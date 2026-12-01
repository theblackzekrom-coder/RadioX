// See tidal_source.h. Adapted in part from g0ldyy/fh6-universal-radio
// (GPL-3.0). Changes from that project: per-process loopback instead of
// endpoint loopback, Windows-side conversion to the sink's 44.1 kHz S16 format,
// app-matched media-session selection, and the AudioSource contract used here.

#include "tidal_source.h"
#include "guard.h"
#include "app_follow.h"
#include "audio_apps.h"

#include "bridge_state.h"
#include "log_file.h"

#include <Windows.h>
#include <TlHelp32.h>
#include <appmodel.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#pragma comment(lib, "runtimeobject.lib")

namespace bridge {

namespace {

using Microsoft::WRL::ComPtr;
namespace media_control = winrt::Windows::Media::Control;
namespace streams = winrt::Windows::Storage::Streams;
using SteadyClock = std::chrono::steady_clock;

// Matches FmodInject's PCM contract.
constexpr uint32_t kSampleRate = 44100;
constexpr uint32_t kChannels = 2;
constexpr uint32_t kFrameBytes = kChannels * sizeof(int16_t);
constexpr uint32_t kBytesPerSecond = kSampleRate * kFrameBytes;

// Cushion accumulated whenever the sink runs dry, to absorb capture jitter.
constexpr size_t kPrimeBytes = kBytesPerSecond * 80 / 1000;
// Upper bound on queued audio. Capture is real time and runs on a different
// clock than the game mixer, so excess is dropped instead of becoming latency.
// Must stay above the 250 ms menu-resume prebuffer in fmod_inject.cpp.
constexpr size_t kMaxBufferedBytes = kBytesPerSecond * 350 / 1000;
// A gap this long means playback stopped; discard any partial cushion.
constexpr auto kStagingStaleAfter = std::chrono::milliseconds(500);

constexpr auto kMediaPollInterval = std::chrono::milliseconds(500);
constexpr auto kAsyncTimeout = std::chrono::seconds(2);
constexpr auto kPlayingHold = std::chrono::milliseconds(1500);
constexpr auto kArtworkSettle = std::chrono::seconds(6);
constexpr auto kArtworkRecheck = std::chrono::seconds(5);
// Auto keeps capturing this long after the last session vanishes.
constexpr auto kFollowGrace = std::chrono::seconds(5);
constexpr uint64_t kMaxArtworkBytes = 4ull * 1024 * 1024;  // logo upload limit
// Below this position a "previous" command would leave the current song.
constexpr uint32_t kAlreadyAtStartMs = 3000;

std::string hresult_text(const char* where, HRESULT hr) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s failed: 0x%08lX", where,
                  static_cast<unsigned long>(hr));
    return buf;
}

std::wstring widen(std::string_view value) {
    if (value.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, value.data(),
                                      static_cast<int>(value.size()),
                                      nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(),
                        static_cast<int>(value.size()), out.data(), n);
    return out;
}

std::string lower_ascii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return value;
}

std::string alphanumerics(const std::string& value) {
    std::string out;
    for (char c : lower_ascii(value)) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out.push_back(c);
    }
    return out;
}

// "YouTube Music.exe" -> "youtubemusic", compared against media-session app ids
// with punctuation removed, so "com.github.th-ch.youtube-music" matches.
std::string session_needle(const std::string& exe) {
    std::string stem = lower_ascii(exe);
    if (stem.ends_with(".exe")) stem.resize(stem.size() - 4);
    return alphanumerics(stem);
}

// Root of the target's process tree: a matching process whose parent does not
// also match. With several independent instances, the one with the most
// matching descendants wins. Returns 0 when the app is not running.
uint32_t find_root_process(const std::wstring& exe) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;

    std::unordered_map<uint32_t, uint32_t> parents;  // matching pid -> parent
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, exe.c_str()) == 0) {
                parents[entry.th32ProcessID] = entry.th32ParentProcessID;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);

    std::unordered_map<uint32_t, size_t> tree_sizes;
    for (const auto& [pid, parent] : parents) {
        uint32_t root = pid;
        std::unordered_set<uint32_t> seen{root};  // PID reuse can form cycles
        for (auto it = parents.find(root);
             it != parents.end() && parents.count(it->second) &&
             seen.insert(it->second).second;
             it = parents.find(root)) {
            root = it->second;
        }
        ++tree_sizes[root];
    }

    uint32_t best = 0;
    size_t best_size = 0;
    for (const auto& [root, size] : tree_sizes) {
        if (size > best_size || (size == best_size && root < best)) {
            best = root;
            best_size = size;
        }
    }
    return best;
}

