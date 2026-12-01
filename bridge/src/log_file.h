// File logger for version.dll context (no console available).
//
// Writes spotify-radio/logs/spotify-radio.log, flushed on every line. Each
// session starts a new file, and so does reaching the size cap; older files are
// numbered .1, .2, .3 and the oldest is deleted. Thread-safe. Also keeps the
// last lines and warnings in memory for the dashboard.

#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <filesystem>

namespace bridge::log {

inline constexpr size_t kDefaultMaxBytes = 2 * 1024 * 1024;  // per file
inline constexpr int kDefaultFiles = 4;                       // current + old

// header is appended to the first line of every file (version and so on).
void init(const std::filesystem::path& path, std::string_view header = {},
          size_t max_bytes = kDefaultMaxBytes, int files = kDefaultFiles);
void shutdown();
void write(std::string_view level, std::string_view msg);

inline void info (std::string_view m) { write("INFO",  m); }
inline void warn (std::string_view m) { write("WARN",  m); }
inline void error(std::string_view m) { write("ERROR", m); }

// Read-only snapshots for the status UI. Each call returns a copy
// of the in-memory rings so the caller can serialize without holding
// the logger mutex.
std::vector<std::string> tail(size_t max = 50);
std::vector<std::string> recent_errors(size_t max = 5);

} // namespace bridge::log
