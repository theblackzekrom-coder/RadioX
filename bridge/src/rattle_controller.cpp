#include "rattle_controller.h"

#include "guard.h"
#include "json_lite.h"
#include "log_file.h"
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
}

Controller::~Controller() {
    if (shared_) ::UnmapViewOfFile(shared_);
    if (mapping_) ::CloseHandle(mapping_);
}

void Controller::process(float* buffer, size_t frames, int channels) {
    if (suppressed_) {
        idle();
        return;
    }
    engine_.process(buffer, frames, channels);
    last_audio_ms_.store(::GetTickCount64(), std::memory_order_relaxed);
    publish();
}

void Controller::idle() {
    engine_.idle();
    publish();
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
    }
    if (packet.race_on) set_car(packet.ordinal, packet.car_class, packet.cylinders);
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
}

void Controller::load_car_table(const std::filesystem::path& path) {
    std::lock_guard lock(mutex_);
    if (cars_.load(path)) {
        log::info("[rattle] car table: " + std::to_string(cars_.size()) + " cars");
    } else {
        log::warn("[rattle] cars.json missing or invalid; using class defaults");
    }
    engine_.set_looseness(looseness_locked());
}

void Controller::push_locked() {
    engine_.set_enabled(enabled_);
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
    out << "\n  ],\n  \"cars\": {";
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
        << "},\"car\":{\"ordinal\":" << car_ordinal_
        << ",\"class\":" << car_class_
        << ",\"name\":\"" << (car ? escape(car->display_name()) : std::string())
        << "\",\"type\":\"" << (car ? escape(car->type) : std::string())
        << "\",\"looseness\":" << std::lround(looseness_locked() * 100)
        << ",\"custom\":" << (custom ? "true" : "false")
        << ",\"basis\":\"" << (custom ? "saved" : car ? "table" : "fallback")
        << "\"},\"emitters\":[";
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
