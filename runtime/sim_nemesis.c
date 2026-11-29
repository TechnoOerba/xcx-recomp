// Global Nemesis for simulated online. The DE gets its two world bosses from the server: the squad session's reply carries a list of
// "raid" entries (index, questId, rpMax, rpTotal, appearancePosixTimeSec; parsed at main+0x4e99d0), which the online
// state hands to the Nemesis holder H = *(*(*(main+0x1d558e0)) + 0x68) through main+0x4b3d30(H, &vector). H keeps
// them as 0x40-byte slots from +0xcd8 (slot 0: the first Nemesis, slot 1: the second) and its update (main+0x4b3da8)
// compares rpTotal with rpMax and posts the game's own notices (RP down by tenths, active, defeated, rewards). Offline
// nothing ever fills H, so the banners say the Nemesis is not available.
//
// Here the server is a function of the clock: one Nemesis at a time, the two taking turns week by week,
// each appearing Friday 18:00 local and staying until its pool is empty. The crowd's share follows the squad curve
// (sim_roster_crowd) and empties 1,000,000 RP in 72 h at Steady, 36 h at Lively, 120 h at Quiet; the last 5% goes at
// half pace; from Thursday 18:00 a final push doubles it, so it always falls before the next one. The player's
// attempts count in full on top (sim_nemesis_attempt). Everything of ours is kept per save, in the mod state file
// beside each save slot ("per save" below; with mod state off, <profile>/sim-online/nemesis.txt); the crowd's
// part needs no storage, so time away costs nothing and a lost record only resets your share.
#include "cfg.h"
#include "host.h"
#include "mod_state.h"
#include "platform/platform.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int rt_world_loaded(void);   // romfs_mods.c
static void points(int amount, const char *why);

enum { RP_MAX = 1000000, WEEK = 7 * 24 * 3600, STEP = 900, ATTEMPTS = 10 };
#define ONLINE_G 0x1d558e0ull
#define FEED_FN 0x4b3d30ull   // H's copy of the server's raid list: (H, &{begin, end}) of 0x20-byte entries
// The quest rows (SCL_SquadQuestList, ids from 20001): slot 0's Nemesis has two variants, slot 1's three.
static const unsigned quest_rows[2][3] = {{20201, 20202, 0}, {20203, 20204, 20205}};
static const unsigned n_variants[2] = {2, 3};

// ---- the clock: Friday 18:00 local of the week t is in

static int64_t shift;   // test clock knob: our clock minus the real one (the game's own clock stays real)

static int64_t now_s(void) {
    const char *e = cfg_get("XCX_SIM_NEMESIS_CLOCK");   // test knob: the Nemesis clock as unix seconds, or +/-hours
    static int read;   // the knob shifts the clock once; time still runs from there
    int64_t t = (int64_t)time(NULL);
    if (!read) {
        read = 1;
        if (e && *e) shift = *e == '+' || *e == '-' ? (int64_t)(atof(e) * 3600) : (int64_t)strtoll(e, NULL, 10) - t;
    }
    return t + shift;
}

static int64_t friday_1800(int64_t t) {   // the latest Friday 18:00 local at or before t
    time_t tt = (time_t)t;
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    tm.tm_mday -= (tm.tm_wday - 5 + 7) % 7;
    tm.tm_hour = 18, tm.tm_min = 0, tm.tm_sec = 0, tm.tm_isdst = -1;
    int64_t f = (int64_t)mktime(&tm);
    if (f > t) {
        tm.tm_mday -= 7, tm.tm_isdst = -1;
        f = (int64_t)mktime(&tm);
    }
    return f;
}

// The event number: weeks since Friday 2026-01-02 18:00 local (calendar only, never the roster seed, so co-op partners
// see the same Nemesis on the same day). Even weeks: slot 0's Nemesis, odd: slot 1's.
static int64_t event_of(int64_t t, int64_t *appear) {
    static int64_t epoch;
    if (!epoch) {
        struct tm tm = {0};
        tm.tm_year = 126, tm.tm_mon = 0, tm.tm_mday = 2, tm.tm_hour = 18, tm.tm_isdst = -1;
        epoch = (int64_t)mktime(&tm);
    }
    int64_t f = friday_1800(t);
    if (appear) *appear = f;
    return (f - epoch + WEEK / 2) / WEEK;   // rounded: a DST week is an hour off
}

// ---- the crowd's share

static const double target_h[3] = {120, 72, 36};   // Quiet, Steady, Lively: hours to empty a pool from a Friday start

// The crowd's RP per second of curve weight, per setting: 1,000,000 over target hours from a Friday 18:00 (any Friday:
// the curve only knows weekdays and hours), without the end's slowdown (the slowdown is small and taken as part of
// the pace).
static double scale_of(int setting) {
    static double k[3];
    if (setting < 0 || setting > 2) setting = 1;
    if (!k[setting]) {
        int64_t f = friday_1800(now_s()), end = f + (int64_t)(target_h[setting] * 3600);
        double w = 0;
        for (int64_t t = f; t < end; t += STEP) w += sim_roster_crowd(t, setting) * STEP;
        k[setting] = RP_MAX / w;
    }
    return k[setting];
}

// The crowd's RP from base_t (with base RP already done) to t: the curve's weight, half pace past 95%, double from
// Thursday 18:00 (six days in).
static double crowd_until(double base, int64_t base_t, int64_t t, int64_t appear, int setting, double yours) {
    double rp = base, k = scale_of(setting);
    for (int64_t s = base_t; s < t && rp + yours < RP_MAX; s += STEP) {
        int64_t d = t - s < STEP ? t - s : STEP;
        double r = k * sim_roster_crowd(s, setting) * (double)d;
        if (rp + yours >= RP_MAX * 0.95) r *= 0.5;
        if (s >= appear + 6 * 24 * 3600) r *= 2;
        rp += r;
    }
    return rp;
}

// ---- the sidecar

static struct {
    int64_t event;          // the event this record is about
    double crowd_base;      // the crowd's RP at base_t, under base_setting
    int64_t base_t;
    int base_setting;
    uint64_t yours;         // the player's RP this event
    uint64_t lifetime;      // the player's RP in the events before this one (the Rankings board)
    int attempts;           // finished attempts this event
    int attempts_today;     // since the last 04:00 reset
    int64_t reset_at;       // the next attempt reset
    int64_t seen;           // the latest clock seen (a clock set back never refills the pool)
    char claimed[256];      // event numbers whose rewards were claimed, comma separated
    int tenth;              // the last RP tenth the feed posted
    int fell;               // the fall was posted (and paid, if you took part)
    int64_t offer;          // the event whose reward waits in Online > Rewards (-1: none)
    int offer_slot;
    uint64_t offer_rp;      // your RP in it (the reward tier)
    unsigned offer_pay;     // its Material Tickets, paid at the claim
} st;
static int loaded, dirty;
enum { POOL_N = 512 };
static uint64_t helped_rp[POOL_N];   // RP your recruits took off the Nemesis beside you, all events (Rankings)

static void side_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/nemesis.txt", cfg && cfg->profile ? cfg->profile : ".");
}

static void st_reset(void) {
    memset(&st, 0, sizeof st);
    memset(helped_rp, 0, sizeof helped_rp);
    st.event = -1, st.base_setting = -1, st.offer = -1;
}

