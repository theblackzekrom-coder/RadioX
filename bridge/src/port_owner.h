// Which program holds a UDP port, for the Data Out setup card.

#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include <cstdint>
#include <string>
#include <vector>

namespace bridge {

// The executable name of the program bound to 127.0.0.1 or any address on this
// UDP port, or an empty string when it cannot be found.
inline std::string udp_port_owner(uint16_t port) {
    ULONG size = 0;
    GetExtendedUdpTable(nullptr, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0);
    if (size == 0 || size > 4u * 1024 * 1024) return {};
    std::vector<unsigned char> table(size);
    if (GetExtendedUdpTable(table.data(), &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) != NO_ERROR) {
        return {};
    }
    const auto* rows = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(table.data());
    for (DWORD i = 0; i < rows->dwNumEntries; ++i) {
        const MIB_UDPROW_OWNER_PID& row = rows->table[i];
        if (ntohs(static_cast<u_short>(row.dwLocalPort)) != port) continue;
        if (row.dwOwningPid == GetCurrentProcessId()) continue;  // our own socket
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, row.dwOwningPid);
        if (!process) return "process " + std::to_string(row.dwOwningPid);
        wchar_t path[MAX_PATH] = {};
        DWORD length = MAX_PATH;
        std::string name;
        if (QueryFullProcessImageNameW(process, 0, path, &length)) {
            std::wstring full(path, length);
            const size_t slash = full.find_last_of(L"\\/");
            const std::wstring base = slash == std::wstring::npos ? full : full.substr(slash + 1);
            const int n = WideCharToMultiByte(CP_UTF8, 0, base.c_str(), -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                name.resize(n - 1);
                WideCharToMultiByte(CP_UTF8, 0, base.c_str(), -1, name.data(), n, nullptr, nullptr);
            }
        }
        CloseHandle(process);
        return name.empty() ? "process " + std::to_string(row.dwOwningPid) : name;
    }
    return {};
}

}  // namespace bridge
