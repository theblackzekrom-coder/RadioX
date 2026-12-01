// Shared-memory block that carries emitter activity from the radio mod to the
// BassShake ReShade add-on. Both live in the game process.

#pragma once

#include <cstdint>

namespace bridge::rattle {

constexpr wchar_t kSharedName[] = L"Local\\SpotifyRadioRattle";
constexpr uint32_t kSharedMagic = 0x4C545252u;  // "RRTL"
constexpr uint32_t kSharedVersion = 1;
// A reader treats the data as silence once it is older than this.
constexpr uint64_t kSharedStaleMs = 250;

struct SharedBlock {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t sequence;  // odd while the writer is inside the block
    uint32_t exterior;           // 1 = exterior camera mix
    uint64_t tick_ms;            // GetTickCount64() of the last write
    float activity[8];           // trunk, plate, rear glass, door L, door R,
    float frequency[8];          // dash, mirror L, mirror R
};

}  // namespace bridge::rattle
