#include "haptics_hook.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace bridge::haptics {

namespace {

struct VIBRATION { WORD left, right; };
using SetStateFn = DWORD(WINAPI*)(DWORD, VIBRATION*);

struct Patched { void** slot; void* original; };
std::mutex g_mutex;              // scan / restore only, never the hook path
std::mutex g_tap_mutex;
std::vector<Patched> g_patched;
SetStateFn g_real = nullptr;     // first real XInputSetState seen
const wchar_t* const kDlls[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll",
                                L"xinput1_2.dll", L"xinput1_1.dll"};
std::atomic<bool> g_first_call[2] = {};

uint64_t qpc_us() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<uint64_t>(c.QuadPart) * 1000000ull / static_cast<uint64_t>(freq.QuadPart);
}

int patch_module(HMODULE module, const std::vector<void*>& targets, void* replacement) {
    auto* base = reinterpret_cast<BYTE*>(module);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return 0;
    int count = 0;
    for (auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
         imp->Name; ++imp) {
        auto* name = reinterpret_cast<const char*>(base + imp->Name);
        if (_strnicmp(name, "xinput", 6) != 0) continue;
        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        for (; thunk->u1.Function; ++thunk) {
            void** slot = reinterpret_cast<void**>(&thunk->u1.Function);
            bool match = false;
            for (void* t : targets) match = match || *slot == t;
            if (!match) continue;
            DWORD old = 0;
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
            g_patched.push_back({slot, *slot});
            *slot = replacement;
            VirtualProtect(slot, sizeof(void*), old, &old);
            ++count;
        }
    }
    return count;
}

// A module we cannot read is left alone.
int guarded_patch(HMODULE m, const std::vector<void*>& targets, void* replacement) {
    __try {
        return patch_module(m, targets, replacement);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

}  // namespace

void (*g_haptics_logger)(const char*) = nullptr;

uint64_t Hook::clock_us() { return qpc_us(); }

Hook& Hook::instance() {
    static Hook hook;
    return hook;
}

float Hook::delay_ms() const {
    const bool audio = path() == Path::DualSenseAudio;
    const float base = audio ? kAudioBaseMs : kRumbleBaseMs;
    const float offset = (audio ? settings_.offset_audio_ms : settings_.offset_rumble_ms).load(std::memory_order_relaxed);
    return std::max(0.0f, base + std::clamp(offset, kOffsetMinMs, kOffsetMaxMs));
}

bool Hook::output_allowed(uint64_t now_us) const {
    if (!settings_.enabled.load(std::memory_order_relaxed) || safe_.load(std::memory_order_relaxed) ||
        faulted_.load(std::memory_order_relaxed)) {
        return false;
    }
    if (feel_test_running(now_us)) return true;
    return driving_.load(std::memory_order_relaxed) || !settings_.off_in_menus.load(std::memory_order_relaxed);
}

void Hook::push(const Features& f, uint64_t t_us) {
    if (!settings_.enabled.load(std::memory_order_relaxed) || safe_.load(std::memory_order_relaxed)) return;
    queue_.push(t_us ? t_us : qpc_us(), f, delay_ms());
}

void Hook::set_safe_mode(bool on) {
    const bool was = safe_.exchange(on, std::memory_order_relaxed);
    if (on) restore();
    if (was != on && g_haptics_logger) g_haptics_logger(on ? "testrec: event=safe-mode on" : "testrec: event=safe-mode off");
}

int Hook::scan() {
    if (safe_.load() || faulted_.load() || !settings_.enabled.load()) return xinput_patched_.load();
    wgi_scan(false);  // Windows.Gaming.Input: what FH5 uses
    std::lock_guard lock(g_mutex);
    std::vector<void*> targets;
    for (const wchar_t* dll : kDlls) {
        HMODULE m = GetModuleHandleW(dll);
        if (!m) continue;
        if (void* p = reinterpret_cast<void*>(GetProcAddress(m, "XInputSetState"))) {
            targets.push_back(p);
            if (!g_real) g_real = reinterpret_cast<SetStateFn>(p);
        }
    }
    if (targets.empty()) return xinput_patched_.load();
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Hook::hooked_xinput_set_state), &self);
    std::vector<HMODULE> mods(512);
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods.data(),
                            static_cast<DWORD>(mods.size() * sizeof(HMODULE)), &needed)) {
        return xinput_patched_.load();
    }
    mods.resize(std::min<size_t>(mods.size(), needed / sizeof(HMODULE)));
    for (HMODULE m : mods) {
        // Our own module is left alone, unless we are linked into the program
        // itself (the stand-in game in the tests).
        if (m == self && self != GetModuleHandleW(nullptr)) continue;
        guarded_patch(m, targets, reinterpret_cast<void*>(&Hook::hooked_xinput_set_state));
    }
    xinput_patched_.store(static_cast<int>(g_patched.size()));
    return xinput_patched_.load();
}