std::string narrow(const wchar_t* value) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, out.data(), n, nullptr, nullptr);
    out.resize(static_cast<size_t>(n) - 1);
    return out;
}

std::vector<ProcessInfo> running_processes() {
    std::vector<ProcessInfo> out;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            ProcessInfo info;
            info.exe = narrow(entry.szExeFile);
            if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                             entry.th32ProcessID)) {
                wchar_t id[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
                UINT32 length = APPLICATION_USER_MODEL_ID_MAX_LENGTH;
                if (GetApplicationUserModelId(process, &length, id) == ERROR_SUCCESS) {
                    info.app_id = narrow(id);
                }
                CloseHandle(process);
            }
            out.push_back(std::move(info));
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return out;
}

class ActivationHandler final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          Microsoft::WRL::FtmBase,
          IActivateAudioInterfaceCompletionHandler> {
public:
    ActivationHandler() : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~ActivationHandler() {
        if (done_) CloseHandle(done_);
    }

    STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation*) override {
        SetEvent(done_);
        return S_OK;
    }

    HANDLE done() const { return done_; }

private:
    HANDLE done_;
};

HRESULT activate_process_loopback(uint32_t pid, bool exclude,
                                  ComPtr<IAudioClient>& client) {
    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode =
        exclude ? PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE
                : PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;

    PROPVARIANT activation{};
    activation.vt = VT_BLOB;
    activation.blob.cbSize = sizeof(params);
    activation.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    auto handler = Microsoft::WRL::Make<ActivationHandler>();
    if (!handler || !handler->done()) return E_OUTOFMEMORY;

    ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = ActivateAudioInterfaceAsync(
        VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
        &activation, handler.Get(), &operation);
    if (FAILED(hr)) return hr;
    if (WaitForSingleObject(handler->done(), 5000) != WAIT_OBJECT_0) {
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }

    HRESULT activate_hr = E_FAIL;
    ComPtr<IUnknown> unknown;
    hr = operation->GetActivateResult(&activate_hr, &unknown);
    if (FAILED(hr)) return hr;
    if (FAILED(activate_hr)) return activate_hr;
    return unknown.As(&client);
}

// Waits for a WinRT operation with a deadline so an unresponsive media session
// cannot wedge the media thread.
template <typename Operation>
auto await_result(Operation operation)
    -> std::optional<decltype(operation.GetResults())> {
    if (operation.wait_for(kAsyncTimeout) !=
        winrt::Windows::Foundation::AsyncStatus::Completed) {
        operation.Cancel();
        return std::nullopt;
    }
    return operation.GetResults();
}

uint32_t clamp_ms(winrt::Windows::Foundation::TimeSpan span) {
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(span).count();
    if (ms <= 0) return 0;
    return static_cast<uint32_t>(std::min<int64_t>(
        ms, std::numeric_limits<uint32_t>::max()));
}

struct Artwork {
    std::vector<uint8_t> bytes;
    std::string mime;
};

std::optional<Artwork> read_thumbnail(
    const streams::IRandomAccessStreamReference& reference) {
    if (!reference) return std::nullopt;
    try {
        auto stream = await_result(reference.OpenReadAsync());
        if (!stream || !*stream) return std::nullopt;
        const uint64_t size = stream->Size();
        if (size == 0 || size > kMaxArtworkBytes) return std::nullopt;

        streams::DataReader reader{*stream};
        auto loaded =
            await_result(reader.LoadAsync(static_cast<uint32_t>(size)));
        if (!loaded || *loaded != size) return std::nullopt;

        Artwork art;
        art.bytes.resize(static_cast<size_t>(size));
        reader.ReadBytes(winrt::array_view<uint8_t>(
            art.bytes.data(), art.bytes.data() + art.bytes.size()));
        art.mime = winrt::to_string(stream->ContentType());
        if (art.mime.empty()) art.mime = "image/jpeg";
        return art;
    } catch (const winrt::hresult_error&) {
        return std::nullopt;
    }
}

} // namespace

struct ExternalAppSource::Media {
    media_control::GlobalSystemMediaTransportControlsSessionManager manager{
        nullptr};
    std::string track_key;
    // Auto mode.
    std::string followed_id;
    struct Resolved {
        std::string exe;
        SteadyClock::time_point retry_after{};  // while unknown
    };
    std::unordered_map<std::string, Resolved> exe_by_id;
    SteadyClock::time_point last_followed{};
    uint64_t artwork_revision = 0;
    SteadyClock::time_point artwork_settle_until{};
    SteadyClock::time_point artwork_next_check{};

    bool ensure_manager() {
        if (manager) return true;
        auto result = await_result(
            media_control::GlobalSystemMediaTransportControlsSessionManager::
                RequestAsync());
        if (result) manager = *result;
        return static_cast<bool>(manager);
    }

