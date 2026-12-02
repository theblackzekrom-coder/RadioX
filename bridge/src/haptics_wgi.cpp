// Windows.Gaming.Input: hooks IGamepad::put_Vibration, which is how FH5 rumbles
// (it imports no XInputSetState). The method lives in a vtable shared by every
// Gamepad object, so patching one slot covers every controller and every caller
// in the process.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "haptics_hook.h"

#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.gaming.input.h>

#include <mutex>

namespace bridge::haptics {

namespace {

using PutFn = HRESULT(STDMETHODCALLTYPE*)(void*, WgiVibration);
constexpr size_t kPutVibrationSlot = 7;  // IInspectable has 6 methods, then get_Vibration

std::mutex g_wgi_mutex;
void** g_vtable = nullptr;
void* g_original = nullptr;
PutFn g_real_put = nullptr;

bool in_module(void* address, const wchar_t* module_name) {
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &owner)) {
        return false;
    }
    return owner && owner == GetModuleHandleW(module_name);
}

// Replaces slot 7 of `vtable`. `any_module` is for the tests, whose fake object does
// not live in Windows.Gaming.Input.dll.
bool patch_vtable(void** vtable, bool any_module) {
    if (vtable[kPutVibrationSlot] == reinterpret_cast<void*>(&Hook::hooked_put_vibration)) return true;
    void* original = vtable[kPutVibrationSlot];
    if (!any_module && !in_module(original, L"Windows.Gaming.Input.dll")) return false;
    DWORD old = 0;
    if (!VirtualProtect(&vtable[kPutVibrationSlot], sizeof(void*), PAGE_READWRITE, &old)) return false;
    g_vtable = vtable;
    g_original = original;
    g_real_put = reinterpret_cast<PutFn>(original);
    vtable[kPutVibrationSlot] = reinterpret_cast<void*>(&Hook::hooked_put_vibration);
    VirtualProtect(&vtable[kPutVibrationSlot], sizeof(void*), old, &old);
    return true;
}

}  // namespace

long __stdcall Hook::hooked_put_vibration(void* self, WgiVibration v) {
    Hook& h = instance();
    PutFn real = g_real_put;
    if (!real) return E_FAIL;
    if (h.faulted_.load(std::memory_order_relaxed)) return real(self, v);
    WgiVibration out = v;
    __try {
        const float game[4] = {static_cast<float>(v.left), static_cast<float>(v.right),
                               static_cast<float>(v.left_trigger), static_cast<float>(v.right_trigger)};
        float merged[4];
        h.merge(Api::WinGamingInput, game, merged, Hook::clock_us());
        out.left = merged[0];
        out.right = merged[1];
        // Triggers are only touched when "kick on triggers" is on (the merge leaves
        // the game's value alone otherwise, since the music's trigger level is 0).
        out.left_trigger = merged[2];
        out.right_trigger = merged[3];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        h.fault("merge raised an exception");
        return real(self, v);
    }
    return real(self, out);
}

int wgi_patch_object(void* object, bool any_module) {
    if (!object) return 0;
    std::lock_guard lock(g_wgi_mutex);
    return patch_vtable(*reinterpret_cast<void***>(object), any_module) ? 1 : 0;
}

int wgi_scan(bool any_module) {
    // The game loads Windows.Gaming.Input itself the first time it asks for a
    // gamepad. Until then there is nothing to hook and nothing of ours should
    // trigger the load.
    if (!any_module && !GetModuleHandleW(L"Windows.Gaming.Input.dll")) {
        Hook::instance().note_wgi(false, 0);
        return 0;
    }
    std::lock_guard lock(g_wgi_mutex);
    const HRESULT init = RoInitialize(RO_INIT_MULTITHREADED);
    const bool initialised = SUCCEEDED(init);   // S_FALSE also counts
    int pads = 0;
    HSTRING cls = nullptr;
    HSTRING_HEADER header;
    ABI::Windows::Gaming::Input::IGamepadStatics* statics = nullptr;
    if (SUCCEEDED(WindowsCreateStringReference(RuntimeClass_Windows_Gaming_Input_Gamepad,
            static_cast<UINT32>(wcslen(RuntimeClass_Windows_Gaming_Input_Gamepad)), &header, &cls)) &&
        SUCCEEDED(RoGetActivationFactory(cls, __uuidof(ABI::Windows::Gaming::Input::IGamepadStatics),
                                         reinterpret_cast<void**>(&statics))) && statics) {
        ABI::Windows::Foundation::Collections::IVectorView<ABI::Windows::Gaming::Input::Gamepad*>* list = nullptr;
        if (SUCCEEDED(statics->get_Gamepads(&list)) && list) {
            unsigned size = 0;
            list->get_Size(&size);
            pads = static_cast<int>(size);
            if (size > 0) {
                ABI::Windows::Gaming::Input::IGamepad* pad = nullptr;
                if (SUCCEEDED(list->GetAt(0, &pad)) && pad) {
                    patch_vtable(*reinterpret_cast<void***>(pad), any_module);
                    pad->Release();
                }
            }
            list->Release();
        }
        statics->Release();
    }
    if (initialised && init == S_OK) RoUninitialize();
    Hook::instance().note_wgi(g_vtable != nullptr && g_vtable[kPutVibrationSlot] ==
                                  reinterpret_cast<void*>(&Hook::hooked_put_vibration), pads);
    return pads;
}

void wgi_restore() {
    std::lock_guard lock(g_wgi_mutex);
    if (g_vtable && g_original) {
        DWORD old = 0;
        if (VirtualProtect(&g_vtable[kPutVibrationSlot], sizeof(void*), PAGE_READWRITE, &old)) {
            if (g_vtable[kPutVibrationSlot] == reinterpret_cast<void*>(&Hook::hooked_put_vibration)) {
                g_vtable[kPutVibrationSlot] = g_original;
            }
            VirtualProtect(&g_vtable[kPutVibrationSlot], sizeof(void*), old, &old);
        }
    }
    g_vtable = nullptr;
    g_original = nullptr;
}

}  // namespace bridge::haptics