// The profile file's record into st (st reset first); 0 when there is no file.
static int side_read(const char *p) {
    char line[400];
    st_reset();
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        char key[32], val[300] = "";
        if (sscanf(line, "%31[^=]=%299[^\n]", key, val) < 1) continue;
        if (!strcmp(key, "event")) st.event = strtoll(val, NULL, 10);
        else if (!strcmp(key, "crowd")) st.crowd_base = atof(val);
        else if (!strcmp(key, "crowd_at")) st.base_t = strtoll(val, NULL, 10);
        else if (!strcmp(key, "crowd_setting")) st.base_setting = atoi(val);
        else if (!strcmp(key, "yours")) st.yours = strtoull(val, NULL, 10);
        else if (!strcmp(key, "lifetime")) st.lifetime = strtoull(val, NULL, 10);
        else if (!strcmp(key, "attempts")) st.attempts = atoi(val);
        else if (!strcmp(key, "attempts_today")) st.attempts_today = atoi(val);
        else if (!strcmp(key, "reset_at")) st.reset_at = strtoll(val, NULL, 10);
        else if (!strcmp(key, "seen")) st.seen = strtoll(val, NULL, 10);
        else if (!strcmp(key, "claimed")) snprintf(st.claimed, sizeof st.claimed, "%s", val);
        else if (!strcmp(key, "tenth")) st.tenth = atoi(val);
        else if (!strcmp(key, "fell")) st.fell = atoi(val);
        else if (!strcmp(key, "helped")) {   // "id:rp id:rp ..."
            for (char *q = val; *q;) {
                char *end;
                long id = strtol(q, &end, 10);
                if (end == q || *end != ':') break;
                unsigned long long rp = strtoull(end + 1, &end, 10);
                if (id >= 0 && id < POOL_N) helped_rp[id] = rp;
                while (*end == ' ') end++;
                q = end;
            }
        }
        else if (!strcmp(key, "offer")) {
            long long e = -1;
            int sl = 0;
            unsigned long long rp = 0;
            unsigned pay = 0;
            if (sscanf(val, "%lld %d %llu %u", &e, &sl, &rp, &pay) == 4 && sl >= 0 && sl < 2)
                st.offer = e, st.offer_slot = sl, st.offer_rp = rp, st.offer_pay = pay;
        }
    }
    fclose(f);
    return 1;
}

static void side_load(void) {
    char p[600];
    side_path(p, sizeof p);
    side_read(p);
}

static void side_save(void) {
    char p[600], tmp[620];
    side_path(p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "# Global Nemesis (simulated online); never part of the game's save\n");
    fprintf(f, "event=%lld\ncrowd=%.0f\ncrowd_at=%lld\ncrowd_setting=%d\nyours=%llu\nattempts=%d\nattempts_today=%d\n"
               "reset_at=%lld\nseen=%lld\nclaimed=%s\ntenth=%d\nfell=%d\nlifetime=%llu\noffer=%lld %d %llu %u\n",
            (long long)st.event, st.crowd_base, (long long)st.base_t, st.base_setting, (unsigned long long)st.yours,
            st.attempts, st.attempts_today, (long long)st.reset_at, (long long)st.seen, st.claimed, st.tenth, st.fell,
            (unsigned long long)st.lifetime, (long long)st.offer, st.offer_slot, (unsigned long long)st.offer_rp, st.offer_pay);
    fprintf(f, "helped=");
    for (int id = 0; id < POOL_N; id++)
        if (helped_rp[id]) fprintf(f, "%d:%llu ", id, (unsigned long long)helped_rp[id]);
    fputc('\n', f);
    fclose(f);
    remove(p);
    rename(tmp, p);
    dirty = 0;
}

// ---- per save (mod state; revised : "Move Nemesis to per save"). The record above lives in the
// mod state file beside each save slot (runtime/mod_state.c, docs/mod-state.md) under the runtime owner "sim-online",
// names "nemesis-gn/...", as the Divisions ledger does (sim_div.c). Each save is its own player: its share, attempts
// and reward claims, like the game's own last-claimed index for the Rewards screen, which the game keeps in its save
// too. Only the latest clock seen is the player's whatever the save (<profile>/sim-online/nemesis-clock.txt), so
// setting the clock back and loading another save never refills a pool. The first save loaded without a record takes
// over an older build's profile file (renamed .migrated). With mod state off (XCX_MOD_STATE=0) the record is that
// profile file, as before.
#define CORE_OWNER "sim-online"
#define GN "nemesis-gn/"
static uint32_t seen_loads = 0xffffffffu;   // mod_state_loads() the record was last read at
static int64_t prof_seen = -1;              // the profile's latest clock seen (-1: not read yet)
static int64_t prof_seen_written;
__attribute__((constructor)) static void gn_owner(void) { mod_state_owner(CORE_OWNER); }
static int per_save(void) { return mod_state_on(); }

static void clock_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/nemesis-clock.txt", cfg && cfg->profile ? cfg->profile : ".");
}
static void clock_read(void) {
    if (prof_seen >= 0) return;
    prof_seen = 0;
    char p[600], line[64];
    clock_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return;
    long long v;
    if (fgets(line, sizeof line, f) && sscanf(line, "seen=%lld", &v) == 1 && v > 0) prof_seen = v;
    fclose(f);
    prof_seen_written = prof_seen;
}
static void clock_write(void) {
    if (prof_seen <= prof_seen_written) return;
    char p[600], dir[600];
    clock_path(p, sizeof p);
    snprintf(dir, sizeof dir, "%s", p);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, plat_file_mkdir_p(dir);
    char buf[48];
    int n = snprintf(buf, sizeof buf, "seen=%lld\n", (long long)prof_seen);
    if (plat_file_write_atomic(p, buf, (size_t)n)) prof_seen_written = prof_seen;
}

static int get32(const char *name, uint32_t *v) {
    char k[96];
    snprintf(k, sizeof k, GN "%s", name);
    return mod_state_value(CORE_OWNER, k, v);
}
static void put32(const char *name, uint32_t v) {
    char k[96];
    snprintf(k, sizeof k, GN "%s", name);
    mod_state_set_value(CORE_OWNER, k, v);
}
static uint64_t get64(const char *name) {   // two values: name (the low 32 bits) and name/hi
    char hi[80];
    uint32_t lo = 0, h = 0;
    snprintf(hi, sizeof hi, "%s/hi", name);
    get32(name, &lo), get32(hi, &h);
    return (uint64_t)h << 32 | lo;
}
static void put64(const char *name, uint64_t v) {
    char hi[80];
    snprintf(hi, sizeof hi, "%s/hi", name);
    put32(name, (uint32_t)v), put32(hi, (uint32_t)(v >> 32));
}

// The older build's one profile file: the first save loaded without a record takes it over.
static int migrate(void) {
    char p[600], done[620];
    side_path(p, sizeof p);
    if (!side_read(p)) return 0;
    snprintf(done, sizeof done, "%s.migrated", p);
    int moved = plat_file_replace(p, done);
    rt_log("sim nemesis: this save takes over the record of %s%s", p, moved ? " (renamed .migrated)" : " (NOT renamed)");
    return 1;
}

