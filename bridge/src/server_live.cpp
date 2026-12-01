#include "server_live.h"

#include "json_lite.h"
#include "log_file.h"
#include "options.h"
#include "rattle_controller.h"
#include "safety.h"
#include "server.h"
#include "source_manager.h"
#include "version_generated.h"

#include "../vendor/httplib.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

namespace bridge {

namespace {

constexpr const char* kJson = "application/json";

std::string quoted(const std::string& text) { return "\"" + jsonlite::escape(text) + "\""; }

struct Snapshot {
    std::string fixed;               // everything but the position
    std::optional<uint32_t> position;
    bool playing = false;
};

Snapshot take(const ServerConfig& config, SourceManager& sources) {
    const AudioSource* source = sources.active_source();
    const SourceTrack track = sources.full_track();
    Snapshot out;
    out.playing = sources.is_playing();
    out.position = sources.current_position_ms();
    const std::string id = source ? source->id() : "";
    std::string& s = out.fixed;
    s = "\"source\":" + quoted(id) +
        ",\"sourceName\":" + quoted(source ? source->display_name() : "") +
        ",\"appName\":" + quoted(sources.active_app_name()) +
        ",\"available\":" + (id.empty() || id == "vanilla" ? "false" : "true") +
        ",\"connected\":" + (source && source->is_connected() ? "true" : "false") +
        ",\"playing\":" + (out.playing ? "true" : "false") +
        ",\"title\":" + quoted(track.title) + ",\"artist\":" + quoted(track.artist) +
        ",\"album\":" + quoted(track.album) +
        ",\"durationMs\":" + std::to_string(track.duration_ms) +
        ",\"artworkKey\":" + quoted(track.artwork_bytes.empty() ? "" : track.artwork_key) +
        ",\"safeMode\":" + (config.safety && config.safety->active() ? "true" : "false") +
        ",\"safeReason\":" + quoted(config.safety ? config.safety->reason() : "") +
        ",\"version\":" + quoted(SR_VERSION);
    return out;
}

std::string object(const Snapshot& snapshot, const std::string& extra = {}) {
    return "{" + snapshot.fixed + ",\"positionMs\":" +
           (snapshot.position ? std::to_string(*snapshot.position) : std::string("null")) +
           extra + "}";
}

std::string hud_json(const hud::Settings& s) {
    return "{\"mode\":" + quoted(s.mode) + ",\"seconds\":" + std::to_string(s.seconds) +
           ",\"position\":" + quoted(s.position) +
           ",\"offsetX\":" + std::to_string(s.offset_x) +
           ",\"offsetY\":" + std::to_string(s.offset_y) +
           ",\"scale\":" + std::to_string(s.scale) +
           ",\"opacity\":" + std::to_string(s.opacity) +
           ",\"accent\":" + quoted(s.accent) + ",\"art\":" + (s.art ? "true" : "false") + "}";
}

bool is_json(const httplib::Request& req) {
    return req.get_header_value("Content-Type").rfind(kJson, 0) == 0;
}

void refuse(httplib::Response& res, int status, const std::string& why) {
    res.status = status;
    res.set_content("{\"ok\":false,\"error\":" + quoted(why) + "}", kJson);
}

// Applies the keys present. Whole numbers only.
bool apply_hud(const jsonlite::Json& body, hud::Settings& s, std::string& error) {
    for (const auto& [key, value] : body.fields) {
        const bool number = value.type == jsonlite::Json::Type::Number &&
                            value.number == std::floor(value.number) &&
                            std::abs(value.number) <= 100000;
        const bool text = value.type == jsonlite::Json::Type::String;
        const int n = number ? static_cast<int>(value.number) : 0;
        if (key == "mode" && text) s.mode = value.text;
        else if (key == "position" && text) s.position = value.text;
        else if (key == "accent" && text) s.accent = value.text;
        else if (key == "art" && value.type == jsonlite::Json::Type::Bool) s.art = value.boolean;
        else if (key == "offsetX" && number) s.offset_x = n;
        else if (key == "offsetY" && number) s.offset_y = n;
        else if (key == "seconds" && number && n >= 0) s.seconds = static_cast<uint32_t>(n);
        else if (key == "scale" && number && n >= 0) s.scale = static_cast<uint32_t>(n);
        else if (key == "opacity" && number && n >= 0) s.opacity = static_cast<uint32_t>(n);
        else {
            error = "invalid " + key;
            return false;
        }
    }
    return hud::validate(s, &error);
}

}  // namespace

std::string live_json(const ServerConfig& config, SourceManager& sources) {
    return object(take(config, sources));
}

void register_live_routes(httplib::Server& server, const ServerConfig& config,
                          PlaybackOptionsStore& options, SourceManager& sources,
                          rattle::Controller* rattle, std::atomic<bool>& running,
                          std::atomic<bool>& serving) {
    // Sends a message when something changes, when the position jumps, and every
    // five seconds while playing; clients advance the position themselves.
    // ?meters=1 adds the eight rattle meters, ten times a second.
    server.Get("/api/live", [&config, &sources, rattle, &running, &serving](
                                const httplib::Request& req, httplib::Response& res) {
        const bool meters = rattle && req.get_param_value("meters") == "1";
        res.set_header("Cache-Control", "no-cache");
        res.set_header("X-Accel-Buffering", "no");
        res.set_content_provider(
            "text/event-stream",
            [&config, &sources, rattle, &running, &serving, meters](size_t,
                                                                   httplib::DataSink& sink) {
                using clock = std::chrono::steady_clock;
                Snapshot sent;
                std::string sent_meters;
                auto sent_at = clock::time_point{};
                auto beat = clock::now();
                bool first = true;
                while (running.load() && serving.load()) {
                    Snapshot now = take(config, sources);
                    const auto time = clock::now();
                    const auto since =
                        std::chrono::duration_cast<std::chrono::milliseconds>(time - sent_at)
                            .count();
                    bool jumped = now.position.has_value() != sent.position.has_value();
                    if (now.position && sent.position) {
                        const long long expected =
                            *sent.position + (sent.playing ? since : 0);
                        jumped = std::llabs(static_cast<long long>(*now.position) -
                                            expected) > 1500;
                    }
                    std::string extra;
                    if (meters) extra = ",\"meters\":" + rattle->meters_json();
                    if (first || now.fixed != sent.fixed || jumped || extra != sent_meters ||
                        (now.playing && since >= 5000)) {
                        const std::string message = "data: " + object(now, extra) + "\n\n";
                        if (!sink.write(message.data(), message.size())) return false;
                        sent = std::move(now);
                        sent_meters = std::move(extra);
                        sent_at = beat = time;
                        first = false;
                    } else if (time - beat >= std::chrono::seconds(10)) {
                        // Lets both ends notice a dead connection.
                        if (!sink.write(": heartbeat\n\n", 13)) return false;
                        beat = time;
                    }
                    std::this_thread::sleep_for(
                        std::chrono::milliseconds(meters ? 100 : 250));
                }
                return false;
            });
    });

    server.Get("/api/artwork", [&sources](const httplib::Request&, httplib::Response& res) {
        const SourceTrack track = sources.full_track();
        res.set_header("Cache-Control", "no-store");
        if (track.artwork_bytes.empty()) {
            res.status = 404;
            res.set_content("{\"error\":\"no artwork\"}", kJson);
            return;
        }
        // Only image types are echoed back as such.
        const std::string type = track.artwork_mime.rfind("image/", 0) == 0
                                     ? track.artwork_mime
                                     : std::string("application/octet-stream");
        res.set_header("X-Content-Type-Options", "nosniff");
        res.set_content(std::string(track.artwork_bytes.begin(), track.artwork_bytes.end()),
                        type.c_str());
    });

    server.Get("/api/hud", [&options](const httplib::Request&, httplib::Response& res) {
        res.set_header("Cache-Control", "no-store");
        res.set_content(hud_json(options.snapshot().hud), kJson);
    });

    server.Post("/api/hud", [&options](const httplib::Request& req, httplib::Response& res) {
        if (!is_json(req)) return refuse(res, 415, "application/json required");
        jsonlite::Json body;
        if (req.body.size() > 1024 || !jsonlite::JsonReader(req.body).read_document(body) ||
            body.type != jsonlite::Json::Type::Object) {
            return refuse(res, 400, "invalid JSON");
        }
        PlaybackOptions next = options.snapshot();
        std::string error;
        if (!apply_hud(body, next.hud, error)) return refuse(res, 400, error);
        if (!options.update(next, &error)) {
            log::warn("[server] HUD settings failed: " + error);
            return refuse(res, 500, "could not persist options");
        }
        res.set_content(hud_json(next.hud), kJson);
    });

    server.Post("/api/hud/preview", [&config](const httplib::Request& req,
                                              httplib::Response& res) {
        if (!is_json(req)) return refuse(res, 415, "application/json required");
        if (!config.hud_preview || !config.hud_preview()) {
            return refuse(res, 409, "The HUD needs the game window and safe mode off.");
        }
        res.set_content("{\"ok\":true}", kJson);
    });
}

}  // namespace bridge
