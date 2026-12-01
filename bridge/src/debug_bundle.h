// The "Export debug bundle" zip: logs, settings with secrets removed, and
// version information. Never includes credential caches.

#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace bridge {

// An uncompressed zip of (name, contents) entries.
std::string make_zip(const std::vector<std::pair<std::string, std::string>>& files);

// Replaces the values of the LAN PIN and token in options.json text.
std::string redact_options(std::string json);

// Strings that identify the person: their user folder, user and computer name.
std::vector<std::pair<std::string, std::string>> personal_strings();
// Replaces those, case-insensitively, and anything shaped like an e-mail
// address.
std::string redact_personal(
    std::string text, const std::vector<std::pair<std::string, std::string>>& personal);

// mod_dir is the spotify-radio folder. info becomes info.txt.
std::string build_debug_bundle(const std::filesystem::path& mod_dir,
                               const std::string& info);

}  // namespace bridge
