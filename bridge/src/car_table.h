// CarOrdinal -> car lookup (spotify-radio/cars.json) and the default rattle
// looseness derived from a car's type and model year.
//
// cars.json is converted from https://github.com/gradbradice/forza-car-db
// (MIT) by scripts/update-car-table.py.

#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace bridge::rattle {

struct CarInfo {
    int year = 0;
    std::string make;
    std::string model;
    std::string type;  // the game's car type, e.g. "Classic Muscle"; may be empty

    std::string display_name() const {
        return std::to_string(year) + " " + make + " " + model;
    }
};

class CarTable {
public:
    // Replaces the table. Returns false, leaving it empty, if the file is
    // missing or malformed.
    bool load(const std::filesystem::path& path);
    const CarInfo* find(int ordinal) const;
    size_t size() const { return cars_.size(); }

private:
    std::map<int, CarInfo> cars_;
};

// 1.0 = average. Old, utilitarian and muscle cars are higher; modern sports
// and supercars lower. Types not listed are judged by year alone.
float car_looseness(std::string_view type, int year);

}  // namespace bridge::rattle
