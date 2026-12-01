// A stand-in for the game in the DLL smoke test: loads the version.dll beside
// it, checks that a forwarded export works, stays up for a while and exits
// normally.
//
//   host <seconds>

#include <Windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

int wmain(int argc, wchar_t** argv) {
    wchar_t path[MAX_PATH];
    ::GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring self = path;
    const std::wstring dll = self.substr(0, self.find_last_of(L'\\') + 1) + L"version.dll";
    const HMODULE mod = ::LoadLibraryW(dll.c_str());
    if (!mod) {
        std::printf("LoadLibrary failed %lu\n", ::GetLastError());
        return 2;
    }
    using SizeFn = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
    const auto size = reinterpret_cast<SizeFn>(
        reinterpret_cast<void*>(::GetProcAddress(mod, "GetFileVersionInfoSizeW")));
    DWORD ignored = 0;
    if (!size || !size(L"C:\\Windows\\System32\\kernel32.dll", &ignored)) {
        std::printf("forwarded export failed\n");
        return 3;
    }
    ::Sleep((argc > 1 ? static_cast<DWORD>(_wtoi(argv[1])) : 5) * 1000);
    return 0;
}
