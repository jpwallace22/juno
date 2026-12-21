#include "keep.h"

#include <esp_attr.h>

#include "clock.h"
#include "kept.h"
#include "log.h"
#include "settings.h"
#include "uptime.h"

namespace hub::keep {

namespace {
constexpr uint32_t kBootMagic = 0x424F4F31;  // "BOO1"
RTC_NOINIT_ATTR KeptBoot boot;               // the fail-safe count: survives a restart, not a power cut
KeepVerdict verdict = KeepVerdict::fresh;
int64_t lastBoot = -1;
bool settledDone = false;
}  // namespace

int64_t begin(bool powerCut, bool unplanned) {
    lastBoot = clock::lastBootS();
    verdict = keepAtBoot(boot, kBootMagic, settings::keep(), powerCut, unplanned, lastBoot);
    if (verdict != KeepVerdict::restore) return -1;
    clock::restore();
    return lastBoot;
}

void logDecision() {
    if (verdict == KeepVerdict::restore)
        log::info("keep: restored the history, log and clock (the last boot ran %lld s)", (long long)lastBoot);
    else if (verdict == KeepVerdict::failSafe || verdict == KeepVerdict::implausible)
        log::warn("keep: %s", keepVerdictText(verdict));
    else
        log::info("keep: %s", keepVerdictText(verdict));
}

void poll() {
    clock::keep();
    if (!settledDone && nowMs() >= Millis(kSettleS) * kSecond) {
        settledDone = true;
        keepSettled(boot, kBootMagic);
    }
}

}  // namespace hub::keep
