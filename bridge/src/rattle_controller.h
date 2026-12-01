// Settings, per-car profiles, sample loading and activity publishing for the
// Bass Rattle engine. Persisted in spotify-radio/rattle.json.

#pragma once

#include "rattle_engine.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace bridge::rattle {

struct SharedBlock;

// Default looseness for a car with no saved profile. Data Out carries no body
// style or model year, so performance class (0 = D) stands in for age and a
// big engine in a low class stands in for "muscle".
float default_looseness(int car_class, int cylinders);

class Controller {
public:
    // mod_dir is the spotify-radio folder. publish = create the shared block
    // read by the ReShade add-on.
    Controller(std::filesystem::path mod_dir, bool publish);
    ~Controller();
    Controller(const Controller&) = delete;
    Controller& operator=(const Controller&) = delete;

    // Audio thread.
    void process(float* buffer, size_t frames, int channels);
    void idle();
    bool test_active() const { return engine_.test_active(); }

    // Telemetry thread. ordinal <= 0 is ignored (menus).
    void set_car(int ordinal, int car_class, int cylinders);

    // HTTP thread.
    bool enabled() const { return engine_.enabled(); }
    std::string status_json() const;
    // Applies the keys present in a partial JSON update.
    bool apply_json(const std::string& body, std::string& error);
    void start_test() { engine_.start_test_sweep(); }

private:
    struct EmitterSetting {
        float freq_hz, q, threshold, decay_ms;
        float level = 1.0f;
        bool muted = false;
    };

    void load();
    bool save_locked() const;
    void push_locked();
    void load_samples();
    void publish();
    float looseness_locked() const;

    std::filesystem::path mod_dir_;
    Engine engine_;

    mutable std::mutex mutex_;
    bool enabled_ = false;
    int deadening_ = 25;       // percent
    bool exterior_ = false;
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
