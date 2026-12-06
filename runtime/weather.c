// Test hook (test_hooks.h, docs/testing.md): pin the weather, so picture tests see the same sky on every boot.
//
//   XCX_WEATHER=N        every weather change the game makes applies row N of the continent's weather table instead
//                        (default unset: the game's own). Read at start.
//   XCX_WEATHER=clear    the clear row, CLEAR_ROW below
//   XCX_WEATHER=game     the game's own weather, but log its changes
//   plan line "weather N|clear|game"   the same from that point of a test plan (XCX_WEATHER must have armed the set;
//                        without it the line is logged as needing the key)
//
// Every weather roll goes through one function, main+0xe2964 (the weather manager, a row id), at load and on every
// later roll. Set "weather" (recomp/patches-upd.txt) makes it store the row it was asked for and the manager on the
// patch page, take the row at page +0x130 instead (0: the asked-for row), and, past the function's own checks of the
// row against the continent's table, store the row the table accepted. Each present, weather_frame logs what it sees:
//
//   [host] weather: applied row 1 (the game asked for row 4) at world 7.3 s, manager 0x...
//
// "applied" is the row the table accepted: the function may still leave the weather as it is when the same kind is
// already showing. A roll the function's table checks skip (no table yet, or a row outside it, such as a pinned row
// the continent's table lacks) is never accepted; every 5 s weather_frame reports when fewer rolls were accepted than
// asked for:
//
//   [host] weather: 14 roll(s) asked for in the last 5 s, 0 accepted (pinned row 64; skipped by the table checks)
//
// The same accepted row again within 5 s is counted, not logged line by line. Two rolls within one frame count as one.
// The same id means different weather on each continent; row 1 is clear in Primordia, and 1..64 is a bound on the value
// only. One path, main+0xe4110, applies weather without this function (not traced): neither pinned nor logged.
#include "host.h"
#include "platform/platform.h"
#include "test_hooks.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    WEATHER_ROW_PAGE = 0x130,        // the pinned row, 0 none (we write, the first site reads)
    WEATHER_ASKED_PAGE = 0x134,      // the row the game asked for (the first site writes, we read and clear)
    WEATHER_MANAGER_PAGE = 0x138,    // the weather manager, 8 bytes (the first site)
    WEATHER_ACCEPTED_PAGE = 0x140,   // the row the table accepted (the second site writes, we read and clear)
    CLEAR_ROW = 1,
    MAX_ROW = 64,
};
_Static_assert(WEATHER_ACCEPTED_PAGE >= WEATHER_MANAGER_PAGE + 8, "the accepted row must not overlap the manager");
_Static_assert(WEATHER_ACCEPTED_PAGE + 4 <= 0x144, "the weather slots end at +0x144");

// The row applied in place of the game's (0: the game's own) lives on the patch page, where the site reads it: one
// copy, written by the plan line (the present's thread) and read by the frame work (guest render thread).
static uint32_t pinned(void) {
    return __atomic_load_n((uint32_t *)((uint8_t *)rt_patch_page() + WEATHER_ROW_PAGE), __ATOMIC_ACQUIRE);
}

// "N", "clear" or "game" -> the row (0 = the game's own); -1 when it is none of them.
static long parse_row(const char *v) {
    if (!strcmp(v, "clear")) return CLEAR_ROW;
    if (!strcmp(v, "game")) return 0;
    long row = 0;
    for (const char *p = v; *p; p++) {   // digits only (no sign, no blanks), at most 2
        if (*p < '0' || *p > '9' || p - v >= 2) return -1;
        row = row * 10 + (*p - '0');
    }
    return row >= 1 && row <= MAX_ROW ? row : -1;
}

static void pin(uint32_t row) {
    __atomic_store_n((uint32_t *)((uint8_t *)rt_patch_page() + WEATHER_ROW_PAGE), row, __ATOMIC_RELEASE);
}

// A slot's value, cleared; 0 without one. A load first: the page's cache line also holds slots the guest's patched code
// reads every frame, and an exchange every frame would pull it away from them.
static uint32_t take(uint8_t *page, unsigned off) {
    uint32_t *slot = (uint32_t *)(page + off);
    return __atomic_load_n(slot, __ATOMIC_RELAXED) ? __atomic_exchange_n(slot, 0u, __ATOMIC_ACQ_REL) : 0;
}

