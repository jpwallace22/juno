#include "starlink.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace juno::starlink {

namespace {

/// Minimal protobuf wire-format reader.
struct Reader {
    enum class Kind { varint, fixed64, fixed32, bytes };
    struct Value {
        Kind kind;
        uint64_t u = 0;
        float f = 0;
        const uint8_t* p = nullptr;
        size_t len = 0;
    };

    const uint8_t* b;
    size_t n;
    size_t i = 0;

    bool varint(uint64_t& out) {
        out = 0;
        for (int shift = 0; i < n && shift < 64; shift += 7) {
            uint8_t byte = b[i++];
            out |= uint64_t(byte & 0x7F) << shift;
            if (!(byte & 0x80)) return true;
        }
        return false;
    }

    bool next(int& field, Value& v) {
        uint64_t key;
        if (i >= n || !varint(key)) return false;
        field = int(key >> 3);
        switch (key & 7) {
            case 0:
                v.kind = Kind::varint;
                return varint(v.u);
            case 1:
                if (i + 8 > n) return false;
                v.kind = Kind::fixed64;
                v.u = 0;
                for (int k = 0; k < 8; k++) v.u |= uint64_t(b[i + k]) << (8 * k);
                i += 8;
                return true;
            case 2: {
                uint64_t len;
                if (!varint(len) || i + len > n) return false;
                v.kind = Kind::bytes;
                v.p = b + i;
                v.len = size_t(len);
                i += size_t(len);
                return true;
            }
            case 5: {
                if (i + 4 > n) return false;
                uint32_t u = uint32_t(b[i]) | uint32_t(b[i + 1]) << 8 | uint32_t(b[i + 2]) << 16 |
                             uint32_t(b[i + 3]) << 24;
                std::memcpy(&v.f, &u, 4);
                v.kind = Kind::fixed32;
                i += 4;
                return true;
            }
            default:
                return false;
        }
    }
};

/// First data frame of a gRPC-Web response (5-byte header: flag, big-endian length).
bool grpcWebMessage(const uint8_t* b, size_t n, const uint8_t*& msg, size_t& len, std::string* error) {
    size_t i = 0;
    while (i + 5 <= n) {
        uint8_t flag = b[i];
        size_t l = size_t(b[i + 1]) << 24 | size_t(b[i + 2]) << 16 | size_t(b[i + 3]) << 8 | b[i + 4];
        if (i + 5 + l > n) break;
        if (flag & 0x80) {  // trailers
            std::string text(reinterpret_cast<const char*>(b + i + 5), l);
            size_t at = text.find("grpc-status:");
            if (at != std::string::npos) {
                size_t end = text.find("\r\n", at);
                std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
                while (!line.empty() && line.back() == ' ') line.pop_back();
                if (line != "grpc-status: 0") {
                    if (error) *error = text;
                    return false;
                }
            }
        } else {
            msg = b + i + 5;
            len = l;
            return true;
        }
        i += 5 + l;
    }
    if (error) *error = "not a gRPC-Web response";
    return false;
}

bool field(int number, const uint8_t* msg, size_t n, Reader::Value& out) {
    Reader r{msg, n};
    int f;
    Reader::Value v;
    while (r.next(f, v))
        if (f == number && v.kind == Reader::Kind::bytes) return out = v, true;
    return false;
}

void appendFloats(const Reader::Value& v, std::vector<float>& out) {
    if (v.kind == Reader::Kind::fixed32) {
        out.push_back(v.f);
    } else if (v.kind == Reader::Kind::bytes) {  // packed
        for (size_t k = 0; k + 4 <= v.len; k += 4) {
            float f;
            std::memcpy(&f, v.p + k, 4);
            out.push_back(f);
        }
    }
}

bool response(const uint8_t* body, size_t n, int number, Reader::Value& out, std::string* error) {
    const uint8_t* msg;
    size_t len;
    if (!grpcWebMessage(body, n, msg, len, error)) return false;
    if (!field(number, msg, len, out)) {
        if (error) *error = "missing response";
        return false;
    }
    return true;
}

template <typename It>
std::optional<double> mean(It begin, It end) {
    if (begin == end) return std::nullopt;
    double sum = 0;
    size_t count = 0;
    for (It it = begin; it != end; ++it) sum += *it, count++;
    return sum / double(count);
}

}  // namespace

