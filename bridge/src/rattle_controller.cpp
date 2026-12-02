#include "rattle_controller.h"

#include "guard.h"
#include "json_lite.h"
#include "log_file.h"
#include "port_owner.h"
#include "rattle_shared.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string_view>

namespace bridge::rattle {

namespace {

using jsonlite::Json;
using jsonlite::JsonReader;

bool number_in(const Json& object, const char* key, float low, float high, float& out) {
    const Json* v = object.get(key);
    if (!v || v->type != Json::Type::Number) return false;
    out = std::clamp(static_cast<float>(v->number), low, high);
    return true;
}

bool bool_in(const Json& object, const char* key, bool& out) {
    const Json* v = object.get(key);
    if (!v || v->type != Json::Type::Bool) return false;
    out = v->boolean;
    return true;
}

int emitter_index(const std::string& id) {
    for (int i = 0; i < kEmitterCount; ++i) {
        if (id == kEmitters[i].id) return i;
    }
    return -1;
}

const char* output_id(int output) { return cabin::output_spec(static_cast<cabin::Output>(output)).id; }
int output_from_id(const std::string& id, int fallback) {
    for (int i = 0; i < 4; ++i) {
        if (id == output_id(i)) return i;
    }
    return fallback;
}
int profile_from_id(const std::string& id) {
    for (int i = 0; i < 7; ++i) {
        if (id == cabin::spec(static_cast<cabin::Profile>(i)).id) return i;
    }
    return -1;
}

// "haptics" and "cabin" objects, shared by load and the HTTP update.
void read_audio_settings(const Json& root, haptics::Settings& h, cabin::Settings& c, Engine& engine,
                         std::map<int, int>* profiles, std::string* error) {
    float value = 0;
    bool flag = false;
    if (const Json* o = root.get("haptics")) {
        if (bool_in(*o, "enabled", flag)) h.enabled = flag;
        if (number_in(*o, "intensity", 0, 200, value)) h.intensity = value / 100.0f;
        if (number_in(*o, "balance", 0, 100, value)) h.sub_vs_rattle = value / 100.0f;
        if (number_in(*o, "gamePriority", 0, 100, value)) h.game_priority = value / 100.0f;
        if (number_in(*o, "offsetRumbleMs", haptics::kOffsetMinMs, haptics::kOffsetMaxMs, value)) h.offset_rumble_ms = value;
        if (number_in(*o, "offsetAudioMs", haptics::kOffsetMinMs, haptics::kOffsetMaxMs, value)) h.offset_audio_ms = value;
        // "offsetMs" moves the path that is active (the calibration slider).
        if (number_in(*o, "offsetMs", haptics::kOffsetMinMs, haptics::kOffsetMaxMs, value)) {
            (haptics::Hook::instance().path() == haptics::Path::DualSenseAudio ? h.offset_audio_ms
                                                                              : h.offset_rumble_ms) = value;
            // Test recorder: the slider result (at most one line a second; the periodic line has the last value).
            static std::atomic<uint64_t> last_log{0};
            const uint64_t now = ::GetTickCount64();
            if (now - last_log.load() > 1000) {
                last_log = now;
                log::info("testrec: event=calibration slider offsetMs=" + std::to_string(std::lround(value)));
            }
        }
        if (number_in(*o, "kickMix", 0, 200, value)) h.kick_mix = value / 100.0f;
        if (number_in(*o, "dsLowHz", 30, 200, value)) h.ds_low_hz = value;
        if (number_in(*o, "dsHighHz", 70, 500, value)) h.ds_high_hz = value;
        if (bool_in(*o, "dualsenseAudio", flag)) h.dualsense_audio = flag;
        if (bool_in(*o, "offInMenus", flag)) h.off_in_menus = flag;
        if (bool_in(*o, "kickOnTriggers", flag)) h.kick_on_triggers = flag;
        if (const Json* mode = o->get("mode")) {
            h.mode = mode->text == "kicks" ? static_cast<int>(haptics::Mode::KicksOnly)
                                           : static_cast<int>(haptics::Mode::AllBass);
        }
    }
    if (const Json* o = root.get("cabin")) {
        if (bool_in(*o, "enabled", flag)) c.enabled = flag;
        if (bool_in(*o, "aftermarket", flag)) c.aftermarket = flag;
        if (number_in(*o, "amount", 0, 150, value)) c.amount = value / 100.0f;
        if (const Json* out = o->get("output")) {
            const int i = output_from_id(out->text, -1);
            if (i < 0) {
                if (error) *error = "output must be tv, headphones, sub or shaker";
            } else {
                c.output = i;
            }
        }
    }
    if (number_in(root, "rattleLevelDb", -24, 12, value)) engine.set_level_db(value);
    (void)profiles;
}

uint32_t le32(const unsigned char* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
uint16_t le16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// PCM 16/24-bit or 32-bit float WAV, any channel count, resampled to 48 kHz
// mono. Anything longer than ten seconds is cut off.
bool load_wav(const std::filesystem::path& path, std::vector<float>& out) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size < 44 || size > 16u * 1024 * 1024) return false;
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
    if (std::memcmp(bytes.data(), "RIFF", 4) || std::memcmp(bytes.data() + 8, "WAVE", 4)) {
        return false;
    }
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const unsigned char* data = nullptr;
    size_t data_size = 0;
    for (size_t at = 12; at + 8 <= bytes.size();) {
        const size_t length = le32(&bytes[at + 4]);
        const size_t body = at + 8;
        const size_t usable = std::min(length, bytes.size() - body);
        if (!std::memcmp(&bytes[at], "fmt ", 4) && usable >= 16) {
            format = le16(&bytes[body]);
            channels = le16(&bytes[body + 2]);
            rate = le32(&bytes[body + 4]);
            bits = le16(&bytes[body + 14]);
            if (format == 0xFFFE && usable >= 26) format = le16(&bytes[body + 24]);
        } else if (!std::memcmp(&bytes[at], "data", 4)) {
            data = &bytes[body];
            data_size = usable;
        }
        at = body + length + (length & 1);
    }
    const bool pcm = format == 1 && (bits == 16 || bits == 24);
    const bool flt = format == 3 && bits == 32;
    if (!data || (!pcm && !flt) || !channels || channels > 8 ||
        rate < 8000 || rate > 192000) {
        return false;
    }
    const size_t width = bits / 8;
    const size_t frames = std::min<size_t>(data_size / (width * channels),
                                           static_cast<size_t>(rate) * 10);
    if (frames < 2) return false;
    std::vector<float> mono(frames);
    for (size_t f = 0; f < frames; ++f) {
        float sum = 0;
        for (size_t c = 0; c < channels; ++c) {
            const unsigned char* p = data + (f * channels + c) * width;
            float s = 0;
            if (flt) {
                std::memcpy(&s, p, 4);
                if (!std::isfinite(s)) s = 0;
            } else if (bits == 16) {
                s = static_cast<int16_t>(le16(p)) / 32768.0f;
            } else {
                const uint32_t u = (static_cast<uint32_t>(p[0]) << 8) |
                                   (static_cast<uint32_t>(p[1]) << 16) |
                                   (static_cast<uint32_t>(p[2]) << 24);
                s = static_cast<int32_t>(u) / 2147483648.0f;
            }
            sum += s;
        }
        mono[f] = std::clamp(sum / channels, -1.0f, 1.0f);
    }
    const double step = static_cast<double>(rate) / kSampleRate;
    const size_t count = static_cast<size_t>((frames - 1) / step) + 1;
    out.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const double at = i * step;
        const size_t a = static_cast<size_t>(at);
        const size_t b = std::min(a + 1, frames - 1);
        const float t = static_cast<float>(at - a);
        out[i] = mono[a] + (mono[b] - mono[a]) * t;
    }
    return true;
}

}  // namespace

