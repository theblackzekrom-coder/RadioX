// v1 slim HTTP server. Listens on 127.0.0.1 unless LAN access is switched on;
// see server_system.h for who may use it.
//
// Main routes:
//   GET /api/state    — one-shot JSON snapshot of BridgeState
//   GET /api/events   — SSE stream that emits the JSON snapshot whenever
//                       the store's revision counter advances
//   GET /api/options  — current persistent playback options
//   POST /api/options — validate + persist playback options
//   GET /*            — static files from the SPA dist directory

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace bridge {

class BridgeStateStore;
class PlaybackOptionsStore;
class SourceManager;
struct PlaybackOptions;
namespace rattle { class Controller; }
class Transport;
class SafeMode;

struct ServerConfig {
    uint16_t port = 8103;
    std::filesystem::path ui_dist_dir;  // absolute path to SPA dist/
    std::filesystem::path locales_dir;  // editable locale JSON files
    std::filesystem::path mod_dir;      // radiox, for the debug bundle
    std::string game = "unknown";       // for the debug bundle
    SafeMode* safety = nullptr;
    // Shows the HUD for ten seconds; false if it cannot show.
    std::function<bool()> hud_preview;
};

// Blocking — runs on the calling thread. Returns when running goes
// false (the listening loop polls running every ~1 s via httplib's
// shutdown mechanism).
void run_server(const ServerConfig& cfg,
                BridgeStateStore& store,
                PlaybackOptionsStore& options,
                SourceManager& sources,
                const std::function<void(const PlaybackOptions&)>& on_options_changed,
                // Bootstrap Spotify login with an OAuth access token (web-UI
                // "Log in with Spotify" flow). Returns true if accepted.
                const std::function<bool(const std::string& access_token)>& on_spotify_oauth,
                std::atomic<bool>& running,
                rattle::Controller* rattle = nullptr,
                Transport* transport = nullptr);

} // namespace bridge
