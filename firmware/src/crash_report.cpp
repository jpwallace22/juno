#include "crash_report.h"

#include <esp_core_dump.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#include "log.h"

namespace hub::crashreport {

namespace {
struct Report {
    bool ok = false;
    std::string reason, task, firmware;
    std::vector<unsigned long> calls;  // the backtrace, innermost first
    unsigned long pc = 0, vaddr = 0;
    bool corrupted = false;
};

Report read() {
    Report r;
    if (esp_core_dump_image_check() != ESP_OK) return r;  // none, or not whole
    esp_core_dump_summary_t s;
    if (esp_core_dump_get_summary(&s) != ESP_OK) return r;
    r.ok = true;
    char reason[96] = "";
    if (esp_core_dump_get_panic_reason(reason, sizeof reason) == ESP_OK) r.reason = reason;
    // Its first sentence: a watchdog's reason goes on to list the tasks over several lines.
    if (const size_t end = r.reason.find_first_of(".\n:"); end != std::string::npos) r.reason.resize(end);
    while (!r.reason.empty() && r.reason.back() == ' ') r.reason.pop_back();
    if (r.reason.empty()) r.reason = "unknown";
    r.task = s.exc_task;
    r.firmware = reinterpret_cast<const char*>(s.app_elf_sha256);
    r.pc = s.exc_pc;
    r.vaddr = s.ex_info.exc_vaddr;
    r.corrupted = s.exc_bt_info.corrupted;
    for (uint32_t i = 0; i < s.exc_bt_info.depth && i < 16; i++) r.calls.push_back(s.exc_bt_info.bt[i]);
    return r;
}

/// Addresses `from` to `to` (exclusive), space separated.
std::string addresses(const Report& r, size_t from, size_t to) {
    std::string out;
    char a[12];
    for (size_t i = from; i < to && i < r.calls.size(); i++) {
        snprintf(a, sizeof a, "%s0x%08lx", out.empty() ? "" : " ", r.calls[i]);
        out += a;
    }
    return out;
}

std::string head(const Report& r) {
    char buf[200];
    snprintf(buf, sizeof buf, "%s in %s at 0x%08lx (address 0x%08lx), firmware %s", r.reason.c_str(), r.task.c_str(),
             r.pc, r.vaddr, r.firmware.c_str());
    return buf;
}
}  // namespace

std::string begin(bool crashed) {
    if (!crashed) return "";
    const Report r = read();
    if (!r.ok) {
        log::warn("crash report: none in flash");
        return "";
    }
    // One line for what and where, then the calls, 8 to a line (a log line holds 150 characters).
    log::error("crash report: %s", head(r).c_str());
    for (size_t i = 0; i < r.calls.size(); i += 8)
        log::error("crash report calls%s: %s", r.corrupted ? " (stack damaged)" : "", addresses(r, i, i + 8).c_str());
    return r.reason + " in " + r.task;
}

std::string describe() {
    const Report r = read();
    if (!r.ok) return "no crash report in flash";
    return head(r) + "\n  calls" + (r.corrupted ? " (stack damaged)" : "") + ": " + addresses(r, 0, r.calls.size());
}

}  // namespace hub::crashreport
