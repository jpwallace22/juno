#include "data_usage.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <freertos/idf_additions.h>

#include <ctime>
#include <mutex>
#include <vector>

#include "clock.h"
#include "log.h"
#include "server_roots.h"
#include "starlink_account.h"
#include "state.h"
#include "uptime.h"

namespace hub::usage {

namespace {
constexpr uint32_t kStack = 16 * 1024;  // in PSRAM: internal RAM is the scarce one
constexpr uint32_t kLookEveryMs = 5000;
constexpr int32_t kTimeoutMs = 10'000;
constexpr size_t kLongest = 8 * 1024 - 64;  // a sign-in, in its slot

TaskHandle_t taskHandle = nullptr;
std::mutex mu;  // everything down to `line`
std::string cookies;
uint32_t signInNumber = 0;  // goes up with each new one, so an answer about the last one isn't taken for it
std::string toSave;         // a newer one from Starlink, for the main loop to write
Asking asking;

std::optional<Line> line;  // the task's own: which account to ask about
std::string lastError;

/// Starlink's answers are read into PSRAM.
struct Psram : ArduinoJson::Allocator {
    void* allocate(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }
    void deallocate(void* p) override { heap_caps_free(p); }
    void* reallocate(void* p, size_t n) override { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM); }
} psram;

// ---- The sign-in in flash: the partition nothing else uses, as it doesn't belong in the settings (they go to the server
// and the phone). Two slots, written in turn, so a power cut while saving leaves the one before.

struct Slot {
    uint32_t magic, number, length, crc;
};
constexpr uint32_t kMagic = 0x4A53494E;
constexpr size_t kSlotSize = 8 * 1024;
uint32_t savedNumber = 0;

const esp_partition_t* partition() {
    static const esp_partition_t* p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
    return p;
}

std::string load() {
    std::string best;
    for (size_t i = 0; partition() && i < 2; i++) {
        Slot s{};
        if (esp_partition_read(partition(), i * kSlotSize, &s, sizeof s) != ESP_OK || s.magic != kMagic || !s.length ||
            s.length > kLongest || s.number <= savedNumber)
            continue;
        std::string text(s.length, '\0');
        if (esp_partition_read(partition(), i * kSlotSize + sizeof s, text.data(), s.length) != ESP_OK ||
            esp_rom_crc32_le(0, reinterpret_cast<const uint8_t*>(text.data()), s.length) != s.crc)
            continue;
        best.swap(text), savedNumber = s.number;
    }
    return best;
}

/// From the main loop only: a task whose stack is in PSRAM must not write flash.
bool save(const std::string& text) {
    if (!partition() || text.empty() || text.size() > kLongest) return false;
    const Slot s{kMagic, savedNumber + 1, uint32_t(text.size()),
                 esp_rom_crc32_le(0, reinterpret_cast<const uint8_t*>(text.data()), text.size())};
    const size_t at = (s.number % 2) * kSlotSize;
    if (esp_partition_erase_range(partition(), at, kSlotSize) != ESP_OK ||
        esp_partition_write(partition(), at + sizeof s, text.data(), text.size()) != ESP_OK ||
        esp_partition_write(partition(), at, &s, sizeof s) != ESP_OK)  // last: it makes the slot count
        return false;
    savedNumber = s.number;
    return true;
}

// ---- Asking. The sign-in goes only to www.starlink.com, for 15 minutes of access; that goes to api.starlink.com.

class Collect : public Stream {
public:
    std::string data;
    size_t write(uint8_t c) override { return data += char(c), 1; }
    size_t write(const uint8_t* b, size_t n) override { return data.append(reinterpret_cast<const char*>(b), n), n; }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
};

int get(const std::string& url, const char* header, const std::string& value, std::string& body,
        CookieJar* sent = nullptr) {
    NetworkClientSecure tls;
    tls.setCACert(SERVER_ROOT_CAS);
    tls.setHandshakeTimeout(kTimeoutMs / 1000);
    HTTPClient http;
    http.setConnectTimeout(kTimeoutMs);
    http.setTimeout(kTimeoutMs);
    http.setReuse(false);
    http.setUserAgent("JunoHub/1.0");
    if (sent) http.setCookieJar(sent);
    if (!http.begin(tls, url.c_str())) return -1;
    http.addHeader("Accept", "application/json");
    http.addHeader(header, value.c_str());
    const int code = http.GET();
    if (code == 200) {
        Collect out;
        out.data.reserve(8 * 1024);  // this size comes from PSRAM
        http.writeToStream(&out);
        body.swap(out.data);
    }
    http.end();
    return code;
}

enum class Answer { got, failed, refused };

Answer ask(const std::string& signedIn, Month& month, std::string& newer, std::string& why) {
    std::string body;
    CookieJar sent;
    int code = get("https://www.starlink.com/api/auth/auth/refresh-token", "Cookie", signedIn, body, &sent);
    if (code == 401) return Answer::refused;
    if (code != 200) return why = "sign-in: HTTP " + std::to_string(code), Answer::failed;
    const std::string access = readAccess(body);
    if (access.empty()) return why = "sign-in: no access in the answer", Answer::failed;
    std::vector<std::pair<std::string, std::string>> named;
    for (const auto& c : sent) named.emplace_back(c.name.c_str(), c.value.c_str());
    newer = replacement(named);

    const std::string api = "https://api.starlink.com", bearer = "Bearer " + access;
    if (!line) {
        code = get(api + "/webagg/v2/accounts/service-lines", "Authorization", bearer, body);
        if (code != 200) return why = "service lines: HTTP " + std::to_string(code), Answer::failed;
        line = readLine(body, &psram);
        if (!line) return why = "service lines: none in the answer", Answer::failed;
    }
    code =
        get(api + "/telemetryagg/v1/data-usage/account/" + line->account + "/service-line/" + line->line + "/annotated",
            "Authorization", bearer, body);
    if (code != 200) {
        line.reset();  // it may have changed: look it up again next time
        return why = "usage: HTTP " + std::to_string(code), Answer::failed;
    }
    const auto m = readMonth(body, time(nullptr), why, &psram);
    if (!m) return why = "usage: " + why, Answer::failed;
    month = *m;
    return Answer::got;
}

/// One look: is it time, and is there anything to ask with?
void look() {
    if (!clock::synced()) return;
    bool online;
    {
        std::lock_guard<std::mutex> lock(stateMu);
        online = state.dish && state.dish->state == juno::starlink::State::online;
        if (state.usage && time(nullptr) >= state.usage->endsAt) {  // last month's figure isn't this month's
            state.usage.reset(), state.usageAt = 0;
            std::lock_guard<std::mutex> l(mu);
            if (!asking.ended()) asking.atOnce();
        }
    }
    std::string signedIn;
    uint32_t number;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (cookies.empty() || !asking.due(nowMs(), online)) return;
        signedIn = cookies, number = signInNumber;
    }
    Month month;
    std::string newer, why;
    const Answer a = ask(signedIn, month, newer, why);

