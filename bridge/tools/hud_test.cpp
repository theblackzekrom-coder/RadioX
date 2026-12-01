// Offline checks for source migration, Auto session following, the HUD's
// timing, layout, text drawing and its overlay window over a stand-in game
// window (kept off screen). Exit code 0 = all checks passed.
//
//   hud_test [folder for sample pictures]

#include "../src/app_follow.h"
#include "../src/guard.h"
#include "../src/hud_model.h"
#include "../src/hud_overlay.h"
#include "../src/options.h"
#include "../src/safety.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace bridge;

namespace {

int g_failures = 0, g_passes = 0;

const char* utf8(const char8_t* text) { return reinterpret_cast<const char*>(text); }

void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what.c_str());
    ++(ok ? g_passes : g_failures);
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

// ---- migration ---------------------------------------------------------------

// A settings file as an earlier version wrote it.
std::string old_file(const std::string& source, const std::string& extra = {}) {
    std::string json = options_to_json(PlaybackOptions{});
    auto drop = [&json](const std::string& key) {
        const size_t at = json.find("\"" + key + "\":");
        if (at == std::string::npos) return;
        size_t end = json.find(",\"", at + 1);
        json.erase(at, end == std::string::npos ? std::string::npos : end + 1 - at);
    };
    for (const char* key : {"appTargetExe", "appMediaSessionId", "appVolume", "appFavorites"}) {
        drop(key);
    }
    const std::string current = "\"activeSource\":\"app\"";
    json.replace(json.find(current), current.size(),
                 "\"activeSource\":\"" + source + "\"" + extra);
    return json;
}

void migration_checks() {
    PlaybackOptions o;
    check(o.active_source == "app" && o.app.target_exe == "auto",
          "new settings: Any app in Auto");
    check(split_favorites(o.app_favorites).front() == "TIDAL.exe" &&
              contains(o.app_favorites, "Spotify.exe") && contains(o.app_favorites, "msedge.exe"),
          "default favourites: TIDAL, Spotify and browsers");

    PlaybackOptions tidal;
    check(parse_options_json(old_file("tidal", ",\"tidalTargetExe\":\"TIDAL.exe\""
                                               ",\"tidalVolume\":140"),
                             tidal) &&
              tidal.active_source == "app" && tidal.app.target_exe == "TIDAL.exe" &&
              tidal.app.volume_percent == 140,
          "a saved Tidal source becomes Any app pinned to TIDAL.exe, volume kept");
    PlaybackOptions custom;
    check(parse_options_json(old_file("tidal", ",\"tidalTargetExe\":\"TIDALPlayer.exe\""
                                               ",\"tidalMediaSessionId\":\"x!y\""),
                             custom) &&
              custom.app.target_exe == "TIDALPlayer.exe" && custom.app.media_session_id == "x!y",
          "a custom Tidal target and session id carry over");
    PlaybackOptions yt;
    check(parse_options_json(old_file("ytmusic", ",\"ytmusicTargetExe\":\"chrome.exe\""), yt) &&
              yt.active_source == "app" && yt.app.target_exe == "chrome.exe",
          "a saved YouTube Music source becomes Any app pinned to its browser");
    PlaybackOptions bare;
    check(parse_options_json(old_file("ytmusic"), bare) && bare.app.target_exe == "brave.exe",
          "with no saved target, the old default is pinned");
    PlaybackOptions spotify;
    check(parse_options_json(old_file("spotify", ",\"tidalTargetExe\":\"TIDAL.exe\""), spotify) &&
              spotify.active_source == "spotify" && spotify.app.target_exe == "auto",
          "other sources stay, and Any app starts in Auto");
    PlaybackOptions unchosen;
    check(parse_options_json(old_file("app", ",\"appTargetExe\":\"\""), unchosen) &&
              unchosen.app.target_exe == "auto",
          "an earlier Any app with nothing chosen becomes Auto");
    PlaybackOptions pinned;
    check(parse_options_json(old_file("app", ",\"appTargetExe\":\"vlc.exe\""), pinned) &&
              pinned.app.target_exe == "vlc.exe", "a pinned Any app stays pinned");
    const std::string saved = options_to_json(tidal);
    check(!contains(saved, "tidalTargetExe") && !contains(saved, "ytmusic"),
          "saved settings drop the old preset keys");
    PlaybackOptions again;
    check(parse_options_json(saved, again) && again.app.target_exe == "TIDAL.exe",
          "migrating twice changes nothing");
    check(!is_valid_active_source("tidal") && !is_valid_active_source("ytmusic"),
          "the preset sources no longer exist");
    check(is_valid_favorites("a.exe, b.exe") && is_valid_favorites("") &&
              !is_valid_favorites("forzahorizon5.exe") && !is_valid_favorites("c:\\x.exe"),
          "favourites validation");

    PlaybackOptions h;
    check(h.hud.mode == "change" && h.hud.seconds == 6 && h.hud.position == "speedometer" &&
              h.hud.accent == "#ff2a7f", "HUD defaults: on track change, 6 s, by the speedometer");
    h.hud.mode = "always";
    h.hud.offset_x = -120;
    h.hud.scale = 150;
    h.hud.art = false;
    PlaybackOptions parsed;
    check(parse_options_json(options_to_json(h), parsed) && parsed.hud.mode == "always" &&
              parsed.hud.offset_x == -120 && parsed.hud.scale == 150 && !parsed.hud.art,
          "HUD settings round-trip");
    std::string bad = options_to_json(h);
    bad.replace(bad.find("\"hudScale\":150"), 14, "\"hudScale\":999");
    check(parse_options_json(bad, parsed) && parsed.hud.scale == 100 &&
              parsed.hud.mode == "always", "a bad HUD value keeps its default only");
}

