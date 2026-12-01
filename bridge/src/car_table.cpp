#include "car_table.h"

#include "json_lite.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace bridge::rattle {

namespace {

// Looseness of each body type for a car from 1985-1999; the year then shifts
// it. "Cult Cars" is absent on purpose: it spans every era.
struct TypeValue {
    std::string_view type;
    float looseness;
};
constexpr TypeValue kTypes[] = {
    // Muscle
    {"Classic Muscle", 1.55f}, {"Retro Muscle", 1.25f}, {"Modern Muscle", 1.05f},
    // Classics
    {"Vintage Racers", 1.55f}, {"Rare Classics", 1.35f}, {"Classic Racers", 1.30f},
    {"Classic Sports Cars", 1.30f}, {"Classic Rally", 1.35f}, {"Rods and Customs", 1.30f},
    // Trucks and off-road
    {"Trucks", 1.45f}, {"Pickups & 4x4's", 1.35f}, {"Vans and Utility", 1.30f},
    {"Offroad", 1.25f}, {"Unlimited Offroad", 1.35f}, {"Buggies", 1.35f},
    {"Unlimited Buggies", 1.30f}, {"UTV's", 1.35f},
    // Everyday and older performance
    {"Retro Rally", 1.10f}, {"Retro Hot Hatch", 1.15f}, {"Retro Sports Cars", 1.00f},
    {"Retro Saloons", 0.95f}, {"Retro Supercars", 0.85f}, {"Drift Cars", 1.20f},
    {"Rally Monsters", 1.15f}, {"Modern Rally", 1.00f}, {"Hot Hatch", 1.05f},
    {"Super Hot Hatch", 0.95f}, {"Sports Utility Heroes", 0.85f},
    // Modern and refined
    {"Modern Sports Cars", 0.80f}, {"Super Saloons", 0.70f}, {"GT Cars", 0.70f},
    {"Super GT", 0.65f}, {"Modern Supercars", 0.60f}, {"Hypercars", 0.55f},
    {"Track Toys", 0.90f}, {"Extreme Track Toys", 0.80f},
};

}  // namespace

float car_looseness(std::string_view type, int year) {
    float value = 0;
    for (const TypeValue& entry : kTypes) {
        if (entry.type == type) {
            const float shift = year < 1970 ? 0.15f
                              : year < 1985 ? 0.10f
                              : year < 2000 ? 0.0f
                              : year < 2010 ? -0.05f
                                            : -0.10f;
            value = entry.looseness + shift;
            break;
        }
    }
    if (value == 0) {
        value = year < 1970 ? 1.45f
              : year < 1985 ? 1.30f
              : year < 2000 ? 1.05f
              : year < 2010 ? 0.85f
                            : 0.70f;
    }
    return std::clamp(value, 0.40f, 1.70f);
}

bool CarTable::load(const std::filesystem::path& path) {
    using jsonlite::Json;
    cars_.clear();
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > 4u * 1024 * 1024) return false;
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();
    Json root;
    if (!jsonlite::JsonReader(text).read_document(root)) return false;
    const Json* list = root.get("cars");
    if (!list || list->type != Json::Type::Array) return false;
    for (const Json& item : list->items) {
        const Json* id = item.get("id");
        const Json* year = item.get("year");
        const Json* make = item.get("make");
        const Json* model = item.get("model");
        const Json* type = item.get("type");
        if (!id || !year || !make || !model ||
            id->type != Json::Type::Number || year->type != Json::Type::Number ||
            id->number < 1 || id->number > 1000000 ||
            year->number < 1880 || year->number > 3000) {
            continue;
        }
        cars_[static_cast<int>(id->number)] = {
            static_cast<int>(year->number), make->text, model->text,
            type ? type->text : std::string()};
    }
    return !cars_.empty();
}

const CarInfo* CarTable::find(int ordinal) const {
    const auto it = cars_.find(ordinal);
    return it == cars_.end() ? nullptr : &it->second;
}

}  // namespace bridge::rattle
