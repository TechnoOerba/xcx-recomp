// Test hook (test_hooks.h, docs/testing.md): set the game's time of day, for tests that need a given light or a given
// crowd. How long a game day lasts is the Game tab's Day length (day_length.c, XCX_DAY_LENGTH); day_length.h has the
// clock's layout.
//
//   XCX_TIME_OF_DAY=HH:MM      set the clock to this time (default off). Forward only: an earlier time is the next
//                              day's, as the game's own Change Time does
//   XCX_TIME_OF_DAY_AT=S       ... at this many seconds of the run's clock (frame_step_world_us: from the first
//                              presented frame, the title screen included; default 2), and not before the clock can
//                              be used (see below), which is some seconds after the save loaded
//   XCX_TIME_OF_DAY_THEN=HH:MM@S,...   further jumps, each at S seconds of the run's clock (at most 8): a test can skip
//                              the hours where nothing changes (dawn, then jump to the evening)
//   XCX_TIME_OF_DAY_LOG=S      log "tod: w=<s> r=<real s> now HH:MM" every S seconds, from 0.5 (default off)
//   plan line "time HH:MM"     set the clock from a test plan (forward only); the plan goes on once the set holds and
//                              the light followed (LIGHT_NS after the write), so a picture after it shows the new light
//
// When the clock can be used is Day length's call (rt_day_length_hours: game build 2.0.0, a save loaded, the clock
// running and read as a clock once). On another build the keys only log; a clock Day length gives up on later is
// logged once and the sets still asked for are dropped. On top of that a
// set is written only while the game's clock update runs (its stamp moved in the last half second: it stores the time
// now there every frame, and stops on the title screen and during loads), as day_length.c's clock_runs also asks.
//
// A set writes the packed game time (+0x2C, by compare-and-swap, so a minute the game adds meanwhile is never undone
// into a day back) and the float to match it. It holds once the game's update ran after the write (the stamp moved)
// and the packed time reads the asked minute or the one after: logged "tod: set 06:10 -> 18:30: clock reads 18:30".
// The update recomputes the time period from the packed time; the light follows at its next whole-second tick. A set
// that doesn't hold (the update undid it, or a load overwrote it) is written again, for up to 10 s, then logged
// MISSED. Jumps are set one at a time, the one with the earliest due moment first, whatever order the key lists them in.
#include "day_length.h"
#include "host.h"
#include "platform/platform.h"
#include "test_hooks.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { THEN_MAX = 8 };
static const uint64_t RUNS_NS = 500000000ull;             // the update runs: its stamp moved this recently
static const uint64_t RETRY_NS = 10000000000ull;          // a set is written again for this long, then MISSED
static const uint64_t LINE_WAIT_NS = 120000000000ull;     // the plan's time line waits at most this long
// The light follows the clock about a second after a set (the update's next whole-second tick): a plan line goes on
// this long after the write at the earliest, so its next picture shows the new light.
static const uint64_t LIGHT_NS = 1500000000ull;

// The jumps from the keys, parsed at start-up: [0] is XCX_TIME_OF_DAY, then XCX_TIME_OF_DAY_THEN's, in key order.
static struct { int min; double at; int done; } jumps[1 + THEN_MAX];
static int njumps;
static double log_every;           // XCX_TIME_OF_DAY_LOG, 0 off
static double last_log = -1e9;
static uint64_t stamp_seen, stamp_moved_ns;   // the update's stamp, and when it last moved
// The set in flight: the minute, the clock before it, the plan line's generation (0: a key's jump), the stamp at the
// last write, when it was first and last written.
static struct { int on, min, held_min; unsigned gen; double before; uint64_t stamp, first_ns, at_ns, held_ns; } pending;
// The plan line (time_line, on the present's thread) and the frame work (guest render thread) share these, atomically:
static int line_min = -1;                  // the minute of the newest "time" line
static unsigned line_asked, line_done;     // its generation, and the newest generation finished (set, or withdrawn)

static uint64_t main_base(void) {
    const RtLoaded *m = ldr_module(0);
    return m ? m->base : 0;
}

static void fmt_hm(double h, char *out, size_t n) {
    int m = (int)floor(h * 60.0 + 0.5) % 1440;
    snprintf(out, n, "%02d:%02d", m / 60, m % 60);
}

