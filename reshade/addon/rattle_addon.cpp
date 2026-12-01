// ReShade add-on: copies the radio mod's bass rattle activity into the uniforms
// of BassShake.fx. It only reads a shared-memory block and sets effect values.

#include <reshade.hpp>

#include "../../bridge/src/rattle_shared.h"

#include <Windows.h>

#include <cstring>

using namespace reshade::api;
using bridge::rattle::SharedBlock;

extern "C" __declspec(dllexport) const char *NAME = "Radio Bass Rattle feed";
extern "C" __declspec(dllexport) const char *DESCRIPTION =
    "Sends the radio mod's bass rattle activity to BassShake.fx.";

namespace {

HANDLE g_mapping = nullptr;
const SharedBlock *g_shared = nullptr;
ULONGLONG g_next_open = 0;

struct Values {
    float rear[4] = {};  // trunk, plate, rear glass, dash
    float side[4] = {};  // door L, door R, mirror L, mirror R
    float info[4] = {};  // exterior, bass Hz, live
};

Values read_values() {
    Values values;
    const ULONGLONG now = GetTickCount64();
    if (!g_shared) {
        if (now < g_next_open) return values;
        g_next_open = now + 1000;  // the radio mod may start after ReShade
        g_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, bridge::rattle::kSharedName);
        if (!g_mapping) return values;
        g_shared = static_cast<const SharedBlock *>(
            MapViewOfFile(g_mapping, FILE_MAP_READ, 0, 0, sizeof(SharedBlock)));
        if (!g_shared) {
            CloseHandle(g_mapping);
            g_mapping = nullptr;
            return values;
        }
    }
    // The writer runs on the audio thread; retry if it was mid-update.
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t before = g_shared->sequence;
        MemoryBarrier();
        SharedBlock copy;
        std::memcpy(&copy, g_shared, sizeof(copy));
        MemoryBarrier();
        if ((before & 1) || before != g_shared->sequence) continue;
        if (copy.magic != bridge::rattle::kSharedMagic ||
            copy.version != bridge::rattle::kSharedVersion ||
            now - copy.tick_ms > bridge::rattle::kSharedStaleMs) {
            break;
        }
        const float *a = copy.activity;
        const float rear[4] = {a[0], a[1], a[2], a[5]};
        const float side[4] = {a[3], a[4], a[6], a[7]};
        std::memcpy(values.rear, rear, sizeof(rear));
        std::memcpy(values.side, side, sizeof(side));
        int loudest = 0;
        for (int i = 1; i < 8; ++i) {
            if (a[i] > a[loudest]) loudest = i;
        }
        values.info[0] = static_cast<float>(copy.exterior);
        values.info[1] = copy.frequency[loudest];
        values.info[2] = 1.0f;
        break;
    }
    return values;
}

void on_begin_effects(effect_runtime *runtime, command_list *, resource_view,
                      resource_view) {
    const Values values = read_values();
    runtime->enumerate_uniform_variables(
        "BassShake.fx", [&values](effect_runtime *rt, effect_uniform_variable variable) {
            char source[32] = "";
            if (!rt->get_annotation_string_from_uniform_variable(variable, "source", source)) {
                return;
            }
            const float *data = std::strcmp(source, "sr_rattle_rear") == 0 ? values.rear
                : std::strcmp(source, "sr_rattle_side") == 0 ? values.side
                : std::strcmp(source, "sr_rattle_info") == 0 ? values.info
                : nullptr;
            if (data) rt->set_uniform_value_float(variable, data, 4);
        });
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        if (!reshade::register_addon(module)) return FALSE;
        reshade::register_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
        break;
    case DLL_PROCESS_DETACH:
        reshade::unregister_addon(module);
        if (g_shared) UnmapViewOfFile(g_shared);
        if (g_mapping) CloseHandle(g_mapping);
        g_shared = nullptr;
        g_mapping = nullptr;
        break;
    }
    return TRUE;
}