float default_looseness(int car_class, int cylinders) {
    // D, C, B, A, S1, S2, then anything faster.
    static constexpr float by_class[] = {1.35f, 1.20f, 1.05f, 0.85f, 0.65f, 0.50f, 0.45f};
    if (car_class < 0) return 1.0f;  // no telemetry yet
    float value = by_class[std::min(car_class, 6)];
    if (cylinders >= 8 && car_class <= 3) value += 0.15f;
    return value;
}

Controller::Controller(std::filesystem::path mod_dir, bool publish)
    : mod_dir_(std::move(mod_dir)) {
    for (int i = 0; i < kEmitterCount; ++i) {
        const auto& spec = kEmitters[i];
        emitters_[i] = {spec.freq_hz, spec.q, spec.threshold, spec.decay_ms};
    }
    load();
    load_samples();
    {
        std::lock_guard lock(mutex_);
        push_locked();
    }
    if (publish) {
        mapping_ = ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                        0, sizeof(SharedBlock), kSharedName);
        if (mapping_) {
            shared_ = static_cast<SharedBlock*>(::MapViewOfFile(
                mapping_, FILE_MAP_WRITE, 0, 0, sizeof(SharedBlock)));
        }
        if (shared_) {
            shared_->magic = kSharedMagic;
            shared_->version = kSharedVersion;
        } else {
            log::warn("[rattle] shared block unavailable; ReShade shake disabled");
        }
    }
    {
        std::lock_guard lock(mutex_);
        apply_cabin_locked();
    }
    haptics::g_haptics_logger = [](const char* line) { log::info(line); };
    // Only the real mod and the probe publish; the unit-test tools must not
    // patch their own imports.
    if (publish) worker_ = std::thread([this] { worker(); });
}

Controller::~Controller() {
    stop_worker_ = true;
    if (worker_.joinable()) worker_.join();
    ds_audio_.stop();
    haptics::Hook::instance().restore();
    if (shared_) ::UnmapViewOfFile(shared_);
    if (mapping_) ::CloseHandle(mapping_);
}