void Hook::restore() {
    wgi_restore();
    wgi_patched_.store(false);
    std::lock_guard lock(g_mutex);
    for (const Patched& p : g_patched) {
        DWORD old = 0;
        if (VirtualProtect(p.slot, sizeof(void*), PAGE_READWRITE, &old)) {
            *p.slot = p.original;
            VirtualProtect(p.slot, sizeof(void*), old, &old);
        }
    }
    g_patched.clear();
    xinput_patched_.store(0);
}

void Hook::fault(const char* why) {
    std::snprintf(fault_, sizeof(fault_), "%s", why);
    faulted_.store(true);
    restore();  // the game's own rumble path, untouched
    if (g_haptics_logger) {
        char line[200];
        std::snprintf(line, sizeof(line), "testrec: event=feature-fault feature=haptics why=\"%.120s\"", why);
        g_haptics_logger(line);
    }
}

void Hook::log_sample(const Sample& s) {
    const size_t h = log_head_.load(std::memory_order_relaxed);
    log_[h % kLog] = s;
    log_head_.store(h + 1, std::memory_order_release);
}

// ---- the merge --------------------------------------------------------------------

void Hook::merge(Api api, const float game[4], float out[4], uint64_t t_us) {
    const int a = static_cast<int>(api);
    calls_[a].hit(t_us);
    last_call_us_.store(t_us, std::memory_order_relaxed);
    if (!g_first_call[a].exchange(true) && g_haptics_logger) {
        g_haptics_logger(api == Api::XInput ? "[haptics] the game calls XInputSetState"
                                            : "[haptics] the game calls Windows.Gaming.Input IGamepad::put_Vibration");
    }
    float g[4];
    for (int i = 0; i < 4; ++i) {
        g[i] = std::clamp(game[i], 0.0f, 1.0f);
        game_[i].store(g[i], std::memory_order_relaxed);
        out[i] = g[i];
    }
    // The audio path measures the game's rumble to step back; it never changes it.
    const float duck = settings_.game_priority.load(std::memory_order_relaxed);
    const float level = std::max({g[0], g[1], 0.5f * (g[2] + g[3])});
    const float want = 1.0f - level * duck;
    const float old = duck_gain_.load(std::memory_order_relaxed);
    duck_gain_.store(want < old ? want : old + (want - old) * 0.15f, std::memory_order_relaxed);

    if (!settings_.enabled.load(std::memory_order_relaxed) || safe_.load(std::memory_order_relaxed) ||
        faulted_.load(std::memory_order_relaxed)) {
        for (int i = 0; i < 4; ++i) { music_[i].store(0); out_[i].store(out[i]); }
        return;
    }
    Features f = latest_;
    Features due;
    if (queue_.take(t_us, due)) {
        latest_ = f = due;
        last_audio_us_ = t_us;
    } else if (t_us - last_audio_us_ > 300'000ull) {
        latest_ = f = {};   // no fresh audio: fall to zero rather than hang
    }
    Motors m;
    if (path() == Path::Rumble && output_allowed(t_us)) m = shaper_.shape(f, settings_);
    else shaper_.prev_left = shaper_.prev_right = 0;
    const float music[4] = {m.left, m.right, m.trigger_left, m.trigger_right};
    for (int i = 0; i < 4; ++i) {
        out[i] = merge_motor(g[i], music[i], duck);
        music_[i].store(music[i], std::memory_order_relaxed);
        out_[i].store(out[i], std::memory_order_relaxed);
    }
    log_sample({static_cast<uint32_t>(t_us / 1000), g[0], g[1], music[0], music[1], out[0], out[1]});
}

