#include "app_follow.h"

#include <algorithm>
#include <cctype>
#include <tuple>

namespace bridge {

namespace {

std::string lower(std::string_view value) {
    std::string out(value);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string alphanumerics(std::string_view value) {
    std::string out;
    for (const char c : lower(value)) {
        if (std::isalnum(static_cast<unsigned char>(c))) out.push_back(c);
    }
    return out;
}

std::string stem(std::string_view exe) {
    std::string name = lower(exe);
    if (name.size() > 4 && name.ends_with(".exe")) name.resize(name.size() - 4);
    return name;
}

bool is_game(std::string_view text) {
    return lower(text).find("forzahorizon") != std::string::npos;
}

// Position in the favourites, or the list's size.
size_t rank(const SessionInfo& session, const std::vector<std::string>& favorites) {
    for (size_t i = 0; i < favorites.size(); ++i) {
        if (!session.exe.empty()) {
            if (lower(session.exe) == lower(favorites[i])) return i;
        } else {
            const std::string needle = alphanumerics(stem(favorites[i]));
            if (needle.size() >= 4 &&
                alphanumerics(session.id).find(needle) != std::string::npos) {
                return i;
            }
        }
    }
    return favorites.size();
}

// Browsers and others whose session id does not contain the exe name.
struct Known {
    std::string_view id;   // lower case, matched as a substring
    std::string_view exe;
};
constexpr Known kKnown[] = {
    {"308046b0af4a39cb", "firefox.exe"},   // Firefox's installation hash
    {"6f193ccc56814779", "firefox.exe"},
    {"msedge", "msedge.exe"},
    {"microsoftedge", "msedge.exe"},
    {"chrome", "chrome.exe"},
    {"brave", "brave.exe"},
    {"opera", "opera.exe"},
    {"vivaldi", "vivaldi.exe"},
    {"zunemusic", "Microsoft.Media.Player.exe"},
};

}  // namespace

int choose_session(const std::vector<SessionInfo>& sessions,
                   const std::vector<std::string>& favorites,
                   const std::string& previous_id) {
    auto eligible = [](const SessionInfo& s) { return !is_game(s.id) && !is_game(s.exe); };
    const bool any_playing = std::any_of(sessions.begin(), sessions.end(),
                                         [&](const SessionInfo& s) {
                                             return eligible(s) && s.playing;
                                         });
    int best = -1;
    std::tuple<size_t, bool, bool> best_key;
    for (int i = 0; i < static_cast<int>(sessions.size()); ++i) {
        const SessionInfo& s = sessions[i];
        if (!eligible(s) || (any_playing && !s.playing)) continue;
        if (!any_playing && !previous_id.empty() && s.id == previous_id) return i;
        const std::tuple<size_t, bool, bool> key{rank(s, favorites), !s.current,
                                                 s.id != previous_id};
        if (best < 0 || key < best_key) {
            best = i;
            best_key = key;
        }
    }
    return best;
}

std::string resolve_session_exe(std::string_view session_id,
                                const std::vector<ProcessInfo>& processes,
                                const std::vector<std::string>& audio_exes) {
    if (session_id.empty() || is_game(session_id)) return {};
    const std::string id = lower(session_id);
    // Many desktop players use the exe name (sometimes with a path).
    if (id.ends_with(".exe")) {
        const size_t slash = session_id.find_last_of("\\/");
        const std::string_view name =
            slash == std::string_view::npos ? session_id : session_id.substr(slash + 1);
        for (const ProcessInfo& process : processes) {
            if (lower(process.exe) == lower(name)) return process.exe;
        }
        return std::string(name);
    }
    // Packaged apps report the same id from their process.
    for (const ProcessInfo& process : processes) {
        if (!process.app_id.empty() && lower(process.app_id) == id) return process.exe;
    }
    const std::string wanted = alphanumerics(session_id);
    // The longest program name found inside the id, audio programs first.
    auto longest = [&wanted](const std::vector<std::string>& names, size_t minimum) {
        std::string best;
        size_t length = 0;
        for (const std::string& exe : names) {
            const std::string needle = alphanumerics(stem(exe));
            if (needle.size() >= minimum && needle.size() > length &&
                wanted.find(needle) != std::string::npos) {
                best = exe;
                length = needle.size();
            }
        }
        return best;
    };
    if (std::string exe = longest(audio_exes, 3); !exe.empty()) return exe;
    for (const Known& known : kKnown) {
        if (id.find(known.id) != std::string::npos) return std::string(known.exe);
    }
    std::vector<std::string> names;
    names.reserve(processes.size());
    for (const ProcessInfo& process : processes) names.push_back(process.exe);
    return longest(names, 4);
}

std::string app_display_name(std::string_view exe) {
    static constexpr Known names[] = {
        {"tidal.exe", "TIDAL"},          {"spotify.exe", "Spotify"},
        {"chrome.exe", "Chrome"},        {"msedge.exe", "Microsoft Edge"},
        {"firefox.exe", "Firefox"},      {"brave.exe", "Brave"},
        {"opera.exe", "Opera"},          {"vivaldi.exe", "Vivaldi"},
        {"vlc.exe", "VLC"},              {"foobar2000.exe", "foobar2000"},
        {"applemusic.exe", "Apple Music"},
        {"microsoft.media.player.exe", "Media Player"},
    };
    const std::string wanted = lower(exe);
    for (const Known& known : names) {
        if (wanted == known.id) return std::string(known.exe);
    }
    std::string name(exe);
    if (name.size() > 4 && wanted.ends_with(".exe")) name.resize(name.size() - 4);
    if (!name.empty()) {
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    }
    return name;
}

std::vector<std::string> split_favorites(std::string_view list) {
    std::vector<std::string> out;
    while (!list.empty() && out.size() < kMaxFavorites) {
        const size_t comma = list.find(',');
        std::string_view item = list.substr(0, comma);
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
        while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
        if (item.empty()) continue;
        const std::string key = lower(item);
        if (std::none_of(out.begin(), out.end(),
                         [&](const std::string& s) { return lower(s) == key; })) {
            out.emplace_back(item);
        }
    }
    return out;
}

std::string join_favorites(const std::vector<std::string>& favorites) {
    std::string out;
    for (const std::string& exe : favorites) out += (out.empty() ? "" : ",") + exe;
    return out;
}

}  // namespace bridge