    // The program behind a session id; looked up once, retried while unknown.
    std::string exe_for(const std::string& id) {
        auto found = exe_by_id.find(id);
        if (found != exe_by_id.end() &&
            (!found->second.exe.empty() || SteadyClock::now() < found->second.retry_after)) {
            return found->second.exe;
        }
        std::vector<std::string> audio;
        for (const AudioApp& app : list_audio_apps()) audio.push_back(app.exe);
        const std::string exe = resolve_session_exe(id, running_processes(), audio);
        // Looking costs a walk over every process.
        exe_by_id[id] = {exe, SteadyClock::now() + std::chrono::seconds(5)};
        return exe;
    }

    media_control::GlobalSystemMediaTransportControlsSession follow(
        const Settings& settings, std::vector<std::string>* all_ids) {
        const auto current = manager.GetCurrentSession();
        const std::string current_id =
            current ? winrt::to_string(current.SourceAppUserModelId()) : std::string();
        std::vector<media_control::GlobalSystemMediaTransportControlsSession> found;
        std::vector<SessionInfo> infos;
        for (auto const& session : manager.GetSessions()) {
            SessionInfo info;
            info.id = winrt::to_string(session.SourceAppUserModelId());
            if (all_ids) all_ids->push_back(info.id);
            info.exe = exe_for(info.id);
            info.playing =
                session.GetPlaybackInfo().PlaybackStatus() ==
                media_control::GlobalSystemMediaTransportControlsSessionPlaybackStatus::
                    Playing;
            info.current = info.id == current_id;
            infos.push_back(std::move(info));
            found.push_back(session);
        }
        const int index =
            choose_session(infos, split_favorites(settings.favorites), followed_id);
        if (index < 0) return nullptr;
        followed_id = infos[index].id;
        return found[index];
    }

    // The session belonging to the target app, or null. Never falls back to
    // another app, so we cannot read or control the wrong player.
    media_control::GlobalSystemMediaTransportControlsSession pick(
        const Settings& settings, std::vector<std::string>* all_ids) {
        media_control::GlobalSystemMediaTransportControlsSession best{nullptr};
        if (!ensure_manager()) return best;
        if (settings.target_exe == kAutoTarget) {
            return follow(settings, all_ids);
        }
        // Capturing everything: show and control what Windows calls current.
        if (settings.target_exe == kAllAudioTarget &&
            settings.media_session_id.empty()) {
            for (auto const& session : manager.GetSessions()) {
                if (all_ids) {
                    all_ids->push_back(
                        winrt::to_string(session.SourceAppUserModelId()));
                }
            }
            return manager.GetCurrentSession();
        }
        const std::string wanted = lower_ascii(settings.media_session_id);
        const std::string needle = session_needle(settings.target_exe);
        for (auto const& session : manager.GetSessions()) {
            const std::string app_id =
                winrt::to_string(session.SourceAppUserModelId());
            if (all_ids) all_ids->push_back(app_id);
            const std::string lowered = lower_ascii(app_id);
            const bool match =
                !wanted.empty()
                    ? lowered == wanted
                    : !needle.empty() &&
                          alphanumerics(app_id).find(needle) != std::string::npos;
            if (!match) continue;
            const bool playing =
                session.GetPlaybackInfo().PlaybackStatus() ==
                media_control::
                    GlobalSystemMediaTransportControlsSessionPlaybackStatus::
                        Playing;
            if (!best || playing) best = session;
        }
        return best;
    }
};

ExternalAppSource::ExternalAppSource(const char* id, const char* display_name,
                                     Sink sink, Settings settings)
    : id_(id), display_name_(display_name), sink_(std::move(sink)) {
    configure(std::move(settings));
}

ExternalAppSource::~ExternalAppSource() {
    shutdown();
}

void ExternalAppSource::configure(Settings settings) {
    gain_.store(static_cast<float>(settings.volume_percent) / 100.0f,
                std::memory_order_release);
    {
        std::lock_guard lock(mtx_);
        const bool target_changed =
            settings.target_exe != settings_.target_exe ||
            settings.media_session_id != settings_.media_session_id;
        settings_ = std::move(settings);
        if (!target_changed) return;
        set_followed_locked({});
        clear_media_state_locked();
        capture_error_.clear();
    }
    // The capture thread re-resolves its process when this changes.
    settings_revision_.fetch_add(1, std::memory_order_acq_rel);
    command_cv_.notify_all();
}

void ExternalAppSource::set_followed_locked(const std::string& exe) {
    if (exe == followed_exe_) return;
    followed_exe_ = exe;
    // Makes the capture thread move to the new program.
    follow_revision_.fetch_add(1, std::memory_order_acq_rel);
    if (!exe.empty()) log_info("following " + exe);
}