static void sync_in(void) {
    uint32_t l = mod_state_loads();
    if (l == seen_loads) return;
    seen_loads = l;
    clock_read();
    uint32_t v;
    char name[48];
    if (!get32("event", &v) && migrate()) {
        dirty = 1;
    } else {
        st_reset();
        if (get32("event", &v)) st.event = (int64_t)v - 1;
        if (get32("crowd", &v)) st.crowd_base = v;
        if (get32("crowd_at", &v)) st.base_t = v;
        if (get32("crowd_setting", &v)) st.base_setting = (int)v - 1;
        st.yours = get64("yours"), st.lifetime = get64("lifetime");
        if (get32("attempts", &v)) st.attempts = (int)v;
        if (get32("attempts_today", &v)) st.attempts_today = (int)v;
        if (get32("reset_at", &v)) st.reset_at = v;
        if (get32("seen", &v)) st.seen = v;
        if (get32("tenth", &v)) st.tenth = (int)v;
        if (get32("fell", &v)) st.fell = (int)v;
        if (get32("offer", &v)) st.offer = (int64_t)v - 1;
        if (get32("offer_slot", &v) && v < 2) st.offer_slot = (int)v;
        st.offer_rp = get64("offer_rp");
        if (get32("offer_pay", &v)) st.offer_pay = v;
        int64_t up_to = (st.event > st.offer ? st.event : st.offer) + 2;
        for (int64_t ev = 0; ev <= up_to && ev < 100000; ev++) {
            snprintf(name, sizeof name, "claimed/%lld", (long long)ev);
            if (get32(name, &v) && v) {
                char e[24];
                snprintf(e, sizeof e, "%s%lld", st.claimed[0] ? "," : "", (long long)ev);
                if (strlen(st.claimed) + strlen(e) < sizeof st.claimed) strcat(st.claimed, e);
            }
        }
        for (int id = 0; id < POOL_N; id++) {
            snprintf(name, sizeof name, "helped/%d", id);
            helped_rp[id] = get64(name);
        }
        dirty = 0;
    }
    if (st.seen < prof_seen) st.seen = prof_seen;   // the clock seen in any save
    rt_log("sim nemesis: record of this save read (event %lld, yours %llu, %d attempts, before %llu, claimed [%s]%s)",
           (long long)st.event, (unsigned long long)st.yours, st.attempts, (unsigned long long)st.lifetime, st.claimed,
           st.fell ? ", fallen" : "");
}

static void store(void) {
    if (!dirty) return;
    char name[48];
    put32("event", (uint32_t)(st.event + 1));
    put32("crowd", (uint32_t)llround(st.crowd_base < 0 ? 0 : st.crowd_base));
    put32("crowd_at", (uint32_t)st.base_t);
    put32("crowd_setting", (uint32_t)(st.base_setting + 1));
    put64("yours", st.yours), put64("lifetime", st.lifetime);
    put32("attempts", (uint32_t)st.attempts), put32("attempts_today", (uint32_t)st.attempts_today);
    put32("reset_at", (uint32_t)st.reset_at), put32("seen", (uint32_t)st.seen);
    put32("tenth", (uint32_t)st.tenth), put32("fell", (uint32_t)st.fell);
    put32("offer", (uint32_t)(st.offer + 1)), put32("offer_slot", (uint32_t)st.offer_slot);
    put64("offer_rp", st.offer_rp), put32("offer_pay", st.offer_pay);
    for (const char *q = st.claimed; *q;) {   // "ev,ev,..." (only ever grows)
        char *end;
        long long ev = strtoll(q, &end, 10);
        if (end == q) break;
        snprintf(name, sizeof name, "claimed/%lld", ev);
        put32(name, 1);
        q = *end == ',' ? end + 1 : end;
    }
    for (int id = 0; id < POOL_N; id++)
        if (helped_rp[id]) snprintf(name, sizeof name, "helped/%d", id), put64(name, helped_rp[id]);
    if (st.seen > prof_seen) prof_seen = st.seen;
    dirty = 0;
}

// The record is the one of the save the game holds (always so in file mode); read again after each load.
static int ready(void) {
    if (!per_save()) {
        if (!loaded) side_load(), loaded = 1;
        return 1;
    }
    if (!mod_state_current()) return 0;
    sync_in();
    return 1;
}

// Every so often: the record out (the mod state reaches its file at the game's next save; the profile files at once).
static void persist(void) {
    if (!per_save()) {
        if (dirty) side_save();
        return;
    }
    if (mod_state_current() && seen_loads == mod_state_loads()) store();
    clock_write();
}

static int64_t next_reset(int64_t t) {   // the next 04:00 local after t
    time_t tt = (time_t)t;
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    if (tm.tm_hour >= 4) tm.tm_mday++;
    tm.tm_hour = 4, tm.tm_min = 0, tm.tm_sec = 0, tm.tm_isdst = -1;
    return (int64_t)mktime(&tm);
}

// ---- the state now

typedef struct {
    int64_t event, appear, next_appear;
    int slot;          // the game's slot of this event's Nemesis
    double crowd;      // the crowd's RP so far
    uint64_t dealt;    // crowd + yours, at most RP_MAX
    int fallen;
} Now;

static Now state_now(int64_t t) {
    Now n;
    n.event = event_of(t, &n.appear);
    n.next_appear = friday_1800(n.appear + WEEK + 3600);
    n.slot = (int)(((n.event % 2) + 2) % 2);
    if (st.event != n.event) {   // a new event: your part starts over (the old one's claims stay)
        if (st.event >= 0) st.lifetime += st.yours;
        st.event = n.event, st.crowd_base = 0, st.base_t = n.appear, st.base_setting = sim_roster_activity();
        st.yours = 0, st.attempts = 0, st.attempts_today = 0, st.reset_at = next_reset(t), st.tenth = 0, st.fell = 0;
        dirty = 1;
    }
    int setting = sim_roster_activity();
    if (setting != st.base_setting) {   // Squad activity changed: the pace changes from now on, no jump
        st.crowd_base = crowd_until(st.crowd_base, st.base_t, t, n.appear, st.base_setting, (double)st.yours);
        st.base_t = t, st.base_setting = setting, dirty = 1;
    }
    n.crowd = crowd_until(st.crowd_base, st.base_t, t, n.appear, setting, (double)st.yours);
    double d = n.crowd + (double)st.yours;
    n.dealt = d >= RP_MAX ? RP_MAX : (uint64_t)d;
    n.fallen = n.dealt >= RP_MAX;
    return n;
}

// A Nemesis is up (not fallen) at t, a real-clock time (the roster's): the squad runs 8 fuller. Read-only: the
// roster asks about any time it models, so this never touches the sidecar's event state (state_now would start the
// event of t over and drop your share and attempts). The event up now: its state; any other: the crowd alone from
// its appearance.
int sim_nemesis_up(int64_t t) {
    if (!sim_owns(OPT_NEMESIS)) return 0;
    static int64_t at = -1;
    static int up;
    if (at >= 0 && t >= at && t < at + 60) return up;   // asked per BLADE: the answer holds a minute
    at = t;
    int64_t ours = t + shift, now = now_s(), ap, ap_now;
    int64_t ev = event_of(ours, &ap), ev_now = event_of(now, &ap_now);
    if (ev == ev_now && ready()) up = !state_now(now).fallen;
    else up = crowd_until(0, ap, ours, ap, sim_roster_activity(), 0) < RP_MAX;
    return up;
}

