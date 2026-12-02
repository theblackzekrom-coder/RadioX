// Settings, per-car profiles, sample loading and activity publishing for the
// Bass Rattle engine. Persisted in radiox/rattle.json.

#pragma once

#include "camera_tracker.h"
#include "cabin.h"
#include "controller_detect.h"
#include "dualsense_audio.h"
#include "haptic_signal.h"
#include "car_table.h"
#include "dataout_packet.h"
#include "haptics_hook.h"
#include "rattle_engine.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge::rattle {

struct SharedBlock;

// Fallback for a car that is not in cars.json: performance class (0 = D) stands
// in for age and a big engine in a low class stands in for "muscle".
float default_looseness(int car_class, int cylinders);

class Controller {
public:
    // mod_dir is the radiox folder. publish = create the shared block
    // read by the ReShade add-on.
    Controller(std::filesystem::path mod_dir, bool publish);
    ~Controller();
    Controller(const Controller&) = delete;
    Controller& operator=(const Controller&) = delete;

    // Audio thread.
    void process(float* buffer, size_t frames, int channels);
    void idle();
    bool test_active() const { return !suppressed_ && engine_.test_active(); }

    // Safe mode: no rattle audio and no screen shake, settings untouched.
    void set_suppressed(bool on) {
        suppressed_ = on;
        haptics::Hook::instance().set_safe_mode(on);
    }

    // Loads the CarOrdinal table. Call it only for the game the table is for.
    void load_car_table(const std::filesystem::path& path);

    // The test recorder's context ("build=... src=... play=... menu=..."), set once.
    void set_test_context(std::function<std::string()> context);

    // Telemetry thread. ordinal <= 0 is ignored (menus).
    void set_car(int ordinal, int car_class, int cylinders);
    void telemetry(const DataOutPacket& packet);
    void telemetry_datagram(int length, bool parsed);  // every datagram, even unreadable
    void telemetry_port(uint16_t port);  // before any attempt to open it
    void telemetry_listening(bool listening, uint16_t port);

    // Camera tracking (input thread).
    void set_camera_options(const CameraOptions& options);
    void camera_press();   // ignored unless the player is driving, see below
    void camera_resync();  // back to the default view

    // HTTP thread.
    bool enabled() const { return !suppressed_ && engine_.enabled(); }
    // Whether activity is shared with the ReShade screen shake add-on.
    bool screen_shake() const { return shake_ && !suppressed_; }
    std::string status_json() const;
    // The eight emitter activity levels as a JSON array.
    std::string meters_json() const;
    // From Data Out: -1 nothing received yet, 0 not driving, 1 driving.
    int driving_state() const;
    // Applies the keys present in a partial JSON update.
    bool apply_json(const std::string& body, std::string& error);
    void start_test() { engine_.start_test_sweep(); }
    // Controller haptics "Feel test": 10 s of bass sweep and kicks.
    void start_feel_test() { haptics::Hook::instance().start_feel_test(); }
    void stop_feel_test() { haptics::Hook::instance().stop_feel_test(); }
    // "Tap along": one tap now. Returns JSON with the tap count and, after eight, the result.
    std::string tap_along();

    // Test recorder (called by the worker thread; public for the tests).
    void testrec_tick(uint64_t tick);

private:
    struct EmitterSetting {
        float freq_hz, q, threshold, decay_ms;
        float level = 1.0f;
        bool muted = false;
    };

    void load();
    void apply_cabin_locked();
    cabin::Profile cabin_profile_locked(bool* automatic = nullptr) const;
    void worker();
    // Test recorder: one "testrec:" log line every 10 s while driving and on each
    // menu/pause transition. Logging only; worker thread.
    void testrec_write(const char* reason);
    bool save_locked() const;
    void push_locked();
    void load_samples();
    void publish();
    float looseness_locked() const;
    void apply_camera_locked();
    // "open": presses count. "notDriving": Data Out says menu or paused, or has
    // gone quiet. "unchecked": no Data Out yet, so every press counts.
    const char* camera_gate_locked() const;

    std::filesystem::path mod_dir_;
    Engine engine_;
    cabin::Processor cabin_;
    haptics::Analyzer analyzer_;
    haptics::Signal ds_signal_;
    haptics::FloatRing ds_ring_;
    haptics::DualSenseAudio ds_audio_;
    haptics::ControllerInfo controller_;
    std::string ds_error_;
    size_t kick_pos_ = static_cast<size_t>(-1);   // the Feel test's kick being mixed in
    std::map<int, int> cabin_profiles_;   // CarOrdinal -> cabin::Profile override
    float road_ = 0;                      // smoothed road roughness 0..1
    float last_susp_[4] = {};
    std::thread worker_;
    std::function<std::string()> test_context_;   // guarded by mutex_
    struct Recorder {
        double sum[6] = {};     // game L/R, music L/R, merged L/R
        float peak[6] = {};
        int samples = 0;
        uint64_t last_write_ms = 0;
        int last_driving = -2;
    } rec_;
    std::atomic<bool> stop_worker_{false};

    mutable std::mutex mutex_;
    bool enabled_ = true;
    int deadening_ = 45;       // percent; the default is a moderate rattle
    // Experimental and off by default: controller haptics are the main "feel"
    // effect. It only shows where the ReShade add-on is installed.
    std::atomic<bool> shake_{false};
    std::atomic<bool> suppressed_{false};
    enum class CameraMode { Auto, Interior, Exterior };
    CameraMode camera_mode_ = CameraMode::Auto;
    CameraCycle camera_;
    CameraOptions camera_options_;
    CarTable cars_;
    DataOutStats telemetry_;
    bool listening_ = false;
    bool listen_failed_ = false;
    std::string port_owner_;
    uint16_t port_ = 5300;
    std::array<EmitterSetting, kEmitterCount> emitters_{};
    std::map<int, int> car_profiles_;  // CarOrdinal -> looseness percent
    int car_ordinal_ = 0;
    int car_class_ = -1;
    int cylinders_ = 0;

    // Filled once in the constructor, then only read by the audio thread.
    std::array<std::vector<float>, kEmitterCount> sample_data_;
    std::array<Sample, kEmitterCount> samples_{};

    std::atomic<uint64_t> last_audio_ms_{0};
    void* mapping_ = nullptr;
    SharedBlock* shared_ = nullptr;
};

}  // namespace bridge::rattle