void Controller::process(float* buffer, size_t frames, int channels) {
    if (suppressed_) {
        idle();
        return;
    }
    auto& hook = haptics::Hook::instance();
    // Feel test: a steady kick at 100 BPM is mixed into the radio, so the thump
    // being calibrated goes through the whole real chain.
    const int beat = hook.beat_in_block(haptics::Hook::clock_us(), frames, kSampleRate);
    if (beat >= 0) kick_pos_ = 0;
    size_t first_kick_frame = beat >= 0 ? static_cast<size_t>(beat) : 0;
    if (kick_pos_ != static_cast<size_t>(-1)) {
        for (size_t i = first_kick_frame; i < frames; ++i) {
            const float t = static_cast<float>(kick_pos_) / kSampleRate;
            const float v = 0.7f * std::sin(6.2831853f * 55.0f * t) * std::exp(-t / 0.09f);
            for (int c = 0; c < channels && c < 2; ++c) buffer[i * channels + c] += v;
            if (++kick_pos_ > static_cast<size_t>(0.5f * kSampleRate)) { kick_pos_ = static_cast<size_t>(-1); break; }
        }
    }
    // The music as the radio plays it: this is what the controller should feel.
    haptics::Features features = analyzer_.analyse(buffer, frames, channels);
    const bool ds = hook.path() == haptics::Path::DualSenseAudio;
    float ds_out[2048];   // up to 1024 frames of stereo per slice
    if (ds) {
        const auto& s = hook.settings();
        haptics::SignalParams p;
        p.intensity = s.intensity;
        const float balance = s.sub_vs_rattle;
        const bool kicks_only = s.mode.load() == static_cast<int>(haptics::Mode::KicksOnly);
        p.sub_weight = kicks_only ? 0.0f : 2.0f * balance;
        p.kick_weight = s.kick_mix;
        p.rattle_weight = 2.0f * (1.0f - balance);
        p.low_hz = s.ds_low_hz;
        p.high_hz = s.ds_high_hz;
        p.right_scale = engine_.exterior() ? 0.85f : 1.0f;
        p.game_duck = hook.game_duck();
        p.active = hook.output_allowed();
        p.delay_samples = static_cast<int>(hook.delay_ms() * 48.0f);
        // The buzz is known only after the rattle engine has run, so use last block's.
        float last_buzz = 0;
        for (int i = 0; i < kEmitterCount; ++i) last_buzz = std::max(last_buzz, engine_.activity(i));
        for (size_t at = 0; at < frames; at += 1024) {
            const size_t n = std::min<size_t>(1024, frames - at);
            ds_signal_.generate(buffer + at * channels, n, channels, features.kick, last_buzz, p, ds_out);
            ds_ring_.write(ds_out, n * 2);
        }
    }
    // Car acoustics first, then the rattles on top, then one ceiling for both.
    cabin_.settings().exterior = engine_.exterior();
    cabin_.process(buffer, frames, channels);
    engine_.process(buffer, frames, channels);
    cabin_.finish(buffer, frames, channels);
    float buzz = 0;
    for (int i = 0; i < kEmitterCount; ++i) buzz = std::max(buzz, engine_.activity(i));
    features.buzz = buzz;
    hook.push(features, 0);
    last_audio_ms_.store(::GetTickCount64(), std::memory_order_relaxed);
    publish();
}

// Off the audio thread: finds what the game rumbles through (its modules and
// gamepads can appear late), watches controllers come and go, and chooses the path:
// DualSense over USB uses its audio haptics, everything else the rumble merge.
void Controller::set_test_context(std::function<std::string()> context) {
    std::lock_guard lock(mutex_);
    test_context_ = std::move(context);
}

void Controller::testrec_tick(uint64_t tick) {
    auto& hook = haptics::Hook::instance();
    const uint64_t now = ::GetTickCount64();
    if (tick % 2 == 0) {   // every 20 ms: average and peak of the left and right motors
        const auto s = hook.snapshot();
        const float v[6] = {s.game[0], s.game[1], s.music[0], s.music[1], s.out[0], s.out[1]};
        for (int i = 0; i < 6; ++i) {
            rec_.sum[i] += v[i];
            rec_.peak[i] = std::max(rec_.peak[i], v[i]);
        }
        ++rec_.samples;
    }
    if (tick % 10 != 0) return;
    const int driving = driving_state();
    if (!rec_.last_write_ms) rec_.last_write_ms = now;
    const char* reason = nullptr;
    if (rec_.last_driving == 1 && driving == 0) reason = "menu-or-pause";
    else if (rec_.last_driving == 0 && driving == 1) reason = "driving";
    else if (driving == 1 && now - rec_.last_write_ms >= 10000) reason = "periodic";
    rec_.last_driving = driving;
    if (reason) testrec_write(reason);
}

void Controller::testrec_write(const char* reason) {
    const auto s = haptics::Hook::instance().snapshot();
    const uint64_t now = ::GetTickCount64();
    std::function<std::string()> context;
    {
        std::lock_guard lock(mutex_);
        context = test_context_;
    }
    const std::string ctx = context ? context() : std::string();
    char levels[260];
    const double n = rec_.samples > 0 ? rec_.samples : 1;
    std::snprintf(levels, sizeof(levels),
                  "game=%.2f/%.2f,%.2f/%.2f music=%.2f/%.2f,%.2f/%.2f merged=%.2f/%.2f,%.2f/%.2f",
                  rec_.sum[0] / n, rec_.peak[0], rec_.sum[1] / n, rec_.peak[1],
                  rec_.sum[2] / n, rec_.peak[2], rec_.sum[3] / n, rec_.peak[3],
                  rec_.sum[4] / n, rec_.peak[4], rec_.sum[5] / n, rec_.peak[5]);
    std::string line;
    {
        using jsonlite::escape;
        std::lock_guard lock(mutex_);
        const CarInfo* car = cars_.find(car_ordinal_);
        const CameraView& view = camera_.current();
        line = std::string("testrec: ") + reason + " " + ctx +
               " controller=\"" + controller_.type + "\" conn=" + controller_.connection +
               " hid=" + (controller_.ids.empty() ? "none" : controller_.ids) +
               " xinputSlots=" + std::to_string(controller_.xinput_slots) +
               " steam=" + (controller_.steam_running ? "1" : "0") +
               " path=" + s.path + " haptics=" + s.state +
               " gameApi=\"" + s.api + "\" calls/s=" + std::to_string(s.calls_per_second) +
               " levels(avg/peak L,R)[" + levels + "]" +
               " dataOutPkts/s=" + std::to_string(telemetry_.per_second(now)) +
               " car=\"" + (car ? escape(car->display_name()) : std::string("unknown")) +
               "\" ordinal=" + std::to_string(car_ordinal_) +
               " cabin=" + cabin::spec(cabin_profile_locked()).id +
               " camera=" + (engine_.exterior() ? "exterior" : "interior") + "/" + view.id +
               " offsetMs=" + std::to_string(std::lround(s.offset_ms)) +
               (s.feel_test ? " feelTest=1" : "");
    }
    log::info(line);
    for (int i = 0; i < 6; ++i) { rec_.sum[i] = 0; rec_.peak[i] = 0; }
    rec_.samples = 0;
    rec_.last_write_ms = now;
}