unsigned long __stdcall Hook::hooked_xinput_set_state(unsigned long user, void* vibration) {
    Hook& h = instance();
    SetStateFn real = g_real;
    if (!real) return ERROR_DEVICE_NOT_CONNECTED;
    auto* v = static_cast<VIBRATION*>(vibration);
    if (!v || h.faulted_.load(std::memory_order_relaxed)) return real(user, v);
    VIBRATION out = *v;
    __try {
        if (user == 0) {
            const float game[4] = {from_word(v->left), from_word(v->right), 0, 0};
            float merged[4];
            h.merge(Api::XInput, game, merged, qpc_us());
            out.left = to_word(merged[0]);
            out.right = to_word(merged[1]);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        h.fault("merge raised an exception");
        return real(user, v);
    }
    return real(user, &out);
}

void Hook::set_xinput_backend_for_test(void* function) { g_real = reinterpret_cast<SetStateFn>(function); }

// ---- calibration ---------------------------------------------------------------------

void Hook::start_feel_test(uint64_t now_us) {
    const uint64_t t = now_us ? now_us : qpc_us();
    std::lock_guard lock(g_tap_mutex);
    tap_count_ = 0;
    last_calibration_.store(-999.0f);
    next_beat_us_.store(t + 300'000ull);
    feel_start_us_.store(t | 1);
    if (g_haptics_logger) g_haptics_logger("testrec: event=feel-test start");
}

void Hook::stop_feel_test() {
    if (feel_start_us_.exchange(0) && g_haptics_logger) g_haptics_logger("testrec: event=feel-test stop");
}

bool Hook::feel_test_running(uint64_t now_us) const {
    const uint64_t s = feel_start_us_.load(std::memory_order_relaxed);
    if (!s) return false;
    const uint64_t t = now_us ? now_us : qpc_us();
    return t >= s && t - s < 120'000'000ull;
}

int Hook::beat_in_block(uint64_t block_start_us, size_t frames, float rate) {
    if (!feel_test_running(block_start_us)) return -1;
    const uint64_t period = static_cast<uint64_t>(kBeatPeriodMs * 1000.0);
    uint64_t next = next_beat_us_.load(std::memory_order_relaxed);
    if (next + period < block_start_us) {   // stalled: jump to the next beat on the grid
        next += ((block_start_us - next) / period) * period;
    }
    const uint64_t end = block_start_us + static_cast<uint64_t>(frames * 1e6 / rate);
    if (next >= block_start_us && next < end) {
        next_beat_us_.store(next + period, std::memory_order_relaxed);
        return static_cast<int>((next - block_start_us) * rate / 1e6);
    }
    next_beat_us_.store(next, std::memory_order_relaxed);
    return -1;
}

int Hook::add_tap(double now_ms, std::string& result) {
    std::lock_guard lock(g_tap_mutex);
    if (!feel_test_running(0)) { result = "start the Feel test first"; return 0; }
    if (tap_count_ < 16) taps_[tap_count_++] = now_ms;
    if (tap_count_ < 8) return tap_count_;
    const double beat0_ms = (feel_start_us_.load() & ~1ull) / 1000.0 + 300.0;
    double delay = 0;
    if (tap_delay_ms(taps_, tap_count_, beat0_ms, delay)) {
        const bool audio = path() == Path::DualSenseAudio;
        const float offset = offset_for_delay(delay, audio ? kAudioBaseMs : kRumbleBaseMs);
        (audio ? settings_.offset_audio_ms : settings_.offset_rumble_ms).store(offset);
        last_calibration_.store(static_cast<float>(delay));
        char buf[96];
        std::snprintf(buf, sizeof(buf), "delay %.0f ms, offset %.0f ms saved", delay, offset);
        result = buf;
        if (g_haptics_logger) {
            char line[160];
            std::snprintf(line, sizeof(line), "testrec: event=calibration tap-along delayMs=%.0f offsetMs=%.0f", delay, offset);
            g_haptics_logger(line);
        }
    } else {
        result = "the taps were too uneven; try again";
        if (g_haptics_logger) g_haptics_logger("testrec: event=calibration tap-along rejected (taps too uneven)");
    }
    tap_count_ = 0;
    return 8;
}

// ---- status ------------------------------------------------------------------------------

std::vector<Sample> Hook::recent_samples(size_t count) const {
    std::vector<Sample> out;
    const size_t h = log_head_.load(std::memory_order_acquire);
    count = std::min({count, kLog, h});
    for (size_t i = h - count; i < h; ++i) out.push_back(log_[i % kLog]);
    return out;
}

Hook::Snapshot Hook::snapshot() const {
    Snapshot s{};
    const uint64_t t = qpc_us();
    const bool audio = path() == Path::DualSenseAudio;
    s.api = calls_[1].total() ? "Windows.Gaming.Input" : calls_[0].total() ? "XInput" : "none seen yet";
    s.calls_per_second = calls_[0].per_second(t) + calls_[1].per_second(t);
    s.state = faulted_.load() ? "fault" : safe_.load() ? "safe" : !settings_.enabled.load() ? "off" : "on";
    s.path = audio ? "dualsense-audio" : "rumble";
    for (int i = 0; i < 4; ++i) {
        s.game[i] = game_[i].load(); s.music[i] = music_[i].load(); s.out[i] = out_[i].load();
    }
    s.offset_ms = (audio ? settings_.offset_audio_ms : settings_.offset_rumble_ms).load();
    s.last_calibration_ms = last_calibration_.load();
    s.feel_test = feel_test_running(t);
    s.safe = safe_.load();
    s.faulted = faulted_.load();
    return s;
}

std::string Hook::status_json() const {
    char buf[1400];
    const uint64_t t = qpc_us();
    const uint64_t last = last_call_us_.load();
    const bool calling = last && t - last < 1'000'000ull;
    const bool hooked = xinput_patched_.load() > 0 || wgi_patched_.load();
    const bool audio = path() == Path::DualSenseAudio;
    const char* state = faulted_.load() ? "fault" : safe_.load() ? "safe" :
        !settings_.enabled.load() ? "off" : (!hooked && !audio) ? "not hooked" :
        (calling || audio) ? "active" : "waiting for the game";
    const int xi = calls_[0].per_second(t), wg = calls_[1].per_second(t);
    const char* api = (calls_[1].total() ? "Windows.Gaming.Input" : calls_[0].total() ? "XInput" : "none seen yet");
    const float off = (audio ? settings_.offset_audio_ms : settings_.offset_rumble_ms).load();
    std::snprintf(buf, sizeof(buf),
        "{\"state\":\"%s\",\"path\":\"%s\",\"xinputSlots\":%d,\"wgiPatched\":%s,\"wgiGamepads\":%d,"
        "\"gameApi\":\"%s\",\"callsPerSecond\":%d,\"apis\":{\"xinput\":{\"calls\":%llu,\"perSecond\":%d},"
        "\"wgi\":{\"calls\":%llu,\"perSecond\":%d}},"
        "\"game\":[%.3f,%.3f,%.3f,%.3f],\"music\":[%.3f,%.3f,%.3f,%.3f],\"out\":[%.3f,%.3f,%.3f,%.3f],"
        "\"duck\":%.3f,\"fault\":\"%s\",\"feelTest\":%s,\"offsetMs\":%.0f,\"baseMs\":%.0f,"
        "\"lastCalibrationMs\":%.0f}",
        state, audio ? "dualsense-audio" : "rumble", xinput_patched_.load(),
        wgi_patched_.load() ? "true" : "false", wgi_gamepads_.load(), api, xi + wg,
        static_cast<unsigned long long>(calls_[0].total()), xi,
        static_cast<unsigned long long>(calls_[1].total()), wg,
        game_[0].load(), game_[1].load(), game_[2].load(), game_[3].load(),
        music_[0].load(), music_[1].load(), music_[2].load(), music_[3].load(),
        out_[0].load(), out_[1].load(), out_[2].load(), out_[3].load(),
        duck_gain_.load(), fault_, feel_test_running(t) ? "true" : "false", off,
        audio ? kAudioBaseMs : kRumbleBaseMs, last_calibration_.load());
    return buf;
}

}  // namespace bridge::haptics
