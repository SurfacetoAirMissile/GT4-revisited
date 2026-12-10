#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace gt4r::net {

inline constexpr std::uint16_t kRaceUploadPort = 47650;
inline constexpr const char* kRaceUploadPath = "/api/races";
inline constexpr const char* kStatusSnapshotPath = "/api/status";
inline constexpr const char* kGarageSnapshotPath = "/api/garage";
inline constexpr const char* kEventsSnapshotPath = "/api/events";

struct RaceUploadTarget {
    std::string host;
    std::uint16_t port = kRaceUploadPort;
};

struct RaceUploadResponse {
    bool accepted = false;
    int status_code = 0;
    std::string error;
};

// Accepts a numeric IPv4 or IPv6 address, optionally followed by a port.
bool parse_race_upload_target(std::string_view text, RaceUploadTarget& target, std::string* error = nullptr);

// Sends one JSON document to a fixed request path over HTTP. The caller runs this off the app thread.
RaceUploadResponse post_json(std::string_view server, std::string_view path, std::string_view json, int timeout_ms = 3000,
                             const std::atomic<bool>* cancel = nullptr);
// Compatibility wrapper for the race-history endpoint.
RaceUploadResponse post_race_history(std::string_view server, std::string_view json, int timeout_ms = 3000,
                                     const std::atomic<bool>* cancel = nullptr);

} // namespace gt4r::net