void Controller::worker() {
    auto& hook = haptics::Hook::instance();
    uint64_t tick = 0, tries = 0;
    while (!stop_worker_.load(std::memory_order_relaxed)) {
        testrec_tick(tick);
        if (tick++ % 200 == 0) {   // every 2 s
            if (!suppressed_) hook.scan();
            const haptics::ControllerInfo info = haptics::detect_controllers();
            const auto& s = hook.settings();
            const bool want = !suppressed_ && s.enabled && s.dualsense_audio && info.dualsense &&
                              info.dualsense_usb && !hook.faulted();
            std::string error;
            if (want) {
                if (!ds_audio_.running() && tries++ % 5 == 0) {   // retry every 10 s
                    ds_ring_.clear();
                    if (!ds_audio_.start(&ds_ring_, error)) {
                        log::warn("[haptics] DualSense audio haptics unavailable: " + error);
                    } else {
                        log::info("[haptics] DualSense audio haptics on: " + ds_audio_.endpoint_name());
                    }
                }
            } else if (ds_audio_.running()) {
                ds_audio_.stop();   // releases the endpoint cleanly
                log::info("[haptics] DualSense audio haptics off");
            }
            hook.set_path(ds_audio_.running() ? haptics::Path::DualSenseAudio : haptics::Path::Rumble);
            std::lock_guard lock(mutex_);
            controller_ = info;
            if (ds_audio_.running()) ds_error_.clear();
            else if (!error.empty()) ds_error_ = error;
            else if (!want) {
                ds_error_ = !info.dualsense ? "" : !info.dualsense_usb
                    ? "The DualSense is on Bluetooth, which has no audio haptics: using rumble."
                    : "Audio haptics are switched off.";
            }
            if (info.dualsense && info.xinput_slots > 0 && !ds_audio_.running() && info.dualsense_usb) {
                ds_error_ += (ds_error_.empty() ? "" : " ") + std::string(
                    "Steam Input may be holding the DualSense. In Steam: right-click Forza Horizon 5 > Properties > Controller > "
                    "Disable Steam Input, or turn off PlayStation Configuration Support in Steam's controller settings.");
            }
        }
        ::Sleep(10);
    }
}

std::string Controller::tap_along() {
    std::string result;
    const double now_ms = static_cast<double>(haptics::Hook::clock_us()) / 1000.0;
    const int taps = haptics::Hook::instance().add_tap(now_ms, result);
    char buf[256];
    std::snprintf(buf, sizeof(buf), "{\"taps\":%d,\"result\":\"%s\"}", taps, result.c_str());
    return buf;
}

void Controller::idle() {
    engine_.idle();
    publish();
}

cabin::Profile Controller::cabin_profile_locked(bool* automatic) const {
    const auto saved = cabin_profiles_.find(car_ordinal_);
    if (car_ordinal_ > 0 && saved != cabin_profiles_.end() && saved->second >= 0 && saved->second <= 6) {
        if (automatic) *automatic = false;
        return static_cast<cabin::Profile>(saved->second);
    }
    if (automatic) *automatic = true;
    if (const CarInfo* car = cars_.find(car_ordinal_)) {
        return cabin::choose_profile(car->type, car->model, car->year);
    }
    return cabin::Profile::Coupe;
}

void Controller::apply_cabin_locked() {
    cabin_.settings().profile = static_cast<int>(cabin_profile_locked());
}

void Controller::publish() {
    if (!shared_) return;
    ::InterlockedIncrement(reinterpret_cast<volatile LONG*>(&shared_->sequence));
    shared_->exterior = engine_.exterior() ? 1u : 0u;
    for (int i = 0; i < kEmitterCount; ++i) {
        shared_->activity[i] = screen_shake() ? engine_.activity(i) : 0.0f;
        shared_->frequency[i] = engine_.frequency(i);
    }
    shared_->tick_ms = ::GetTickCount64();
    ::InterlockedIncrement(reinterpret_cast<volatile LONG*>(&shared_->sequence));
}

// A saved profile wins, then the car table, then class and cylinders.
float Controller::looseness_locked() const {
    const auto saved = car_profiles_.find(car_ordinal_);
    if (car_ordinal_ > 0 && saved != car_profiles_.end()) {
        return saved->second / 100.0f;
    }
    if (const CarInfo* car = cars_.find(car_ordinal_)) {
        return car_looseness(car->type, car->year);
    }
    return default_looseness(car_class_, cylinders_);
}

void Controller::apply_camera_locked() {
    engine_.set_exterior(camera_mode_ == CameraMode::Auto
                             ? !camera_.current().interior
                             : camera_mode_ == CameraMode::Exterior);
}

const char* Controller::camera_gate_locked() const {
    if (!telemetry_.received()) return "unchecked";
    return telemetry_.driving(::GetTickCount64()) ? "open" : "notDriving";
}

void Controller::set_camera_options(const CameraOptions& options) {
    std::lock_guard lock(mutex_);
    camera_options_ = options;
    camera_.configure(options.order, options.default_view);
    apply_camera_locked();
}

