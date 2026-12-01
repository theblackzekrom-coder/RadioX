// Live state for clients that should not poll (GET /api/live, server-sent
// events), the current artwork (GET /api/artwork) and the HUD settings
// (GET/POST /api/hud, POST /api/hud/preview).

#pragma once

#include <atomic>
#include <string>

namespace httplib {
class Server;
}

namespace bridge {

class PlaybackOptionsStore;
class SourceManager;
struct ServerConfig;
namespace rattle { class Controller; }

// The JSON object /api/live sends, without the meters.
std::string live_json(const ServerConfig& config, SourceManager& sources);

void register_live_routes(httplib::Server& server, const ServerConfig& config,
                          PlaybackOptionsStore& options, SourceManager& sources,
                          rattle::Controller* rattle, std::atomic<bool>& running,
                          std::atomic<bool>& serving);

}  // namespace bridge