static uint32_t attempts_left(void);
// For the chat's variables: 1 while a Nemesis is up, with the percent of its RP left and your attempts left today.
int sim_nemesis_status(int *rp_left_pct, int *attempts) {
    if (!sim_owns(OPT_NEMESIS)) return 0;
    if (!loaded) side_load(), loaded = 1;
    Now n = state_now(now_s());
    if (n.fallen) return 0;
    int left = (int)((RP_MAX - n.dealt) * 100 / RP_MAX);
    *rp_left_pct = left < 1 ? 1 : left, *attempts = (int)attempts_left();
    return 1;
}

void sim_nemesis_attempt(uint64_t amount) {
    if (!ready()) { rt_log("sim nemesis: an attempt ended before the save's record was read; not counted"); return; }
    int64_t t = now_s();
    Now n = state_now(t);
    if (n.fallen) return;
    st.yours += amount, st.attempts++, st.attempts_today++, dirty = 1;
    points(st.attempts == 1 ? 1000 : st.attempts <= 10 ? 150 : 0, st.attempts == 1 ? "first attempt" : "attempt");
    rt_log("sim nemesis: your attempt took %llu RP (yours %llu, %d attempts)", (unsigned long long)amount,
           (unsigned long long)st.yours, st.attempts);
}

// A recruit's part of your attempt (their own hits on the boss). It joins the crowd's RP (the pool falls by
// it, your share does not grow) and their own Rankings total. Before sim_nemesis_attempt of the same attempt.
void sim_nemesis_helped(int id, uint64_t amount) {
    if (!ready()) return;
    int64_t t = now_s();
    Now n = state_now(t);
    if (n.fallen || !amount) return;
    st.crowd_base = n.crowd + (double)amount, st.base_t = t, st.base_setting = sim_roster_activity(), dirty = 1;
    if (id >= 0 && id < POOL_N) helped_rp[id] += amount;
}

// Attempts: ten a day while the Nemesis is up, reset at 04:00 local. Mediators at rank 8: eleven.
static int perk(void);
static uint32_t attempts_left(void) {   // Mediators' rank 8 perk: eleven
    int max = ATTEMPTS + (perk() == 7);
    return st.attempts_today >= max ? 0 : (uint32_t)(max - st.attempts_today);
}

// ---- the game's holder

static uint64_t holder(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t p = m ? *(const uint64_t *)(uintptr_t)(m->base + ONLINE_G) : 0;
    uint64_t g = p ? *(const uint64_t *)(uintptr_t)p : 0;
    return g ? *(const uint64_t *)(uintptr_t)(g + 0x68) : 0;
}

typedef struct {   // one raid entry as the server's reply parses it (main+0x4e99d0)
    uint32_t index, quest;
    uint64_t rp_max, rp_total, appear;
} Raid;
_Static_assert(sizeof(Raid) == 0x20, "a raid entry is 0x20 bytes");

static int plausible(uint64_t p) { return p > 0x10000 && p < 0x8000000000ull; }

// Damage taken (patch set sim_nemesis, site main+0x1ce5fc: the game's damage function adds each hit's HP loss to the
// patch page). Read every controller read; the hits since the last look go to the last one hit (several targets hit
// inside one frame is rare, and only the boss's total matters). A small table of targets keeps each one's total and
// the highest HP seen, so the boss is the one with by far the most HP.
enum { PG_DMG = 0xe00, PG_HITS = 0xe08, PG_TARGET = 0xe10, PG_HP = 0xe18, PG_END_ARGS = 0xe20, PG_ENDS = 0xe50,
       PG_BY = 0xa00, N_TARGETS = 16, N_BY = 64 };
typedef struct { uint64_t who, dealt; uint32_t hp_max, hits; int64_t last; } Target;
static Target targets[N_TARGETS];
static uint64_t dmg_seen;
static uint32_t hits_seen;
static void damage_read(void) {
    uint8_t *pg = rt_patch_page();
    if (!pg) return;
    uint64_t dmg, who;
    uint32_t hits, hp;
    memcpy(&dmg, pg + PG_DMG, 8), memcpy(&hits, pg + PG_HITS, 4), memcpy(&who, pg + PG_TARGET, 8), memcpy(&hp, pg + PG_HP, 4);
    if (hits == hits_seen) return;
    uint64_t d = dmg - dmg_seen;
    uint32_t n = hits - hits_seen;
    dmg_seen = dmg, hits_seen = hits;
    int k = -1, low = 0;
    for (int i = 0; i < N_TARGETS; i++) {
        if (targets[i].who == who) { k = i; break; }
        if (!targets[i].who) { k = i; break; }
        if (targets[i].dealt < targets[low].dealt) low = i;
    }
    if (k < 0) k = low, memset(&targets[k], 0, sizeof *targets);
    Target *t = &targets[k];
    t->who = who, t->dealt += d, t->hits += n, t->last = (int64_t)time(NULL);
    if (hp > t->hp_max) t->hp_max = hp;
}
// Who dealt it: the hit record (main+0x72db0, patch site main+0x72f20) names the attacker's handle at +0x14,
// and the damage site adds each hit's HP loss to a bucket by that handle's index (patch page +0xa00: indices 0..31 for
// the party, whose handles have the top bit clear, 32..63 for enemies). The party's handles are made in party order
// (you 0x0048000c, the three after you 0x...0d, 0e, 0f), so you are the lowest of the party's.
// Hits that name no attacker (handle 0) land in bucket 0, which is left out. Neither the leader's controller nor the
// game data block holds the handles.
static uint64_t by_seen[N_BY];
static void by_read(uint64_t *by) {
    uint8_t *pg = rt_patch_page();
    if (pg) memcpy(by, pg + PG_BY, sizeof(uint64_t) * N_BY);
    else memset(by, 0, sizeof(uint64_t) * N_BY);
}
static void damage_clear(void) {
    memset(targets, 0, sizeof targets);
    by_read(by_seen);
}

// The attempt's boss damage d split between you and your recruits (party entries 1..n, ids from sim_recruit.c) by
// their own hits; the parts sum to d. No recruits: all of it is yours (your story party fights for you).
static uint64_t damage_split(uint64_t d) {
    int ids[3], n = sim_recruit_fielded(ids);
    if (!n || !d) return d;
    uint64_t by[N_BY], part[32] = {0}, sum = 0;
    by_read(by);
    int lo = -1, hi = -1;
    for (int i = 1; i < 32; i++) {   // bucket 0: hits with no attacker (handle 0) land there, never a party member's
        part[i] = by[i] - by_seen[i], sum += part[i];
        if (part[i]) hi = i, lo = lo < 0 ? i : lo;
    }
    if (!sum) return d;
    // You are the party's first handle, the lowest one. The recruits fight on their own and always land hits, so
    // when only n handles hit (one short of the party) the missing one is yours: you are the one below them.
    int you = lo;
    if (hi - lo + 1 == n && lo > 0) you = lo - 1;
    char line[300];
    uint64_t mine = you >= 0 && you < 32 ? part[you] * d / sum : 0;
    int o = snprintf(line, sizeof line, "sim nemesis: shares of %llu: you %llu", (unsigned long long)d, (unsigned long long)mine);
    for (int k = 0; k < n; k++) {
        int i = you + 1 + k;
        uint64_t a = i >= 0 && i < 32 ? part[i] * d / sum : 0;
        sim_nemesis_helped(ids[k], a);
        if (o < (int)sizeof line) o += snprintf(line + o, sizeof line - (size_t)o, ", %s %llu", sim_recruit_name(k), (unsigned long long)a);
    }
    rt_log("%s", line);
    return mine;
}
// The fight's boss: the one hit with by far the most HP (a Nemesis has hundreds of thousands; party members and
// ordinary enemies a few thousand), once it has been hit.
enum { BOSS_HP_MIN = 200000 };
// Only targets hit in the last three minutes: a big enemy fought in the field before the attempt drops out.
static const Target *damage_boss(void) {
    const Target *b = NULL;
    int64_t now = (int64_t)time(NULL);
    for (int i = 0; i < N_TARGETS; i++)
        if (targets[i].who && now - targets[i].last < 180 && (!b || targets[i].hp_max > b->hp_max)) b = &targets[i];
    return b;
}