void Controller::camera_press() {
    // During the Feel test the camera button (RB or the keyboard key) is the tap for
    // "tap along"; it must not also move the tracked camera.
    if (haptics::Hook::instance().feel_test_running()) {
        tap_along();
        return;
    }
    std::lock_guard lock(mutex_);
    // The same controls navigate menus, which must not move the tracked view.
    if (telemetry_.received() && !telemetry_.driving(::GetTickCount64())) return;
    camera_.next();
    apply_camera_locked();
    log::info(std::string("[rattle] camera -> ") + camera_.current().id);
}

void Controller::camera_resync() {
    std::lock_guard lock(mutex_);
    camera_.reset();
    apply_camera_locked();
    log::info(std::string("[rattle] camera resync -> ") + camera_.current().id);
}

void Controller::telemetry(const DataOutPacket& packet) {
    {
        std::lock_guard lock(mutex_);
        // Presses counted before the first packet may have been menu moves.
        if (!telemetry_.received()) {
            camera_.reset();
            apply_camera_locked();
        }
        telemetry_.on_packet(::GetTickCount64(), packet);
        // Rough road: suspension moving fast and rumble under the wheels. It
        // rises quickly and falls over about half a second.
        float moved = 0, surface = 0;
        for (int i = 0; i < 4; ++i) {
            moved += std::fabs(packet.suspension[i] - last_susp_[i]);
            surface += packet.surface[i];
            last_susp_[i] = packet.suspension[i];
        }
        const float raw = std::clamp(moved * 3.0f + surface * 0.5f, 0.0f, 1.0f);
        road_ = raw > road_ ? raw : road_ + (raw - road_) * 0.06f;
        const float t = std::clamp((packet.speed - 25.0f) / 40.0f, 0.0f, 1.0f);  // 90 to 235 km/h
        engine_.set_road(packet.race_on ? road_ : 0.0f);
        engine_.set_masking(t * t * (3.0f - 2.0f * t));
        haptics::Hook::instance().set_driving(packet.race_on);
    }
    if (packet.race_on) set_car(packet.ordinal, packet.car_class, packet.cylinders);
}

void Controller::telemetry_datagram(int length, bool parsed) {
    std::lock_guard lock(mutex_);
    telemetry_.on_datagram(::GetTickCount64(), length, parsed);
}

void Controller::telemetry_port(uint16_t port) {
    std::lock_guard lock(mutex_);
    port_ = port;
}

void Controller::telemetry_listening(bool listening, uint16_t port) {
    std::lock_guard lock(mutex_);
    listening_ = listening;
    listen_failed_ = !listening;
    port_ = port;
    port_owner_ = listening ? std::string() : udp_port_owner(port);
}

void Controller::load_car_table(const std::filesystem::path& path) {
    std::lock_guard lock(mutex_);
    if (cars_.load(path)) {
        log::info("[rattle] car table: " + std::to_string(cars_.size()) + " cars");
    } else {
        log::warn("[rattle] cars.json missing or invalid; using class defaults");
    }
    engine_.set_looseness(looseness_locked());
    apply_cabin_locked();
}

void Controller::push_locked() {
    engine_.set_enabled(enabled_);
    apply_cabin_locked();
    engine_.set_deadening(deadening_ / 100.0f);
    apply_camera_locked();
    engine_.set_looseness(looseness_locked());
    for (int i = 0; i < kEmitterCount; ++i) {
        const EmitterSetting& e = emitters_[i];
        EmitterParams& p = engine_.params(i);
        p.freq_hz = e.freq_hz;
        p.q = e.q;
        p.threshold = e.threshold;
        p.decay_ms = e.decay_ms;
        p.level = e.level;
        p.muted = e.muted;
    }
}

void Controller::set_car(int ordinal, int car_class, int cylinders) {
    if (ordinal <= 0 || car_class < 0 || car_class > 15 ||
        cylinders < 0 || cylinders > 32) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (ordinal == car_ordinal_ && car_class == car_class_ && cylinders == cylinders_) {
        return;
    }
    car_ordinal_ = ordinal;
    car_class_ = car_class;
    cylinders_ = cylinders;
    engine_.set_looseness(looseness_locked());
    apply_cabin_locked();
    const CarInfo* car = cars_.find(ordinal);
    log::info("[rattle] car ordinal=" + std::to_string(ordinal) + " (" +
              (car ? car->display_name() : std::string("not in table")) + ")" +
              " class=" + std::to_string(car_class) +
              " looseness=" + std::to_string(static_cast<int>(
                  std::lround(looseness_locked() * 100))) + "%");
}

void Controller::load_samples() {
    const auto dir = mod_dir_ / "rattles";
    for (int i = 0; i < kEmitterCount; ++i) {
        const auto path = dir / (std::string(kEmitters[i].id) + ".wav");
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) continue;
        if (!load_wav(path, sample_data_[i])) {
            log::warn(std::string("[rattle] unsupported sample for ") + kEmitters[i].id);
            continue;
        }
        samples_[i] = {sample_data_[i].data(), sample_data_[i].size()};
        engine_.params(i).sample.store(&samples_[i], std::memory_order_release);
        log::info(std::string("[rattle] loaded sample layer for ") + kEmitters[i].id);
    }
}