void ExternalAppSource::shutdown() {
    active_.store(false, std::memory_order_release);
    std::lock_guard lifecycle(lifecycle_mtx_);
    stop_capture();
    {
        std::lock_guard lock(command_mtx_);
        media_stop_ = true;
    }
    command_cv_.notify_all();
    if (media_thread_.joinable()) media_thread_.join();
}

bool ExternalAppSource::is_connected() const {
    if (!active_.load(std::memory_order_acquire)) return false;
    std::lock_guard lock(mtx_);
    return session_found_ || capturing_.load(std::memory_order_acquire);
}

bool ExternalAppSource::is_playing() const {
    return playing_.load(std::memory_order_acquire);
}

SourceTrack ExternalAppSource::last_track() const {
    std::lock_guard lock(mtx_);
    return track_;
}

std::optional<uint32_t> ExternalAppSource::current_position_ms() const {
    std::lock_guard lock(mtx_);
    if (!position_known_) return std::nullopt;
    uint64_t position = position_base_ms_;
    if (playing_.load(std::memory_order_acquire)) {
        position += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                SteadyClock::now() - position_sampled_at_)
                .count());
    }
    if (track_.duration_ms != 0) {
        position = std::min<uint64_t>(position, track_.duration_ms);
    }
    return static_cast<uint32_t>(
        std::min<uint64_t>(position, std::numeric_limits<uint32_t>::max()));
}

std::string ExternalAppSource::app_name() const {
    std::lock_guard lock(mtx_);
    if (settings_.target_exe == kAllAudioTarget) return "All PC audio";
    return app_display_name(settings_.target_exe == kAutoTarget ? followed_exe_
                                                                : settings_.target_exe);
}

void ExternalAppSource::log_info(const std::string& message) const {
    log::info(std::string("[") + id_ + "] " + message);
}

void ExternalAppSource::log_warn(const std::string& message) const {
    log::warn(std::string("[") + id_ + "] " + message);
}

// ---- transport ---------------------------------------------------------------

bool ExternalAppSource::enqueue(Command command) {
    {
        std::lock_guard lock(command_mtx_);
        if (media_stop_) return false;
        // Bounded: if the media session stalls, old commands are worthless.
        if (commands_.size() >= 8) commands_.pop_front();
        commands_.push_back(command);
    }
    command_cv_.notify_all();
    return true;
}

void ExternalAppSource::pause_at_audio_boundary() {
    {
        std::lock_guard lock(mtx_);
        if (playing_.load(std::memory_order_acquire) && position_known_) {
            position_base_ms_ += static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    SteadyClock::now() - position_sampled_at_)
                    .count());
        }
        playing_.store(false, std::memory_order_release);
        playing_hold_until_ = SteadyClock::now() + kPlayingHold;
    }
    enqueue(Command::Pause);
}

void ExternalAppSource::resume_rewound(uint32_t rewind_ms) {
    (void)rewind_ms;  // no reliable seek on external players
    if (!active_.load(std::memory_order_acquire)) return;
    {
        std::lock_guard lock(mtx_);
        position_sampled_at_ = SteadyClock::now();
        playing_.store(true, std::memory_order_release);
        playing_hold_until_ = SteadyClock::now() + kPlayingHold;
    }
    enqueue(Command::Play);
}

bool ExternalAppSource::restart_current_track() {
    {
        std::lock_guard lock(mtx_);
        if (!session_found_) return false;
    }
    return enqueue(Command::Restart);
}

bool ExternalAppSource::next_track() {
    {
        std::lock_guard lock(mtx_);
        if (!window_control_ && (!session_found_ || !can_next_)) return false;
        position_known_ = false;
    }
    return enqueue(Command::Next);
}

bool ExternalAppSource::previous_track() {
    {
        std::lock_guard lock(mtx_);
        if (!window_control_ && (!session_found_ || !can_previous_)) return false;
        position_known_ = false;
    }
    return enqueue(Command::Previous);
}

// ---- lifecycle ---------------------------------------------------------------

void ExternalAppSource::on_activated() {
    std::lock_guard lifecycle(lifecycle_mtx_);
    active_.store(true, std::memory_order_release);
    start_media_thread();
    start_capture();
}

void ExternalAppSource::on_deactivated() {
    std::lock_guard lifecycle(lifecycle_mtx_);
    active_.store(false, std::memory_order_release);
    // The media thread stays up so the pause that follows a source switch is
    // still delivered; it stops polling while inactive.
    stop_capture();
}

void ExternalAppSource::set_pcm_enabled(bool enabled) {
    pcm_enabled_.store(enabled, std::memory_order_release);
}