// Seconds since the boss was last hit (a fight going on), or -1 when no boss has been hit (sim_recruit.c).
int64_t sim_nemesis_boss_quiet(void) {
    const Target *b = damage_boss();
    return b && b->hp_max >= BOSS_HP_MIN ? (int64_t)time(NULL) - b->last : -1;
}
static uint64_t fight_dealt;   // the boss's damage in the attempt going on (0 outside one)

// The fight's RP bar: the arena shows the RP left from main+0x2723e38 (and +0x2723e40), the start of a 0x524-byte
// block the game copies every frame (main+0x60f744, memcpy at main+0x60f808, found with a watchpoint) from
// G+0x22350, G = *(*(main+0x1d55158)). The game sets that source once, when the attempt starts, from the pool as it
// was then. Writing the RP left there
// (and every other copy of the number: twelve) changes them all, but the enemy plate's text stays: it is a string built when the plate opens, so the live bar needs
// the plate's own refresh (main+0x610720's plate, rect_TxtRp) found and called. Until then the writes run only under
// the test knob XCX_SIM_NEMESIS_BAR=1: while an attempt is going, the RP left (the pool less the crowd's share and
// your party's damage so far) goes into the source's two copies, only while both still agree and hold an RP number.
#define BAR_G 0x1d55158ull
#define BAR_OFF 0x22358ull
static void bar_write(uint64_t left) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("XCX_SIM_NEMESIS_BAR"); on = e && !strcmp(e, "1"); }
    if (!on) return;
    const RtLoaded *m = ldr_module(0);
    uint64_t p = 0, g = 0;
    if (m) memcpy(&p, (const void *)(uintptr_t)(m->base + BAR_G), 8);
    if (plausible(p)) memcpy(&g, (const void *)(uintptr_t)p, 8);
    if (!plausible(g)) return;
    uint32_t a, b, v = (uint32_t)(left > RP_MAX ? RP_MAX : left);
    memcpy(&a, (const void *)(uintptr_t)(g + BAR_OFF), 4);
    memcpy(&b, (const void *)(uintptr_t)(g + BAR_OFF + 8), 4);
    if (a != b || a == 0 || a > RP_MAX || a == v) return;
    memcpy((void *)(uintptr_t)(g + BAR_OFF), &v, 4);
    memcpy((void *)(uintptr_t)(g + BAR_OFF + 8), &v, 4);
    static int told;
    if (!told++) rt_log("sim nemesis: the fight's RP bar follows the attempt (%u -> %u)", a, v);
}

// Hand the game the two entries, as the server's reply would: the event's Nemesis with its pool, the other one with
// its next appearance (the squad selection screen counts down to it).
static void feed(Cpu *c, uint64_t H, const Now *n, int64_t t) {
    static _Alignas(16) Raid raid[2];
    static uint64_t vec[2];
    for (int s = 0; s < 2; s++) {
        int64_t ev = s == n->slot ? n->event : n->event + 1;
        int64_t ap = s == n->slot ? n->appear : n->next_appear;
        int64_t k = ev / 2;   // this slot's own count of events
        raid[s].index = (uint32_t)(ev > 0 ? ev : 0);
        raid[s].quest = quest_rows[s][(unsigned)(k % n_variants[s])];
        raid[s].rp_max = RP_MAX;
        uint64_t live = n->dealt + (s == n->slot ? fight_dealt : 0);   // the party's damage so far, live
        raid[s].rp_total = s == n->slot ? (live > RP_MAX ? RP_MAX : live) : 0;
        if (s == n->slot && fight_dealt) bar_write(RP_MAX - raid[s].rp_total);
        raid[s].appear = (uint64_t)(ap - shift);   // in the game's clock, which the knob doesn't move
    }
    vec[0] = (uint64_t)(uintptr_t)&raid[0], vec[1] = (uint64_t)(uintptr_t)&raid[2];
    // H only takes the list while it is on (+0x10d8; online, the login switches it on), and its update only acts on a
    // slot whose state (+0) is 1 and shows the slot's remaining attempts (+0x30, the notices' and the banner's count):
    // the server's side of those, set here before the game's own copy runs (which also runs H's update).
    uint8_t *h = (uint8_t *)(uintptr_t)H;
    if (!h[0x10d8]) h[0x10d8] = 1, rt_log("sim nemesis: the game's Nemesis holder switched on");
    for (int s = 0; s < 2; s++) {
        uint8_t *e = h + 0xcd0 + 0x40 * s;
        uint32_t one = 1, left = s == n->slot ? attempts_left() : ATTEMPTS;
        memcpy(e, &one, 4);
        memcpy(e + 0x30, &left, 4);
    }
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    rt_call(c, m->base + FEED_FN, 2, H, (uint64_t)(uintptr_t)vec);
    *c = saved;
    (void)t;
}

// ---- the event's ranking: about 120 BLADEs fight each event (80 at Quiet, 160 at Lively); their shares of the
// crowd's RP fall off steeply (dedicated players at the top), seeded by the event, so the list is the same every look.
static int participants(void) { static const int n[3] = {80, 120, 160}; int a = sim_roster_activity(); return n[a < 0 || a > 2 ? 1 : a]; }

static double share_weight(int i) {   // i: place in the crowd's own order, 0 the biggest
    double w = 1.0;
    for (int k = 0; k < 9; k++) w *= 1.0 / (1.0 + (double)i / 12.0);   // about (1 + i/12)^-9: a long, thin tail
    return w;
}

// Your place among the participants once you took this much RP of a crowd total, 1 the top.
static int place_of(uint64_t yours, double crowd) {
    int n = participants(), place = 1;
    double sum = 0;
    for (int i = 0; i < n; i++) sum += share_weight(i);
    for (int i = 0; i < n; i++)
        if (crowd * share_weight(i) / sum > (double)yours) place++;
    return place;
}

// ---- the Rankings board: Online > Rankings' own Nemesis board (RankID 2, RP claimed, all events) through
// sim_rank.c. Each event, the BLADEs who fight it are a fixed draw from the pool (level 30 and up, about
// participants() of them), ordered by level, how much each plays and that event's form; place i takes the share
// share_weight(i) of the crowd's RP. Past events count whole (every one fell); the one up counts what the crowd has
// taken so far. Deterministic per BLADE and event, so the board only grows.
static uint64_t rmix(uint64_t x) {
    x ^= x >> 30, x *= 0xBF58476D1CE4E5B9ull, x ^= x >> 27, x *= 0x94D049BB133111EBull, x ^= x >> 31;
    return x;
}
static double runit(uint64_t k) { return (double)(rmix(k) >> 11) / 9007199254740992.0; }
static double rnormal(uint64_t k) {
    double u = runit(k) * 0.999999 + 0.0000005, v = runit(k ^ 0x5bd1e995);
    return sqrt(-2.0 * log(u)) * cos(6.283185307179586 * v);
}
static double lifetime_rp[POOL_N];
static int64_t lifetime_at = -1;

