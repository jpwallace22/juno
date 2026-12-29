#include "starlink_account.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace hub::usage {

namespace {
constexpr int64_t kDayS = 86400;

JsonDocument document(ArduinoJson::Allocator* memory) { return memory ? JsonDocument(memory) : JsonDocument(); }

struct Date {
    int y = 0, m = 0, d = 0;
};
/// "2026-12-04T00:00:00+00:00": Starlink's months start and end at midnight UTC.
std::optional<Date> dateIn(const char* s) {
    if (!s) return std::nullopt;
    char* end = nullptr;
    Date x;
    x.y = int(std::strtol(s, &end, 10));
    if (*end != '-') return std::nullopt;
    x.m = int(std::strtol(end + 1, &end, 10));
    if (*end != '-' || x.m < 1 || x.m > 12) return std::nullopt;
    x.d = int(std::strtol(end + 1, &end, 10));
    if (x.d < 1 || x.d > 31) return std::nullopt;
    return x;
}

/// Unix time at its midnight UTC (Howard Hinnant's days_from_civil).
int64_t startOf(const Date& x) {
    const int64_t y = x.y - (x.m <= 2), era = y / 400, yoe = y - era * 400;
    const int64_t doy = (153 * (x.m + (x.m > 2 ? -3 : 9)) + 2) / 5 + x.d - 1;
    return (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * kDayS;
}

std::string dayName(const Date& x) {
    constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return std::string(kMonths[x.m - 1]) + " " + std::to_string(x.d);
}

/// The first text value under `key`, however deep.
std::string find(JsonVariantConst v, const char* key) {
    for (JsonPairConst p : v.as<JsonObjectConst>()) {
        if (p.key() == key && p.value().is<const char*>() && *p.value().as<const char*>()) return p.value();
        if (std::string s = find(p.value(), key); !s.empty()) return s;
    }
    for (JsonVariantConst x : v.as<JsonArrayConst>())
        if (std::string s = find(x, key); !s.empty()) return s;
    return "";
}

constexpr const char kCookie[] = "Starlink.Com.Access.V1";  // the cookie's own name, not for people
constexpr const char kChunks[] = "chunks-";

using Cookies = std::vector<std::pair<std::string, std::string>>;
std::string whole(const Cookies& all) {
    auto value = [&](const std::string& name) {
        for (const auto& [n, v] : all)
            if (n == name) return v;
        return std::string();
    };
    const std::string first = value(kCookie);
    if (first.empty()) return "";
    std::string out = kCookie + ("=" + first);
    if (first.rfind(kChunks, 0) != 0) return out;
    const int n = int(std::strtol(first.c_str() + sizeof kChunks - 1, nullptr, 10));
    if (n < 1 || n > 9) return "";
    for (int i = 1; i <= n; i++) {
        const std::string name = kCookie + ("C" + std::to_string(i)), v = value(name);
        if (v.empty()) return "";
        out.append("; ").append(name).append("=").append(v);
    }
    return out;
}
}  // namespace

std::optional<Month> readMonth(const std::string& json, int64_t now, std::string& why, ArduinoJson::Allocator* memory) {
    JsonDocument filter;
    filter["content"]["dataBuckets"][0]["name"] = true;
    filter["content"]["servicePlan"]["usageLimitGB"] = true;
    JsonObject keep = filter["content"]["billingCyclesAnnotated"][0].to<JsonObject>();
    keep["startDate"] = keep["endDate"] = keep["dailyData"] = true;
    JsonDocument doc = document(memory);
    if (const auto e = deserializeJson(doc, json, DeserializationOption::Filter(filter)))
        return why = std::string("not JSON: ") + e.c_str(), std::nullopt;

    const JsonObjectConst c = doc["content"];
    std::vector<bool> counts;  // by bucket: false for low-speed data
    for (JsonObjectConst b : c["dataBuckets"].as<JsonArrayConst>())
        counts.push_back(std::string(b["name"] | "").find("Low Speed") == std::string::npos);
    for (JsonObjectConst m : c["billingCyclesAnnotated"].as<JsonArrayConst>()) {
        const auto start = dateIn(m["startDate"]), end = dateIn(m["endDate"]);
        if (!start || !end) continue;
        const int64_t from = startOf(*start), to = startOf(*end);
        if (now < from || now >= to) continue;
        Month out;
        out.from = dayName(*start), out.to = dayName(*end), out.startsAt = from, out.endsAt = to;
        out.length = int((to - from) / kDayS);
        const size_t today = size_t((now - from) / kDayS);
        for (JsonArrayConst day : m["dailyData"].as<JsonArrayConst>()) {
            double gb = 0;
            size_t bucket = 0;
            for (JsonVariantConst x : day) {
                if (bucket >= counts.size() || counts[bucket]) gb += x.as<double>();
                bucket++;
            }
            out.gb += gb, out.high = std::max(out.high, gb);
            if (out.days.size() <= today) out.days.push_back(float(gb));
        }
        out.limitGB = c["servicePlan"]["usageLimitGB"] | 0.0;
        if (out.limitGB > 0) out.pct = std::min(100, int(std::lround(out.gb / out.limitGB * 100)));
        return out;
    }
    return why = "no billing month for today", std::nullopt;
}

std::optional<Line> readLine(const std::string& json, ArduinoJson::Allocator* memory) {
    JsonDocument doc = document(memory);
    if (deserializeJson(doc, json)) return std::nullopt;
    Line l;
    l.account = find(doc, "accountReferenceId");
    if (l.account.empty()) l.account = find(doc, "accountNumber");
    l.line = find(doc, "serviceLineNumber");
    if (l.account.empty() || l.line.empty()) return std::nullopt;
    return l;
}

std::string readAccess(const std::string& json) {
    JsonDocument doc;
    if (deserializeJson(doc, json)) return "";
    return doc["accessToken"] | "";
}

std::string signInFrom(const std::string& cookies) {
    Cookies all;
    for (size_t at = 0; at < cookies.size();) {
        size_t end = cookies.find(';', at);
        if (end == std::string::npos) end = cookies.size();
        std::string one = cookies.substr(at, end - at);
        at = end + 1;
        one.erase(0, one.find_first_not_of(" \t\r\n"));
        if (const size_t eq = one.find('='); eq != std::string::npos) {
            one.erase(one.find_last_not_of(" \t\r\n") + 1);
            all.emplace_back(one.substr(0, eq), one.substr(std::min(eq + 1, one.size())));
        }
    }
    return whole(all);
}

std::string replacement(const std::vector<std::pair<std::string, std::string>>& setCookies) {
    return whole(setCookies);
}

}  // namespace hub::usage
