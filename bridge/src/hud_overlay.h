// Draws the Now Playing strip over the game.
//
// It is a separate click-through, never-active, topmost window composed by
// Windows: nothing in the game's graphics is hooked or patched, so it cannot
// break rendering and it sits alongside ReShade, RTSS and the Steam and Discord
// overlays. It does not show over a true exclusive-fullscreen game. Any failure
// switches the HUD off (guards::hud) and removes the window.

#pragma once

#include "hud_model.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge::hud {

inline constexpr const wchar_t* kWindowClass = L"RadioXHud";

// What to draw.
struct Frame {
    std::string title;
    std::string artist;
    std::string art_key;
    std::vector<uint8_t> art;       // encoded image; empty = no picture
    // Album art is on: without a picture a placeholder tile takes its place.
    bool art_slot = false;
    std::optional<float> progress;
    uint32_t accent = 0xff2a7f;
    float scale = 1.0f;
    int width = 0, height = 0;
};

// Text and shapes through Direct2D and DirectWrite, so any script and colour
// emoji work through Windows' font fallback. Long lines end in an ellipsis.
class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Premultiplied BGRA, width * height pixels, top row first. Throws on
    // failure.
    void render(const Frame& frame, std::vector<uint32_t>& pixels);
    // Characters no installed font can draw (they would show as boxes).
    size_t missing_glyphs(const std::string& text);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class Overlay {
public:
    struct Deps {
        // The current game state; game_window and game_foreground are filled in
        // by the overlay unless `fills_window_state` is set.
        std::function<Inputs()> inputs;
        std::function<Settings()> settings;
        // Artwork of the current track, if any.
        std::function<void(std::string& key, std::vector<uint8_t>& bytes)> art;
        // The window to draw over. Defaults to this process's largest one.
        std::function<void*()> game_window;
        bool fills_window_state = false;  // tests
    };

    explicit Overlay(Deps deps);
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    void start();
    void stop();
    // Shows the strip for ten seconds. False if the HUD cannot show at all.
    bool preview();

private:
    void run();

    Deps deps_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> preview_requested_{false};
};

// This process's largest visible window that is not a tool window.
void* find_own_game_window();

}  // namespace bridge::hud