void Controller::load() {
    std::ifstream file(mod_dir_ / "rattle.json", std::ios::binary);
    if (!file) return;
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();
    Json root;
    if (text.size() > 1u << 20 || !JsonReader(text).read_document(root) ||
        root.type != Json::Type::Object) {
        log::warn("[rattle] rattle.json is invalid; using defaults");
        return;
    }
    bool_in(root, "enabled", enabled_);
    bool shake = false;
    if (bool_in(root, "shake", shake)) shake_ = shake;
    float value = 0;
    if (number_in(root, "deadening", 0, 100, value)) deadening_ = static_cast<int>(value);
    if (const Json* camera = root.get("cameraMode")) {
        camera_mode_ = camera->text == "interior"   ? CameraMode::Interior
                       : camera->text == "exterior" ? CameraMode::Exterior
                                                    : CameraMode::Auto;
    }
    read_audio_settings(root, haptics::Hook::instance().settings(), cabin_.settings(), engine_,
                        &cabin_profiles_, nullptr);
    if (const Json* map = root.get("cabin")) {
        if (const Json* cars = map->get("cars")) {
            for (const auto& [key, entry] : cars->fields) {
                const int ordinal = std::atoi(key.c_str());
                const int profile = profile_from_id(entry.text);
                if (ordinal > 0 && profile >= 0) cabin_profiles_[ordinal] = profile;
            }
        }
    }
    if (const Json* list = root.get("emitters")) {
        for (const Json& item : list->items) {
            const Json* id = item.get("id");
            const int i = id ? emitter_index(id->text) : -1;
            if (i < 0) continue;
            EmitterSetting& e = emitters_[i];
            number_in(item, "freq", 25, 120, e.freq_hz);
            number_in(item, "q", 0.7f, 20, e.q);
            number_in(item, "threshold", 0.01f, 1, e.threshold);
            number_in(item, "decayMs", 20, 2000, e.decay_ms);
            if (number_in(item, "level", 0, 200, value)) e.level = value / 100.0f;
            bool_in(item, "muted", e.muted);
        }
    }
    if (const Json* cars = root.get("cars")) {
        for (const auto& [key, entry] : cars->fields) {
            const int ordinal = std::atoi(key.c_str());
            if (ordinal > 0 && entry.type == Json::Type::Number) {
                car_profiles_[ordinal] =
                    static_cast<int>(std::clamp(entry.number, 10.0, 200.0));
            }
        }
    }
}

namespace {
const char* mode_name(int mode) {
    static constexpr const char* names[] = {"auto", "interior", "exterior"};
    return names[mode];
}
}  // namespace

bool Controller::save_locked() const {
    std::ostringstream out;
    out << "{\n  \"enabled\": " << (enabled_ ? "true" : "false")
        << ",\n  \"shake\": " << (shake_ ? "true" : "false")
        << ",\n  \"deadening\": " << deadening_
        << ",\n  \"cameraMode\": \"" << mode_name(static_cast<int>(camera_mode_))
        << "\",\n  \"emitters\": [";
    for (int i = 0; i < kEmitterCount; ++i) {
        const EmitterSetting& e = emitters_[i];
        out << (i ? "," : "") << "\n    {\"id\": \"" << kEmitters[i].id
            << "\", \"freq\": " << e.freq_hz << ", \"q\": " << e.q
            << ", \"threshold\": " << e.threshold << ", \"decayMs\": " << e.decay_ms
            << ", \"level\": " << std::lround(e.level * 100)
            << ", \"muted\": " << (e.muted ? "true" : "false") << "}";
    }
    {
        auto& h = haptics::Hook::instance().settings();
        const auto& c = const_cast<cabin::Processor&>(cabin_).settings();
        out << "\n  ],\n  \"rattleLevelDb\": " << engine_.level_db()
            << ",\n  \"haptics\": {\"enabled\": " << (h.enabled ? "true" : "false")
            << ", \"intensity\": " << std::lround(h.intensity * 100)
            << ", \"balance\": " << std::lround(h.sub_vs_rattle * 100)
            << ", \"mode\": \"" << (h.mode.load() == static_cast<int>(haptics::Mode::KicksOnly) ? "kicks" : "all")
            << "\", \"gamePriority\": " << std::lround(h.game_priority * 100)
            << ", \"offsetRumbleMs\": " << std::lround(h.offset_rumble_ms.load())
            << ", \"offsetAudioMs\": " << std::lround(h.offset_audio_ms.load())
            << ", \"kickMix\": " << std::lround(h.kick_mix * 100)
            << ", \"dsLowHz\": " << std::lround(h.ds_low_hz.load())
            << ", \"dsHighHz\": " << std::lround(h.ds_high_hz.load())
            << ", \"dualsenseAudio\": " << (h.dualsense_audio ? "true" : "false")
            << ", \"offInMenus\": " << (h.off_in_menus ? "true" : "false")
            << ", \"kickOnTriggers\": " << (h.kick_on_triggers ? "true" : "false")
            << "},\n  \"cabin\": {\"enabled\": " << (c.enabled ? "true" : "false")
            << ", \"output\": \"" << output_id(c.output.load())
            << "\", \"aftermarket\": " << (c.aftermarket ? "true" : "false")
            << ", \"amount\": " << std::lround(c.amount * 100) << ", \"cars\": {";
        bool first_car = true;
        for (const auto& [ordinal, profile] : cabin_profiles_) {
            out << (first_car ? "" : ", ") << "\"" << ordinal << "\": \""
                << cabin::spec(static_cast<cabin::Profile>(profile)).id << "\"";
            first_car = false;
        }
        out << "}}";
    }
    out << ",\n  \"cars\": {";
    bool first = true;
    for (const auto& [ordinal, percent] : car_profiles_) {
        out << (first ? "" : ",") << "\n    \"" << ordinal << "\": " << percent;
        first = false;
    }
    out << "\n  }\n}\n";

    std::error_code ec;
    std::filesystem::create_directories(mod_dir_, ec);
    const auto target = mod_dir_ / "rattle.json";
    const auto temp = mod_dir_ / "rattle.json.tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!(file << out.str()) || !file.flush()) return false;
    }
    return ::MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