static int by_strength_desc(const void *a, const void *b) {
    const double *x = a, *y = b;
    return x[0] > y[0] ? -1 : x[0] < y[0] ? 1 : (int)(x[1] - y[1]);
}

static void lifetime_build(int64_t t) {
    if (lifetime_at >= 0 && t - lifetime_at < 60) return;   // one board open asks per BLADE: once a minute is enough
    lifetime_at = t;
    memset(lifetime_rp, 0, sizeof lifetime_rp);
    double days = sim_roster_days();
    int64_t first = event_of(t - (int64_t)((days > 0 ? days : 0) * 86400.0), NULL), last = event_of(t, NULL);
    if (last - first > 520) first = last - 520;   // ten years is plenty
    Now n = state_now(t);
    int eligible = 0, lv[POOL_N];
    for (int id = 0; id < POOL_N; id++) {
        lv[id] = sim_build_arrived(id) ? sim_build_level(id) : 0;
        if (lv[id] >= 30) eligible++;
    }
    if (!eligible) return;
    double p = (double)participants() / eligible, sum = 0;
    for (int i = 0; i < participants(); i++) sum += share_weight(i);
    static double fighters[POOL_N][2];
    for (int64_t ev = first; ev <= last; ev++) {
        double crowd = ev == last ? n.crowd : (double)RP_MAX;
        int k = 0;
        for (int id = 0; id < POOL_N; id++) {
            if (lv[id] < 30) continue;
            uint64_t h = (uint64_t)id * 0x9E3779B97F4A7C15ull ^ (uint64_t)ev * 0xC2B2AE3D27D4EB4Full;
            if (runit(h ^ 0xA7) >= p) continue;
            double play = exp(0.55 * rnormal((uint64_t)id * 0x9E3779B97F4A7C15ull ^ 0x1234));   // the BLADE's own habit
            fighters[k][0] = pow(lv[id] / 60.0, 1.6) * play * exp(0.3 * rnormal(h ^ 0x51));
            fighters[k][1] = id, k++;
        }
        qsort(fighters, (size_t)k, sizeof fighters[0], by_strength_desc);
        for (int i = 0; i < k; i++) lifetime_rp[(int)fighters[i][1]] += crowd * share_weight(i) / sum;
    }
}

// A BLADE's RP claimed over all events (id 0..511), or yours (id -1); 0 when not ours.
uint64_t sim_nemesis_rank_value(int id) {
    if (!sim_owns(OPT_NEMESIS)) return 0;
    int have = ready();   // (before a save is in: the cast's own totals, nothing of yours)
    int64_t t = now_s();
    if (id < 0) return have ? st.lifetime + st.yours : 0;
    if (id >= POOL_N) return 0;
    lifetime_build(t);
    if (helped_rp[id]) {   // once per BLADE: the board asked about one who fought beside you
        static uint8_t told[POOL_N];
        if (!told[id]) told[id] = 1, rt_log("sim nemesis: rankings: BLADE %d has %llu RP from fighting beside you", id,
                                             (unsigned long long)helped_rp[id]);
    }
    return (uint64_t)llround(lifetime_rp[id]) + helped_rp[id];
}

// ---- notices: the game's own Nemesis rows of MNU_SocialInfo, through the feed's queue (one at a time):
// slot 0 active 57, RP down to 90..10% 59..67, defeated 68; slot 1 the same from 69 (71..79, 80). (Rewards
// available, 39, waits for the Rewards screen's list.)
static unsigned row_active(int slot) { return slot ? 69u : 57u; }
static unsigned row_tenth(int slot, int tenth) { return (slot ? 70u : 58u) + (unsigned)tenth; }
static unsigned row_fallen(int slot) { return slot ? 80u : 68u; }

// Division points (the divisions ledger: sim_div.c): the player's own,
// credited to the division they are in at that moment, capped per appearance by the ledger. Simulated BLADEs' shares
// need no input: the ledger models the weekly totals whole.
static void points(int amount, const char *why) {
    if (amount <= 0) return;
    rt_log("sim nemesis: division points NEMESIS %d to division %d (%s)", amount, sim_roster_own_division() + 1, why);
    sim_div_points(SIM_DIV_NEMESIS, sim_roster_own_division(), (double)amount, (long)st.event);
}

// The rank 8 Nemesis perk of the player's division (divisions.md, Living Mira): -1 none, else the division 0..7
// (Pathfinders, Interceptors, Harriers, Reclaimers, Curators, Prospectors, Outfitters, Mediators).
static int perk(void) { return sim_div_perk(8); }

// ---- the Global Nemesis Rewards list
// The Rewards screen (main+0x6f1090) lists, per slot, the claim record's entries (H+0xcb8: per slot a vector at
// +0x10 + slot * 32 of 0x28-byte entries {state 1, index, quest row, your RP, ...}, room for two reserved by the game)
// and shows for each the reward master's tier (*(main+0x2713e90) +0x30: per slot a vector at + slot * 32 + 0x68 of
// {RP from, item type, item id, count}, the last tier at or under your RP). Claiming stores the event's index as the
// slot's last claimed one (record +4 + slot * 4, kept in the save) and reports to the server (asleep offline): the
// item is ours to add. main+0x4b31e0(H, slot) is the game's own "something to claim" check (the row's gray).
#define MASTER_G 0x2713e90ull
#define CLAIMABLE_FN 0x4b31e0ull
#define ITEM_ADD_FN 0x13e8bcull   // add one item (type, id, &out u32)
enum { ITEM_MATERIAL = 26 };   // the game's item type of ITM_MaterialList (main+0x13bbf8: type 26 -> table 122)
typedef struct { uint32_t from, type, id, count; } Tier;
// The Yggralith materials (ITM_MaterialList rows): Silver and Golden Nut, Noble Scale, Golden Heart, by your RP.
static const Tier tiers[] = {{0, ITEM_MATERIAL, 275, 2}, {20000, ITEM_MATERIAL, 331, 2}, {60000, ITEM_MATERIAL, 390, 1},
                             {150000, ITEM_MATERIAL, 750, 1}};
typedef struct { uint32_t state, pad, index, quest; uint64_t rp, rp_all, rest; } Claim;
_Static_assert(sizeof(Claim) == 0x28, "a claim record entry is 0x28 bytes");

static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }
static void wr64(uint64_t a, uint64_t v) { memcpy((void *)(uintptr_t)a, &v, 8); }