bool decodeStatus(const uint8_t* body, size_t n, Status& s, std::string* error) {
    Reader::Value resp;
    if (!response(body, n, 2004, resp, error)) return false;
    s = {};
    Reader r{resp.p, resp.len};
    int f;
    Reader::Value v;
    while (r.next(f, v)) {
        using K = Reader::Kind;
        if (f == 2 && v.kind == K::bytes) {
            Reader d{v.p, v.len};
            int g;
            Reader::Value w;
            while (d.next(g, w))
                if (g == 1 && w.kind == K::varint) s.uptimeS = double(w.u);
        } else if (f == 1003 && v.kind == K::fixed32) {
            s.dropRate = v.f;
        } else if (f == 1004 && v.kind == K::bytes) {
            Reader d{v.p, v.len};
            int g;
            Reader::Value w;
            while (d.next(g, w)) {
                if (g == 1 && w.kind == K::fixed32) s.fractionObstructed = w.f;
                else if (g == 5 && w.kind == K::varint) s.currentlyObstructed = w.u != 0;
                else if (g == 9 && w.kind == K::fixed32) s.timeObstructed = w.f;
                else if (g == 11 && w.kind == K::varint) s.obstructionMapValid = w.u != 0;
            }
        } else if (f == 1005 && v.kind == K::bytes) {
            Reader d{v.p, v.len};
            int g;
            Reader::Value w;
            while (d.next(g, w))
                if (w.kind == K::varint && w.u != 0) s.alerts.push_back(g);
        } else if (f == 1007 && v.kind == K::fixed32) {
            s.downlinkBps = v.f;
        } else if (f == 1009 && v.kind == K::fixed32) {
            s.latencyMs = v.f;
        } else if (f == 1018 && v.kind == K::varint) {
            s.snrAboveNoiseFloor = v.u != 0;
        } else if (f == 1024 && v.kind == K::varint) {
            s.disablementCode = int(v.u);
        }
    }
    return true;
}

std::vector<double> ordered(const std::vector<float>& ring, uint64_t current) {
    const size_t n = ring.size();
    std::vector<double> out;
    if (n == 0) return out;
    if (current < n) {
        out.assign(ring.begin(), ring.begin() + size_t(current));
        return out;
    }
    const size_t start = size_t(current % n);
    out.reserve(n);
    for (size_t k = 0; k < n; k++) out.push_back(ring[(start + k) % n]);
    return out;
}

bool decodeHistory(const uint8_t* body, size_t n, History& h, std::string* error) {
    Reader::Value resp;
    if (!response(body, n, 2006, resp, error)) return false;
    h = {};
    uint64_t current = 0;
    std::vector<float> latency, drop, power;
    Reader r{resp.p, resp.len};
    int f;
    Reader::Value v;
    while (r.next(f, v)) {
        if (f == 1 && v.kind == Reader::Kind::varint) current = v.u;
        else if (f == 1001) appendFloats(v, drop);
        else if (f == 1002) appendFloats(v, latency);
        else if (f == 1010) appendFloats(v, power);
        else if (f == 1009 && v.kind == Reader::Kind::bytes) {
            Reader d{v.p, v.len};
            int g;
            Reader::Value w;
            Outage o;
            while (d.next(g, w)) {
                if (g == 1 && w.kind == Reader::Kind::varint) o.cause = int(w.u);
                if (g == 3 && w.kind == Reader::Kind::varint) o.durationS = double(w.u) / 1e9;
            }
            h.outages.push_back(o);
        }
    }
    h.latencyMs = ordered(latency, current);
    h.dropRate = ordered(drop, current);
    h.powerW = ordered(power, current);
    return true;
}