// ---- Auto ----------------------------------------------------------------------

void follow_checks() {
    const auto favorites = split_favorites(kDefaultFavorites);
    // A little simulation: players start, pause and vanish.
    std::vector<SessionInfo> world;
    std::string followed;
    auto step = [&](std::vector<SessionInfo> next) {
        world = std::move(next);
        const int index = choose_session(world, favorites, followed);
        followed = index < 0 ? "" : world[index].id;
        return followed;
    };
    const SessionInfo tidal{"com.squirrel.TIDAL.TIDAL", "TIDAL.exe", true, false};
    const SessionInfo browser{"Chrome", "chrome.exe", true, true};
    const SessionInfo vlc{"vlc", "vlc.exe", true, true};
    auto with = [](SessionInfo s, bool playing, bool current) {
        s.playing = playing;
        s.current = current;
        return s;
    };
    check(step({}) == "", "no sessions: follow nothing");
    check(step({with(vlc, true, true)}) == "vlc", "one player: follow it");
    check(step({with(vlc, true, true), with(tidal, true, false)}) == tidal.id,
          "a playing favourite beats Windows' current session");
    check(step({with(browser, true, true), with(tidal, true, false)}) == tidal.id,
          "favourites are ranked in list order");
    check(step({with(browser, true, true), with(tidal, false, false)}) == "Chrome",
          "switching players: the one that plays wins");
    check(step({with(browser, false, false), with(tidal, false, true)}) == "Chrome",
          "paused for a menu: stay on the followed player");
    check(step({with(tidal, false, true)}) == tidal.id, "followed player closed: move on");
    check(step({with(vlc, true, false), SessionInfo{"other", "other.exe", true, true}}) == "other",
          "among non-favourites, Windows' current session wins");
    check(step({with(vlc, true, false), SessionInfo{"other", "other.exe", true, false}}) == "other",
          "and otherwise the one already followed");
    check(step({SessionInfo{"Microsoft.ForzaHorizon5!x", "ForzaHorizon5.exe", true, true}}) == "",
          "the game is never followed");
    followed.clear();
    check(step({with(vlc, false, false), with(browser, false, true)}) == "Chrome",
          "nothing playing yet: favourite, then current");

    const std::vector<ProcessInfo> processes = {
        {"TIDAL.exe", ""}, {"chrome.exe", ""}, {"firefox.exe", ""},
        {"AppleMusic.exe", "AppleInc.AppleMusicWin_nzyj5cx40ttqa!App"},
        {"Spotify.exe", ""}, {"foobar2000.exe", ""}};
    auto exe = [&](const char* id) { return resolve_session_exe(id, processes, {}); };
    check(exe("Spotify.exe") == "Spotify.exe", "resolve: exe name as id");
    check(exe("com.squirrel.TIDAL.TIDAL") == "TIDAL.exe", "resolve: name inside the id");
    check(exe("AppleInc.AppleMusicWin_nzyj5cx40ttqa!App") == "AppleMusic.exe",
          "resolve: packaged app by its process");
    check(exe("308046B0AF4A39CB") == "firefox.exe", "resolve: Firefox's hashed id");
    check(exe("Chrome") == "chrome.exe" && exe("MSEdge") == "msedge.exe", "resolve: browsers");
    check(resolve_session_exe("x.player.musicbee", {}, {"MusicBee.exe"}) == "MusicBee.exe",
          "resolve: a program that is making sound");
    check(exe("Unknown.App!x") == "" && exe("ForzaHorizon5") == "",
          "resolve: unknown ids and the game give nothing");
    check(app_display_name("msedge.exe") == "Microsoft Edge" &&
              app_display_name("musicbee.exe") == "Musicbee" && app_display_name("") == "",
          "display names");
}

