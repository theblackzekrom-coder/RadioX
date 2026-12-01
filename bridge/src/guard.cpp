#include "guard.h"

#include "log_file.h"

#include <Windows.h>

#include <cstdio>
#include <exception>
#include <mutex>

namespace bridge {

namespace {

// Function-local so it exists before any namespace-scope Guard is constructed.
struct Registry {
    std::mutex mutex;
    std::vector<Guard*> list;
};
Registry& registry() {
    static Registry r;
    return r;
}

constexpr DWORD kCppException = 0xE06D7363;

// Returns false and fills `why` when fn threw.
bool call_cpp(void (*fn)(void*), void* context, char* why, size_t size) {
    try {
        fn(context);
        return true;
    } catch (const std::exception& e) {
        std::snprintf(why, size, "exception: %s", e.what());
    } catch (...) {
        std::snprintf(why, size, "unknown exception");
    }
    return false;
}

// Separate function: __try cannot live where C++ objects need unwinding.
bool call_seh(void (*fn)(void*), void* context, char* why, size_t size) {
    DWORD code = 0;
    __try {
        return call_cpp(fn, context, why, size);
    } __except (code = GetExceptionCode(),
                // A stack overflow cannot be survived; C++ ones are caught above.
                code == EXCEPTION_STACK_OVERFLOW || code == kCppException
                    ? EXCEPTION_CONTINUE_SEARCH
                    : EXCEPTION_EXECUTE_HANDLER) {
        std::snprintf(why, size, "fault 0x%08lX", code);
        return false;
    }
}

}  // namespace

Guard::Guard(const char* name) : name_(name) {
    std::lock_guard lock(registry().mutex);
    registry().list.push_back(this);
}

Guard::~Guard() {
    std::lock_guard lock(registry().mutex);
    std::erase(registry().list, this);
}

bool Guard::invoke(void (*fn)(void*), void* context) noexcept {
    char why[sizeof(error_)] = {};
    if (call_seh(fn, context, why, sizeof(why))) return true;
    fail(why);
    return false;
}

void Guard::fail(const char* why) noexcept {
    // The first failure wins; the text is complete before it becomes visible.
    static std::atomic_flag writing = ATOMIC_FLAG_INIT;
    while (writing.test_and_set(std::memory_order_acquire)) {
    }
    if (!failed()) {
        std::snprintf(error_, sizeof(error_), "%s", why);
        failed_.store(true, std::memory_order_release);
    }
    writing.clear(std::memory_order_release);
}

void Guard::reset() noexcept {
    failed_.store(false);
    reported_.store(false);
    error_[0] = 0;
}

void Guard::report_pending() {
    std::lock_guard lock(registry().mutex);
    for (Guard* guard : registry().list) {
        if (guard->failed() && !guard->reported_.exchange(true)) {
            log::error(std::string("[guard] ") + guard->name_ +
                       " failed and is now off: " + guard->error_);
        }
    }
}

std::vector<Guard::State> Guard::all() {
    std::lock_guard lock(registry().mutex);
    std::vector<State> out;
    for (const Guard* guard : registry().list) {
        out.push_back({guard->name_, !guard->failed(), guard->error()});
    }
    return out;
}

namespace guards {
Guard audio{"audio"};
Guard rattle{"rattle"};
Guard chime{"chime"};
Guard radio{"radio"};
Guard metadata{"metadata"};
Guard input{"input"};
Guard skip{"skip"};
Guard dataOut{"dataOut"};
Guard capture{"capture"};
Guard spotify{"spotify"};
Guard airplay{"airplay"};
Guard localFiles{"localFiles"};
Guard onlineRadio{"onlineRadio"};
Guard startup{"startup"};
Guard server{"server"};
Guard status{"status"};
Guard hud{"hud"};
}  // namespace guards

}  // namespace bridge