static int master_fill(Cpu *c, int slot) {   // the tiers into the master's list for the slot (allocated once)
    const RtLoaded *m = ldr_module(0);
    uint64_t M = m ? rd64(m->base + MASTER_G) : 0;
    if (!plausible(M) || !plausible(rd64(M + 0x30))) return 0;
    uint64_t v = rd64(M + 0x30) + (uint64_t)slot * 32 + 0x68, need = sizeof tiers;
    uint64_t b = rd64(v), cap = rd64(v + 0x10), al = rd64(v + 0x18);
    if (!plausible(b) || cap - b < need) {
        if (!plausible(al)) return 0;
        Cpu saved = *c;
        uint64_t p = rt_call(c, rd64(rd64(al) + 0x10), 3, al, need, (uint64_t)8);   // the vector's own allocator
        *c = saved;
        if (!plausible(p)) return 0;
        if (plausible(b) && b != rd64(v + 8)) {   // something else is there: leave it
            return 0;
        }
        wr64(v, p), wr64(v + 0x10, p + need), b = p;
    }
    memcpy((void *)(uintptr_t)b, tiers, need);
    wr64(v + 8, b + need);
    return 1;
}

static int claim_write(uint64_t H, int slot, const Claim *e, int n) {   // n entries into the record's slot vector
    uint64_t rec = rd64(H + 0xcb8);
    if (!plausible(rec)) return 0;
    uint64_t v = rec + 0x10 + (uint64_t)slot * 32, b = rd64(v), cap = rd64(v + 0x10);
    if (!plausible(b) || cap - b < (uint64_t)n * sizeof(Claim)) return 0;
    memcpy((void *)(uintptr_t)b, e, (size_t)n * sizeof(Claim));
    wr64(v + 8, b + (uint64_t)n * sizeof(Claim));
    return 1;
}

static uint32_t claimable(Cpu *c, uint64_t H, int slot) {
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    uint32_t r = (uint32_t)rt_call(c, m->base + CLAIMABLE_FN, 2, H, (uint64_t)slot);
    *c = saved;
    return r;
}

// The claim record's entry for an event: the game lists an entry only when its index is older than the slot's current
// event (main+0x4b31e0: the event's own index is refused, the one before it in the same slot accepted),
// so the entry carries the slot's previous index with this event's quest and your RP. Claiming stores that index as
// the slot's last claimed (in the save); the next event in the slot is two higher, so it is newer again.
static uint32_t claim_index(int64_t ev) { return (uint32_t)(ev - 2); }

// Offers the event's reward on the Rewards screen; 1 when the game's own check then has it to claim.
static int reward_offer(Cpu *c, uint64_t H, int slot, int64_t ev, uint64_t yours) {
    if (!H || ev < 3) return 0;
    if (!master_fill(c, slot)) { rt_log("sim nemesis: reward list: no master list for slot %d", slot); return 0; }
    unsigned quest = quest_rows[slot][(unsigned)((ev / 2) % n_variants[slot])];
    Claim e = {1, 0, claim_index(ev), quest, yours, RP_MAX, 0};
    if (!claim_write(H, slot, &e, 1)) { rt_log("sim nemesis: reward list: no room in the claim record"); return 0; }
    uint32_t r = claimable(c, H, slot);
    rt_log("sim nemesis: reward list: event %lld (slot %d, %llu RP) offered; the game's check says %u", (long long)ev,
           slot, (unsigned long long)yours, r);
    return r == claim_index(ev);
}

static const Tier *tier_of(uint64_t rp) {
    const Tier *t = &tiers[0];
    for (size_t i = 0; i < sizeof tiers / sizeof *tiers; i++)
        if (rp >= tiers[i].from) t = &tiers[i];
    return t;
}

static void mark_claimed(int64_t ev) {
    char e[24];
    snprintf(e, sizeof e, "%s%lld", st.claimed[0] ? "," : "", (long long)ev);
    if (strlen(st.claimed) + strlen(e) < sizeof st.claimed) strcat(st.claimed, e);
}

static void reward_pay(Cpu *c, unsigned tickets, uint64_t rp, const char *how) {
    const Tier *t = tier_of(rp);
    const RtLoaded *m = ldr_module(0);
    for (uint32_t k = 0; k < t->count; k++) {   // the item call the Division Rewards claim uses (sim_div.c)
        uint32_t out = 0;
        Cpu saved = *c;
        rt_call(c, m->base + ITEM_ADD_FN, 3, (uint64_t)t->type, (uint64_t)t->id, (uint64_t)(uintptr_t)&out);
        *c = saved;
    }
    rt_log("sim nemesis: reward %s: %u of item %u (type %u)", how, t->count, t->id, t->type);
    squad_local_pay_tickets(c, tickets, "Global Nemesis");
}

// Each poll while the world is up: the offer waiting in the claim record (memory only, so a restart or a return to
// the title needs it again), and its claim (the slot's last claimed index reached the offer's).
static void reward_watch(Cpu *c, uint64_t H) {
    if (st.offer < 0 || !H) return;
    uint64_t rec = rd64(H + 0xcb8);
    if (!plausible(rec)) return;
    uint32_t last;
    memcpy(&last, (const void *)(uintptr_t)(rec + 4 + (uint64_t)st.offer_slot * 4), 4);
    if (last >= claim_index(st.offer)) {
        rt_log("sim nemesis: event %lld's reward claimed in Online > Rewards", (long long)st.offer);
        reward_pay(c, st.offer_pay, st.offer_rp, "claimed");
        mark_claimed(st.offer);
        st.offer = -1, dirty = 1;
        return;
    }
    uint64_t v = rec + 0x10 + (uint64_t)st.offer_slot * 32;
    if (rd64(v + 8) == rd64(v)) reward_offer(c, H, st.offer_slot, st.offer, st.offer_rp);   // gone: offer it again
}