bool Controller::apply_json(const std::string& body, std::string& error) {
    Json root;
    if (body.size() > 4096 || !JsonReader(body).read_document(root) ||
        root.type != Json::Type::Object) {
        error = "invalid JSON";
        return false;
    }
    std::lock_guard lock(mutex_);
    bool_in(root, "enabled", enabled_);
    bool shake = false;
    if (bool_in(root, "shake", shake)) shake_ = shake;
    float value = 0;
    if (number_in(root, "deadening", 0, 100, value)) {
        deadening_ = static_cast<int>(std::lround(value));
    }
    if (const Json* camera = root.get("camera")) {
        if (camera->text == "auto") {
            camera_mode_ = CameraMode::Auto;
        } else if (camera->text == "interior") {
            camera_mode_ = CameraMode::Interior;
        } else if (camera->text == "exterior") {
            camera_mode_ = CameraMode::Exterior;
        } else {
            error = "camera must be auto, interior or exterior";
            return false;
        }
    }
    if (const Json* item = root.get("emitter")) {
        const Json* id = item->get("id");
        const int i = id ? emitter_index(id->text) : -1;
        if (i < 0) {
            error = "unknown emitter";
            return false;
        }
        bool_in(*item, "muted", emitters_[i].muted);
        if (number_in(*item, "level", 0, 200, value)) emitters_[i].level = value / 100.0f;
    }
    // A number saves a profile for the current car; null returns it to auto.
    if (const Json* car = root.get("carLooseness")) {
        if (car_ordinal_ <= 0) {
            error = "no car detected yet";
            return false;
        }
        if (car->type == Json::Type::Number) {
            car_profiles_[car_ordinal_] =
                static_cast<int>(std::lround(std::clamp(car->number, 10.0, 200.0)));
        } else {
            car_profiles_.erase(car_ordinal_);
        }
    }
    std::string audio_error;
    read_audio_settings(root, haptics::Hook::instance().settings(), cabin_.settings(), engine_,
                        &cabin_profiles_, &audio_error);
    if (!audio_error.empty()) {
        error = audio_error;
        return false;
    }
    if (const Json* map = root.get("cabin")) {
        if (const Json* profile = map->get("carProfile")) {
            if (car_ordinal_ <= 0) {
                error = "no car detected yet";
                return false;
            }
            const int id = profile_from_id(profile->text);
            if (id >= 0) {
                cabin_profiles_[car_ordinal_] = id;
            } else {
                cabin_profiles_.erase(car_ordinal_);   // "auto" or anything else
            }
        }
    }
    push_locked();
    if (!save_locked()) {
        error = "could not save rattle.json";
        return false;
    }
    return true;
}

std::string Controller::meters_json() const {
    const uint64_t last = last_audio_ms_.load(std::memory_order_relaxed);
    const bool audio = last && ::GetTickCount64() - last < 500;
    std::string out = "[";
    for (int i = 0; i < kEmitterCount; ++i) {
        char value[16];
        std::snprintf(value, sizeof(value), "%.2f",
                      audio && enabled() ? engine_.activity(i) : 0.0f);
        out += (i ? "," : "") + std::string(value);
    }
    return out + "]";
}

int Controller::driving_state() const {
    std::lock_guard lock(mutex_);
    if (!telemetry_.received()) return -1;
    return telemetry_.driving(::GetTickCount64()) ? 1 : 0;
}

