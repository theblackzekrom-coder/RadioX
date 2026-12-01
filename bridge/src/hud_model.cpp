#include "hud_model.h"

#include <algorithm>
#include <cmath>

namespace bridge::hud {

bool is_valid_position(std::string_view p) {
    return p == "speedometer" || p == "bottom-right" || p == "bottom-left" ||
           p == "bottom-center" || p == "top-right" || p == "top-left" || p == "top-center";
}

bool parse_colour(std::string_view text, uint32_t& rgb) {
    if (text.size() != 7 || text[0] != '#') return false;
    uint32_t value = 0;
    for (const char c : text.substr(1)) {
        const int digit = c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                 : -1;
        if (digit < 0) return false;
        value = value * 16 + static_cast<uint32_t>(digit);
    }
    rgb = value;
    return true;
}

bool validate(const Settings& s, std::string* error) {
    auto fail = [error](const char* why) {
        if (error) *error = why;
        return false;
    };
    uint32_t ignored = 0;
    if (s.mode != "off" && s.mode != "change" && s.mode != "always") {
        return fail("mode must be off, change or always");
    }
    if (s.seconds < 2 || s.seconds > 30) return fail("seconds must be 2-30");
    if (!is_valid_position(s.position)) return fail("unknown position");
    if (std::abs(s.offset_x) > 1000 || std::abs(s.offset_y) > 1000) {
        return fail("offsets must be -1000 to 1000");
    }
    if (s.scale < 50 || s.scale > 200) return fail("scale must be 50-200");
    if (s.opacity < 20 || s.opacity > 100) return fail("opacity must be 20-100");
    if (!parse_colour(s.accent, ignored)) return fail("colour must look like #ff2a7f");
    return true;
}

Decision Timeline::update(const Inputs& in, const Settings& s) {
    if (in.track_key != track_key_) {
        track_key_ = in.track_key;
        pending_ = !in.title.empty();
        pending_since_ = in.now_ms;
        show_until_ = 0;
    }
    Decision out;
    if (!in.game_window || in.safe_mode) {
        preview_until_ = 0;
        return out;
    }
    auto progress = [&in]() -> std::optional<float> {
        if (!in.position_ms || !in.duration_ms) return std::nullopt;
        return std::min(1.0f, static_cast<float>(*in.position_ms) /
                                  static_cast<float>(in.duration_ms));
    };
    // A preview ignores the mode and what the game is doing.
    if (in.now_ms < preview_until_) {
        out.visible = out.preview = true;
        out.progress = in.title.empty() ? std::optional<float>(0.4f) : progress();
        return out;
    }
    const bool allowed =
        s.mode != "off" && !in.radio_off && in.game_foreground &&
        in.driving != Driving::No &&
        !(in.driving == Driving::Unknown && in.menu_hold) &&
        !(in.station_known && !in.station_active) && !in.title.empty();
    if (pending_ && in.now_ms - pending_since_ > kPendingMs) pending_ = false;
    if (!allowed) return out;
    if (pending_) {
        pending_ = false;
        show_until_ = in.now_ms + uint64_t{s.seconds} * 1000;
    }
    out.visible = s.mode == "always" || in.now_ms < show_until_;
    if (out.visible) out.progress = progress();
    return out;
}

Layout layout(int width, int height, const Settings& s) {
    Layout out;
    if (width <= 0 || height <= 0) return out;
    const float unit = static_cast<float>(height) / 1080.0f;
    float scale = unit * static_cast<float>(s.scale) / 100.0f;
    // Never wider or taller than the picture.
    scale = std::min({scale, static_cast<float>(width) / kDesignWidth,
                      static_cast<float>(height) / kDesignHeight});
    out.scale = scale;
    const int w = std::max(1, static_cast<int>(std::lround(kDesignWidth * scale)));
    const int h = std::max(1, static_cast<int>(std::lround(kDesignHeight * scale)));
    const int margin = static_cast<int>(std::lround(24 * unit));
    int x = width - w - margin, y = height - h - margin;
    if (s.position == "speedometer") {
        // FH5's speedometer fills roughly the bottom-right square whose side is
        // 0.4 of the picture height; sit just left of it.
        x = width - static_cast<int>(std::lround(height * 0.44f)) - w;
        y = height - static_cast<int>(std::lround(height * 0.045f)) - h;
    } else {
        if (s.position.ends_with("left")) x = margin;
        if (s.position.ends_with("center")) x = (width - w) / 2;
        if (s.position.starts_with("top")) y = margin;
    }
    x += static_cast<int>(std::lround(s.offset_x * unit));
    y += static_cast<int>(std::lround(s.offset_y * unit));
    out.box = {std::clamp(x, 0, std::max(0, width - w)),
               std::clamp(y, 0, std::max(0, height - h)), w, h};
    return out;
}

}  // namespace bridge::hud
