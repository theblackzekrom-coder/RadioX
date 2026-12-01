#include "safety.h"

#include "log_file.h"

#include <Windows.h>

#include <cstring>
#include <fstream>

namespace bridge {

void SafeMode::on_change(std::function<void(bool)> listener) {
    std::lock_guard lock(mutex_);
    listener_ = std::move(listener);
    if (listener_) listener_(active_);
}

void SafeMode::enter(const char* reason) {
    std::lock_guard lock(mutex_);
    if (active_) return;
    reason_ = reason;
    active_.store(true, std::memory_order_release);
    if (listener_) listener_(true);
    log::warn(std::string("[safety] safe mode on (") + reason +
              "): rattle, screen shake and input reading are off");
}

void SafeMode::leave() {
    std::lock_guard lock(mutex_);
    if (!active_) return;
    reason_.clear();
    active_.store(false, std::memory_order_release);
    if (listener_) listener_(false);
    log::info("[safety] safe mode off");
}

std::string SafeMode::reason() const {
    std::lock_guard lock(mutex_);
    return reason_;
}

bool SessionMarker::begin(const std::filesystem::path& file) {
    std::string previous;
    {
        std::ifstream in(file, std::ios::binary);
        if (in) in >> previous;
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const std::wstring& native = file.native();
    if (native.size() >= std::size(path_)) return false;
    std::memcpy(path_, native.c_str(), (native.size() + 1) * sizeof(wchar_t));
    had_window_ = window_closed_ = false;
    if (!write("running\n")) {
        log::warn("[safety] cannot write the session marker; crash detection is off");
    }
    return previous == "running";
}

bool SessionMarker::write(const char* text) noexcept {
    if (!path_[0]) return false;
    const HANDLE file = ::CreateFileW(path_, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const DWORD size = static_cast<DWORD>(std::strlen(text));
    const bool ok = ::WriteFile(file, text, size, &written, nullptr) && written == size;
    ::FlushFileBuffers(file);
    ::CloseHandle(file);
    return ok;
}

void SessionMarker::end_clean() noexcept { write("clean\n"); }

void SessionMarker::window_state(bool has_window) noexcept {
    if (has_window) {
        had_window_ = true;
        if (window_closed_ && write("running\n")) window_closed_ = false;
    } else if (had_window_ && !window_closed_ && write("clean\n")) {
        window_closed_ = true;
    }
}

bool process_has_visible_window() noexcept {
    struct Search {
        DWORD process;
        bool found;
    } search{::GetCurrentProcessId(), false};
    ::EnumWindows(
        [](HWND window, LPARAM parameter) -> BOOL {
            auto& state = *reinterpret_cast<Search*>(parameter);
            DWORD process = 0;
            ::GetWindowThreadProcessId(window, &process);
            // A hidden or empty window does not count; a minimised one does.
            if (process != state.process || !::IsWindowVisible(window) ||
                (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                return TRUE;
            }
            RECT rect{};
            if (!::IsIconic(window) &&
                (!::GetWindowRect(window, &rect) || rect.right - rect.left < 200 ||
                 rect.bottom - rect.top < 150)) {
                return TRUE;
            }
            state.found = true;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

}  // namespace bridge