void ExternalAppSource::publish_state(BridgeStateStore& store) const {
    BridgeState::ExternalAppState state;
    {
        std::lock_guard lock(mtx_);
        state.target_exe = settings_.target_exe;
        state.media_session_id = settings_.media_session_id;
        state.volume_percent = settings_.volume_percent;
        state.favorites = settings_.favorites;
        state.followed_exe = followed_exe_;
        const std::string& shown = settings_.target_exe == kAutoTarget ? followed_exe_
                                   : settings_.target_exe == kAllAudioTarget
                                       ? std::string()
                                       : settings_.target_exe;
        state.app_name = app_display_name(shown);
        state.matched_session = matched_session_;
        state.sessions = sessions_;
        state.session_found = session_found_;
        state.error = !capture_error_.empty() ? capture_error_ : media_error_;
    }
    state.app_running = app_running_.load(std::memory_order_acquire);
    state.capturing = capturing_.load(std::memory_order_acquire);
    state.playing = playing_.load(std::memory_order_acquire);
    store.set_external_source(id_, state);
}

// ---- media session -----------------------------------------------------------

void ExternalAppSource::start_media_thread() {
    if (media_thread_.joinable()) return;
    {
        std::lock_guard lock(command_mtx_);
        media_stop_ = false;
    }
    media_thread_ = std::thread([this] {
        guards::capture.run([this] { media_thread_fn(); });
    });
}

void ExternalAppSource::media_thread_fn() {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (const winrt::hresult_error& e) {
        std::lock_guard lock(mtx_);
        media_error_ = hresult_text("WinRT initialization", e.code());
        return;
    }

    {
        Media media;
        auto next_poll = SteadyClock::now();
        uint64_t seen_revision = settings_revision_.load();
        while (true) {
            std::optional<Command> command;
            {
                std::unique_lock lock(command_mtx_);
                command_cv_.wait_until(lock, next_poll, [&] {
                    return media_stop_ || !commands_.empty() ||
                           seen_revision != settings_revision_.load();
                });
                if (media_stop_) break;
                if (!commands_.empty()) {
                    command = commands_.front();
                    commands_.pop_front();
                }
            }

            const uint64_t revision = settings_revision_.load();
            if (revision != seen_revision) {
                seen_revision = revision;
                media.track_key.clear();
                next_poll = SteadyClock::now();
            }

            try {
                if (command) {
                    run_command(media, *command);
                    next_poll = std::min(
                        next_poll,
                        SteadyClock::now() + std::chrono::milliseconds(200));
                }
                if (SteadyClock::now() >= next_poll) {
                    next_poll = SteadyClock::now() + kMediaPollInterval;
                    if (active_.load(std::memory_order_acquire)) {
                        poll_media(media);
                    } else {
                        media.track_key.clear();
                    }
                }
            } catch (const winrt::hresult_error& e) {
                // Sessions disappear while we use them; reacquire next poll.
                media.manager = nullptr;
                std::lock_guard lock(mtx_);
                media_error_ = hresult_text("Media session", e.code());
                session_found_ = false;
            } catch (const std::exception& e) {
                std::lock_guard lock(mtx_);
                media_error_ = std::string("Media session: ") + e.what();
                session_found_ = false;
            }
        }
    }
    winrt::uninit_apartment();
}

void ExternalAppSource::run_command(Media& media, Command command) {
    Settings settings;
    {
        std::lock_guard lock(mtx_);
        settings = settings_;
    }
    auto session = media.pick(settings, nullptr);
    if (!session && settings.target_exe != kAutoTarget &&
        command != Command::Restart) {
        void* window = find_app_window(widen(settings.target_exe));
        const AppCommand message =
            command == Command::Pause  ? AppCommand::Pause
            : command == Command::Play ? AppCommand::Play
            : command == Command::Next ? AppCommand::Next
                                       : AppCommand::Previous;
        if (send_app_command(window, message)) return;
    }
    if (!session) {
        log_warn("no media session for " + settings.target_exe +
                 "; transport command dropped");
        return;
    }

    std::optional<bool> ok;
    switch (command) {
    case Command::Pause:
        ok = await_result(session.TryPauseAsync());
        break;
    case Command::Play:
        ok = await_result(session.TryPlayAsync());
        break;
    case Command::Next:
        ok = await_result(session.TrySkipNextAsync());
        break;
    case Command::Previous:
        ok = await_result(session.TrySkipPreviousAsync());
        break;
    case Command::Restart: {
        // Not a seek: Tidal accepts position changes and ignores them.
        // "Previous" restarts the song once it is a few seconds in.
        const auto position = current_position_ms();
        if (position && *position < kAlreadyAtStartMs) return;
        ok = await_result(session.TrySkipPreviousAsync());
        break;
    }
    }
    if (!ok || !*ok) {
        log_warn("media session rejected transport command " +
                 std::to_string(static_cast<int>(command)));
        std::lock_guard lock(mtx_);
        playing_hold_until_ = {};  // let the next poll show the real state
    }
}

