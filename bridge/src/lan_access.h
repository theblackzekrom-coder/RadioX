// Who may use the dashboard.
//
// This PC (a loopback connection that names a loopback host) may do anything.
// Other devices get in only while LAN access is on, with a session cookie they
// receive for the right PIN. Web pages from elsewhere are refused either way.

#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace bridge {

inline constexpr const char* kLanCookie = "sr_lan";

std::string generate_pin();    // six digits
std::string generate_token();  // 32 hex characters
bool is_valid_pin(std::string_view pin);
bool is_valid_token(std::string_view token);

bool is_loopback_address(std::string_view address);
// Whether a Host header names this PC's loopback interface. Refusing other
// names for loopback connections stops DNS rebinding.
bool is_loopback_host(std::string_view host);
// An absent Origin is fine; a present one must be the page we served.
bool is_same_origin(std::string_view origin, std::string_view host);
std::string cookie_value(std::string_view cookie_header, std::string_view name);
bool secrets_equal(std::string_view a, std::string_view b);

// Slows PIN guessing: after five wrong PINs, no attempt counts for a minute.
class PinGate {
public:
    static constexpr int kAttempts = 5;
    static constexpr uint64_t kLockMs = 60000;

    enum class Result { Accepted, Wrong, Locked };

    explicit PinGate(std::function<uint64_t()> clock = {});
    Result attempt(std::string_view entered, std::string_view pin);

private:
    std::function<uint64_t()> clock_;
    std::mutex mutex_;
    int failures_ = 0;
    uint64_t locked_until_ = 0;
};

// IPv4 addresses other devices may reach this PC on; adapters with a gateway
// come first.
std::vector<std::string> lan_ipv4_addresses();

}  // namespace bridge