// ---- HUD timing and layout ----------------------------------------------------

hud::Inputs driving_inputs(uint64_t now, const std::string& song = "a") {
    hud::Inputs in;
    in.now_ms = now;
    in.game_window = in.game_foreground = true;
    in.station_known = in.station_active = true;
    in.driving = hud::Driving::Yes;
    in.track_key = in.title = song;
    in.artist = "artist";
    in.duration_ms = 200000;
    in.position_ms = 50000;
    return in;
}

void timing_checks() {
    hud::Settings s;
    hud::Timeline t;
    auto d = t.update(driving_inputs(1000), s);
    check(d.visible && d.progress && std::abs(*d.progress - 0.25f) < 0.001f,
          "change: shows on a new song, with progress");
    check(t.update(driving_inputs(6999), s).visible, "still there just before 6 s");
    check(!t.update(driving_inputs(7001), s).visible, "gone after 6 s");
    check(t.update(driving_inputs(9000, "b"), s).visible, "back for the next song");
    s.seconds = 2;
    t.update(driving_inputs(20000, "c"), s);
    check(!t.update(driving_inputs(22001, "c"), s).visible, "the duration is configurable");

    auto menu = driving_inputs(30000, "d");
    menu.driving = hud::Driving::No;
    check(!t.update(menu, s).visible, "hidden while not driving (menus, map, photo mode)");
    check(t.update(driving_inputs(45000, "d"), s).visible,
          "a song changed in a menu is announced on return");
    menu = driving_inputs(100000, "e");
    menu.driving = hud::Driving::No;
    t.update(menu, s);
    check(!t.update(driving_inputs(100000 + 61000, "e"), s).visible,
          "but not a minute later");

    s.mode = "always";
    check(t.update(driving_inputs(200000, "f"), s).visible &&
              t.update(driving_inputs(900000, "f"), s).visible, "always: stays");
    auto in = driving_inputs(900100, "f");
    in.driving = hud::Driving::No;
    check(!t.update(in, s).visible, "always: still hidden in menus");
    in = driving_inputs(900200, "f");
    in.driving = hud::Driving::Unknown;
    check(t.update(in, s).visible, "without Data Out it shows");
    in.menu_hold = true;
    check(!t.update(in, s).visible, "without Data Out, the menu pause hides it");
    in = driving_inputs(900300, "f");
    in.station_active = false;
    check(!t.update(in, s).visible, "hidden on another station");
    in.station_known = false;
    check(t.update(in, s).visible, "shown if the station cannot be told");
    in = driving_inputs(900400, "f");
    in.game_foreground = false;
    check(!t.update(in, s).visible, "hidden when the game is not in front");
    in = driving_inputs(900500, "f");
    in.safe_mode = true;
    check(!t.update(in, s).visible, "off in safe mode");
    in = driving_inputs(900600, "f");
    in.radio_off = true;
    check(!t.update(in, s).visible, "off with the original game audio");
    in = driving_inputs(900700, "");
    check(!t.update(in, s).visible, "nothing to show without a title");
    in = driving_inputs(900800, "g");
    in.position_ms.reset();
    d = t.update(in, s);
    check(d.visible && !d.progress, "no position: no progress bar");
    in = driving_inputs(900900, "g");
    in.duration_ms = 0;
    check(!t.update(in, s).progress, "no duration (radio): no progress bar");
    in = driving_inputs(901000, "g");
    in.position_ms = 999999;
    check(*t.update(in, s).progress == 1.0f, "progress never passes the end");

    s.mode = "off";
    check(!t.update(driving_inputs(902000, "h"), s).visible, "off: never");
    t.preview(903000);
    in = driving_inputs(903100, "h");
    in.driving = hud::Driving::No;
    in.game_foreground = false;
    d = t.update(in, s);
    check(d.visible && d.preview, "preview shows even when off and not in front");
    in.now_ms = 912999;
    check(t.update(in, s).visible, "preview lasts 10 s");
    in.now_ms = 913001;
    check(!t.update(in, s).visible, "and then ends");
    t.preview(920000);
    in = driving_inputs(920100);
    in.safe_mode = true;
    check(!t.update(in, s).visible, "no preview in safe mode");

    for (const auto& [w, h] : {std::pair{1920, 1080}, {2560, 1440}, {3440, 1440},
                               {1280, 720}, {800, 600}, {300, 50}}) {
        bool inside = true;
        for (const char* position : {"speedometer", "bottom-right", "bottom-left",
                                     "bottom-center", "top-right", "top-left", "top-center"}) {
            hud::Settings p;
            p.position = position;
            for (const int offset : {0, 1000, -1000}) {
                p.offset_x = p.offset_y = offset;
                p.scale = offset ? 200 : 100;
                const auto box = hud::layout(w, h, p).box;
                inside &= box.x >= 0 && box.y >= 0 && box.x + box.width <= w &&
                          box.y + box.height <= h && box.width > 0 && box.height > 0;
            }
        }
        check(inside, "layout stays inside " + std::to_string(w) + "x" + std::to_string(h));
    }
    hud::Settings p;
    const auto full = hud::layout(1920, 1080, p);
    check(full.box.width == 420 && full.box.height == 76 &&
              full.box.x + 420 == 1920 - 475 && full.box.y + 76 == 1080 - 49,
          "default: left of the speedometer, near the bottom");
    check(hud::layout(3840, 2160, p).box.width == 840, "scales with the picture height");
    p.scale = 150;
    check(hud::layout(1920, 1080, p).box.width == 630, "scales with the setting");
    p = {};
    p.position = "top-left";
    p.offset_x = 10;
    p.offset_y = 20;
    const auto corner = hud::layout(1920, 1080, p).box;
    check(corner.x == 34 && corner.y == 44, "corner preset plus offset");
    check(hud::layout(0, 0, p).box.width == 0, "an empty picture gives an empty box");
    uint32_t rgb = 0;
    check(hud::parse_colour("#FF2a7f", rgb) && rgb == 0xff2a7f &&
              !hud::parse_colour("ff2a7f", rgb) && !hud::parse_colour("#ff2a7", rgb) &&
              !hud::parse_colour("#gg2a7f", rgb), "colour parsing");
}