void ExternalAppSource::clear_media_state_locked() {
    windows_current_.store(false, std::memory_order_release);
    track_ = {};
    matched_session_.clear();
    media_error_.clear();
    session_found_ = false;
    can_next_ = false;
    can_previous_ = false;
    position_known_ = false;
    window_control_ = false;
    playing_hold_until_ = {};
    playing_.store(false, std::memory_order_release);
}

bool ExternalAppSource::poll_window(const Settings& settings, uint64_t revision,
                                    std::vector<std::string>& ids) {
    const bool everything = settings.target_exe == kAllAudioTarget;
    if (settings.target_exe == kAutoTarget) return false;
    std::string title;
    const bool window =
        !everything && find_app_window(widen(settings.target_exe), &title);
    if (!window && !app_running_.load(std::memory_order_acquire)) return false;
    const uint64_t heard = last_audible_ms_.load(std::memory_order_acquire);
    const bool audible = heard && GetTickCount64() - heard < kAudibleHoldMs;

    SourceTrack next;
    std::string name = settings.target_exe;
    if (name.size() > 4) name.resize(name.size() - 4);  // ".exe"
    next.title = everything ? "All PC audio" : title.empty() ? name : title;
    next.artist = everything ? "" : name;
    next.uri = std::string(id_) + ":" + next.title + '\x1f' + next.artist;

    std::lock_guard lock(mtx_);
    if (revision != settings_revision_.load()) return true;
    track_ = std::move(next);
    matched_session_.clear();
    sessions_ = std::move(ids);
    media_error_.clear();
    session_found_ = false;
    can_next_ = can_previous_ = false;
    position_known_ = false;
    window_control_ = window;
    windows_current_.store(false, std::memory_order_release);
    if (SteadyClock::now() >= playing_hold_until_) {
        playing_.store(audible, std::memory_order_release);
    }
    return true;
}

