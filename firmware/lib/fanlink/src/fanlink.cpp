#include "fanlink.h"

#include <algorithm>
#include <iterator>

namespace fanlink {

namespace {
constexpr uint8_t kHeader[] = {0xFF, 0xFF, 'J', 'F', 1};
constexpr size_t kReportSize = kBroadcastSize - sizeof kHeader;
enum : uint8_t { kTellReport = 1, kTellResult = 2, kTellNote = 3 };
constexpr size_t kNoteSize = 10;

template <typename T>
void put(uint8_t*& to, T v) {
    for (size_t i = 0; i < sizeof v; i++) *to++ = uint8_t(uint32_t(v) >> (8 * i));
}
template <typename T>
T get(const uint8_t*& from) {
    uint32_t v = 0;
    for (size_t i = 0; i < sizeof(T); i++) v |= uint32_t(*from++) << (8 * i);
    return T(v);
}

void putReport(uint8_t* to, const Report& r) {
    put(to, r.millivolts), put(to, uint16_t(r.shunt)), put(to, r.boot), put(to, r.lastPress);
    *to = uint8_t(r.autoLight | r.powerCut << 1 | r.sensor << 2 | r.wifi << 3 | r.trial << 4 | r.peak << 5);
}
/// Nothing for a report without its boot number: the board hasn't measured yet.
std::optional<Report> getReport(const uint8_t* from) {
    Report r;
    r.millivolts = get<uint16_t>(from), r.shunt = int16_t(get<uint16_t>(from));
    r.boot = get<uint32_t>(from), r.lastPress = get<uint32_t>(from);
    r.autoLight = *from & 1, r.powerCut = *from & 2, r.sensor = *from & 4;
    r.wifi = *from & 8, r.trial = *from & 16, r.peak = uint8_t(*from >> 5);
    if (!r.boot) return std::nullopt;
    return r;
}
}  // namespace

constexpr int kPeakStep = 800;  // of 2.5 µV

uint8_t peakStep(int shunt) { return uint8_t(1 + std::clamp(shunt / kPeakStep, 0, 6)); }
std::optional<int> peakShunt(uint8_t step) {
    if (!step) return std::nullopt;
    return (step - 1) * kPeakStep;
}

Broadcast broadcast(const Report& r) {
    Broadcast b;
    std::copy(std::begin(kHeader), std::end(kHeader), b.begin());
    putReport(b.data() + sizeof kHeader, r);
    return b;
}

std::optional<Report> readBroadcast(const uint8_t* d, size_t n) {
    if (n != kBroadcastSize || !std::equal(std::begin(kHeader), std::end(kHeader), d)) return std::nullopt;
    return getReport(d + sizeof kHeader);
}

Bytes write(const Ask& a) {
    Bytes b;
    uint8_t* to = b.d.data();
    *to++ = uint8_t(a.kind);
    switch (a.kind) {
        case Ask::Kind::hello: to = std::copy(a.secret.begin(), a.secret.end(), to); break;
        case Ask::Kind::press: put(to, a.number), put(to, a.button); break;
        case Ask::Kind::timing:
            put(to, a.tap), put(to, a.power), put(to, a.hold), put(to, a.gap);
            if (a.step || a.stepGap) put(to, a.step), put(to, a.stepGap);  // an older board can't read it with these
            break;
        case Ask::Kind::update: break;
    }
    b.n = size_t(to - b.d.data());
    return b;
}

std::optional<Ask> readAsk(const uint8_t* d, size_t n) {
    if (!n) return std::nullopt;
    Ask a;
    a.kind = Ask::Kind(*d++);
    switch (a.kind) {
        case Ask::Kind::hello:
            if (n != 17) return std::nullopt;
            std::copy(d, d + 16, a.secret.begin());
            return a;
        case Ask::Kind::press:
            if (n != 6) return std::nullopt;
            a.number = get<uint32_t>(d), a.button = *d;
            return a;
        case Ask::Kind::timing:
            if (n != 9 && n != 13) return std::nullopt;
            a.tap = get<uint16_t>(d), a.power = get<uint16_t>(d), a.hold = get<uint16_t>(d), a.gap = get<uint16_t>(d);
            if (n == 13) a.step = get<uint16_t>(d), a.stepGap = get<uint16_t>(d);
            return a;
        case Ask::Kind::update:
            if (n != 1) return std::nullopt;
            return a;
    }
    return std::nullopt;
}

Bytes write(const Tell& t) {
    Bytes b;
    if (t.report) {
        b.d[0] = kTellReport;
        putReport(b.d.data() + 1, *t.report);
        b.n = 1 + kReportSize;
    } else if (t.note) {
        uint8_t* to = b.d.data();
        *to++ = kTellNote, *to++ = uint8_t(t.note->what);
        put(to, uint32_t(t.note->value)), put(to, t.note->agoS);
        b.n = kNoteSize;
    } else {
        uint8_t* to = b.d.data();
        *to++ = kTellResult, *to++ = uint8_t(t.result);
        put(to, t.number);
        b.n = 6;
    }
    return b;
}

std::optional<Tell> readTell(const uint8_t* d, size_t n) {
    Tell t;
    if (n == 1 + kReportSize && d[0] == kTellReport) {
        t.report = getReport(d + 1);
        return t.report ? std::optional(t) : std::nullopt;
    }
    if (n == kNoteSize && d[0] == kTellNote) {
        Note note;
        note.what = Note::What(d[1]);
        d += 2;
        note.value = int32_t(get<uint32_t>(d)), note.agoS = get<uint32_t>(d);
        t.note = note;
        return t;
    }
    if (n != 6 || d[0] != kTellResult || d[1] > uint8_t(Result::unreadable)) return std::nullopt;
    t.result = Result(d[1]);
    d += 2;
    t.number = get<uint32_t>(d);
    return t;
}

std::string text(const Note& n) {
    const std::string v = std::to_string(n.value);
    switch (n.what) {
        case Note::What::started: {
            constexpr const char* kWhy[] = {"power on", "software", "crash", "brownout", "watchdog"};
            const bool known = n.value >= 0 && size_t(n.value) < std::size(kWhy);
            return std::string("started, reset: ") + (known ? kWhy[n.value] : "other");
        }
        case Note::What::sensorLost: return "its power sensor stopped answering";
        case Note::What::sensorBack: return "its power sensor answers again";
        case Note::What::broadcastStopped: return "its broadcast had stopped by itself; started again";
        case Note::What::hungUp: return "hung up on someone who didn't sign in";
        case Note::What::noWifi: return "asked for an update, but it doesn't see the van Wi-Fi (" + v + " networks)";
        case Note::What::updateFailed: return "update failed (" + v + ")";
        case Note::What::provedGood: return "new firmware kept";
        case Note::What::lost: return v + " earlier notes lost";
    }
    return "note " + std::to_string(int(n.what)) + " (" + v + ")";  // from a newer board
}

bool warns(const Note& n) {
    if (n.what == Note::What::started) return n.value > int32_t(Restart::software);
    return n.what != Note::What::sensorBack && n.what != Note::What::provedGood;
}

std::optional<std::array<uint8_t, 16>> secretFrom(const char* hex) {
    std::array<uint8_t, 16> out{};
    for (int i = 0; i < 32; i++) {
        const char c = hex[i];  // a short one stops at its end: the 0 isn't a digit
        const int v = c >= '0' && c <= '9'                     ? c - '0'
                      : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10
                                                               : -1;
        if (v < 0) return std::nullopt;
        out[i / 2] = uint8_t(out[i / 2] << 4 | v);
    }
    if (hex[32]) return std::nullopt;
    return out;
}

}  // namespace fanlink
