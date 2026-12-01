#include "debug_bundle.h"

#include <Windows.h>
#include <Lmcons.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <regex>

#pragma comment(lib, "advapi32.lib")

namespace bridge {

namespace {

constexpr size_t kMaxFileBytes = 4 * 1024 * 1024;

uint32_t crc32(const std::string& data) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (const char ch : data) c = table[(c ^ static_cast<unsigned char>(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void put16(std::string& out, uint32_t value) {
    out.push_back(static_cast<char>(value & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
}
void put32(std::string& out, uint32_t value) {
    put16(out, value & 0xFFFF);
    put16(out, value >> 16);
}

// The last kMaxFileBytes of a file, or false if it cannot be read.
bool read_tail(const std::filesystem::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) return false;
    const std::streamoff take =
        std::min<std::streamoff>(size, static_cast<std::streamoff>(kMaxFileBytes));
    in.seekg(size - take, std::ios::beg);
    out.assign(static_cast<size_t>(take), '\0');
    in.read(out.data(), take);
    out.resize(static_cast<size_t>(in.gcount()));
    return true;
}

std::string utf8(const wchar_t* text) {
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    out.resize(static_cast<size_t>(size) - 1);
    return out;
}

void replace_all_ignoring_case(std::string& text, const std::string& find,
                               const std::string& with) {
    if (find.empty()) return;
    auto equal = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    };
    size_t from = 0;
    while (from < text.size()) {
        const auto at = std::search(text.begin() + from, text.end(), find.begin(),
                                    find.end(), equal);
        if (at == text.end()) return;
        const size_t position = static_cast<size_t>(at - text.begin());
        text.replace(position, find.size(), with);
        from = position + with.size();
    }
}

}  // namespace

std::string make_zip(const std::vector<std::pair<std::string, std::string>>& files) {
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    const uint32_t time = (now.wHour << 11) | (now.wMinute << 5) | (now.wSecond / 2);
    const uint32_t date = ((now.wYear - 1980) << 9) | (now.wMonth << 5) | now.wDay;

    std::string out, directory;
    for (const auto& [name, data] : files) {
        const uint32_t offset = static_cast<uint32_t>(out.size());
        const uint32_t crc = crc32(data);
        const uint32_t size = static_cast<uint32_t>(data.size());
        // Fields shared by the local header and the directory entry.
        std::string fields;
        put16(fields, 20);      // version needed
        put16(fields, 0x0800);  // names are UTF-8
        put16(fields, 0);       // stored
        put16(fields, time);
        put16(fields, date);
        put32(fields, crc);
        put32(fields, size);
        put32(fields, size);
        put16(fields, static_cast<uint32_t>(name.size()));
        put16(fields, 0);       // no extra field

        put32(out, 0x04034B50);
        out += fields + name + data;

        put32(directory, 0x02014B50);
        put16(directory, 20);  // version made by
        directory += fields;
        put16(directory, 0);   // comment
        put16(directory, 0);   // disk
        put16(directory, 0);   // internal attributes
        put32(directory, 0);   // external attributes
        put32(directory, offset);
        directory += name;
    }
    const uint32_t start = static_cast<uint32_t>(out.size());
    out += directory;
    put32(out, 0x06054B50);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<uint32_t>(files.size()));
    put16(out, static_cast<uint32_t>(files.size()));
    put32(out, static_cast<uint32_t>(directory.size()));
    put32(out, start);
    put16(out, 0);
    return out;
}

std::string redact_options(std::string json) {
    for (const char* key : {"\"lanPin\"", "\"lanToken\""}) {
        size_t from = 0;
        while ((from = json.find(key, from)) != std::string::npos) {
            size_t at = json.find(':', from + std::string_view(key).size());
            if (at == std::string::npos) break;
            at = json.find_first_not_of(" \t\r\n", at + 1);
            if (at == std::string::npos) break;
            size_t end;
            if (json[at] == '"') {
                end = json.find('"', at + 1);
                end = end == std::string::npos ? json.size() : end + 1;
            } else {
                end = json.find_first_of(",}\r\n", at);
                if (end == std::string::npos) end = json.size();
            }
            json.replace(at, end - at, "\"(redacted)\"");
            from = at;
        }
    }
    return json;
}

std::vector<std::pair<std::string, std::string>> personal_strings() {
    std::vector<std::pair<std::string, std::string>> out;
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"USERPROFILE", buffer, MAX_PATH);
    if (length && length < MAX_PATH) {
        const std::string profile = utf8(buffer);
        std::string forward = profile, escaped;
        std::replace(forward.begin(), forward.end(), '\\', '/');
        for (const char c : profile) escaped += c == '\\' ? "\\\\" : std::string(1, c);
        out.push_back({escaped, "%USERPROFILE%"});
        out.push_back({profile, "%USERPROFILE%"});
        out.push_back({forward, "%USERPROFILE%"});
    }
    // Short names would also match ordinary words.
    DWORD size = MAX_PATH;
    if (::GetComputerNameW(buffer, &size) && size > 3) out.push_back({utf8(buffer), "(pc)"});
    size = MAX_PATH;
    if (::GetUserNameW(buffer, &size) && size > 4) out.push_back({utf8(buffer), "(user)"});
    return out;
}

std::string redact_personal(
    std::string text, const std::vector<std::pair<std::string, std::string>>& personal) {
    for (const auto& [find, with] : personal) replace_all_ignoring_case(text, find, with);
    // Line by line: std::regex recurses, and a log can be large.
    static const std::regex email(
        R"([A-Za-z0-9._%+-]{1,64}@[A-Za-z0-9-]{1,63}(\.[A-Za-z0-9-]{1,63}){1,4})");
    std::string out;
    out.reserve(text.size());
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end + 1;
        std::string line = text.substr(start, end - start);
        if (line.find('@') != std::string::npos && line.size() < 8192) {
            line = std::regex_replace(line, email, "(email)");
        }
        out += line;
        start = end;
    }
    return out;
}

std::string build_debug_bundle(const std::filesystem::path& mod_dir,
                               const std::string& info) {
    const auto personal = personal_strings();
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"info.txt", redact_personal(info, personal)});
    std::string text;
    if (read_tail(mod_dir / "options.json", text)) {
        files.push_back({"options.json", redact_personal(redact_options(text), personal)});
    }
    for (const char* name : {"rattle.json", "session.state"}) {
        if (read_tail(mod_dir / name, text)) {
            files.push_back({name, redact_personal(text, personal)});
        }
    }
    std::error_code ec;
    std::vector<std::filesystem::path> logs;
    for (std::filesystem::directory_iterator it(mod_dir / "logs", ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == ".log") logs.push_back(it->path());
    }
    std::sort(logs.begin(), logs.end());
    for (const auto& log : logs) {
        if (read_tail(log, text)) {
            files.push_back({"logs/" + utf8(log.filename().c_str()),
                             redact_personal(text, personal)});
        }
    }
    return make_zip(files);
}

}  // namespace bridge