void ExternalAppSource::poll_media(Media& media) {
    Settings settings;
    uint64_t revision = 0;
    {
        std::lock_guard lock(mtx_);
        settings = settings_;
        revision = settings_revision_.load();
    }

    std::vector<std::string> ids;
    auto session = media.pick(settings, &ids);
    if (settings.target_exe == kAutoTarget) {
        const std::string exe =
            session ? media.exe_for(winrt::to_string(session.SourceAppUserModelId()))
                    : std::string();
        std::lock_guard lock(mtx_);
        if (revision != settings_revision_.load()) return;
        if (session) {
            media.last_followed = SteadyClock::now();
            set_followed_locked(exe);
            media_error_.clear();
        } else if (SteadyClock::now() - media.last_followed > kFollowGrace) {
            set_followed_locked({});
        }
    }
    if (!session) {
        if (poll_window(settings, revision, ids)) {
            media.track_key.clear();
            return;
        }
        std::lock_guard lock(mtx_);
        if (revision != settings_revision_.load()) return;
        clear_media_state_locked();
        sessions_ = std::move(ids);
        media.track_key.clear();
        return;
    }

    const auto current = media.manager.GetCurrentSession();
    windows_current_.store(
        current && current.SourceAppUserModelId() == session.SourceAppUserModelId(),
        std::memory_order_release);

    auto properties = await_result(session.TryGetMediaPropertiesAsync());
    if (!properties || !*properties) return;

    SourceTrack next;
    next.title = winrt::to_string(properties->Title());
    next.artist = winrt::to_string(properties->Artist());
    if (next.artist.empty()) {
        next.artist = winrt::to_string(properties->AlbumArtist());
    }
    next.album = winrt::to_string(properties->AlbumTitle());

    const auto playback = session.GetPlaybackInfo();
    const bool session_playing =
        playback.PlaybackStatus() ==
        media_control::GlobalSystemMediaTransportControlsSessionPlaybackStatus::
            Playing;
    // Capturing everything, a program without a media session may be the one
    // making the sound while Windows' current session sits paused.
    const uint64_t heard = last_audible_ms_.load(std::memory_order_acquire);
    const bool playing =
        session_playing || (settings.target_exe == kAllAudioTarget && heard &&
                            GetTickCount64() - heard < kAudibleHoldMs);
    const auto controls = playback.Controls();

    const auto timeline = session.GetTimelineProperties();
    const auto span = timeline.EndTime() - timeline.StartTime();
    next.duration_ms = clamp_ms(span);
    bool position_known = next.duration_ms != 0;
    uint32_t position = 0;
    if (position_known) {
        auto elapsed = timeline.Position() - timeline.StartTime();
        // Players publish the timeline infrequently; extrapolate while playing.
        const auto age = winrt::clock::now() - timeline.LastUpdatedTime();
        if (session_playing && age.count() > 0 && age < span) elapsed += age;
        position = std::min(clamp_ms(elapsed), next.duration_ms);
    }

    std::string key;
    if (!next.title.empty()) {
        key = next.title + '\x1f' + next.artist + '\x1f' + next.album;
        next.uri = std::string(id_) + ":" + key;
    }

    const auto now = SteadyClock::now();
    const bool changed = key != media.track_key;
    if (changed) {
        media.track_key = key;
        media.artwork_settle_until = now + kArtworkSettle;
        media.artwork_next_check = now;
    }

    // Thumbnails often arrive after the title, and may briefly still show the
    // previous song, so keep rereading until the track has settled.
    std::optional<Artwork> art;
    if (!key.empty() && now >= media.artwork_next_check) {
        art = read_thumbnail(properties->Thumbnail());
        media.artwork_next_check =
            now < media.artwork_settle_until ? now : now + kArtworkRecheck;
    }

    std::lock_guard lock(mtx_);
    if (revision != settings_revision_.load()) return;

    if (!changed) {
        next.artwork_key = std::move(track_.artwork_key);
        next.artwork_mime = std::move(track_.artwork_mime);
        next.artwork_bytes = std::move(track_.artwork_bytes);
    }
    if (art && art->bytes != next.artwork_bytes) {
        next.artwork_key = std::string(id_) + ":art:" +
                           std::to_string(++media.artwork_revision);
        next.artwork_mime = std::move(art->mime);
        next.artwork_bytes = std::move(art->bytes);
    }
    next.artwork_loading = !key.empty() && next.artwork_bytes.empty() &&
                           now < media.artwork_settle_until;
    if (next.artwork_loading && next.artwork_key.empty()) {
        next.artwork_key = std::string(id_) + ":pending:" +
                           std::to_string(media.artwork_revision);
    }

    track_ = std::move(next);
    matched_session_ = winrt::to_string(session.SourceAppUserModelId());
    sessions_ = std::move(ids);
    media_error_.clear();
    session_found_ = true;
    window_control_ = false;
    can_next_ = controls.IsNextEnabled();
    can_previous_ = controls.IsPreviousEnabled();
    if (now >= playing_hold_until_) {
        playing_.store(playing, std::memory_order_release);
    }
    position_known_ = position_known;
    position_base_ms_ = position;
    position_sampled_at_ = now;
}

// ---- capture -----------------------------------------------------------------

void ExternalAppSource::start_capture() {
    if (capture_thread_.joinable()) return;
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop) {
        set_capture_error("Could not create capture event");
        return;
    }
    capture_stop_event_ = stop;
    capture_thread_ = std::thread([this, stop] {
        guards::capture.run([&] { capture_thread_fn(stop); });
    });
}

void ExternalAppSource::stop_capture() {
    if (capture_stop_event_) SetEvent(capture_stop_event_);
    if (capture_thread_.joinable()) capture_thread_.join();
    if (capture_stop_event_) {
        CloseHandle(capture_stop_event_);
        capture_stop_event_ = nullptr;
    }
}

void ExternalAppSource::set_capture_error(std::string error) {
    std::lock_guard lock(mtx_);
    if (capture_error_ == error) return;  // retries would flood the log
    capture_error_ = std::move(error);
    if (!capture_error_.empty()) log_warn(capture_error_);
}

void ExternalAppSource::capture_thread_fn(void* stop_event) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com)) {
        set_capture_error(hresult_text("CoInitializeEx", com));
        return;
    }
    do {
        std::wstring exe;
        {
            std::lock_guard lock(mtx_);
            exe = widen(settings_.target_exe == kAutoTarget ? followed_exe_
                                                            : settings_.target_exe);
        }
        // "*": everything but this process, which inside the game is the game.
        const bool everything = exe == widen(kAllAudioTarget);
        const uint32_t pid = everything    ? GetCurrentProcessId()
                             : exe.empty() ? 0
                                           : find_root_process(exe);
        app_running_.store(pid != 0, std::memory_order_release);
        if (pid != 0) {
            capture_process(pid, stop_event, everything);
        } else {
            set_capture_error({});
        }
    } while (WaitForSingleObject(stop_event, 1000) == WAIT_TIMEOUT);
    app_running_.store(false, std::memory_order_release);
    CoUninitialize();
}