static void news(Cpu *c, const Now *n, int fresh_session) {
    if (!sim_online_joined()) return;   // the feed runs while in a squad
    static int64_t warned;
    if (perk() == 0 && n->fallen && n->next_appear - now_s() <= 2 * 3600 && warned != n->next_appear) {
        warned = n->next_appear;   // Pathfinders' rank 8 perk: word of the next Nemesis two hours ahead
        const char *names[32];
        int divs[32], ids[32], k = sim_roster_squad(names, divs, ids, 32);
        if (k > 0) {
            char line[160];
            snprintf(line, sizeof line, "%s\nScouts say a Nemesis drops within two hours.", names[0]);
            sim_notice_queue_from(44, line, ids[0]);
        }
    }
    if (fresh_session && !n->fallen) sim_notice_queue_num(row_active(n->slot), attempts_left());
    int tenth = (int)((double)n->dealt * 10 / RP_MAX);
    if (tenth > 9) tenth = 9;
    if (!n->fallen && tenth > st.tenth) {   // only the latest tenth after an absence, not a burst
        st.tenth = tenth, dirty = 1;
        sim_notice_queue_num(row_tenth(n->slot, tenth), attempts_left());
    }
    if (n->fallen && !st.fell) {
        st.fell = 1, dirty = 1;
        sim_notice_queue_num(row_fallen(n->slot), 0);   // defeated: nothing left to attempt
        int took_part = st.attempts > 0;
        int np = participants(), place = took_part ? place_of(st.yours, n->crowd) : 0;
        rt_log("sim nemesis: event %lld fell; you %s (place %d of %d, %llu RP)", (long long)n->event,
               took_part ? "took part" : "did not take part", place, np + took_part, (unsigned long long)st.yours);
        if (took_part) {
            // The set for taking part and the extras for a big share. The DE's Global Nemesis Rewards screen reads
            // a reward list we can't fill yet, so the set is paid at the fall in Material Tickets, the ticket
            // currency the game pays everything online in: 240 (about a level 50-60 mission's pay), +120 top quarter,
            // +120 top ten (in place of the rare materials until the item path is found).
            unsigned pay = 240;
            if (place <= (np + 1) / 4) pay += 120;
            if (place <= 10) pay += 120;
            // The rank 8 perks at the claim (the division you are in now). Those that act in the fight (drops,
            // part breaks) wait for the fight; until then each is a same-size stand-in in tickets (a perk
            // whose hook isn't found gets a substitute of the same size and kind).
            int pk = perk();
            if (pk == 1 || pk == 5) pay += pay / 10;                      // Interceptors, Prospectors: +10%
            else if (pk == 2 || pk == 3 || pk == 4 || pk == 6) pay += 60;  // Harriers, Reclaimers, Curators, Outfitters
            if (pk >= 0) rt_log("sim nemesis: rank 8 perk of division %d at the claim", pk + 1);
            // The set waits in Online > Rewards > Global Nemesis Rewards (the material for your RP's tier, the
            // tickets with it), and the game's own rewards-available notice (row 39) says so; paid at the claim
            // (reward_watch). Should the game refuse the entry, it is paid now as before.
            if (reward_offer(c, holder(), n->slot, n->event, st.yours)) {
                st.offer = n->event, st.offer_slot = n->slot, st.offer_rp = st.yours, st.offer_pay = pay;
                sim_notice_queue_num(39, 0);
            } else {
                reward_pay(c, pay, st.yours, "paid at the fall (the Rewards list refused it)");
                mark_claimed(n->event);
            }
            points(place <= 10 ? 1500 : place <= (np + 1) / 4 ? 1000 : 500, "share at the fall");
        }
        if (sim_living()) {   // a squad mate's word on it, in the feed (Living Mira: the talkers are its voices)
            const char *names[32];
            int divs[32], ids[32], k = sim_roster_squad(names, divs, ids, 32);
            if (k > 0) {
                char line[160];
                if (took_part)
                    snprintf(line, sizeof line, "%s\nIt's down! You placed %d of %d. Rewards are waiting.", names[0], place, np + 1);
                else
                    snprintf(line, sizeof line, "%s\nThe Nemesis is down. Next week, then.", names[0]);
                sim_notice_queue_from(44, line, ids[0]);
            }
        }
    }
}

// At start (sim_online_init, after the Online mode's owners): the squad selection screen's banner patches
// (patch set sim_nemesis, recomp/patches-upd.txt) run only while the Nemesis is ours.
void sim_nemesis_init(void) {
    int set = rt_patch_set("sim_nemesis");
    if (set < 0) return;
    int on = sim_owns(OPT_NEMESIS);
    rt_patch_switch(set, on);
    rt_log("sim nemesis: %s", on ? "ours (the squad screen's banners follow our record)" : "not ours: the game's own");
}

// Every controller read (squad_local.c): once connected (Connect to Server) or in a squad, the record goes to the game
// every 10 s.
void sim_nemesis_poll(Cpu *c) {
    static int64_t next_feed, next_save;
    static int logged_event = -2;
    if (!rt_world_loaded()) { sim_recruit_forget(); return; }   // at the title: the next save brings its own party
    if (!sim_owns(OPT_NEMESIS)) return;
    sim_recruit_poll(c);   // the party back after an attempt with recruits (sim_recruit.c)
    int64_t t = now_s();
    uint64_t H = holder();
    damage_read();
    {   // The attempt's end: the battle's end reported it to the holder (patch site main+0x4b21d0 counts the
        // calls). Your share is the boss's damage in it (online the boss's HP was the RP you claimed).
        static uint32_t ends_seen;
        static int ends_init;
        uint8_t *pg = rt_patch_page();
        uint32_t ends = 0;
        if (pg) memcpy(&ends, pg + PG_ENDS, 4);
        if (!ends_init) ends_seen = ends, ends_init = 1;
        if (ends != ends_seen) {
            ends_seen = ends;
            uint64_t a[6];
            memcpy(a, pg + PG_END_ARGS, sizeof a);
            const Target *b = damage_boss();
            uint64_t d = b && b->hp_max >= BOSS_HP_MIN ? b->dealt : 0;
            rt_log("sim nemesis: attempt ended (the game's report: %#llx %#llx %#llx %#llx %#llx %#llx); the boss took %llu",
                   (unsigned long long)a[0], (unsigned long long)a[1], (unsigned long long)a[2], (unsigned long long)a[3],
                   (unsigned long long)a[4], (unsigned long long)a[5], (unsigned long long)d);
            if (sim_online_connected()) sim_nemesis_attempt(damage_split(d));   // counts even when nothing hit home
            sim_recruit_attempt_over();   // recruits leave once the result screen has had its time
            damage_clear(), fight_dealt = 0, next_feed = 0;
        }
    }
    {   // the attempt going on: the boss's damage so far (the RP bar falls with it, fed every second)
        const Target *b = damage_boss();
        uint64_t d = b && b->hp_max >= BOSS_HP_MIN ? b->dealt : 0;
        if (d != fight_dealt) {
            if (!fight_dealt) {
                rt_log("sim nemesis: attempt: the boss (HP %u) took its first hit", b->hp_max);
            }
            fight_dealt = d;
        }
    }
    if (!sim_online_connected() || !H) return;   // online, the record came with logging in
    if (!ready()) return;   // the save's record (per save: once the mod state of the loaded save is in)
    if (t < st.seen) t = st.seen;   // the clock went back: the world doesn't
    if (t > st.seen) st.seen = t, dirty = 1;
    if (t >= st.reset_at) st.attempts_today = 0, st.reset_at = next_reset(t), dirty = 1;
    static int64_t next_watch;
    if (next_feed && t >= next_watch) next_watch = t + 2, reward_watch(c, H);   // after a feed: the slots are ours
    // per save the values reach the mod state each second (its file is written at the game's next save)
    if (t >= next_save) next_save = t + (per_save() ? 1 : 30), persist();
    if (t < next_feed) return;
    next_feed = t + (fight_dealt ? 1 : 10);
    Now n = state_now(t);
    if (n.event != logged_event) {
        logged_event = (int)n.event;
        rt_log("sim nemesis: event %lld, slot %d, appeared %lld, %llu of %d RP down (yours %llu)%s", (long long)n.event,
               n.slot, (long long)n.appear, (unsigned long long)n.dealt, RP_MAX, (unsigned long long)st.yours,
               n.fallen ? ", fallen" : "");
    }
    static int64_t joined_at;   // test knob XCX_SIM_NEMESIS_ATTEMPT=<RP>@<seconds in a squad>: an attempt, for tests
    if (sim_online_joined() && !joined_at) joined_at = t;
    {
        static int done;
        const char *e = cfg_get("XCX_SIM_NEMESIS_ATTEMPT");
        unsigned long long amt = 0;
        int after = 0;
        if (!done && joined_at && e && *e && sscanf(e, "%llu@%d", &amt, &after) >= 1 && t >= joined_at + after)
            done = 1, sim_nemesis_attempt(amt), n = state_now(t);
    }
    static int joined_before;
    int fresh = sim_online_joined() && !joined_before;
    joined_before = sim_online_joined();
    feed(c, H, &n, t);
    news(c, &n, fresh);
}