std::string Controller::status_json() const {
    using jsonlite::escape;
    std::lock_guard lock(mutex_);
    const uint64_t now = ::GetTickCount64();
    const uint64_t last = last_audio_ms_.load(std::memory_order_relaxed);
    const bool audio = last && now - last < 500;
    const CarInfo* car = cars_.find(car_ordinal_);
    const bool custom = car_profiles_.count(car_ordinal_) != 0;
    const CameraView& view = camera_.current();
    std::ostringstream out;
    out << "{\"enabled\":" << (enabled_ ? "true" : "false")
        << ",\"shake\":" << (shake_ ? "true" : "false")
        << ",\"suppressed\":" << (suppressed_ ? "true" : "false")
        << ",\"deadening\":" << deadening_
        << ",\"cameraMode\":\"" << mode_name(static_cast<int>(camera_mode_))
        << "\",\"camera\":\"" << (engine_.exterior() ? "exterior" : "interior")
        << "\",\"tracking\":{\"view\":\"" << view.id
        << "\",\"name\":\"" << view.name
        << "\",\"mix\":\"" << (view.interior ? "interior" : "exterior")
        << "\",\"gate\":\"" << camera_gate_locked()
        << "\",\"key\":\"" << escape(camera_options_.key)
        << "\",\"button\":\"" << escape(camera_options_.button)
        << "\",\"resyncKey\":\"" << escape(camera_options_.resync_key)
        << "\"},\"audioRunning\":" << (audio ? "true" : "false")
        << ",\"testing\":" << (audio && engine_.test_active() ? "true" : "false")
        << ",\"dataOut\":{\"listening\":" << (listening_ ? "true" : "false")
        << ",\"failed\":"
        << (listen_failed_ || guards::dataOut.failed() ? "true" : "false")
        << ",\"port\":" << port_
        << ",\"packetsPerSecond\":" << telemetry_.per_second(now)
        << ",\"lastAgeMs\":"
        << (telemetry_.received() ? static_cast<long long>(telemetry_.age_ms(now)) : -1LL)
        << ",\"stale\":" << (telemetry_.stale(now) ? "true" : "false")
        << ",\"total\":" << telemetry_.total()
        << ",\"lastCarId\":" << telemetry_.last_ordinal()
        << ",\"datagrams\":" << telemetry_.datagrams()
        << ",\"lastLength\":" << telemetry_.last_length()
        << ",\"unparsed\":" << telemetry_.unparsed()
        << ",\"unparsedLength\":" << telemetry_.unparsed_length()
        << ",\"datagramAgeMs\":"
        << (telemetry_.datagrams() ? static_cast<long long>(telemetry_.datagram_age_ms(now)) : -1LL)
        << ",\"portOwner\":\"" << escape(port_owner_) << "\""
        << "},\"car\":{\"ordinal\":" << car_ordinal_
        << ",\"class\":" << car_class_
        << ",\"name\":\"" << (car ? escape(car->display_name()) : std::string())
        << "\",\"year\":" << (car ? car->year : 0)
        << ",\"type\":\"" << (car ? escape(car->type) : std::string())
        << "\",\"looseness\":" << std::lround(looseness_locked() * 100)
        << ",\"custom\":" << (custom ? "true" : "false")
        << ",\"basis\":\"" << (custom ? "saved" : car ? "table" : "fallback")
        << "\"},\"cabin\":{\"profile\":\""
        << cabin::spec(cabin_profile_locked()).id << "\",\"profileName\":\""
        << cabin::spec(cabin_profile_locked()).name << "\",\"auto\":"
        << (cabin_profiles_.count(car_ordinal_) ? "false" : "true")
        << ",\"enabled\":" << (cabin_.settings().enabled ? "true" : "false")
        << ",\"output\":\"" << output_id(cabin_.settings().output.load())
        << "\",\"aftermarket\":" << (cabin_.settings().aftermarket ? "true" : "false")
        << ",\"amount\":" << std::lround(cabin_.settings().amount * 100)
        << "},\"haptics\":" << haptics::Hook::instance().status_json()
        << ",\"hapticsSettings\":{\"enabled\":"
        << (haptics::Hook::instance().settings().enabled ? "true" : "false")
        << ",\"intensity\":" << std::lround(haptics::Hook::instance().settings().intensity * 100)
        << ",\"balance\":" << std::lround(haptics::Hook::instance().settings().sub_vs_rattle * 100)
        << ",\"mode\":\"" << (haptics::Hook::instance().settings().mode.load() ==
                                static_cast<int>(haptics::Mode::KicksOnly) ? "kicks" : "all")
        << "\",\"gamePriority\":" << std::lround(haptics::Hook::instance().settings().game_priority * 100)
        << ",\"offInMenus\":" << (haptics::Hook::instance().settings().off_in_menus ? "true" : "false")
        << ",\"kickMix\":" << std::lround(haptics::Hook::instance().settings().kick_mix * 100)
        << ",\"offsetRumbleMs\":" << std::lround(haptics::Hook::instance().settings().offset_rumble_ms.load())
        << ",\"offsetAudioMs\":" << std::lround(haptics::Hook::instance().settings().offset_audio_ms.load())
        << ",\"dsLowHz\":" << std::lround(haptics::Hook::instance().settings().ds_low_hz.load())
        << ",\"dsHighHz\":" << std::lround(haptics::Hook::instance().settings().ds_high_hz.load())
        << ",\"dualsenseAudio\":" << (haptics::Hook::instance().settings().dualsense_audio ? "true" : "false")
        << "},\"controller\":{\"type\":\"" << escape(controller_.type)
        << "\",\"connection\":\"" << escape(controller_.connection)
        << "\",\"dualsense\":" << (controller_.dualsense ? "true" : "false")
        << ",\"usb\":" << (controller_.dualsense_usb ? "true" : "false")
        << ",\"xinputSlots\":" << controller_.xinput_slots
        << ",\"steam\":" << (controller_.steam_running ? "true" : "false")
        << ",\"remapper\":" << (controller_.remapper_running ? "true" : "false")
        << ",\"note\":\"" << escape(controller_.note)
        << "\",\"audio\":{\"active\":" << (ds_audio_.running() ? "true" : "false")
        << ",\"endpoint\":\"" << escape(ds_audio_.endpoint_name())
        << "\",\"error\":\"" << escape(ds_error_)
        << "\",\"frames\":" << ds_audio_.frames()
        << ",\"underruns\":" << ds_audio_.underruns()
        << "}},\"rattleDb\":" << (audio ? engine_.rattle_db() : -120.0f)
        << ",\"rattleLevelDb\":" << engine_.level_db()
        << ",\"road\":" << road_
        << ",\"emitters\":[";
    for (int i = 0; i < kEmitterCount; ++i) {
        const EmitterSetting& e = emitters_[i];
        out << (i ? "," : "") << "{\"id\":\"" << kEmitters[i].id
            << "\",\"name\":\"" << kEmitters[i].name
            << "\",\"position\":\"" << kEmitters[i].position
            << "\",\"freq\":" << e.freq_hz
            << ",\"level\":" << std::lround(e.level * 100)
            << ",\"muted\":" << (e.muted ? "true" : "false")
            << ",\"sample\":" << (samples_[i].frames ? "true" : "false")
            << ",\"activity\":" << (audio ? engine_.activity(i) : 0.0f) << "}";
    }
    out << "]}";
    return out.str();
}

}  // namespace bridge::rattle