void ExternalAppSource::capture_process(uint32_t pid, void* stop_event,
                                        bool exclude) {
    const uint64_t revision = settings_revision_.load(std::memory_order_acquire);
    const uint64_t followed = follow_revision_.load(std::memory_order_acquire);

    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) {
        set_capture_error("Could not open target process (is it running as "
                          "administrator?)");
        return;
    }
    HANDLE samples_ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    HRESULT hr = samples_ready ? S_OK : E_OUTOFMEMORY;
    const char* stage = "CreateEvent";
    if (SUCCEEDED(hr)) {
        stage = "Process loopback activation";
        hr = activate_process_loopback(pid, exclude, client);
    }
    if (SUCCEEDED(hr)) {
        // Process loopback has no mix format; Windows converts to the one we
        // ask for, which is exactly what the sink consumes.
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = static_cast<WORD>(kChannels);
        format.nSamplesPerSec = kSampleRate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = static_cast<WORD>(kFrameBytes);
        format.nAvgBytesPerSec = kBytesPerSecond;
        stage = "IAudioClient::Initialize";
        hr = client->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            2'000'000 /* 200 ms */, 0, &format, nullptr);
    }
    if (SUCCEEDED(hr)) {
        stage = "IAudioClient::SetEventHandle";
        hr = client->SetEventHandle(samples_ready);
    }
    if (SUCCEEDED(hr)) {
        stage = "IAudioClient::GetService";
        hr = client->GetService(IID_PPV_ARGS(&capture));
    }
    if (SUCCEEDED(hr)) {
        stage = "IAudioClient::Start";
        hr = client->Start();
    }

    if (SUCCEEDED(hr)) {
        set_capture_error({});
        capturing_.store(true, std::memory_order_release);
        log_info(std::string(exclude ? "capturing everything except pid "
                                     : "capturing process tree of pid ") +
                 std::to_string(pid));
        staging_.clear();

        const HANDLE handles[] = {static_cast<HANDLE>(stop_event), process,
                                  samples_ready};
        std::vector<int16_t> silence;
        while (revision == settings_revision_.load(std::memory_order_acquire) &&
               followed == follow_revision_.load(std::memory_order_acquire)) {
            const DWORD wait =
                WaitForMultipleObjects(3, handles, FALSE, 500);
            if (wait == WAIT_OBJECT_0 || wait == WAIT_OBJECT_0 + 1 ||
                wait == WAIT_FAILED) {
                break;
            }
            UINT32 packet = 0;
            stage = "IAudioCaptureClient::GetNextPacketSize";
            while (SUCCEEDED(hr = capture->GetNextPacketSize(&packet)) &&
                   packet > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                stage = "IAudioCaptureClient::GetBuffer";
                hr = capture->GetBuffer(&data, &frames, &flags, nullptr,
                                        nullptr);
                if (FAILED(hr)) break;
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || !data) {
                    silence.assign(static_cast<size_t>(frames) * kChannels, 0);
                    deliver_pcm(silence.data(), frames);
                } else {
                    deliver_pcm(reinterpret_cast<const int16_t*>(data), frames);
                }
                capture->ReleaseBuffer(frames);
            }
            if (FAILED(hr)) break;
        }
        client->Stop();
        capturing_.store(false, std::memory_order_release);
        log_info("capture stopped");
    }

    if (FAILED(hr)) set_capture_error(hresult_text(stage, hr));
    if (samples_ready) CloseHandle(samples_ready);
    CloseHandle(process);
}

void ExternalAppSource::deliver_pcm(const int16_t* samples, size_t frames) {
    if (frames == 0) return;
    // Quieter than about -60 dB counts as silence.
    for (size_t i = 0; i < frames * kChannels; ++i) {
        if (samples[i] > 32 || samples[i] < -32) {
            last_audible_ms_.store(GetTickCount64(), std::memory_order_release);
            break;
        }
    }
    const auto now = SteadyClock::now();
    if (now - last_packet_at_ > kStagingStaleAfter) staging_.clear();
    last_packet_at_ = now;

    // Dropping while the sink is closed keeps old audio from playing later.
    if (!pcm_enabled_.load(std::memory_order_acquire) || !sink_.accepting()) {
        staging_.clear();
        return;
    }

    const size_t buffered = sink_.buffered_bytes();
    if (buffered > kMaxBufferedBytes) return;

    const float gain = gain_.load(std::memory_order_acquire);
    if (buffered != 0 && staging_.empty()) {
        sink_.feed(samples, frames, gain);
        return;
    }

    staging_.insert(staging_.end(), samples, samples + frames * kChannels);
    if (staging_.size() * sizeof(int16_t) >= kPrimeBytes) {
        sink_.feed(staging_.data(), staging_.size() / kChannels, gain);
        staging_.clear();
    }
}

} // namespace bridge