    bool ended, wasEnded;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (number != signInNumber) return;  // a new sign-in meanwhile: this was about the old one
        wasEnded = asking.ended();
        if (a == Answer::got) asking.answered(nowMs());
        else if (a == Answer::failed) asking.failed(nowMs());
        else asking.refused(nowMs());
        ended = asking.ended();
        if (!newer.empty() && newer != cookies) cookies = toSave = newer;
    }
    {
        std::lock_guard<std::mutex> lock(stateMu);
        if (a == Answer::got) state.usage = month, state.usageAt = nowMs();
        state.signInEnded = ended;
    }
    // Once, when it starts and when it clears; never what was sent or who to.
    if (a == Answer::refused) why = "Starlink refused the sign-in";
    if (ended && !wasEnded) log::warn("usage: the Starlink sign-in has expired");
    else if (!why.empty() && why != lastError) log::warn("usage: %s", why.c_str());
    else if (a == Answer::got && !lastError.empty()) log::info("usage: Starlink answers again");
    lastError = why;
}

void task(void*) {
    while (true) {
        look();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kLookEveryMs));
    }
}
}  // namespace

void begin() {
    {
        std::lock_guard<std::mutex> lock(mu);
        cookies = load();
    }
    // Behind everything else (priority 0): the encryption is work, and a press or the screen comes first.
    if (xTaskCreatePinnedToCoreWithCaps(task, "usage", kStack, nullptr, 0, &taskHandle, 1,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)
        log::error("usage: couldn't start");
}

void poll() {
    std::string text;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (toSave.empty()) return;
        text.swap(toSave);
    }
    if (save(text)) log::info("usage: Starlink extended the sign-in");
    else log::error("usage: couldn't save the extended sign-in");
}

void askNow() {
    {
        std::lock_guard<std::mutex> lock(mu);
        if (!asking.ended()) asking.atOnce();
    }
    if (taskHandle) xTaskNotifyGive(taskHandle);
}

std::string signIn(const std::string& text) {
    const std::string kept = signInFrom(text);
    if (kept.empty()) return "not a whole Starlink sign-in; nothing changed";
    if (!save(kept)) return log::error("usage: couldn't save the sign-in"), "couldn't save it; nothing changed";
    {
        std::lock_guard<std::mutex> lock(mu);
        cookies = kept, toSave.clear(), signInNumber++;
        asking.signedIn();
    }
    log::info("usage: new Starlink sign-in saved");
    if (taskHandle) xTaskNotifyGive(taskHandle);
    return "saved";
}

std::string describe() {
    char buf[160];
    std::string out;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (cookies.empty()) return "no Starlink sign-in";
    }
    {
        std::lock_guard<std::mutex> lock(stateMu);
        if (state.usage) {
            snprintf(buf, sizeof buf, "%.1f of %.0f GB since %s, %llds ago", state.usage->gb, state.usage->limitGB,
                     state.usage->from.c_str(), (long long)ageS(state.usageAt, nowMs()));
            out = buf;
        } else {
            out = "no answer yet";
        }
        if (state.signInEnded) out += ", sign-in expired";
    }
    snprintf(buf, sizeof buf, " (task stack free %u B)",
             taskHandle ? unsigned(uxTaskGetStackHighWaterMark(taskHandle)) : 0u);
    return out + buf;
}

}  // namespace hub::usage