// After every present: an accepted row is logged (the same row again within 5 s only counted); asked and accepted rolls
// are counted, and every 5 s a shortfall of two or more is reported. Counts, not pairs: the guest thread runs both
// sites in one call, which may straddle our two reads, so one ask can land in a window before its acceptance.
static void weather_frame(uint64_t frame) {
    (void)frame;
    static uint32_t last_asked, last_row, repeats, asked_n, accepted_n;
    static uint64_t row_ns, window_ns;
    uint8_t *page = rt_patch_page();
    uint64_t ns = plat_now_ns();
    uint32_t accepted = take(page, WEATHER_ACCEPTED_PAGE), asked = take(page, WEATHER_ASKED_PAGE);
    if (asked) last_asked = asked, asked_n++;
    if (accepted) accepted_n++;
    if (!window_ns) window_ns = ns;
    if (repeats && ns - row_ns >= 5000000000ull) {   // flush the count even when no new change comes
        rt_log("weather: row %u applied %u more time(s) in the last %.0f s", last_row, repeats, (ns - row_ns) / 1e9);
        repeats = 0, row_ns = ns;
    }
    if (ns - window_ns >= 5000000000ull) {
        if (asked_n > accepted_n + 1) {
            uint32_t pin_now = pinned();
            char pin_text[32];
            if (pin_now) snprintf(pin_text, sizeof pin_text, "pinned row %u", pin_now);
            else snprintf(pin_text, sizeof pin_text, "no row pinned");
            rt_log("weather: %u roll(s) asked for in the last 5 s, %u accepted (%s; skipped by the table checks: no "
                   "table yet, or a row outside it)", asked_n, accepted_n, pin_text);
        }
        asked_n = accepted_n = 0, window_ns = ns;
    }
    if (!accepted) return;
    if (accepted == last_row && ns - row_ns < 5000000000ull) {
        repeats++;
        return;
    }
    if (repeats) rt_log("weather: row %u applied %u more time(s) since", last_row, repeats);
    uint64_t manager = __atomic_load_n((uint64_t *)(page + WEATHER_MANAGER_PAGE), __ATOMIC_ACQUIRE);
    int64_t us = frame_step_world_us();
    double w = us < 0 ? -1.0 : us / 1e6;   // the run's clock (from the first presented frame)
    uint32_t pin_row = pinned();
    if (pin_row && last_asked)
        rt_log("weather: applied row %u (the game asked for row %u) at world %.1f s, manager %#llx", accepted, last_asked,
               w, (unsigned long long)manager);
    else
        rt_log("weather: applied row %u (the game's own) at world %.1f s, manager %#llx", accepted, w,
               (unsigned long long)manager);
    last_row = accepted, repeats = 0, row_ns = ns;
}

// Plan line "weather N|clear|game": the next weather change applies that row. The game rolls the weather when the
// player changes area or the hour turns, so the line takes effect then, not at once.
static int armed;   // XCX_WEATHER armed the patch set: only then does a plan line have something to change

static int weather_line(const char *args, uint64_t frame) {
    (void)frame;
    if (!armed) {   // known, so a plan without the key doesn't read as a typo ("not understood")
        rt_log("weather: plan line \"weather %s\" ignored: it needs XCX_WEATHER to have armed the weather "
               "patch (see the start-up \"weather:\" line)", args);
        return 0;
    }
    long row = parse_row(args);
    if (row < 0) rt_log("weather: plan line \"weather %s\": give a row 1..%d, clear or game", args, MAX_ROW);
    else {
        pin((uint32_t)row);
        if (row) rt_log("weather: plan line: from the next change, row %ld", row);
        else rt_log("weather: plan line: from the next change, the game's own");
    }
    return 0;
}

// boot.c, after rt_patches_init, behind TEST_HOOKS_ON().
void test_weather_init(void) {
    test_plan_op("weather", weather_line);
    if (!test_key_set("XCX_WEATHER")) return;
    const char *v = test_key("XCX_WEATHER");
    int set = rt_patch_set("weather");
    if (set < 0 || !rt_patch_page()) {
        rt_log("weather: XCX_WEATHER=%s ignored: this build has no weather patch", v);
        return;
    }
    long row = parse_row(v);
    if (row < 0) {
        rt_log("weather: XCX_WEATHER=%s ignored: give a row 1..%d, clear or game", v, MAX_ROW);
        return;
    }
    __atomic_store_n((uint32_t *)((uint8_t *)rt_patch_page() + WEATHER_ASKED_PAGE), 0u, __ATOMIC_RELAXED);
    __atomic_store_n((uint32_t *)((uint8_t *)rt_patch_page() + WEATHER_ACCEPTED_PAGE), 0u, __ATOMIC_RELAXED);
    pin((uint32_t)row);
    rt_patch_switch(set, 1);
    armed = 1;
    test_hooks_on_frame(weather_frame);
    if (row)
        rt_log("weather: pinned to row %ld%s (XCX_WEATHER=%s); each change logs \"weather: applied row\"", row,
               row == CLEAR_ROW ? " (clear in Primordia)" : "", v);
    else
        rt_log("weather: the game's own, changes logged (XCX_WEATHER=game)");
}