Summary summary(const Status& s, const History* h) {
    Summary out;
    if (s.disablementCode && *s.disablementCode != 1) out.state = State::accountIssue;
    else if (s.currentlyObstructed) out.state = State::obstructed;
    else if (s.dropRate.value_or(0) >= 1) out.state = s.snrAboveNoiseFloor ? State::offline : State::noSignal;
    else out.state = State::online;

    if (s.latencyMs && *s.latencyMs > 0) out.latencyMs = s.latencyMs;
    if (h) {
        // Last 15 seconds of successful pings.
        const size_t n = std::min(h->latencyMs.size(), h->dropRate.size());
        std::vector<double> recent;
        for (size_t k = n > 15 ? n - 15 : 0; k < n; k++)
            if (h->dropRate[k] < 1 && h->latencyMs[k] > 0) recent.push_back(h->latencyMs[k]);
        if (auto m = mean(recent.begin(), recent.end())) out.latencyMs = m;
    }

    if (h) {
        std::map<int, Dropout> byCause;
        for (const auto& o : h->outages) {
            if (o.cause == 1) continue;  // starting up
            Dropout& d = byCause[o.cause];
            d.cause = outageName(o.cause);
            d.count++;
            d.seconds += o.durationS;
        }
        double down = 0;
        for (auto& [_, d] : byCause) out.dropouts.push_back(d), down += d.seconds;
        std::stable_sort(out.dropouts.begin(), out.dropouts.end(),
                         [](const Dropout& a, const Dropout& b) { return a.seconds > b.seconds; });
        if (s.uptimeS > 0) out.upFraction = std::max(0.0, std::min(1.0, 1 - down / s.uptimeS));

        std::vector<double> power;
        for (double w : h->powerW)
            if (w > 0) power.push_back(w);
        out.powerNowW = mean(power.size() > 15 ? power.end() - 15 : power.begin(), power.end());
        out.powerAvgW = mean(power.begin(), power.end());
        if (!power.empty()) {
            out.powerMinW = *std::min_element(power.begin(), power.end());
            out.powerMaxW = *std::max_element(power.begin(), power.end());
        }
        out.packetLoss = mean(h->dropRate.begin(), h->dropRate.end());
    }

    out.dishUptimeS = s.uptimeS;
    if (s.obstructionMapValid) out.obstructedFraction = s.timeObstructed;
    out.downlinkBps = s.downlinkBps;
    for (int a : s.alerts)
        if (const char* name = alertName(a)) {
            out.alert = name;
            break;
        }
    return out;
}

const char* stateName(State s) {
    switch (s) {
        case State::online: return "Online";
        case State::obstructed: return "Obstructed";
        case State::noSignal: return "No signal";
        case State::offline: return "Offline";
        case State::accountIssue: return "Account issue";
    }
    return "?";
}

const char* outageName(int cause) {
    switch (cause) {
        case 1: return "Starting up";
        case 2: return "Stowed";
        case 3: return "Overheated";
        case 4: return "No schedule";
        case 5: return "No satellites";
        case 6: return "Obstructed";
        case 7: return "No downlink";
        case 8: return "Network";
        case 9: return "Moving";
        case 10: return "Cable test";
        case 11: return "Sleeping";
        case 13: return "Searching sky";
        case 14: return "RF off";
        default: return "Other";
    }
}

const char* alertName(int field) {
    switch (field) {
        case 1: return "Motors stuck";
        case 2: return "Shut down: too hot";
        case 3: return "Slowed: too hot";
        case 4: return "Unexpected location";
        case 5: return "Not level";
        case 6: return "Slow Ethernet";
        case 8: return "Update pending";
        case 9: return "Melting snow";
        case 10: return "Power supply too hot";
        case 11: return "Power-save sleep";
        case 16: return "Low motor current";
        case 17: return "Weaker signal than expected";
        case 18: return "Slow Ethernet";
        case 19: return "Obstruction map reset";
        case 20: return "Water in dish";
        case 21: return "Water in router";
        case 23: return "No Ethernet link";
        default: return nullptr;
    }
}

}  // namespace juno::starlink
