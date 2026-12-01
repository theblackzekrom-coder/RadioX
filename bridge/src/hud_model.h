// The Now Playing HUD's settings, timing and layout. Pure logic, no Windows.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bridge::hud {

struct Settings {
    std::string mode = "change";  // "off", "change" (on track change), "always"
    uint32_t seconds = 6;         // 2-30, "change" mode
    // "speedometer" sits left of FH5's speedometer; the others are corners and
    // edge centres of the game picture.
    std::string position = "speedometer";
    int offset_x = 0;             // pixels at 1080p; right and down are positive
    int offset_y = 0;             // -1000..1000
    uint32_t scale = 100;         // percent, 50-200
    uint32_t opacity = 90;        // percent, 20-100
    std::string accent = "#ff2a7f";
    bool art = true;
};

bool is_valid_position(std::string_view position);
// "#rrggbb" to 0xRRGGBB.
bool parse_colour(std::string_view text, uint32_t& rgb);
bool validate(const Settings& settings, std::string* error = nullptr);

enum class Driving { Unknown, Yes, No };

// One look at the game.
struct Inputs {
    uint64_t now_ms = 0;
    bool game_window = false;      // there is a window to draw over
    bool game_foreground = false;
    bool safe_mode = false;
    bool radio_off = false;        // the original game audio is selected
    Driving driving = Driving::Unknown;  // from Data Out
    bool menu_hold = false;        // the mod paused the music for a menu
    bool station_known = false;
    bool station_active = false;   // Streamer Mode is the tuned station
    std::string track_key;         // changes when the song does
    std::string title;
    std::string artist;
    std::optional<uint32_t> position_ms;
    uint32_t duration_ms = 0;
};

struct Decision {
    bool visible = false;
    bool preview = false;
    std::optional<float> progress;  // 0-1; empty hides the bar
};

class Timeline {
public:
    static constexpr uint64_t kPreviewMs = 10000;
    // A change nobody could see (a skip in a menu) is still announced if the
    // HUD can show within this long.
    static constexpr uint64_t kPendingMs = 60000;

    void preview(uint64_t now_ms) { preview_until_ = now_ms + kPreviewMs; }
    Decision update(const Inputs& inputs, const Settings& settings);

private:
    std::string track_key_;
    bool pending_ = false;
    uint64_t pending_since_ = 0;
    uint64_t show_until_ = 0;
    uint64_t preview_until_ = 0;
};

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
};

struct Layout {
    Rect box;           // within the game picture
    float scale = 1.0f; // from the 420 x 76 design size
};

inline constexpr int kDesignWidth = 300;
inline constexpr int kDesignHeight = 52;

// Where the strip goes in a game picture of that size. Always inside it.
Layout layout(int width, int height, const Settings& settings);

}  // namespace bridge::hud
