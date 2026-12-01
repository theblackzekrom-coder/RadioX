#include "log_file.h"

#include <chrono>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>

namespace bridge::log {

namespace {

std::ofstream g_file;
std::mutex    g_mtx;
std::filesystem::path g_path;
std::string   g_header;
size_t        g_size = 0;
size_t        g_max_bytes = kDefaultMaxBytes;
int           g_files = kDefaultFiles;

constexpr size_t kTailMax  = 200;  // total log ring
constexpr size_t kErrorMax = 20;   // WARN+ERROR ring (subset)
constexpr size_t kLineMax  = 4096;

std::deque<std::string> g_tail;
std::deque<std::string> g_errors;

std::string timestamp(const char* format) {
    const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
    localtime_s(&parts, &t);
    char buf[64];
    std::strftime(buf, sizeof(buf), format, &parts);
    return buf;
}

// name.log -> name.1.log -> name.2.log ...; the oldest is deleted.
std::filesystem::path numbered(int index) {
    if (index == 0) return g_path;
    auto name = g_path.stem();
    name += "." + std::to_string(index);
    name += g_path.extension();
    return g_path.parent_path() / name;
}

void rotate_locked() {
    if (g_file.is_open()) g_file.close();
    std::error_code ec;
    std::filesystem::remove(numbered(g_files - 1), ec);
    for (int i = g_files - 2; i >= 0; --i) {
        std::filesystem::rename(numbered(i), numbered(i + 1), ec);
    }
}

void open_locked() {
    g_file.open(g_path, std::ios::binary | std::ios::trunc);
    g_size = 0;
    if (g_file.is_open()) {
        g_file << g_header << '\n';
        g_file.flush();
        g_size = g_header.size() + 1;
    }
}

} // namespace

void init(const std::filesystem::path& path, std::string_view header,
          size_t max_bytes, int files) {
    std::lock_guard lock(g_mtx);
    g_tail.clear();
    g_errors.clear();
    if (g_file.is_open()) g_file.close();
    g_path = path;
    g_max_bytes = max_bytes;
    g_files = files < 1 ? 1 : files;
    g_header = "=== Session started " + timestamp("%Y-%m-%d %H:%M:%S") + " " +
               std::string(header) + " ===";
    g_tail.push_back(g_header);
    if (g_path.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(g_path.parent_path(), ec);
    // The previous session's log is what explains a crash, so keep it.
    if (std::filesystem::exists(g_path, ec)) rotate_locked();
    open_locked();
}

void shutdown() {
    std::lock_guard lock(g_mtx);
    if (g_file.is_open()) {
        g_file << "=== Session ended ===\n";
        g_file.close();
    }
}

void write(std::string_view level, std::string_view msg) {
    std::lock_guard lock(g_mtx);

    if (msg.size() > kLineMax) msg = msg.substr(0, kLineMax);
    std::string line;
    line.reserve(64 + msg.size());
    line.append("[").append(timestamp("%H:%M:%S")).append("] [");
    line.append(level.data(), level.size()).append("] ");
    line.append(msg.data(), msg.size());

    if (g_file.is_open()) {
        if (g_size + line.size() + 1 > g_max_bytes) {
            rotate_locked();
            open_locked();
        }
        g_file << line << '\n';
        g_file.flush();
        g_size += line.size() + 1;
    }

    g_tail.push_back(line);
    while (g_tail.size() > kTailMax) g_tail.pop_front();

    if (level == "WARN" || level == "ERROR") {
        g_errors.push_back(line);
        while (g_errors.size() > kErrorMax) g_errors.pop_front();
    }
}

std::vector<std::string> tail(size_t max) {
    std::lock_guard lock(g_mtx);
    if (max == 0 || max >= g_tail.size()) {
        return { g_tail.begin(), g_tail.end() };
    }
    return { g_tail.end() - static_cast<std::ptrdiff_t>(max), g_tail.end() };
}

std::vector<std::string> recent_errors(size_t max) {
    std::lock_guard lock(g_mtx);
    if (max == 0 || max >= g_errors.size()) {
        return { g_errors.begin(), g_errors.end() };
    }
    return { g_errors.end() - static_cast<std::ptrdiff_t>(max), g_errors.end() };
}

} // namespace bridge::log
