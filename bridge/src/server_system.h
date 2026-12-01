// Dashboard access control, and the routes for safe mode, LAN access, version
// information and the debug bundle.

#pragma once

#include <atomic>
#include <string>

namespace httplib {
class Server;
struct Request;
struct Response;
}  // namespace httplib

namespace bridge {

class PinGate;
class PlaybackOptionsStore;
struct ServerConfig;

// False if the request was refused, with the response already filled in.
bool allow_request(const httplib::Request& req, httplib::Response& res,
                   PlaybackOptionsStore& options, PinGate& gate);

// Makes sure a PIN and token exist while LAN access is on. If they cannot be
// created, access is switched off.
void ensure_lan_secrets(PlaybackOptionsStore& options);

// restart is set when the listener must be reopened.
void register_system_routes(httplib::Server& server, const ServerConfig& config,
                            PlaybackOptionsStore& options, PinGate& gate,
                            std::atomic<bool>& restart);

// What the debug bundle says about this installation.
std::string system_report(const ServerConfig& config, PlaybackOptionsStore& options);

}  // namespace bridge
