#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <Windows.h>
#include <bcrypt.h>

#include "lan_access.h"

#include <algorithm>
#include <cctype>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace bridge {

namespace {

bool random_bytes(unsigned char* out, size_t size) {
    return ::BCryptGenRandom(nullptr, out, static_cast<ULONG>(size),
                             BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

std::string generate_pin() {
    // Rejection sampling keeps every PIN equally likely.
    constexpr uint32_t kLimit = 4294000000u;  // largest multiple of 1e6
    uint32_t value = 0;
    do {
        if (!random_bytes(reinterpret_cast<unsigned char*>(&value), sizeof(value))) {
            return {};
        }
    } while (value >= kLimit);
    std::string pin = std::to_string(value % 1000000);
    return std::string(6 - pin.size(), '0') + pin;
}

std::string generate_token() {
    unsigned char bytes[16];
    if (!random_bytes(bytes, sizeof(bytes))) return {};
    static constexpr char hex[] = "0123456789abcdef";
    std::string token;
    for (const unsigned char b : bytes) {
        token += hex[b >> 4];
        token += hex[b & 15];
    }
    return token;
}

bool is_valid_pin(std::string_view pin) {
    return pin.size() == 6 && std::all_of(pin.begin(), pin.end(), [](char c) {
        return c >= '0' && c <= '9';
    });
}

bool is_valid_token(std::string_view token) {
    return token.size() == 32 && std::all_of(token.begin(), token.end(), [](char c) {
        return std::isxdigit(static_cast<unsigned char>(c)) != 0;
    });
}

bool is_loopback_address(std::string_view address) {
    return address == "::1" || address.rfind("127.", 0) == 0 ||
           address.rfind("::ffff:127.", 0) == 0;
}

bool is_loopback_host(std::string_view host) {
    std::string name = lower(host);
    if (!name.empty() && name.front() == '[') {
        const size_t close = name.find(']');
        if (close == std::string::npos) return false;
        name.resize(close + 1);
    } else {
        name = name.substr(0, name.find(':'));
    }
    return name == "127.0.0.1" || name == "localhost" || name == "[::1]";
}

bool is_same_origin(std::string_view origin, std::string_view host) {
    if (origin.empty()) return true;
    return !host.empty() && lower(origin) == "http://" + lower(host);
}

std::string cookie_value(std::string_view cookies, std::string_view name) {
    while (!cookies.empty()) {
        const size_t semicolon = cookies.find(';');
        std::string_view pair = cookies.substr(0, semicolon);
        cookies = semicolon == std::string_view::npos ? std::string_view{}
                                                      : cookies.substr(semicolon + 1);
        while (!pair.empty() && pair.front() == ' ') pair.remove_prefix(1);
        const size_t equals = pair.find('=');
        if (equals != std::string_view::npos && pair.substr(0, equals) == name) {
            return std::string(pair.substr(equals + 1));
        }
    }
    return {};
}

bool secrets_equal(std::string_view a, std::string_view b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char difference = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return difference == 0;
}

PinGate::PinGate(std::function<uint64_t()> clock) : clock_(std::move(clock)) {
    if (!clock_) clock_ = [] { return static_cast<uint64_t>(::GetTickCount64()); };
}

PinGate::Result PinGate::attempt(std::string_view entered, std::string_view pin) {
    std::lock_guard lock(mutex_);
    const uint64_t now = clock_();
    if (locked_until_ && now < locked_until_) return Result::Locked;
    locked_until_ = 0;
    if (secrets_equal(entered, pin)) {
        failures_ = 0;
        return Result::Accepted;
    }
    if (++failures_ >= kAttempts) {
        failures_ = 0;
        locked_until_ = now + kLockMs;
    }
    return Result::Wrong;
}

std::vector<std::string> lan_ipv4_addresses() {
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        result = ::GetAdaptersAddresses(
            AF_INET,
            GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS,
            nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    std::vector<std::string> routed, others;
    if (result != NO_ERROR) return routed;
    for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter;
         adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp ||
            adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            continue;
        }
        for (auto* unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next) {
            const auto* address =
                reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr);
            char text[INET_ADDRSTRLEN] = {};
            if (!::inet_ntop(AF_INET, &address->sin_addr, text, sizeof(text))) continue;
            const std::string ip = text;
            if (ip.rfind("169.254.", 0) == 0 || is_loopback_address(ip)) continue;
            (adapter->FirstGatewayAddress ? routed : others).push_back(ip);
        }
    }
    routed.insert(routed.end(), others.begin(), others.end());
    return routed;
}

}  // namespace bridge
