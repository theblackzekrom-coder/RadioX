// The parts of a Forza "Data Out" packet that Car Audio uses, and arrival
// statistics for the dashboard diagnostic.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace bridge {

struct DataOutPacket {
    bool race_on = false;  // false in menus and while paused
    int ordinal = 0;       // CarOrdinal
    int car_class = 0;     // 0 = D
    int cylinders = 0;
};

// All fields live in the 232-byte "sled" prefix shared by every packet format.
inline bool parse_dataout_packet(const char* data, int length, DataOutPacket& out) {
    constexpr int kSledPacketLen = 232;
    if (length < kSledPacketLen) return false;
    auto read = [data](int offset) {
        int32_t value = 0;
        std::memcpy(&value, data + offset, sizeof(value));
        return static_cast<int>(value);
    };
    out.race_on = read(0) != 0;
    out.ordinal = read(212);
    out.car_class = read(216);
    out.cylinders = read(228);
    return true;
}

// Not thread safe; the owner locks.
class DataOutStats {
public:
    static constexpr uint64_t kStaleAfterMs = 3000;

    void on_packet(uint64_t now_ms, const DataOutPacket& packet) {
        const uint64_t slot_id = now_ms / kSlotMs;
        Slot& slot = slots_[slot_id % kSlots];
        if (slot.id != slot_id) slot = {slot_id, 0};
        ++slot.count;
        ++total_;
        last_ms_ = now_ms;
        race_on_ = packet.race_on;
        if (packet.ordinal > 0) ordinal_ = packet.ordinal;
    }

    // Packets seen during the last second.
    int per_second(uint64_t now_ms) const {
        const uint64_t current = now_ms / kSlotMs;
        int sum = 0;
        for (const Slot& slot : slots_) {
            if (slot.count && current - slot.id < kSlots) sum += slot.count;
        }
        return sum;
    }

    bool received() const { return total_ > 0; }
    uint64_t total() const { return total_; }
    uint64_t age_ms(uint64_t now_ms) const { return now_ms - last_ms_; }
    bool stale(uint64_t now_ms) const {
        return !received() || age_ms(now_ms) >= kStaleAfterMs;
    }
    // A packet in the last half second said the player is driving.
    bool driving(uint64_t now_ms) const {
        return received() && race_on_ && age_ms(now_ms) < 500;
    }
    int last_ordinal() const { return ordinal_; }

private:
    static constexpr uint64_t kSlotMs = 100;
    static constexpr size_t kSlots = 10;
    struct Slot {
        uint64_t id = 0;
        int count = 0;
    };
    std::array<Slot, kSlots> slots_{};
    uint64_t total_ = 0;
    uint64_t last_ms_ = 0;
    int ordinal_ = 0;
    bool race_on_ = false;
};

}  // namespace bridge
