#include "server_system.h"

#include "debug_bundle.h"
#include "guard.h"
#include "json_lite.h"
#include "lan_access.h"
#include "log_file.h"
#include "options.h"
#include "safety.h"
#include "server.h"
#include "version_generated.h"

#include "../vendor/httplib.h"

#include <Windows.h>

#include <cstdio>

namespace bridge {

namespace {

constexpr const char* kJson = "application/json";

// Shown to another device until it has the PIN. Self-contained: the dashboard's
// own files are not served to it yet.
constexpr const char* kLoginPage = R"html(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Radio dashboard - PIN</title>
<style>
:root{color-scheme:dark}*{box-sizing:border-box}
body{margin:0;min-height:100vh;display:grid;place-items:center;padding:24px;
background:#0a0a0a;color:#fff;font:16px system-ui,'Segoe UI',sans-serif}
form{width:min(320px,100%);display:flex;flex-direction:column;gap:14px;text-align:center}
h1{font-size:18px;margin:0}p{margin:0;color:#a0a0a0;font-size:13px}
input,button{font:inherit;border-radius:10px;border:1px solid #282828;padding:14px}
input{background:#1a1a1a;color:#fff;text-align:center;font-size:28px;letter-spacing:.3em}
button{background:#1db954;color:#000;font-weight:700}
#message{color:#e74c3c;min-height:1.2em}
</style></head><body>
<form id="login">
<h1>Enter the dashboard PIN</h1>
<p>It is shown on the game PC under Safety and access.</p>
<input id="pin" inputmode="numeric" autocomplete="one-time-code" maxlength="6" pattern="[0-9]{6}" required aria-label="PIN">
<button type="submit">Connect</button>
<p id="message" role="status"></p>
</form>
<script>
document.getElementById('login').addEventListener('submit', async (event) => {
  event.preventDefault();
  const message = document.getElementById('message');
  message.textContent = '';
  try {
    const response = await fetch('/api/lan/login', { method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ pin: document.getElementById('pin').value }) });
    if (response.ok) { location.replace('/'); return; }
    message.textContent = (await response.json()).error;
  } catch { message.textContent = 'Could not reach the game PC.'; }
});
</script></body></html>)html";

std::string quoted(const std::string& text) { return "\"" + jsonlite::escape(text) + "\""; }

void refuse(httplib::Response& res, int status, const char* why) {
    res.status = status;
    res.set_content("{\"ok\":false,\"error\":" + quoted(why) + "}", kJson);
}

bool is_local(const httplib::Request& req) {
    return is_loopback_address(req.remote_addr) &&
           is_loopback_host(req.get_header_value("Host"));
}

bool is_json(const httplib::Request& req) {
    return req.get_header_value("Content-Type").rfind(kJson, 0) == 0;
}

// A request body as a JSON object.
bool read_body(const httplib::Request& req, httplib::Response& res, jsonlite::Json& out) {
    if (!is_json(req)) {
        refuse(res, 415, "application/json required");
        return false;
    }
    if (req.body.size() > 1024 || !jsonlite::JsonReader(req.body).read_document(out) ||
        out.type != jsonlite::Json::Type::Object) {
        refuse(res, 400, "invalid JSON");
        return false;
    }
    return true;
}

std::string system_json(const ServerConfig& config, PlaybackOptionsStore& options,
                        bool local) {
    const PlaybackOptions current = options.snapshot();
    std::string out = "{\"version\":" + quoted(SR_VERSION) +
                      ",\"name\":" + quoted(SR_RELEASE_NAME) +
                      ",\"local\":" + (local ? "true" : "false") + ",\"safeMode\":";
    if (config.safety) {
        out += std::string("{\"active\":") + (config.safety->active() ? "true" : "false") +
               ",\"reason\":" + quoted(config.safety->reason()) +
               ",\"panicKey\":" + quoted(current.skip.panic_key) + "}";
    } else {
        out += "null";
    }
    out += ",\"features\":[";
    bool first = true;
    for (const auto& feature : Guard::all()) {
        out += std::string(first ? "" : ",") + "{\"id\":" + quoted(feature.name) +
               ",\"ok\":" + (feature.ok ? "true" : "false") +
               ",\"error\":" + quoted(feature.error) + "}";
        first = false;
    }
    out += std::string("],\"lan\":{\"enabled\":") + (current.lan.enabled ? "true" : "false");
    // Only this PC learns the PIN.
    if (local && current.lan.enabled) {
        out += ",\"pin\":" + quoted(current.lan.pin) + ",\"urls\":[";
        first = true;
        for (const std::string& ip : lan_ipv4_addresses()) {
            out += std::string(first ? "" : ",") +
                   quoted("http://" + ip + ":" + std::to_string(config.port));
            first = false;
        }
        out += "]";
    }
    out += "}}";
    return out;
}

std::string windows_version() {
    using Fn = LONG(WINAPI*)(OSVERSIONINFOW*);
    const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
    const auto get = ntdll ? reinterpret_cast<Fn>(::GetProcAddress(ntdll, "RtlGetVersion"))
                           : nullptr;
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    if (!get || get(&info) != 0) return "unknown";
    return std::to_string(info.dwMajorVersion) + "." + std::to_string(info.dwMinorVersion) +
           " build " + std::to_string(info.dwBuildNumber);
}

}  // namespace

bool allow_request(const httplib::Request& req, httplib::Response& res,
                   PlaybackOptionsStore& options, PinGate&) {
    const std::string host = req.get_header_value("Host");
    const bool loopback = is_loopback_address(req.remote_addr);
    if (loopback && !is_loopback_host(host)) {
        refuse(res, 403, "open the dashboard as http://127.0.0.1");
        return false;
    }
    const bool reads = req.method == "GET" || req.method == "HEAD";
    if (!reads && !is_same_origin(req.get_header_value("Origin"), host)) {
        refuse(res, 403, "requests from other websites are not accepted");
        return false;
    }
    if (loopback) return true;

    const PlaybackOptions current = options.snapshot();
    if (!current.lan.enabled) {
        refuse(res, 403, "LAN access is off");
        return false;
    }
    if (req.method == "POST" && req.path == "/api/lan/login") return true;
    if (secrets_equal(cookie_value(req.get_header_value("Cookie"), kLanCookie),
                      current.lan.token)) {
        return true;
    }
    if (req.path.rfind("/api/", 0) == 0 || !reads) {
        refuse(res, 401, "PIN required");
    } else {
        res.status = 200;
        res.set_header("Cache-Control", "no-store");
        res.set_content(kLoginPage, "text/html; charset=utf-8");
    }
    return false;
}

void ensure_lan_secrets(PlaybackOptionsStore& options) {
    PlaybackOptions next = options.snapshot();
    if (!next.lan.enabled || (is_valid_pin(next.lan.pin) && is_valid_token(next.lan.token))) {
        return;
    }
    // A new PIN must sign out phones that knew an old one.
    next.lan.pin = generate_pin();
    next.lan.token = generate_token();
    if (next.lan.pin.empty() || next.lan.token.empty()) next.lan.enabled = false;
    std::string error;
    if (!options.update(next, &error)) {
        log::warn("[server] could not save the LAN PIN: " + error);
    }
}

std::string system_report(const ServerConfig& config, PlaybackOptionsStore& options) {
    std::string out = std::string(SR_RELEASE_NAME) + "\nversion " + SR_VERSION +
                      "\nbuilt " __DATE__ " " __TIME__ "\ngame " + config.game +
                      "\nWindows " + windows_version() +
                      "\nactive source " + options.snapshot().active_source + "\n";
    if (config.safety) {
        out += std::string("safe mode ") +
               (config.safety->active() ? "on (" + config.safety->reason() + ")" : "off") +
               "\n";
    }
    out += "\nfeatures:\n";
    for (const auto& feature : Guard::all()) {
        out += "  " + feature.name + ": " + (feature.ok ? "ok" : "FAILED " + feature.error) +
               "\n";
    }
    return out;
}

void register_system_routes(httplib::Server& server, const ServerConfig& config,
                            PlaybackOptionsStore& options, PinGate& gate,
                            std::atomic<bool>& restart) {
    server.Get("/api/system", [&config, &options](const httplib::Request& req,
                                                  httplib::Response& res) {
        Guard::report_pending();
        res.set_header("Cache-Control", "no-store");
        res.set_content(system_json(config, options, is_local(req)), kJson);
    });

    server.Post("/api/safemode", [&config, &options](const httplib::Request& req,
                                                     httplib::Response& res) {
        jsonlite::Json body;
        if (!read_body(req, res, body)) return;
        const jsonlite::Json* active = body.get("active");
        if (!config.safety || !active || active->type != jsonlite::Json::Type::Bool) {
            return refuse(res, 400, "active must be true or false");
        }
        if (active->boolean) {
            config.safety->enter("dashboard");
        } else {
            config.safety->leave();
        }
        res.set_content(system_json(config, options, is_local(req)), kJson);
    });

    server.Post("/api/lan", [&config, &options, &restart](const httplib::Request& req,
                                                          httplib::Response& res) {
        if (!is_local(req)) {
            return refuse(res, 403, "change LAN access from the game PC (http://127.0.0.1)");
        }
        jsonlite::Json body;
        if (!read_body(req, res, body)) return;
        const jsonlite::Json* enabled = body.get("enabled");
        if (!enabled || enabled->type != jsonlite::Json::Type::Bool) {
            return refuse(res, 400, "enabled must be true or false");
        }
        PlaybackOptions next = options.snapshot();
        const bool changed = next.lan.enabled != enabled->boolean;
        next.lan.enabled = enabled->boolean;
        std::string error;
        if (!options.update(next, &error)) {
            log::warn("[server] LAN setting failed: " + error);
            return refuse(res, 500, "could not persist options");
        }
        ensure_lan_secrets(options);
        if (changed) {
            log::info(std::string("[server] LAN access ") +
                      (enabled->boolean ? "on" : "off"));
        }
        res.set_content(system_json(config, options, true), kJson);
        if (changed) restart = true;
    });

    server.Post("/api/lan/login", [&options, &gate](const httplib::Request& req,
                                                    httplib::Response& res) {
        jsonlite::Json body;
        if (!read_body(req, res, body)) return;
        const jsonlite::Json* pin = body.get("pin");
        const PlaybackOptions current = options.snapshot();
        if (!current.lan.enabled || !pin) return refuse(res, 400, "PIN required");
        switch (gate.attempt(pin->text, current.lan.pin)) {
            case PinGate::Result::Locked:
                return refuse(res, 429, "Too many wrong PINs. Wait a minute.");
            case PinGate::Result::Wrong:
                log::warn("[server] wrong PIN from " + req.remote_addr);
                return refuse(res, 401, "Wrong PIN.");
            case PinGate::Result::Accepted:
                break;
        }
        res.set_header("Set-Cookie", std::string(kLanCookie) + "=" + current.lan.token +
                                         "; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict");
        res.set_content("{\"ok\":true}", kJson);
    });

    server.Get("/api/debug-bundle", [&config, &options](const httplib::Request& req,
                                                        httplib::Response& res) {
        if (!is_local(req)) {
            return refuse(res, 403, "export the debug bundle on the game PC");
        }
        Guard::report_pending();
        SYSTEMTIME now{};
        ::GetLocalTime(&now);
        char name[64];
        std::snprintf(name, sizeof(name), "radio-debug-%04u%02u%02u-%02u%02u%02u.zip",
                      now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        res.set_header("Content-Disposition",
                       std::string("attachment; filename=\"") + name + "\"");
        res.set_header("Cache-Control", "no-store");
        res.set_content(build_debug_bundle(config.mod_dir, system_report(config, options)),
                        "application/zip");
    });
}

}  // namespace bridge
