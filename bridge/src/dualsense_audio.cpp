#include "dualsense_audio.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <wtypes.h>
#include <initguid.h>
#include <propkeydef.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>

#include <chrono>
#include <vector>

namespace bridge::haptics {

namespace {

template <class T>
struct ComPtr {
    T* p = nullptr;
    ~ComPtr() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() { return p; }
    explicit operator bool() const { return p != nullptr; }
};

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    return out;
}

}  // namespace

bool DualSenseAudio::start(FloatRing* ring, std::string& error) {
    if (running()) return true;
    stop_.store(false);
    startup_state_.store(0);
    startup_error_.clear();
    name_.clear();
    thread_ = std::thread([this, ring] { run(ring); });
    for (int i = 0; i < 100 && startup_state_.load() == 0; ++i) Sleep(50);
    if (startup_state_.load() != 1) {
        error = startup_error_.empty() ? "the audio endpoint did not start" : startup_error_;
        stop_.store(true);
        if (thread_.joinable()) thread_.join();
        return false;
    }
    return true;
}

void DualSenseAudio::stop() {
    stop_.store(true);
    if (thread_.joinable()) thread_.join();
    running_.store(false);
}

void DualSenseAudio::run(FloatRing* ring) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    auto fail = [&](const std::string& why) {
        startup_error_ = why;
        startup_state_.store(2);
    };
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX* format = nullptr;
    HANDLE event = nullptr;
    bool started = false;
    do {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator)))) {
            fail("cannot open the Windows audio device list");
            break;
        }
        if (FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices))) {
            fail("cannot list the audio outputs");
            break;
        }
        UINT count = 0;
        devices->GetCount(&count);
        for (UINT i = 0; i < count && !device; ++i) {
            ComPtr<IMMDevice> candidate;
            if (FAILED(devices->Item(i, &candidate))) continue;
            ComPtr<IPropertyStore> props;
            if (FAILED(candidate->OpenPropertyStore(STGM_READ, &props))) continue;
            PROPVARIANT name;
            PropVariantInit(&name);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR &&
                wcsstr(name.pwszVal, L"Wireless Controller")) {
                name_ = narrow(name.pwszVal);
                device.p = candidate.p;
                candidate.p = nullptr;
            }
            PropVariantClear(&name);
        }
        if (!device) {
            fail("no \"Wireless Controller\" audio output: the DualSense is not wired by USB, or something (Steam Input, a remapper) has hidden its audio device");
            break;
        }
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client)))) {
            fail("the controller's audio output is in use by another program");
            break;
        }
        if (FAILED(client->GetMixFormat(&format)) || !format) {
            fail("cannot read the controller's audio format");
            break;
        }
        if (format->nChannels < 4) {
            fail("the controller's audio output has " + std::to_string(format->nChannels) +
                 " channels; the haptics need 4 (is it set to stereo in Windows' sound settings?)");
            break;
        }
        bool is_float = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
            is_float = ext->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT;
        }
        if (!is_float || format->wBitsPerSample != 32 || format->nSamplesPerSec != 48000) {
            fail("the controller's audio format is not 48 kHz 32-bit float; set it to that in Windows' sound settings");
            break;
        }
        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event || FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                                200000, 0, format, nullptr))) {
            fail("cannot open the controller's audio output in shared mode");
            break;
        }
        client->SetEventHandle(event);
        UINT32 buffer_frames = 0;
        client->GetBufferSize(&buffer_frames);
        if (FAILED(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render)))) {
            fail("cannot get the render service");
            break;
        }
        // Start with silence.
        BYTE* data = nullptr;
        if (SUCCEEDED(render->GetBuffer(buffer_frames, &data))) render->ReleaseBuffer(buffer_frames, AUDCLNT_BUFFERFLAGS_SILENT);
        if (FAILED(client->Start())) {
            fail("cannot start the controller's audio output");
            break;
        }
        started = true;
        running_.store(true, std::memory_order_release);
        startup_state_.store(1);
        std::vector<float> scratch(4 * 4096);
        const WORD channels = format->nChannels;
        while (!stop_.load(std::memory_order_acquire)) {
            if (WaitForSingleObject(event, 100) != WAIT_OBJECT_0) continue;
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) break;   // device removed
            UINT32 frames = buffer_frames - padding;
            if (frames == 0) continue;
            if (frames > 4096) frames = 4096;
            if (FAILED(render->GetBuffer(frames, &data))) break;
            const size_t served = render_dualsense(*ring, scratch.data(), frames);
            frames_.fetch_add(served);
            if (served < frames) underruns_.fetch_add(1);
            auto* out = reinterpret_cast<float*>(data);
            for (UINT32 i = 0; i < frames; ++i) {
                for (WORD c = 0; c < channels; ++c) out[i * channels + c] = c < 4 ? scratch[4 * i + c] : 0.0f;
            }
            render->ReleaseBuffer(frames, 0);
        }
    } while (false);
    if (started) {
        client->Stop();
        // Leave the actuators silent.
        UINT32 padding = 0;
        BYTE* data = nullptr;
        UINT32 size = 0;
        if (SUCCEEDED(client->GetBufferSize(&size)) && SUCCEEDED(client->GetCurrentPadding(&padding)) && size > padding &&
            SUCCEEDED(render->GetBuffer(size - padding, &data))) {
            render->ReleaseBuffer(size - padding, AUDCLNT_BUFFERFLAGS_SILENT);
        }
    }
    if (format) CoTaskMemFree(format);
    if (event) CloseHandle(event);
    running_.store(false, std::memory_order_release);
    if (startup_state_.load() == 0) fail("stopped");
    if (SUCCEEDED(co)) CoUninitialize();
}

}  // namespace bridge::haptics