// ---- text ------------------------------------------------------------------------

void save_picture(const std::filesystem::path& path, const std::vector<uint32_t>& pixels,
                  int width, int height) {
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(file) + sizeof(info);
    file.bfSize = file.bfOffBits + static_cast<DWORD>(pixels.size() * 4);
    info.biSize = sizeof(info);
    info.biWidth = width;
    info.biHeight = -height;
    info.biPlanes = 1;
    info.biBitCount = 32;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&file), sizeof(file));
    out.write(reinterpret_cast<const char*>(&info), sizeof(info));
    out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 4);
}

// Pixels in the title row that are clearly lighter than the panel.
int ink(const std::vector<uint32_t>& pixels, int width, int x0, int x1, int y0, int y1) {
    int count = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) count += ((pixels[y * width + x] >> 8) & 255) > 120;
    }
    return count;
}

// Strongly red pixels, which only colour glyphs produce in a white-accent frame.
int red(const std::vector<uint32_t>& pixels) {
    int count = 0;
    for (const uint32_t p : pixels) {
        const int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
        count += r > 150 && r - g > 80 && r - b > 60;
    }
    return count;
}

void text_checks(const std::filesystem::path& out) {
    hud::Renderer renderer;
    const struct {
        const char* name;
        const char* text;
    } scripts[] = {
        {"Latin", "Blinding Lights"},
        {"Japanese", utf8(u8"\u591c\u306b\u99c6\u3051\u308b \u30e8\u30a2\u30bd\u30d3")},
        {"Korean", utf8(u8"\ubc29\ud0c4\uc18c\ub144\ub2e8 \ubd04\ub0a0")},
        {"Cyrillic", utf8(u8"\u0413\u0440\u0443\u043f\u043f\u0430 \u043a\u0440\u043e\u0432\u0438")},
        {"Chinese", utf8(u8"\u5468\u6770\u4f26 \u6674\u5929")},
        {"emoji", utf8(u8"Fire \U0001F525 \u2764\uFE0F \U0001F34E")},
    };
    hud::Frame frame;
    frame.width = 420;
    frame.height = 76;
    frame.accent = 0xffffff;
    std::vector<uint32_t> pixels;
    for (const auto& s : scripts) {
        check(renderer.missing_glyphs(s.text) == 0,
              std::string(s.name) + ": every character has a glyph (no boxes)");
        frame.title = s.text;
        frame.artist = s.text;
        frame.progress = 0.5f;
        renderer.render(frame, pixels);
        check(ink(pixels, 420, 20, 400, 10, 36) > 80, std::string(s.name) + ": text is drawn");
        if (!out.empty()) {
            save_picture(out / (std::string(s.name) + ".bmp"), pixels, 420, 76);
        }
    }
    check(red(pixels) > 20, "emoji are drawn in colour");
    check(renderer.missing_glyphs("\xf4\x8f\xbf\xbd") > 0,
          "the missing-glyph check can detect a box");

    // A long title ends in an ellipsis inside the panel.
    frame.title = std::string(300, 'W');
    frame.artist = "a";
    renderer.render(frame, pixels);
    check(ink(pixels, 420, 408, 420, 8, 38) == 0, "a long title stays inside the panel");
    check(ink(pixels, 420, 330, 406, 10, 36) > 40, "and fills the line up to the ellipsis");
    if (!out.empty()) save_picture(out / "long.bmp", pixels, 420, 76);

    frame.title = "Title";
    frame.progress.reset();
    renderer.render(frame, pixels);
    const auto without = pixels;
    frame.progress = 1.0f;
    renderer.render(frame, pixels);
    check(ink(without, 420, 40, 400, 63, 67) == 0 && ink(pixels, 420, 40, 400, 63, 67) > 800,
          "the bar is drawn only when there is progress");
    frame.art = {1, 2, 3, 4};  // not an image
    frame.art_key = "broken";
    renderer.render(frame, pixels);
    check(ink(pixels, 420, 20, 400, 10, 36) > 20, "broken artwork is ignored");
    // The art tile: a placeholder without a picture, the picture with one.
    frame.art.clear();
    frame.art_key.clear();
    frame.title = "Placeholder tile";
    frame.artist = "No artwork from this player";
    frame.progress = 0.4f;
    renderer.render(frame, pixels);
    const auto bare = pixels;
    frame.art_slot = true;
    frame.accent = 0xff2a7f;
    renderer.render(frame, pixels);
    // The tile's corner takes the accent, and the text moves right to make room.
    const uint32_t tile = pixels[20 * 420 + 22];
    check(tile != bare[20 * 420 + 22] && ((tile >> 16) & 255) > ((tile >> 8) & 255) + 30,
          "art on without a picture draws a placeholder");
    if (!out.empty()) save_picture(out / "art-placeholder.bmp", pixels, 420, 76);
    {
        std::ifstream picture(std::filesystem::path(__FILE__).parent_path() / ".." / ".." /
                                  "docs" / "branding" / "icon-256.png",
                              std::ios::binary);
        if (picture) {
            const auto with_placeholder = pixels;
            frame.art.assign(std::istreambuf_iterator<char>(picture), {});
            frame.art_key = "icon";
            frame.title = "With album art";
            frame.artist = "Artist";
            renderer.render(frame, pixels);
            check(pixels != with_placeholder, "album art is drawn in the tile");
            if (!out.empty()) save_picture(out / "art-picture.bmp", pixels, 420, 76);
        }
    }
    frame.art_slot = false;
    frame.scale = 2.0f;
    frame.width = 840;
    frame.height = 152;
    renderer.render(frame, pixels);
    check(pixels.size() == 840u * 152 && (pixels[0] >> 24) == 0 &&
              (pixels[152 / 2 * 840 + 800] >> 24) > 150, "scaled; corners stay transparent");
}