// line_done = max(line_done, gen): a set, or a withdrawn line, finishes that generation and every older one.
static void finish_gen(unsigned gen) {
    unsigned d = __atomic_load_n(&line_done, __ATOMIC_RELAXED);
    while ((int)(gen - d) > 0 && !__atomic_compare_exchange_n(&line_done, &d, gen, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {}
}

// Writes the clock forward to that minute of the day (an earlier one is tomorrow's): the packed game time, then the
// float to match it. 0 when the game's own update stored a new time between our read and our write three times over.
static int put_time(uint64_t b, int minutes) {
    uint32_t *t = (uint32_t *)(uintptr_t)(b + DL_CLOCK + DL_C_TIME);
    for (int k = 0; k < 3; k++) {
        uint32_t v = __atomic_load_n(t, __ATOMIC_ACQUIRE);
        uint64_t now = dl_unpack(v), want = now / 1440 * 1440 + (uint64_t)minutes;
        if (want < now) want += 1440;
        if (!__atomic_compare_exchange_n(t, &v, dl_pack(want, v), 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) continue;
        float f = (float)(minutes * 30.0);
        uint32_t fw;
        memcpy(&fw, &f, 4);
        __atomic_store_n((uint32_t *)(uintptr_t)(b + DL_CLOCK + DL_C_FLOAT), fw, __ATOMIC_RELEASE);
        return 1;
    }
    return 0;
}

// "HH:MM" (two digits each) as a whole -> minutes of the day, or -1.
static int parse_hm(const char *s) {
    for (int i = 0; i < 5; i++)
        if (i == 2 ? s[i] != ':' : (s[i] < '0' || s[i] > '9')) return -1;
    int hh = (s[0] - '0') * 10 + (s[1] - '0'), mm = (s[3] - '0') * 10 + (s[4] - '0');
    return s[5] || hh > 23 || mm > 59 ? -1 : hh * 60 + mm;
}

// A number of seconds, digits and an optional fraction as a whole, or -1.
static double parse_secs(const char *s) {
    if (!*s) return -1;
    for (const char *p = s; *p; p++)
        if ((*p < '0' || *p > '9') && *p != '.') return -1;
    char *end;
    double v = strtod(s, &end);
    return !*end && isfinite(v) ? v : -1;
}

// Plan line "time HH:MM": hands the minute to the frame work, then waits (returning -1, run again next frame) until
// the set finished (held, or MISSED), or LINE_WAIT_NS passed: then the line is withdrawn (logged) and the plan goes on.
static int time_line(const char *args, uint64_t frame) {
    (void)frame;
    static unsigned gen;
    static uint64_t since;
    if (!since) {
        int m = parse_hm(args);
        if (m < 0) {
            rt_log("tod: plan line \"time %s\" is not HH:MM, ignored", args);
            return 0;
        }
        if (rt_day_length_state() != 1) {
            rt_log("tod: plan line \"time %s\" ignored: no usable clock (another game build, or Day length gave up on "
                   "it)", args);
            return 0;
        }
        gen = __atomic_load_n(&line_asked, __ATOMIC_RELAXED) + 1;
        __atomic_store_n(&line_min, m, __ATOMIC_RELAXED);
        __atomic_store_n(&line_asked, gen, __ATOMIC_RELEASE);
        since = plat_now_ns();
    }
    if ((int)(__atomic_load_n(&line_done, __ATOMIC_ACQUIRE) - gen) >= 0) return since = 0, 0;
    if (plat_now_ns() - since < LINE_WAIT_NS) return -1;
    finish_gen(gen);   // withdrawn: the frame work drops it, so it never lands later in the plan
    rt_log("tod: plan line \"time %s\": not set within %llu s (the clock never ran?); withdrawn, the plan goes on",
           args, (unsigned long long)(LINE_WAIT_NS / 1000000000ull));
    since = 0;
    return 0;
}

static void tod_frame(uint64_t frame);

// boot.c, behind TEST_HOOKS_ON(): reads the keys; registers the per-frame work and the plan line.
void test_time_init(void) {
    test_plan_op("time", time_line);
    const int on = test_key_set("XCX_TIME_OF_DAY"), then = test_key_set("XCX_TIME_OF_DAY_THEN"),
              lg = test_key_set("XCX_TIME_OF_DAY_LOG");
    if (rt_day_length_state() == 0) {   // another game build: no clock address
        if (on || then || lg) rt_log("tod: this game build has no clock address; XCX_TIME_OF_DAY* ignored");
        return;
    }
    const char *e;
    double at = 2.0;
    if (test_key_set("XCX_TIME_OF_DAY_AT")) {
        e = test_key("XCX_TIME_OF_DAY_AT");
        if ((at = parse_secs(e)) < 0) rt_log("tod: XCX_TIME_OF_DAY_AT=\"%s\" is not a number of seconds; 2", e), at = 2;
    }
    njumps = 1;   // [0] is XCX_TIME_OF_DAY's, min -1 when it is not set
    jumps[0].min = -1, jumps[0].at = at;
    if (on) {
        e = test_key("XCX_TIME_OF_DAY");
        if ((jumps[0].min = parse_hm(e)) < 0) rt_log("tod: XCX_TIME_OF_DAY=\"%s\" is not HH:MM, ignored", e);
    }
    if (then) {
        e = test_key("XCX_TIME_OF_DAY_THEN");
        char b[512], *save = NULL;
        size_t len = strlen(e);
        snprintf(b, sizeof b, "%s", e);
        if (len >= sizeof b) {   // the part the cut ran through is left out, never read as a shorter value
            char *c = strrchr(b, ',');
            *(c ? c : b) = 0;
            rt_log("tod: XCX_TIME_OF_DAY_THEN is longer than %d characters; its last part and the rest ignored",
                   (int)sizeof b - 1);
        }
        for (char *t = strtok_r(b, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
            if (njumps > THEN_MAX) {
                rt_log("tod: XCX_TIME_OF_DAY_THEN has more than %d jumps; \"%s\" and the rest ignored", THEN_MAX, t);
                break;
            }
            char *a = strchr(t, '@');
            if (a) *a = 0;
            int m = parse_hm(t);
            double s = a ? parse_secs(a + 1) : -1;
            if (m < 0 || s < 0) {
                rt_log("tod: XCX_TIME_OF_DAY_THEN part \"%s%s%s\" is not HH:MM@S, ignored", t, a ? "@" : "", a ? a + 1 : "");
                continue;
            }
            jumps[njumps].min = m, jumps[njumps++].at = s;
        }
    }
    if (lg) {
        e = test_key("XCX_TIME_OF_DAY_LOG");
        if ((log_every = parse_secs(e)) < 0.5)
            rt_log("tod: XCX_TIME_OF_DAY_LOG=\"%s\" is not a number of seconds from 0.5", e), log_every = 0;
    }
    // the per-frame work only for a run that can ask for a set or the log: a key above, or a plan (its "time" lines)
    if (on || then || lg || test_key_set("XCX_MENU_TEST_CAL")) test_hooks_on_frame(tod_frame);
}

// Every present, from test_hooks_frame (after day_length.c's update, so a held clock reads its held time).
static void tod_frame(uint64_t frame) {
    (void)frame;
    uint64_t b = main_base(), ns = plat_now_ns();
    if (!b) return;
    // the update's stamp, every frame (one load), so "it runs" never rests on a first or stale sample
    uint64_t s = __atomic_load_n((uint64_t *)(uintptr_t)(b + DL_CLOCK + DL_C_STAMP), __ATOMIC_ACQUIRE);
    if (!stamp_moved_ns) stamp_seen = s, stamp_moved_ns = ns - RUNS_NS;   // not known to run until it moves
    else if (s != stamp_seen) stamp_seen = s, stamp_moved_ns = ns;
    int runs = ns - stamp_moved_ns < RUNS_NS;
    unsigned asked = __atomic_load_n(&line_asked, __ATOMIC_ACQUIRE);
    int line_waits = (int)(asked - __atomic_load_n(&line_done, __ATOMIC_ACQUIRE)) > 0;
    int due = line_waits || pending.on || log_every > 0;
    for (int i = 0; i < njumps && !due; i++) due = jumps[i].min >= 0 && !jumps[i].done;
    if (!due) return;
    if (rt_day_length_state() == 2) {   // Day length gave up on the clock: say so once, drop what was asked
        static int told;
        if (!told++) rt_log("tod: the game's clock doesn't read as one (Day length gave up on it); time sets still asked "
                            "for and the clock log stopped");
        for (int i = 0; i < njumps; i++) jumps[i].done = 1;
        if (pending.gen) finish_gen(pending.gen);
        if (line_waits) finish_gen(asked);
        pending.on = 0, log_every = 0;
        return;
    }
    double h = rt_day_length_hours();   // -1 until Day length trusts the clock
    if (h < 0) return;
    double w = frame_step_world_us() / 1e6;
    if (pending.on) {
        uint32_t t = __atomic_load_n((uint32_t *)(uintptr_t)(b + DL_CLOCK + DL_C_TIME), __ATOMIC_ACQUIRE);
        int m = (int)(dl_unpack(t) % 1440), off = (m - pending.min + 1440) % 1440;
        char a[8], want[8], got[8];
        fmt_hm(pending.before, a, sizeof a), fmt_hm(pending.min / 60.0, want, sizeof want), fmt_hm(m / 60.0, got, sizeof got);
        if (pending.gen && (int)(__atomic_load_n(&line_done, __ATOMIC_ACQUIRE) - pending.gen) >= 0) {
            if (pending.held_ns) {   // it held, and the line ran out in the light wait
                fmt_hm(pending.held_min / 60.0, got, sizeof got);
                rt_log("tod: set %s -> %s: clock reads %s (its plan line had already timed out)", a, want, got);
            } else if (off <= 1)   // the clock reads the set as the line is withdrawn: held, or written and not yet
                                   // seen by the game's update (it may still undo it, and nothing writes it again)
                rt_log("tod: set %s -> %s: clock reads %s (%s its plan line was withdrawn)", a, want, got,
                       s != pending.stamp ? "held as" : "written, not yet confirmed, when");
            else rt_log("tod: set %s -> %s dropped (its plan line was withdrawn); the clock reads %s", a, want, got);
            pending.on = 0;
            return;
        }
        if (!pending.held_ns) {
            if (s == pending.stamp) return;   // the game's update hasn't run since the write
            if (off > 1 && ns - pending.first_ns < RETRY_NS) {   // undone (the update, a load): write again while it runs
                if (runs && put_time(b, pending.min)) pending.stamp = s, pending.at_ns = ns;
                return;
            }
            if (off <= 1) pending.held_ns = ns, pending.held_min = m;   // held: the clock runs on, never written again
        }
        if (pending.held_ns && pending.gen && ns - pending.at_ns < LIGHT_NS) return;   // the light follows first
        if (pending.held_ns) fmt_hm(pending.held_min / 60.0, got, sizeof got);   // what it read when the set held
        rt_log("tod: set %s -> %s: clock reads %s%s", a, want, got,
               pending.held_ns ? "" : " (MISSED: not held within 10 s)");
        if (pending.gen) finish_gen(pending.gen);
        pending.on = 0;
        return;
    }
    if (!runs) return;   // the title screen or a load: nothing is written until the update runs again
    // the next set: the plan line first (the plan waits for it), else the due jump with the earliest time
    int min = -1, pick = -1;
    unsigned gen = 0;
    if (line_waits) min = __atomic_load_n(&line_min, __ATOMIC_RELAXED), gen = asked;
    else {
        for (int i = 0; i < njumps; i++)
            if (jumps[i].min >= 0 && !jumps[i].done && w >= jumps[i].at && (pick < 0 || jumps[i].at < jumps[pick].at))
                pick = i;
        if (pick >= 0) min = jumps[pick].min;
    }
    if (min >= 0) {
        if (!put_time(b, min)) return;   // the game moved the clock three times meanwhile: next frame
        if (pick >= 0) jumps[pick].done = 1;
        pending.on = 1, pending.min = min, pending.gen = gen, pending.before = h, pending.stamp = s, pending.held_ns = 0;
        pending.first_ns = pending.at_ns = ns;
        return;
    }
    if (log_every > 0 && w - last_log >= log_every) {
        char hm[8];
        fmt_hm(h, hm, sizeof hm);
        rt_log("tod: w=%.1f r=%.2f now %s", w, ns / 1e9, hm);   // r: real seconds (rates against real time)
        last_log = w;
    }
}
