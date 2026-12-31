#include "log.h"
#include "dish.h"

#include <HTTPClient.h>
#include <WiFi.h>

#include <atomic>
#include <vector>

#include "console.h"
#include "net.h"
#include "state.h"
#include "uplink.h"
#include "uptime.h"

namespace hub::dish {

namespace {
using namespace juno;

constexpr Millis kStatusEvery = kMinute;
constexpr Millis kStatusEveryLive = 5 * kSecond;  // while someone is watching
constexpr Millis kHistoryEvery = 15 * kMinute;
constexpr uint16_t kTimeoutMs = 3000;

std::atomic<bool> asked{false};  // console "dish"

// The internet task's own.
Millis lastStatus = 0, lastHistory = 0;
bool haveHistory = false;
starlink::History history;

/// Collects an HTTP body (handles chunked responses via HTTPClient::writeToStream).
class Collect : public Stream {
public:
    std::vector<uint8_t> data;
    size_t write(uint8_t c) override {
        data.push_back(c);
        return 1;
    }
    size_t write(const uint8_t* b, size_t n) override {
        data.insert(data.end(), b, b + n);
        return n;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
};

bool fetch(const uint8_t* frame, size_t n, std::vector<uint8_t>& body, std::string& why) {
    HTTPClient http;
    http.setTimeout(kTimeoutMs);
    http.setConnectTimeout(kTimeoutMs);
    if (!http.begin(starlink::kEndpoint)) return why = "bad endpoint", false;
    http.addHeader("Content-Type", "application/grpc-web+proto");
    http.addHeader("X-Grpc-Web", "1");
    int code = http.POST(const_cast<uint8_t*>(frame), n);
    if (code != 200) {
        why = "HTTP " + std::to_string(code);
        http.end();
        return false;
    }
    Collect out;
    out.data.reserve(http.getSize() > 0 ? size_t(http.getSize()) : 1024);
    http.writeToStream(&out);
    http.end();
    body.swap(out.data);
    return true;
}

/// Reads status (and history when due) and stores the summary. Returns an error, or "".
std::string read(bool forceHistory) {
    std::vector<uint8_t> body;
    std::string why;
    if (!fetch(starlink::kStatusRequest, sizeof starlink::kStatusRequest, body, why)) return "status: " + why;
    starlink::Status s;
    if (!starlink::decodeStatus(body.data(), body.size(), s, &why)) return "status: " + why;
    lastStatus = nowMs();

    if (forceHistory || !haveHistory || nowMs() - lastHistory >= kHistoryEvery) {
        // A failed history read keeps the previous one; the status alone still updates.
        starlink::History h;
        static bool failing = false;  // logged when it starts and when it clears
        if (fetch(starlink::kHistoryRequest, sizeof starlink::kHistoryRequest, body, why) &&
            starlink::decodeHistory(body.data(), body.size(), h, &why)) {
            history = std::move(h);
            haveHistory = true;
            lastHistory = nowMs();
            if (failing) log::info("dish: its watts and dropouts can be read again");
            failing = false;
        } else if (!failing) {
            failing = true;
            log::warn("dish: can't read its watts and dropouts: %s", why.c_str());
        }
    }
    auto sum = starlink::summary(s, haveHistory ? &history : nullptr);
    std::lock_guard<std::mutex> lock(stateMu);
    state.dish = sum;
    state.dishAt = nowMs();
    state.dishWattsAt = haveHistory ? lastHistory : 0;
    state.dishLost = false;
    return "";
}

/// The dish is off or unreachable: every screen says so. Forget its old history (it may have rebooted).
void lose() {
    haveHistory = false;
    std::lock_guard<std::mutex> lock(stateMu);
    state.dish.reset();
    state.dishAt = state.dishWattsAt = 0;
    state.dishLost = true;
}
}  // namespace

void run() {
    static int failed = 0;
    const bool now = asked.exchange(false);
    if (!net::connected()) {
        if (now) console.printf("dish: off Wi-Fi\n");
        // Off the van Wi-Fi. Read both as soon as the hub is back.
        lastStatus = 0;
        failed = 0;
        if (net::answered()) lose();  // just started and still looking: not known yet, so a dash and not "Offline"
        return;
    }
    if (!now && lastStatus && nowMs() - lastStatus < (watching() ? kStatusEveryLive : kStatusEvery)) return;
    std::string err = read(now);
    static std::string lastErr;  // logged when it starts or changes, and when it clears: not every minute
    if (!err.empty()) {
        lastStatus = nowMs();       // try again next minute
        if (++failed >= 2) lose();  // one missed answer isn't a lost dish
        if (err != lastErr) log::warn("dish: %s", err.c_str());
        else console.printf("dish: %s\n", err.c_str());
    } else {
        failed = 0;
        if (!lastErr.empty()) log::info("dish: reachable again");
    }
    lastErr = err;
    if (now && err.empty()) console.printf("dish: %s\n", describe().c_str());
}

std::string describe() {
    std::lock_guard<std::mutex> lock(stateMu);
    if (!state.dish) return "no reading";
    const auto& d = *state.dish;
    char buf[200];
    int n = snprintf(buf, sizeof buf, "%s  %.0f ms  %.1f %% up  loss %.2f %%  %.0f W now (avg %.0f)  up %.1f h",
                     starlink::stateName(d.state), d.latencyMs.value_or(NAN), d.upFraction.value_or(NAN) * 100,
                     d.packetLoss.value_or(NAN) * 100, d.powerNowW.value_or(NAN), d.powerAvgW.value_or(NAN),
                     d.dishUptimeS / 3600);
    std::string out(buf, size_t(n));
    for (const auto& x : d.dropouts) {
        snprintf(buf, sizeof buf, "  · %s %d× %.0f s", x.cause.c_str(), x.count, x.seconds);
        out += buf;
    }
    if (!d.alert.empty()) out += "  ⚠ " + d.alert;
    return out;
}

void askNow() { asked = true; }

}  // namespace hub::dish
