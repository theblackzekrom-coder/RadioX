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
std::vector<Patched> g_patched;
SetStateFn g_real = nullptr;     // first real XInputSetState seen
const wchar_t* const kDlls[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll",
                                L"xinput1_2.dll", L"xinput1_1.dll"};

uint64_t now_us() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<uint64_t>(c.QuadPart) * 1000000ull / static_cast<uint64_t>(freq.QuadPart);
}

// Patches IAT slots of `module` that point at one of `targets`. Returns how many.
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

Hook& Hook::instance() {
    static Hook hook;
    return hook;
}

void Hook::push(const Features& f, uint64_t t_us) {
    if (!settings_.enabled.load(std::memory_order_relaxed) || safe_.load(std::memory_order_relaxed)) {
        return;
    }
    queue_.push(t_us ? t_us : now_us(), f, settings_.latency_ms.load(std::memory_order_relaxed),
                settings_.lead_ms.load(std::memory_order_relaxed));
}

void Hook::set_safe_mode(bool on) {
    safe_.store(on, std::memory_order_relaxed);
    if (on) restore();
}

int Hook::scan() {
    if (safe_.load() || faulted_.load() || !settings_.enabled.load()) return patched_.load();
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
    if (targets.empty()) return patched_.load();
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Hook::hooked_set_state), &self);
    std::vector<HMODULE> mods(512);
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods.data(),
                            static_cast<DWORD>(mods.size() * sizeof(HMODULE)), &needed)) {
        return patched_.load();
    }
    mods.resize(std::min<size_t>(mods.size(), needed / sizeof(HMODULE)));
    for (HMODULE m : mods) {
        // Our own module is left alone, unless we are linked into the program
        // itself (the stand-in game in the tests).
        if (m == self && self != GetModuleHandleW(nullptr)) continue;
        guarded_patch(m, targets, reinterpret_cast<void*>(&Hook::hooked_set_state));
    }
    patched_.store(static_cast<int>(g_patched.size()));
    return patched_.load();
}

void Hook::restore() {
    std::lock_guard lock(g_mutex);
    for (const Patched& p : g_patched) {
        DWORD old = 0;
        if (VirtualProtect(p.slot, sizeof(void*), PAGE_READWRITE, &old)) {
            *p.slot = p.original;
            VirtualProtect(p.slot, sizeof(void*), old, &old);
        }
    }
    g_patched.clear();
    patched_.store(0);
}

void Hook::fault(const char* why) {
    std::snprintf(fault_, sizeof(fault_), "%s", why);
    faulted_.store(true);
    restore();  // the game's own rumble path, untouched
}

void Hook::log_sample(const Sample& s) {
    const size_t h = log_head_.load(std::memory_order_relaxed);
    log_[h % kLog] = s;
    log_head_.store(h + 1, std::memory_order_release);
}

void Hook::start_feel_test() { feel_start_us_.store(now_us() | 1); }
bool Hook::feel_test_running() const {
    const uint64_t s = feel_start_us_.load();
    return s && now_us() - s < 10'000'000ull;
}

void Hook::merge_now(uint16_t game_l, uint16_t game_r, uint16_t& out_l, uint16_t& out_r,
                     uint64_t t_us) {
    out_l = game_l;
    out_r = game_r;
    if (!settings_.enabled.load(std::memory_order_relaxed) || safe_.load(std::memory_order_relaxed)) return;

    Features f = latest_;
    Features due;
    if (queue_.take(t_us, due)) {
        latest_ = f = due;
        last_audio_us_ = t_us;
    } else if (t_us - last_audio_us_ > 300'000ull) {
        // No fresh audio (paused, menu hold): fall to zero rather than hang.
        latest_ = f = {};
    }

    const uint64_t start = feel_start_us_.load(std::memory_order_relaxed);
    const bool testing = start && t_us - start < 10'000'000ull;
    if (testing) {
        f = feel_test(static_cast<float>(t_us - start) / 1e6f);
    } else if (settings_.off_in_menus.load(std::memory_order_relaxed) &&
               !driving_.load(std::memory_order_relaxed)) {
        f = {};
    }
    const Motors m = shaper_.shape(f, settings_);
    const float duck = settings_.game_priority.load(std::memory_order_relaxed);
    const float l = merge_motor(from_word(game_l), m.left, duck);
    const float r = merge_motor(from_word(game_r), m.right, duck);
    out_l = to_word(l);
    out_r = to_word(r);
    out_l_.store(l, std::memory_order_relaxed);
    out_r_.store(r, std::memory_order_relaxed);
    log_sample({static_cast<uint32_t>(t_us / 1000), from_word(game_l), from_word(game_r),
                m.left, m.right, l, r});
}

unsigned long __stdcall Hook::hooked_set_state(unsigned long user, void* vibration) {
    Hook& h = instance();
    SetStateFn real = g_real;
    if (!real) return ERROR_DEVICE_NOT_CONNECTED;
    auto* v = static_cast<VIBRATION*>(vibration);
    if (!v || h.faulted_.load(std::memory_order_relaxed)) return real(user, v);
    VIBRATION out = *v;
    __try {
        const uint64_t t = now_us();
        h.game_calls_.fetch_add(1, std::memory_order_relaxed);
        h.last_game_call_us_.store(t, std::memory_order_relaxed);
        h.last_game_l_.store(v->left, std::memory_order_relaxed);
        h.last_game_r_.store(v->right, std::memory_order_relaxed);
        uint16_t l = v->left, r = v->right;
        if (user == 0) h.merge_now(v->left, v->right, l, r, t);
        out.left = l;
        out.right = r;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        h.fault("merge raised an exception");
        return real(user, v);
    }
    return real(user, &out);
}

void Hook::tick_feel_test_fallback() {
    if (!feel_test_running() || !g_real) return;
    const uint64_t t = now_us();
    // The game is calling often enough: the hook already carries the test.
    if (t - last_game_call_us_.load() < 250'000ull) return;
    uint16_t l = 0, r = 0;
    merge_now(0, 0, l, r, t);
    VIBRATION v{l, r};
    g_real(0, &v);
}

void Hook::set_backend_for_test(void* function) { g_real = reinterpret_cast<SetStateFn>(function); }

std::vector<Sample> Hook::recent_samples(size_t count) const {
    std::vector<Sample> out;
    const size_t h = log_head_.load(std::memory_order_acquire);
    count = std::min({count, kLog, h});
    for (size_t i = h - count; i < h; ++i) out.push_back(log_[i % kLog]);
    return out;
}

std::string Hook::status_json() const {
    char buf[512];
    const uint64_t t = now_us();
    const uint64_t last = last_game_call_us_.load();
    const bool calling = last && t - last < 1'000'000ull;
    const char* state = faulted_.load() ? "fault" : safe_.load() ? "safe" :
        !settings_.enabled.load() ? "off" : patched_.load() == 0 ? "not hooked" :
        calling ? "active" : "waiting for the game";
    std::snprintf(buf, sizeof(buf),
        "{\"state\":\"%s\",\"patched\":%d,\"gameCalls\":%llu,\"gameCalling\":%s,"
        "\"out\":[%.3f,%.3f],\"game\":[%.3f,%.3f],\"fault\":\"%s\",\"feelTest\":%s}",
        state, patched_.load(), static_cast<unsigned long long>(game_calls_.load()),
        calling ? "true" : "false", out_l_.load(), out_r_.load(),
        from_word(last_game_l_.load()), from_word(last_game_r_.load()), fault_,
        const_cast<Hook*>(this)->feel_test_running() ? "true" : "false");
    return buf;
}

}  // namespace bridge::haptics
