#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// Starlink dish over its local gRPC-Web endpoint (http://192.168.100.1:9201). Port of
/// JunoKit/Starlink.swift. Local network only; uses no Starlink data.
namespace juno::starlink {

constexpr const char* kEndpoint = "http://192.168.100.1:9201/SpaceX.API.Device.Device/Handle";
/// gRPC-Web frames for Request { get_status = 1004 {} } and Request { get_history = 1007 {} }.
constexpr uint8_t kStatusRequest[8] = {0, 0, 0, 0, 3, 0xE2, 0x3E, 0};
constexpr uint8_t kHistoryRequest[8] = {0, 0, 0, 0, 3, 0xFA, 0x3E, 0};

struct Status {
    double uptimeS = 0;
    std::optional<double> latencyMs, dropRate, downlinkBps, fractionObstructed, timeObstructed;
    bool currentlyObstructed = false, obstructionMapValid = false, snrAboveNoiseFloor = false;
    std::optional<int> disablementCode;
    std::vector<int> alerts;  // field numbers of alerts that are on
};

struct Outage {
    int cause = 0;
    double durationS = 0;
};

/// The dish's last ~15 minutes, one sample per second, oldest first.
struct History {
    std::vector<double> latencyMs, dropRate, powerW;
    std::vector<Outage> outages;
};

enum class State { online, obstructed, noSignal, offline, accountIssue };

struct Dropout {
    std::string cause;
    int count = 0;
    double seconds = 0;
};

struct Summary {
    State state = State::offline;
    std::optional<double> latencyMs, upFraction;
    double dishUptimeS = 0;
    std::optional<double> obstructedFraction, packetLoss, downlinkBps;
    std::optional<double> powerNowW, powerAvgW, powerMinW, powerMaxW;
    std::vector<Dropout> dropouts;
    std::string alert;  // empty if none
};

/// Both return false (and set `error`) for a bad frame, a gRPC error or a missing response.
bool decodeStatus(const uint8_t* body, size_t n, Status& out, std::string* error = nullptr);
bool decodeHistory(const uint8_t* body, size_t n, History& out, std::string* error = nullptr);
Summary summary(const Status& s, const History* h);

/// Ring buffer → oldest first. `current` counts samples ever written.
std::vector<double> ordered(const std::vector<float>& ring, uint64_t current);

const char* stateName(State s);
const char* outageName(int cause);
const char* alertName(int field);

}  // namespace juno::starlink