// ---- the overlay window ------------------------------------------------------------

LRESULT CALLBACK game_proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    return ::DefWindowProcW(w, m, a, b);
}

HWND find_hud() {
    HWND found = nullptr;
    while ((found = ::FindWindowExW(nullptr, found, hud::kWindowClass, nullptr))) {
        DWORD process = 0;
        ::GetWindowThreadProcessId(found, &process);
        if (process == ::GetCurrentProcessId()) return found;
    }
    return nullptr;
}

void pump(int ms) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    MSG message;
    while (std::chrono::steady_clock::now() < until) {
        while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) ::DispatchMessageW(&message);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void overlay_checks() {
    ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW type{};
    type.lpfnWndProc = game_proc;
    type.hInstance = ::GetModuleHandleW(nullptr);
    type.lpszClassName = L"RadioXStandInGame";
    ::RegisterClassW(&type);
    // Far off screen, so nothing flashes up during the test.
    const int left = -32000, top = -32000;
    HWND game = ::CreateWindowExW(0, type.lpszClassName, L"stand-in game", WS_POPUP, left, top,
                                  1280, 720, nullptr, nullptr, type.hInstance, nullptr);
    ::ShowWindow(game, SW_SHOWNOACTIVATE);
    check(hud::find_own_game_window() == game, "overlay: finds the process's game window");

    std::mutex mutex;
    hud::Inputs state = driving_inputs(0);
    hud::Settings settings;
    settings.mode = "always";
    std::atomic<bool> fault{false};
    hud::Overlay::Deps deps;
    deps.fills_window_state = true;
    deps.inputs = [&]() -> hud::Inputs {
        if (fault) {
            volatile int* volatile nowhere = nullptr;
            *nowhere = 1;
        }
        std::lock_guard lock(mutex);
        auto in = state;
        in.now_ms = ::GetTickCount64();
        return in;
    };
    deps.settings = [&] {
        std::lock_guard lock(mutex);
        return settings;
    };
    guards::hud.reset();
    hud::Overlay overlay(deps);
    overlay.start();
    pump(900);

    auto matches = [&](int w, int h) {
        const HWND window = find_hud();
        RECT r{};
        if (!window || !::IsWindowVisible(window) || !::GetWindowRect(window, &r)) return false;
        POINT corner{0, 0};
        ::ClientToScreen(game, &corner);
        const auto box = hud::layout(w, h, settings).box;
        return r.left == corner.x + box.x && r.top == corner.y + box.y &&
               r.right - r.left == box.width && r.bottom - r.top == box.height;
    };
    const HWND window = find_hud();
    check(window && matches(1280, 720), "overlay: shown where the layout says");
    const LONG_PTR style = window ? ::GetWindowLongPtrW(window, GWL_EXSTYLE) : 0;
    check((style & WS_EX_TRANSPARENT) && (style & WS_EX_NOACTIVATE) && (style & WS_EX_TOPMOST) &&
              (style & WS_EX_LAYERED) && (style & WS_EX_TOOLWINDOW),
          "overlay: click-through, never active, topmost");
    check(::SendMessageTimeoutW(window, WM_NCHITTEST, 0, 0, SMTO_NORMAL, 1000, nullptr) != 0,
          "overlay: answers messages");

    ::SetWindowPos(game, nullptr, left, top, 1600, 900, SWP_NOZORDER | SWP_NOACTIVATE);
    pump(500);
    check(matches(1600, 900), "overlay: follows a resize");
    ::SetWindowPos(game, nullptr, left + 400, top + 300, 800, 600,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    pump(500);
    check(matches(800, 600), "overlay: follows a move");
    // Windowed to borderless full screen size and back.
    const int sw = ::GetSystemMetrics(SM_CXSCREEN), sh = ::GetSystemMetrics(SM_CYSCREEN);
    ::SetWindowLongPtrW(game, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    ::SetWindowPos(game, nullptr, left, top, 1000, 700,
                   SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    pump(400);
    RECT client{};
    ::GetClientRect(game, &client);
    check(matches(client.right, client.bottom), "overlay: uses the picture inside the frame");
    ::SetWindowLongPtrW(game, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    ::SetWindowPos(game, nullptr, left, top, sw, sh,
                   SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    pump(500);
    check(matches(sw, sh), "overlay: follows a switch to full screen");

    auto visible = [] {
        const HWND w = find_hud();
        return w && ::IsWindowVisible(w);
    };
    {
        std::lock_guard lock(mutex);
        state.driving = hud::Driving::No;
    }
    pump(500);
    check(!visible(), "overlay: hidden when not driving");
    check(overlay.preview(), "overlay: preview accepted");
    pump(500);
    check(visible(), "overlay: preview shows it");
    {
        std::lock_guard lock(mutex);
        state.safe_mode = true;
    }
    pump(500);
    check(!visible(), "overlay: safe mode hides it");
    {
        std::lock_guard lock(mutex);
        state = driving_inputs(0);
    }
    pump(500);
    check(visible(), "overlay: back when driving");
    check(!process_has_visible_window() || ::IsWindowVisible(game),
          "overlay: its window does not count as the game's");
    ::ShowWindow(game, SW_HIDE);
    pump(500);
    check(!process_has_visible_window(), "overlay: with the game window gone, none counts");
    ::ShowWindow(game, SW_SHOWNOACTIVATE);
    pump(400);

    fault = true;
    pump(800);
    check(guards::hud.failed(), "overlay: a fault switches the HUD off");
    check(find_hud() == nullptr, "overlay: and removes its window");
    check(!overlay.preview(), "overlay: no preview afterwards");
    overlay.stop();
    check(::IsWindow(game), "overlay: the game window and process are unharmed");
    guards::hud.reset();
    ::DestroyWindow(game);

    // No window at all: nothing is created.
    deps.game_window = [] { return static_cast<void*>(nullptr); };
    fault = false;
    hud::Overlay none(deps);
    none.start();
    pump(500);
    check(find_hud() == nullptr && !none.preview(), "overlay: nothing without a game window");
    none.stop();
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path out = argc > 1 ? argv[1] : "";
    if (!out.empty()) std::filesystem::create_directories(out);
    migration_checks();
    follow_checks();
    timing_checks();
    text_checks(out);
    overlay_checks();
    std::printf("%s (%d passed, %d failed)\n", g_failures ? "FAILED" : "ALL PASSED", g_passes,
                g_failures);
    return g_failures ? 1 : 0;
}
