// Divisions (simulated online, Living Mira): division points, ten ranks, a
// perk every even rank, the weekly ranking of the eight divisions and the daily division supply. The Wii U's division
// system is still in the DE's data and is what this reads: SCL_GetUnionPoint (points per activity: a base and a
// multiplier per division), SCL_OnlineParam UN_PntArg01..08 (a factor per division, percent), SCL_KizunaLv (the ten
// rank thresholds and the ticket amount per rank). The DE's code no longer reads those tables (only their names are
// left), so the counting is ours: what the player does is read from the game's own play statistics.
//
// Play statistics: the achievements count statistics by id (SCL_CountStatsList StatsID 512..), and main+0x500054 reads
// one: a u32 at [main+0x4e4054's block] + 0x171B0 + (id - 512) * 4, that block being the game data object + 0x79A78
// (runtime/achievements.c), so a statistic is at game data + STATS + (id - 512) * 4. Their meaning comes from the
// achievements that use them (SCL_AchiveList, by StatsID): enemies defeated per family (512..543, 588..641, 705),
// missions completed (545), treasure opened (549), collectibles obtained (550), battle spoils opened (553), landmarks
// (548), areas (662), sightseeing spots (663), data probes installed (670), FrontierNav revenue (672), miranium mined
// (673), characters spoken to (567), achievements unlocked (560), the eight manufacturers' levels (788..795). Once a
// second the ledger takes the change of each since the last look; a decrease or a jump of more than JUMP events is a
// save being loaded, and only moves the baseline.
//
// The ledger: points per division, kept for every division (coming back finds them), counted for
// the division the player is in at that moment. They count only in Living Mira while in one of our squads (our session,
// Simulated or Hybrid's Join Your Division). Sources: the player's play (above, the game's table), squad tasks (a
// target the player counted on cleared, all five), the squad share (one point per online division mate in the
// squad per five minutes in which the player played, at most 300 a day), and later milestones through
// sim_div_points (Global Nemesis: at most 4,000 per appearance). Rank: the highest SCL_KizunaLv level whose
// LevelUnionPoint the points reach; each rank-up pays its MaxRewardTicket in Material Tickets once (rank 10 capped at
// 2,500), and every even rank unlocks a perk (2 daily supply, 4 squad tasks, 6 Division Support, 8 Global Nemesis,
// 10 the division's signature). The weekly winner earns 10% more points the next week.
//
// Built in and opt-out: the points, the weekly ranking and the winner's bonus are the runtime's own;
// ranks, their gifts and every perk (supply, squad task tickets, Division Support, the Nemesis and signature perks)
// belong to the Division ranks mod (mod id sim-online.division-ranks, part of the Simulated Online group, installed and
// on by default; tools/data/sim-online/mods/), which switches them on by naming the feature RANKS_FEATURE in its
// mod.json. Its tables are the game's own (the Wii U's), so a mod can tune the ladder through the bdat merge. With the
// mod off, points still count and the division notices show points only.
//
// Kept per save, in the mod state file beside each save slot (runtime/mod_state.c, docs/mod-state.md; : never in
// the game's save): the points, the week and the share under the runtime owner CORE_OWNER, the ranks, gifts paid and
// the last supply day under the ranks mod's id (dormant while it is off). Loading another save brings that save's
// ledger. What is once a day per player, not per save, stays in the profile (<profile>/sim-online/divisions-day.txt:
// the last daily supply and today's squad share), so switching saves never pays a second supply or share the same day.
// The first save loaded without a ledger takes over an older build's <profile>/sim-online/divisions.txt (renamed
// .migrated). With mod state off (XCX_MOD_STATE=0) the ledger is that one profile file, and there are no ranks.
#include "cfg.h"
#include "host.h"
#include "mod_state.h"
#include "sim_div_card.h"
#include "platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int rt_world_loaded(void);   // romfs_mods.c

#define GAMEDATA_PTR 0x1DC1408ull   // main + this: the game data object (null until a save is loaded)
#define STATS 0x90C28u              // game data + this: count statistic 512 (see the top)
#define FUNDS 0x1B5CCu              // game data + this: funds, u32 (runtime/cheats.c, capped by the game at 99,999,999)
#define MIRANIUM 0x1B5D0u           // game data + this: miranium, u32 (runtime/save_meta.c)
#define LEADER_POS 0x1f97ea0ull     // main + this: the party leader's position, three floats (world_probe.c)
#define TABLE_HASH_FN 0x3dd6e0ull   // main+: a data table by its name hash
#define CELL_FN 0x3ddbccull         // main+: a cell (table, column name, row id)
#define TICKET_FN 0x15d7ecull       // main+: add Material Tickets (object, amount, 1), squad_local.c
#define TICKET_OBJ 0x1d55a20ull     // main+: the pointer to the pointer to TICKET_FN's object
#define T_UNIONPOINT 0x9C6A776Du    // SCL_GetUnionPoint
#define T_ONLINEPARAM 0x4155A5BBu   // SCL_OnlineParam
#define T_KIZUNALV 0x1E253F11u      // SCL_KizunaLv
#define NOTICE_DIV 42u              // "Scout Level Up Reward 3", retitled Division (sim_text.c): name + one line
#define NOTICE_REWARDS 37u          // the game's own "Division Rewards Available"
#define ITEM_ADD_FN 0x13e8bcull     // main+: add one item (type, id, &out u32): the Division Rewards claim's call
#define T_SALARY 0x8563D052u        // SCL_Unionsalary: row d+1 = division d+1, item1Type / itm1ID (a battle item)
#define CORE_OWNER "sim-online"     // the mod state's runtime owner of the points (always read)
#define RANKS_FEATURE "sim-online.division-ranks"   // the feature the Division ranks mod names in its mod.json

enum { DIVS = 8, KINDS = 15, RANKS = 10, STAT_FIRST = 512, STAT_LAST = 815, NSTATS = STAT_LAST - STAT_FIRST + 1,
       JUMP = 400, SHARE_CAP = 300, NEMESIS_CAP = 4000, GIFT_CAP = 2500 };

// The activity kinds, in SCL_GetUnionPoint's row order (row id = kind + 1).
enum { K_ENEMY, K_NAMED, K_QUEST, K_COLLECT, K_DISCOVER, K_PROBE, K_TREASURE, K_RENTAL, K_CHAT, K_DEAL, K_DYING,
       K_ACHIEVEMENT, K_ARMS, K_CM, K_RARE };
static const char *const kind_names[KINDS] = {"enemy", "named", "quest", "collectible", "discovery", "data probe",
    "treasure", "scouting", "talk", "deal", "last words", "achievement", "manufacturer", "company", "rare resource"};
static const char *const div_cols[DIVS] = {"UNI_PATHFINDER", "UNI_INTERCEPTOR", "UNI_AVALANCHE", "UNI_TESTAMENT",
    "UNI_COLLEPEDIAN", "UNI_LANDBANK", "UNI_ARMS", "UNI_COMPANION"};
static const char *const div_names[DIVS] = {"Pathfinders", "Interceptors", "Harriers", "Reclaimers", "Curators",
    "Prospectors", "Outfitters", "Mediators"};
static const char *const div_short[DIVS] = {"Pathfinder", "Interceptor", "Harrier", "Reclaimer", "Curator",
    "Prospector", "Outfitter", "Mediator"};

// What the game's tables say, with the values the DE ships as the fallback (a table that can't be read logs so).
static unsigned base_pt[KINDS] = {5, 30, 20, 1, 10, 10, 10, 10, 5, 50, 25, 1, 5, 2, 30};
static unsigned mult[KINDS][DIVS] = {
    {2, 5, 3, 1, 2, 1, 3, 3}, {1, 3, 5, 1, 3, 1, 2, 2}, {3, 4, 3, 2, 2, 2, 1, 5}, {1, 1, 1, 1, 5, 3, 1, 1},
    {3, 1, 1, 3, 3, 4, 1, 1}, {5, 1, 1, 4, 2, 3, 3, 1}, {3, 1, 1, 5, 1, 1, 2, 2}, {1, 2, 3, 3, 1, 1, 1, 4},
    {1, 1, 1, 1, 1, 1, 1, 2}, {1, 1, 2, 1, 1, 1, 1, 2}, {1, 1, 1, 1, 1, 1, 1, 1}, {3, 2, 2, 3, 3, 2, 3, 2},
    {2, 2, 2, 2, 1, 3, 5, 1}, {2, 3, 2, 2, 1, 3, 4, 1}, {1, 1, 1, 1, 2, 5, 1, 1}};
static unsigned pnt_arg[DIVS] = {100, 100, 100, 100, 100, 100, 100, 100};
// Our balance: the game's
// multipliers make an hour in Interceptors' style worth over three times one in Reclaimers'; these factors (percent,
// on top of the game's UN_PntArg) bring an in-style hour to about 2,300 points in every division.
static const unsigned balance[DIVS] = {150, 60, 100, 200, 105, 70, 130, 105};
// The Division ranks mod's curve: rank 6 at about 12 hours, rank 10 at about 25, at 2,300 points an hour. The
// game's SCL_KizunaLv (the Wii U's 141,500 for rank 10, some 60 hours here) gives only the rank-up gifts now.
static unsigned rank_pts[RANKS] = {0, 1000, 3500, 8000, 16000, 28000, 36000, 44000, 51000, 58000};
static unsigned rank_gift[RANKS] = {300, 400, 600, 700, 800, 950, 1100, 1400, 1900, 9999};
static int tables_read;

// Which statistic feeds which kind; RARE counts each MIRANIUM_STEP of miranium mined as one (assumption: the DE has
// no rare-resource statistic; a probe network's mining stands in).
enum { MIRANIUM_STEP = 1000 };
static int stat_kind(int id) {
    if ((id >= 512 && id <= 543) || (id >= 588 && id <= 641) || id == 705) return K_ENEMY;
    switch (id) {
    case 545: return K_QUEST;
    case 550: return K_COLLECT;
    case 548: case 662: case 663: return K_DISCOVER;
    case 670: return K_PROBE;
    case 549: case 553: return K_TREASURE;
    case 567: return K_CHAT;
    case 560: return K_ACHIEVEMENT;
    default: return (id >= 788 && id <= 795) ? K_ARMS : -1;
    }
}

// ---- the saved state
static struct {
    double pts[DIVS];
    int rank[DIVS], gift[DIVS];     // rank now; the highest rank whose gift was paid
    long supply_day;                 // the last day (local, days since 1970) the supply was paid
    long share_day; int share_pts;   // the squad share today
    long nem_event; int nem_pts;     // Global Nemesis points this appearance
    long week; double week_pts[DIVS];   // this week (Monday-based week number) and the player's points per division
    long last_week; int last_winner; // the week whose winner was announced, and the winner (-1 none)
    long mastery_secs, nudge_week;   // play in a mastered division since the last nudge; the week of that nudge
} S = {.last_winner = -1};
static int loaded, dirty;
static uint64_t saved_at;

static uint64_t now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

// Local calendar: days since 1970 of the local date, and Monday-based weeks (1970-01-01 was a Thursday).
static int day_test_offset;   // test knob XCX_SIM_DIV_DAYS (sim_div_test.c): days added to the clock
static long today(void) {
    time_t t = time(NULL) + (time_t)day_test_offset * 86400;
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    // days since 1970-01-01 of the local date
    int y = lt.tm_year + 1900, m = lt.tm_mon + 1, d = lt.tm_mday;
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static long week_of(long day) { return (day + 3) / 7; }   // weeks start on Mondays (day 0 was a Thursday)
static double week_fraction(void) {   // how far into the week we are, 0..1
    time_t t = time(NULL) + (time_t)day_test_offset * 86400;
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    long d = today();
    double into = (double)((d + 3) % 7) + (lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec) / 86400.0;
    return into / 7.0;
}

static void state_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/divisions.txt", cfg && cfg->profile ? cfg->profile : ".");
}

static int per_save(void) { return mod_state_on(); }

static void load(void) {
    if (loaded || per_save()) return;
    loaded = 1;
    char path[1300];
    state_path(path, sizeof path);
    uint64_t n = 0;
    char *t = (char *)plat_file_read(path, &n);
    if (!t) { rt_log("sim div: no saved state yet (%s)", path); return; }
    for (char *line = strtok(t, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        int d, r, g;
        double p;
        long a;
        int b;
        if (sscanf(line, "div %d %lf %d %d", &d, &p, &r, &g) == 4 && d >= 0 && d < DIVS)
            S.pts[d] = p, S.rank[d] = r, S.gift[d] = g;
        else if (sscanf(line, "supply %ld", &a) == 1) S.supply_day = a;
        else if (sscanf(line, "share %ld %d", &a, &b) == 2) S.share_day = a, S.share_pts = b;
        else if (sscanf(line, "nemesis %ld %d", &a, &b) == 2) S.nem_event = a, S.nem_pts = b;
        else if (sscanf(line, "lastweek %ld %d", &a, &b) == 2) S.last_week = a, S.last_winner = b;
        else if (!strncmp(line, "week ", 5)) {
            char *q = line + 5, *e;
            S.week = strtol(q, &e, 10);
            for (int k = 0; k < DIVS && e && *e; k++) q = e, S.week_pts[k] = strtod(q, &e);
        }
    }
    free(t);
    rt_log("sim div: state loaded (%s)", path);
}

static void save(int now) {
    uint64_t ms = now_ms();
    if (per_save() || !dirty || (!now && ms - saved_at < 5000)) return;
    char path[1300], buf[2048];
    state_path(path, sizeof path);
    char dir[1300];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, plat_file_mkdir_p(dir);
    size_t n = (size_t)snprintf(buf, sizeof buf, "divisions 1\n");
    for (int d = 0; d < DIVS; d++)
        n += (size_t)snprintf(buf + n, sizeof buf - n, "div %d %.1f %d %d\n", d, S.pts[d], S.rank[d], S.gift[d]);
    n += (size_t)snprintf(buf + n, sizeof buf - n, "supply %ld\nshare %ld %d\nnemesis %ld %d\nlastweek %ld %d\nweek %ld",
                          S.supply_day, S.share_day, S.share_pts, S.nem_event, S.nem_pts, S.last_week, S.last_winner, S.week);
    for (int d = 0; d < DIVS; d++) n += (size_t)snprintf(buf + n, sizeof buf - n, " %.1f", S.week_pts[d]);
    n += (size_t)snprintf(buf + n, sizeof buf - n, "\n");
    if (plat_file_write_atomic(path, buf, n)) dirty = 0, saved_at = ms;
}

// ---- per save (mod state)
static char ranks_owner[64];   // the enabled mod that turns ranks on ("" none)
static int ranks_on;
static uint32_t seen_loads = 0xffffffffu;   // mod_state_loads() the ledger was last read at
static int have_base;   // (play statistics, below) 0: take a new baseline
static uint32_t base[NSTATS];   // (play statistics, below) the last statistics read
__attribute__((constructor)) static void own_section(void) { mod_state_owner(CORE_OWNER); }

static void follow_ranks(void) {
    char o[64] = "";
    int on = per_save() && mod_state_feature(RANKS_FEATURE, o, sizeof o);
    static int told;
    if (!told || on != ranks_on || strcmp(o, ranks_owner)) {
        told = 1;
        rt_log("sim div: ranks %s%s%s", on ? "on (mod " : "off (the Division ranks mod is not enabled)", on ? o : "",
               on ? ")" : "");
        ranks_on = on;
        snprintf(ranks_owner, sizeof ranks_owner, "%s", o);
        seen_loads = 0xffffffffu;   // read the ranks' values (or drop them)
    }
}

static int got(const char *owner, const char *fmt, int d, uint32_t *v) {
    char name[48];
    snprintf(name, sizeof name, fmt, d);
    return mod_state_value(owner, name, v);
}
static void put(const char *owner, const char *fmt, int d, uint32_t v) {
    char name[48];
    snprintf(name, sizeof name, fmt, d);
    mod_state_set_value(owner, name, v);
}

// Once a day per player (whatever the save): the last supply day and today's squad share, in the profile.
static struct { long supply_day, share_day, prize_week; int share_pts, read; } P;
static void day_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/divisions-day.txt", cfg && cfg->profile ? cfg->profile : ".");
}
static void day_read(void) {
    if (P.read) return;
    P.read = 1;
    char path[1300];
    day_path(path, sizeof path);
    uint64_t n = 0;
    char *text = (char *)plat_file_read(path, &n);
    if (!text) return;
    char *r = realloc(text, (size_t)n + 1);
    if (!r) { free(text); return; }
    text = r;
    text[n] = 0;
    sscanf(text, "supply %ld share %ld %d prize %ld", &P.supply_day, &P.share_day, &P.share_pts, &P.prize_week);
    free(text);
}
// S's once-a-day fields from the profile (after a save's ledger was read), and back (when they changed).
static void day_in(void) {
    day_read();
    if (P.supply_day > S.supply_day) S.supply_day = P.supply_day;   // (a migrated ledger may know a later one)
    S.share_day = P.share_day, S.share_pts = P.share_pts;
}
static int day_dirty;   // P changed on its own (the weekly prize)
static void day_out(void) {
    if (!day_dirty && P.supply_day == S.supply_day && P.share_day == S.share_day && P.share_pts == S.share_pts) return;
    day_dirty = 0;
    P.supply_day = S.supply_day, P.share_day = S.share_day, P.share_pts = S.share_pts;
    char path[1300], dir[1300], buf[96];
    day_path(path, sizeof path);
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, plat_file_mkdir_p(dir);
    int n = snprintf(buf, sizeof buf, "supply %ld share %ld %d prize %ld\n", P.supply_day, P.share_day, P.share_pts,
                     P.prize_week);
    plat_file_write_atomic(path, buf, (size_t)n);
}

// The older build's one profile file: the first save loaded without a ledger takes it over.
static int migrate(void) {
    char path[1300], done[1320];
    state_path(path, sizeof path);
    if (!plat_file_exists(path)) return 0;
    uint64_t n = 0;
    char *text = (char *)plat_file_read(path, &n);
    if (!text) return 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        int d, r, g, b;
        double pt;
        long a;
        if (sscanf(line, "div %d %lf %d %d", &d, &pt, &r, &g) == 4 && d >= 0 && d < DIVS)
            S.pts[d] = pt, S.rank[d] = r, S.gift[d] = g;
        else if (sscanf(line, "supply %ld", &a) == 1) S.supply_day = a;
        else if (sscanf(line, "share %ld %d", &a, &b) == 2) S.share_day = a, S.share_pts = b;
        else if (sscanf(line, "nemesis %ld %d", &a, &b) == 2) S.nem_event = a, S.nem_pts = b;
        else if (sscanf(line, "lastweek %ld %d", &a, &b) == 2) S.last_week = a, S.last_winner = b;
        else if (!strncmp(line, "week ", 5)) {
            char *q = line + 5, *e;
            S.week = strtol(q, &e, 10);
            for (int k = 0; k < DIVS && e && *e; k++) q = e, S.week_pts[k] = strtod(q, &e);
        }
    }
    free(text);
    snprintf(done, sizeof done, "%s.migrated", path);
    int moved = plat_file_replace(path, done);
    rt_log("sim div: this save takes over the ledger of %s%s", path, moved ? " (renamed .migrated)" : " (NOT renamed)");
    return 1;
}

// The ledger of the save the game holds, after each load (or the ranks mod switched).
static void sync_in(void) {
    uint32_t l = mod_state_loads();
    if (l == seen_loads) return;
    seen_loads = l;
    memset(&S, 0, sizeof S);
    S.last_winner = -1;
    have_base = 0;   // the statistics of another save: a new baseline
    uint32_t v;
    int any = mod_state_value(CORE_OWNER, "week", &v);
    if (!any && migrate()) {
        dirty = 1;
    } else {
        if (any) S.week = v;
        for (int d = 0; d < DIVS; d++) {
            if (got(CORE_OWNER, "div/%d/points", d + 1, &v)) S.pts[d] = v / 10.0;
            if (got(CORE_OWNER, "week/%d", d + 1, &v)) S.week_pts[d] = v / 10.0;
        }
        if (mod_state_value(CORE_OWNER, "lastweek", &v)) S.last_week = v;
        if (mod_state_value(CORE_OWNER, "lastwinner", &v)) S.last_winner = (int)v - 1;
        if (mod_state_value(CORE_OWNER, "nemesis/event", &v)) S.nem_event = v;
        if (mod_state_value(CORE_OWNER, "nemesis/points", &v)) S.nem_pts = (int)v;
        if (ranks_on) {
            for (int d = 0; d < DIVS; d++) {
                if (got(ranks_owner, "div/%d/rank", d + 1, &v)) S.rank[d] = (int)v;
                if (got(ranks_owner, "div/%d/gift", d + 1, &v)) S.gift[d] = (int)v;
            }
            if (mod_state_value(ranks_owner, "mastery/secs", &v)) S.mastery_secs = v;
            if (mod_state_value(ranks_owner, "mastery/nudgeweek", &v)) S.nudge_week = v;
        }
        dirty = 0;
    }
    if (!ranks_on) memset(S.rank, 0, sizeof S.rank), memset(S.gift, 0, sizeof S.gift);
    day_in();
    double all = 0;
    for (int d = 0; d < DIVS; d++) all += S.pts[d];
    char mast[96] = "";
    for (int d = 0; d < DIVS; d++)
        if (ranks_on && S.rank[d] >= RANKS) snprintf(mast + strlen(mast), sizeof mast - strlen(mast), "%s%s", mast[0] ? ", " : "", div_names[d]);
    rt_log("sim div: ledger of this save read (%.0f points in all, ranks %s)%s%s", all, ranks_on ? "on" : "off",
           mast[0] ? "; mastered: " : "", mast);
}

static void store(void) {
    if (!dirty) return;
    dirty = 0;
    day_out();
    mod_state_set_value(CORE_OWNER, "week", (uint32_t)S.week);
    for (int d = 0; d < DIVS; d++) {
        put(CORE_OWNER, "div/%d/points", d + 1, (uint32_t)llround(S.pts[d] * 10));
        put(CORE_OWNER, "week/%d", d + 1, (uint32_t)llround(S.week_pts[d] * 10));
    }
    mod_state_set_value(CORE_OWNER, "lastweek", (uint32_t)S.last_week);
    mod_state_set_value(CORE_OWNER, "lastwinner", (uint32_t)(S.last_winner + 1));
    mod_state_set_value(CORE_OWNER, "nemesis/event", (uint32_t)S.nem_event);
    mod_state_set_value(CORE_OWNER, "nemesis/points", (uint32_t)S.nem_pts);
    if (ranks_on) {
        for (int d = 0; d < DIVS; d++) {
            put(ranks_owner, "div/%d/rank", d + 1, (uint32_t)S.rank[d]);
            put(ranks_owner, "div/%d/gift", d + 1, (uint32_t)S.gift[d]);
        }
        mod_state_set_value(ranks_owner, "mastery/secs", (uint32_t)S.mastery_secs);
        mod_state_set_value(ranks_owner, "mastery/nudgeweek", (uint32_t)S.nudge_week);
    }
}

// The ledger is the one of the save the game holds (always so in file mode).
static int state_ready(void) { return !per_save() || (seen_loads == mod_state_loads() && mod_state_current()); }

// ---- the game's tables
static uint64_t gcall(Cpu *c, uint64_t fn, int n, uint64_t a, uint64_t b, uint64_t d) {
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    uint64_t r = rt_call(c, m->base + fn, n, a, b, d);
    *c = saved;
    return r;
}

static unsigned cell(Cpu *c, uint64_t t, const char *col, unsigned id) {
    static char names[16][32];   // column names in host memory the guest reads (the address space is shared)
    static unsigned nn;
    char *nm = names[nn++ % 16];
    snprintf(nm, sizeof names[0], "%s", col);
    return (unsigned)gcall(c, CELL_FN, 3, t, (uint64_t)(uintptr_t)nm, id);
}

static void read_tables(Cpu *c) {
    if (tables_read) return;
    tables_read = 1;
    uint64_t t = gcall(c, TABLE_HASH_FN, 1, T_UNIONPOINT, 0, 0);
    if (t) {
        for (int k = 0; k < KINDS; k++) {
            unsigned b = cell(c, t, "BasePointNormall", (unsigned)k + 1) & 0xffff;
            if (b) base_pt[k] = b;
            for (int d = 0; d < DIVS; d++) {
                unsigned v = cell(c, t, div_cols[d], (unsigned)k + 1) & 0xff;
                if (v) mult[k][d] = v;
            }
        }
    }
    uint64_t op = gcall(c, TABLE_HASH_FN, 1, T_ONLINEPARAM, 0, 0);
    if (op)
        for (int d = 0; d < DIVS; d++) {   // UN_PntArg01..08 are rows 35..42
            unsigned v = cell(c, op, "Value", 35u + (unsigned)d);
            if (v && v <= 10000) pnt_arg[d] = v;
        }
    uint64_t kz = gcall(c, TABLE_HASH_FN, 1, T_KIZUNALV, 0, 0);
    if (kz)
        for (int r = 0; r < RANKS; r++) {
            unsigned p = cell(c, kz, "LevelUnionPoint", (unsigned)r + 1), g = cell(c, kz, "MaxRewardTicket", (unsigned)r + 1);
            (void)p;   // the thresholds are the mod's curve (rank_pts), not the Wii U's
            if (g) rank_gift[r] = g & 0xffff;
        }
    rt_log("sim div: tables: points %s, factors %s, ranks %s; enemy %u x%u..%u, rank 2 at %u, rank 10 at %u",
           t ? "SCL_GetUnionPoint" : "built in", op ? "SCL_OnlineParam" : "built in", kz ? "SCL_KizunaLv" : "built in",
           base_pt[K_ENEMY], mult[K_ENEMY][0], mult[K_ENEMY][1], rank_pts[1], rank_pts[9]);
}

// ---- notices and rewards
static void tickets(Cpu *c, unsigned n, const char *why) {
    const RtLoaded *m = ldr_module(0);
    uint64_t p = m ? *(const uint64_t *)(uintptr_t)(m->base + TICKET_OBJ) : 0;
    uint64_t obj = p ? *(const uint64_t *)(uintptr_t)p : 0;
    if (!n || !obj) { rt_log("sim div: %u Material Tickets (%s) not paid: no ticket object", n, why); return; }
    gcall(c, TICKET_FN, 3, obj, n, 1);
    rt_log("sim div: %u Material Tickets (%s)", n, why);
}

static uint64_t gamedata(void) {
    const RtLoaded *m = ldr_module(0);
    return m ? *(const uint64_t *)(uintptr_t)(m->base + GAMEDATA_PTR) : 0;
}

static void credits(unsigned n, const char *why) {
    uint64_t g = gamedata();
    if (!g || !n) return;
    uint32_t *f = (uint32_t *)(uintptr_t)(g + FUNDS);
    uint64_t v = (uint64_t)*f + n;
    *f = (uint32_t)(v > 99999999u ? 99999999u : v);
    rt_log("sim div: %u credits (%s)", n, why);
}

static void miranium(unsigned n, const char *why) {
    uint64_t g = gamedata();
    if (!g || !n) return;
    uint32_t *f = (uint32_t *)(uintptr_t)(g + MIRANIUM);
    uint64_t v = (uint64_t)*f + n;
    *f = (uint32_t)(v > 999999u ? 999999u : v);   // the game keeps it under the storage cap at its next change
    rt_log("sim div: %u miranium (%s)", n, why);
}

static void notice(const char *top, const char *line) {
    char buf[160];
    snprintf(buf, sizeof buf, "%s\n%s", top, line);
    sim_notice_queue(NOTICE_DIV, buf);
}

static const char *const perk_names[6] = {"", "daily supply", "squad task perk", "Division Support", "Global Nemesis perk",
                                          "signature perk"};

// ---- the ledger
static int player_div(void) { return sim_roster_own_division(); }

// Counting now: Living Mira, our squad session, a division.
static int counting(void) {
    return sim_online_active() && sim_living() && online_session() == SESSION_SIM && player_div() >= 0 && state_ready();
}

// Classic BLADE (runtime/blade.c) levels on the play points this ledger counts. These weak stand-ins keep a build
// without blade.c linking: the feature is then off and gets nothing.
__attribute__((weak)) int blade_on(char *owner, unsigned cap) { (void)owner, (void)cap; return 0; }
__attribute__((weak)) void blade_add_points(double amount) { (void)amount; }
static int blade_feature(void) { char owner[64]; return blade_on(owner, sizeof owner); }

// The player's own play counts while either the ranks side counts or Classic BLADE is on, which needs only a division
// (simulated online and Living Mira may be off).
static int counting_play(void) { return counting() || (blade_feature() && player_div() >= 0 && state_ready()); }

static int rank_of(double p) {
    int r = 1;
    for (int k = 1; k < RANKS; k++)
        if (p >= rank_pts[k]) r = k + 1;
    return r;
}

static Cpu *cur_cpu;   // the controller read's, for rank-up gifts paid during a poll
void sim_div_suggest_line(char *out, size_t cap);   // mastery (below)
int sim_div_support_live(void);   // sim_div_support.c: Division Support's buff is applied in game

static void rank_check(int d) {
    if (!ranks_on && per_save()) return;   // ranks are the Division ranks mod's
    int r = rank_of(S.pts[d]);
    if (r <= S.rank[d]) return;
    int old = S.rank[d];
    S.rank[d] = r;
    dirty = 1;
    unsigned paid = 0;
    for (int k = (S.gift[d] > old ? S.gift[d] : old) + 1; k <= r; k++) {
        unsigned g = rank_gift[k - 1] > GIFT_CAP ? GIFT_CAP : rank_gift[k - 1];
        if (cur_cpu && k >= 2) tickets(cur_cpu, g, "rank-up gift"), paid += g;
        S.gift[d] = k;
    }
    if (old && d == player_div()) {   // the banner; not for a ledger just read. Rank 10: mastery and what next
        char next[96] = "";
        if (r >= RANKS) sim_div_suggest_line(next, sizeof next);
        sim_div_moment_rankup(d, r, paid, next);
        if (r >= RANKS) S.mastery_secs = 0, rt_log("sim div: %s mastered; %s", div_names[d], next[0] ? next : "no division left to suggest");
    }
    char top[40], line[64];
    snprintf(top, sizeof top, "Rank %d %s", r, div_short[d]);
    // honest about perks not built yet (the card and the banner say "coming" too): Division Support until its buff
    // call is found, the five rank 10 signatures without a hook
    int built = r == 6 ? sim_div_support_live() : r == 10 ? (d == 0 || d == 5 || d == 7) : 1;
    if (r >= RANKS) snprintf(line, sizeof line, built ? "Mastered: its signature stays with you" : "Mastered (signature perk coming)");
    else if (r % 2 == 0) snprintf(line, sizeof line, built ? "Rank %d: %s unlocked" : "Rank %d: %s coming", r, perk_names[r / 2]);
    else snprintf(line, sizeof line, "Reached rank %d with the %s", r, div_names[d]);
    notice(top, line);
    rt_log("sim div: %s rank %d -> %d (%.0f points)", div_names[d], old, r, S.pts[d]);
}

static int fever(int d) { return S.last_winner == d && S.last_week == week_of(today()); }

// Points to division d (already scaled by the caller where the table's multipliers apply).
// real: the player's own play (BLADE levels count it too); 0 for the squad share and test points.
static void add_points(int d, double p, const char *why, int real) {
    if (d < 0 || d >= DIVS || p <= 0) return;
    p = p * pnt_arg[d] / 100.0;
    if (fever(d)) p *= 1.10;   // last week's winner
    if (real) blade_add_points(p);
    S.pts[d] += p;
    long w = week_of(today());
    if (S.week != w) {   // a new week: the old one's ranking first (poll does it), then start counting
        S.week = w;
        memset(S.week_pts, 0, sizeof S.week_pts);
    }
    S.week_pts[d] += p;
    dirty = 1;
    if (S.rank[d]) rt_log("sim div: +%.0f %s (%s), %.0f in all, rank %d", p, div_names[d], why, S.pts[d], S.rank[d]);
    else rt_log("sim div: +%.0f %s (%s), %.0f in all", p, div_names[d], why, S.pts[d]);
    rank_check(d);
}

int sim_div_rank(int d) {
    load();
    if (!ranks_on && per_save()) return 0;   // no ranks without the Division ranks mod
    return d >= 0 && d < DIVS ? (S.rank[d] ? S.rank[d] : 1) : 0;
}
double sim_div_points_of(int d) { load(); return d >= 0 && d < DIVS ? S.pts[d] : 0; }

// ---- mastery: rank 10 masters a division. Its rank 10 signature stays with the player for good: full strength
// while in that division, half in any other. The eight signatures touch eight different things (probe revenue, indigen
// EXP, tyrant drops, treasure, collectibles, miranium, gear sales, affinity and mission credits), so mastering several
// adds small separate bonuses and never stacks one number on itself. Living Mira and the ranks mod only, like every perk.
int sim_div_signature(int d) {   // percent of division d's signature that acts now: 100, 50 or 0
    if (!sim_living() || d < 0 || d >= DIVS || sim_div_rank(d) < RANKS) return 0;
    return d == player_div() ? 100 : 50;
}
int sim_div_mastered(int d) { return d >= 0 && d < DIVS && sim_div_rank(d) >= RANKS; }

// A division that fits how the player plays (the mastery banner and the nudge): the game's own lifetime statistics of
// this save per activity, each against an ordinary hour's count of it (our balance model), so the kind they do far more
// than usual stands out; the division that pays 5x for it (4x counts half) wins. Never the current or a mastered one.
// kind_out: the kind that decided it (-1 none). -1 when every other division is mastered or nothing is read yet.
static const double usual_hour[KINDS] = {70, 1.5, 2.5, 45, 3, 1.2, 2, 1, 1, 1, 1, 1, 2, 5, 8};
int sim_div_suggest(int *kind_out) {
    double cnt[KINDS] = {0};
    if (have_base) {
        for (int i = 0; i < NSTATS; i++) {
            int k = stat_kind(STAT_FIRST + i);
            if (k >= 0) cnt[k] += base[i];
        }
        cnt[K_RARE] += base[673 - STAT_FIRST] / (double)MIRANIUM_STEP;
    }
    static const int used[] = {K_ENEMY, K_QUEST, K_COLLECT, K_DISCOVER, K_PROBE, K_TREASURE, K_ARMS, K_RARE};
    int best = -1, best_kind = -1, me = player_div();
    double best_score = -1;
    for (int d = 0; d < DIVS; d++) {
        if (d == me || sim_div_mastered(d)) continue;
        double score = 0, top = 0;
        int top_kind = -1;
        for (unsigned j = 0; j < sizeof used / sizeof used[0]; j++) {
            int k = used[j];
            double w = mult[k][d] >= 5 ? 1.0 : mult[k][d] == 4 ? 0.5 : 0, s = w * cnt[k] / usual_hour[k];
            score += s;
            if (s > top) top = s, top_kind = k;
        }
        score += S.pts[d] / 100000.0;   // a tie-break toward a division already started
        if (score > best_score) best_score = score, best = d, best_kind = top_kind;
    }
    if (kind_out) *kind_out = best_kind;
    return best;
}
static const char *kind_reason(int k) {   // "you <...>": what the player does a lot of
    switch (k) {
    case K_ENEMY: return "hunt a lot";
    case K_QUEST: return "take on a lot of missions";
    case K_COLLECT: return "pick up everything";
    case K_DISCOVER: return "explore a lot";
    case K_PROBE: return "plant a lot of probes";
    case K_TREASURE: return "open a lot of treasure";
    case K_ARMS: return "upgrade a lot of gear";
    case K_RARE: return "mine a lot of miranium";
    default: return "play the way they need";
    }
}
// "Try next: Curators (you pick up everything)" for the mastery banner; empty when there is none.
void sim_div_suggest_line(char *out, size_t cap) {
    int k, d = sim_div_suggest(&k);
    if (d < 0) { if (cap) out[0] = 0; return; }
    snprintf(out, cap, "Try next: %s (you %s)", div_names[d], kind_reason(k));
}
// For the division card (sim_div_card.c): division d's points, the points of its rank and of the next, its rank.
int sim_div_card_data(int d, double *pts, double *from, double *to, int *rank, int *ranks) {
    load();
    if (d < 0 || d >= DIVS) return 0;
    int on = ranks_on || !per_save(), r = on ? rank_of(S.pts[d]) : 0;
    *pts = S.pts[d], *rank = r, *ranks = on;
    *from = r ? rank_pts[r - 1] : 0, *to = r && r < RANKS ? rank_pts[r] : *from;
    return 1;
}
int sim_div_perk(int rank_needed) {   // the player's current division has this rank (Living Mira, a division)
    if (!sim_living()) return -1;
    int d = player_div();
    return d >= 0 && sim_div_rank(d) > 0 && sim_div_rank(d) >= rank_needed ? d : -1;
}

// Other milestones' points. source: SIM_DIV_*; for NEMESIS, event names the
// appearance (the Nemesis cap is per appearance).
void sim_div_points(int source, int division, double amount, long event) {
    load();
    if (source == SIM_DIV_SIM) return;   // simulated BLADEs: the weekly totals are modeled whole (week_total)
    if (!(source == SIM_DIV_PLAY ? counting_play() : counting()) && source != SIM_DIV_TEST) return;
    if (source == SIM_DIV_NEMESIS) {
        if (S.nem_event != event) S.nem_event = event, S.nem_pts = 0;
        double room = NEMESIS_CAP - S.nem_pts;
        if (amount > room) amount = room;
        if (amount <= 0) return;
        S.nem_pts += (int)amount;
    }
    static const char *const why[] = {"play", "squad task", "squad share", "Global Nemesis", "squad mission", "scouting",
                                      "simulated", "test"};
    add_points(division, amount, why[source], source != SIM_DIV_SHARE && source != SIM_DIV_TEST);
}

// ---- squad tasks (squad_local.c): a target the player counted on is cleared, or all five
void sim_div_task(int all_five) {
    load();
    if (!counting()) return;
    add_points(player_div(), all_five ? 150 : 50, all_five ? "all five squad tasks" : "a squad task target", 1);
}

// The rank 4 perk: extra Material Tickets on a cleared target of the division's kind, in percent of the bonus.
// kind 0 enemies, 1 collectibles; tough = the target's TRTicket (10 easy .. 40 tough). Assumptions (no finer target data
// read yet): Interceptors every enemy target; Harriers the tough ones (25+); Outfitters the easier enemy targets (their
// materials); Reclaimers, Curators, Prospectors every collectible target; Mediators 5% on every target; Pathfinders 10%
// on the all-five bonus (all_five = 1).
int sim_div_task_extra(int kind, unsigned tough, int all_five) {
    int d = sim_div_perk(4);
    if (d < 0 || !counting()) return 0;
    if (all_five) return d == 0 ? 10 : d == 7 ? 5 : 0;
    switch (d) {
    case 1: return kind == 0 ? 10 : 0;
    case 2: return kind == 0 && tough >= 25 ? 10 : 0;
    case 6: return kind == 0 && tough < 25 ? 10 : 0;
    case 3: case 4: case 5: return kind == 1 ? 10 : 0;
    case 7: return 5;
    default: return 0;
    }
}

// ---- play statistics
static uint64_t base_gd;
static unsigned long mined_rest;
static float last_pos[3];
static int active_5min;
static uint64_t share_at;
static uint32_t last_funds;   // funds at the last look (the Mediators' signature)

static void read_stats(uint64_t g, uint32_t *out) {
    memcpy(out, (const void *)(uintptr_t)(g + STATS), sizeof(uint32_t) * NSTATS);
}

int div_trace;   // test knob XCX_SIM_DIV_TRACE (sim_div_test.c): every statistic that changes, to the log

static void poll_stats(Cpu *c) {
    uint64_t g = gamedata();
    if (!g || !rt_world_loaded()) { have_base = 0; return; }
    uint32_t now[NSTATS];
    read_stats(g, now);
    uint32_t funds_was = last_funds;
    last_funds = *(const uint32_t *)(uintptr_t)(g + FUNDS);
    if (!have_base || g != base_gd) {
        memcpy(base, now, sizeof base), have_base = 1, base_gd = g;
        rt_log("sim div: statistics baseline (enemies %u, missions %u, probes %u, collectibles %u)",
               now[0] + now[1] + now[2], now[545 - STAT_FIRST], now[670 - STAT_FIRST], now[550 - STAT_FIRST]);
        return;
    }
    unsigned long total = 0;
    int down = 0;
    for (int i = 0; i < NSTATS; i++) {
        if (now[i] < base[i]) down = 1;
        else if (i != 672 - STAT_FIRST && i != 673 - STAT_FIRST) total += now[i] - base[i];   // revenue, mining: amounts
    }
    if (down || total > JUMP) {
        rt_log("sim div: statistics moved by %lu%s: a save was loaded; new baseline", total, down ? " (some went down)" : "");
        memcpy(base, now, sizeof base);
        return;
    }
    if (!total && now[672 - STAT_FIRST] == base[672 - STAT_FIRST] && now[673 - STAT_FIRST] == base[673 - STAT_FIRST]) return;
    active_5min = 1;
    unsigned n[KINDS] = {0};
    for (int i = 0; i < NSTATS; i++) {
        if (now[i] == base[i]) continue;
        unsigned dlt = now[i] - base[i];
        if (div_trace) rt_log("sim div: statistic %d +%u (now %u)", STAT_FIRST + i, dlt, now[i]);
        int k = stat_kind(STAT_FIRST + i);
        if (k >= 0) n[k] += dlt;
    }
    unsigned revenue = now[672 - STAT_FIRST] - base[672 - STAT_FIRST], mined = now[673 - STAT_FIRST] - base[673 - STAT_FIRST];
    mined_rest += mined;
    n[K_RARE] += (unsigned)(mined_rest / MIRANIUM_STEP), mined_rest %= MIRANIUM_STEP;
    memcpy(base, now, sizeof base);
    if (!counting_play()) return;
    int d = player_div();
    for (int k = 0; k < KINDS; k++)
        if (n[k]) {
            char why[48];
            snprintf(why, sizeof why, "%u %s", n[k], kind_names[k]);
            add_points(d, (double)n[k] * base_pt[k] * mult[k][d] * balance[d] / 100.0, why, 1);   // own play only
        }
    // rank 10 signatures that follow these statistics: Pathfinders +5% of FrontierNav revenue as credits,
    // Prospectors +5% of the miranium mined
    int sp = sim_div_signature(0), sr = sim_div_signature(5), sm = sim_div_signature(7);   // mastery
    if (sp && revenue) credits((unsigned)(((uint64_t)revenue * 5 * sp + 9999) / 10000), sp < 100 ? "Pathfinder mastery: probe revenue" : "Pathfinder signature: probe revenue");
    if (sr && mined) miranium((unsigned)(((uint64_t)mined * 5 * sr + 9999) / 10000), sr < 100 ? "Prospector mastery: mining" : "Prospector signature: mining");
    // Mediators: 10% more of the credits a mission pays (the funds gained in the same look as a mission completed)
    uint32_t funds = *(const uint32_t *)(uintptr_t)(g + FUNDS);
    if (sm && n[K_QUEST] && funds > funds_was && funds_was)
        credits((unsigned)((uint64_t)(funds - funds_was) * sm / 1000), sm < 100 ? "Mediator mastery: mission credits" : "Mediator signature: mission credits");
    (void)c;
}

static void poll_activity(void) {   // moving counts as playing (squad share)
    const RtLoaded *m = ldr_module(0);
    if (!m) return;
    const float *p = (const float *)(uintptr_t)(m->base + LEADER_POS);
    float dx = p[0] - last_pos[0], dz = p[2] - last_pos[2];
    if (dx * dx + dz * dz > 4.0f) active_5min = 1;
    memcpy(last_pos, p, sizeof last_pos);
}

static void poll_share(void) {
    uint64_t ms = now_ms();
    if (!share_at) { share_at = ms; return; }
    if (ms - share_at < 300000) return;
    share_at = ms;
    int was_active = active_5min;
    active_5min = 0;
    if (!counting() || !was_active) return;
    long day = today();
    if (S.share_day != day) S.share_day = day, S.share_pts = 0;
    const char *names[64];
    int divs[64], ids[64], n = sim_roster_squad(names, divs, ids, 64), mates = 0, d = player_div();
    for (int k = 0; k < n; k++) mates += divs[k] == d;
    int room = SHARE_CAP - S.share_pts, p = mates < room ? mates : room;
    if (p <= 0) return;
    S.share_pts += p;
    char why[48];
    snprintf(why, sizeof why, "%d division mates online", mates);
    add_points(d, p, why, 0);   // the share has no multiplier of its own; simulated mates, not BLADE points
}

// ---- the daily supply (rank 2): once a day per player, on the first connected minute of the day. The game's own
// Division Rewards (Online > Rewards, worked out by the game: main+0x4e8480) stay as they are in both worlds; this is
// the division's own on top: its item from the Wii U's salary table (SCL_Unionsalary, one battle item per division),
// one more every two ranks, added through the game's own item call as the Division Rewards claim does, and a few
// Material Tickets.
static void poll_supply(Cpu *c) {
    if (!counting()) return;
    int d = sim_div_perk(2);
    if (d < 0) return;
    long day = today();
    if (S.supply_day >= day) return;   // a clock set back waits for the day after the last supply
    S.supply_day = day, dirty = 1;
    int r = sim_div_rank(d);
    static const unsigned salary_builtin[DIVS] = {31, 12, 18, 26, 9, 25, 10, 27};
    unsigned type = 31, id = salary_builtin[d];
    uint64_t t = gcall(c, TABLE_HASH_FN, 1, T_SALARY, 0, 0);
    if (t) {
        unsigned ty = cell(c, t, "item1Type", (unsigned)d + 1) & 0xff, it = cell(c, t, "itm1ID", (unsigned)d + 1) & 0xffff;
        if (ty && it) type = ty, id = it;
    }
    unsigned n = 1u + (unsigned)r / 2u;   // rank 2-3: 2, 4-5: 3 ... 10: 6
    static uint32_t out;
    for (unsigned k = 0; k < n; k++) out = 0, gcall(c, ITEM_ADD_FN, 3, type, id, (uint64_t)(uintptr_t)&out);
    rt_log("sim div: supply: %u of item %u (type %u)%s", n, id, type, t ? "" : " (built-in salary table)");
    tickets(c, 20u * (unsigned)r, "division supply");
    notice(div_short[d], "Your division's supply has arrived");
    rt_log("sim div: daily supply for the %s at rank %d", div_names[d], r);
}

// ---- the weekly ranking: each division's simulated week, plus the player's points in it. A division's week is
// about 150,000 points at Steady (ten Steady weeks of one player), with its own swing of about 15% a week; Quiet and
// Lively scale it like the squad curve. Deterministic per roster seed and week.
static double activity_scale(void) {
    const char *a = cfg_get("XCX_SIM_ACTIVITY");
    if (a && !strcmp(a, "quiet")) return 0.6;
    if (a && !strcmp(a, "lively")) return 1.5;
    return 1.0;
}
static double week_weight(long week, int d) {
    uint64_t x = (uint64_t)week * 0x9E3779B97F4A7C15ull ^ (uint64_t)(d + 1) * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 31, x *= 0x94D049BB133111EBull, x ^= x >> 29;
    return 0.85 + 0.30 * (double)(x % 10000) / 10000.0;
}
static double week_total(long week, int d, double fraction) {
    return 150000.0 * activity_scale() * week_weight(week, d) * fraction + (week == S.week ? S.week_pts[d] : 0);
}

// The weekly prize by place (sizes our assumption, to tune): Material Tickets and credits. Paid once a week per
// player (the day file, like the supply), to a player with points in their division that week.
static const unsigned prize_tickets[DIVS] = {3000, 1500, 750, 250, 250, 250, 250, 250};
static const unsigned prize_credits[DIVS] = {30000, 15000, 8000, 3000, 3000, 3000, 3000, 3000};

static void poll_week(Cpu *c) {
    if (!state_ready()) return;
    long w = week_of(today());
    if (!S.week) { S.week = S.last_week = w, dirty = 1; return; }   // a fresh state: no week behind it to announce
    if (S.last_week == w) return;
    if (!sim_online_joined()) return;   // announced in the feed when next in a squad
    // the week before this one: announce it (the player's points in it if it was the saved week)
    long prev = w - 1;
    double tot[DIVS];
    int order[DIVS];
    for (int d = 0; d < DIVS; d++) tot[d] = 150000.0 * activity_scale() * week_weight(prev, d) + (S.week == prev ? S.week_pts[d] : 0), order[d] = d;
    for (int i = 1; i < DIVS; i++)
        for (int j = i; j > 0 && tot[order[j]] > tot[order[j - 1]]; j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    S.last_week = w, S.last_winner = order[0], dirty = 1;
    int me = player_div(), place = 0;
    double mine = me >= 0 && S.week == prev ? S.week_pts[me] : 0;   // (read before the new week clears it)
    if (S.week != w) S.week = w, memset(S.week_pts, 0, sizeof S.week_pts);
    for (int i = 0; i < DIVS; i++) if (order[i] == me) place = i + 1;
    // the prize by place, once a week per player, for a player who earned in their division that week
    unsigned pt = 0, pc = 0;
    day_read();
    if (place && mine >= 1 && P.prize_week < prev) {
        pt = prize_tickets[place - 1], pc = prize_credits[place - 1];
        P.prize_week = prev, day_dirty = 1;
        tickets(c, pt, "weekly prize");
        credits(pc, "weekly prize");
        rt_log("sim div: week %ld prize: place %d, %u tickets, %u credits (%.0f points of yours)", prev, place, pt, pc, mine);
    }
    double in_order[DIVS];
    for (int i = 0; i < DIVS; i++) in_order[i] = tot[order[i]];
    sim_div_moment_week(order, in_order, me, place, mine, pt, pc);
    char line[80];
    snprintf(line, sizeof line, "1st %s, 2nd %s, 3rd %s", div_short[order[0]], div_short[order[1]], div_short[order[2]]);
    notice("Weekly Ranking", line);
    if (me >= 0) {
        static const char *const nth[] = {"", "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th"};
        snprintf(line, sizeof line, me == order[0] ? "The %s placed %s: 10%% more points" : "The %s placed %s",
                 div_names[me], nth[place]);
        notice(div_short[me], line);
    }
    rt_log("sim div: week %ld ranking: %s %.0f, %s %.0f, %s %.0f ... %s %.0f", prev, div_names[order[0]], tot[order[0]],
           div_names[order[1]], tot[order[1]], div_names[order[2]], tot[order[2]], div_names[order[7]], tot[order[7]]);
}

// ---- the nudge: after NUDGE_S of play in a mastered division (test knob XCX_SIM_DIV_NUDGE_SECS), at most once a
// week, a squad mate (one of the suggested division when the squad has one) says the suggested division could use you.
// Play in a division not yet mastered doesn't count, so switching ends it.
static void poll_mastery(void) {
    if (!counting() || !ranks_on) return;
    int d = player_div();
    if (!sim_div_mastered(d)) return;
    static long need = -1;
    if (need < 0) { const char *e = cfg_get("XCX_SIM_DIV_NUDGE_SECS"); need = e && *e ? atol(e) : 5 * 3600; }
    S.mastery_secs++;
    if (S.mastery_secs % 60 == 0) dirty = 1;
    long w = week_of(today());
    if (S.mastery_secs < need || S.nudge_week == w) return;
    int k, sug = sim_div_suggest(&k);
    if (sug < 0) return;
    S.mastery_secs = 0, S.nudge_week = w, dirty = 1;
    const char *names[64];
    int divs[64], ids[64], n = sim_roster_squad(names, divs, ids, 64), who = -1;
    for (int i = 0; i < n && who < 0; i++) if (divs[i] == sug) who = i;
    char line[200];
    if (who < 0 && n > 0) who = 0;
    if (who >= 0) {
        // short enough for the feed's line (a long one is squeezed): "The Curators could use a collector like you."
        static const char *const who_word[KINDS] = {"hunter", "hunter", "mission runner", "collector", "explorer",
            "prober", "treasure hunter", "scout", "talker", "dealer", "veteran", "achiever", "gear tinkerer", "tinkerer",
            "miner"};
        snprintf(line, sizeof line, "%s\nThe %s could use a %s like you.", names[who], div_names[sug],
                 who_word[k >= 0 && k < KINDS ? k : 0]);
        sim_notice_queue_from(44, line, ids[who]);
    } else {
        snprintf(line, sizeof line, "The %s could use someone like you", div_names[sug]);
        notice(div_short[sug], line);
    }
    rt_log("sim div: nudge: %s mastered, %s suggested (%s)", div_names[d], div_names[sug], kind_names[k >= 0 ? k : 0]);
}

// The weekly ranking's standings now (for the division screen text): division d's place 1..8.
int sim_div_place(int d) {
    load();
    long w = week_of(today());
    double f = week_fraction(), me = week_total(w, d, f);
    int place = 1;
    for (int k = 0; k < DIVS; k++) if (k != d && week_total(w, k, f) > me) place++;
    return place;
}

// This week's race for division d (the division card with ranks off): the player's points in it this week, its
// total so far, the total of the division one place above (0 when d leads) and the days left (1..7).
void sim_div_week(int d, double *mine, double *total, double *above, int *days_left) {
    load();
    long w = week_of(today());
    double f = week_fraction(), me = week_total(w, d, f), up = 0;
    for (int k = 0; k < DIVS; k++) {
        double t = week_total(w, k, f);
        if (k != d && t > me && (!up || t < up)) up = t;
    }
    *mine = d >= 0 && d < DIVS && S.week == w ? S.week_pts[d] : 0;
    *total = me, *above = up;
    int left = (int)ceil(7.0 * (1.0 - f));
    *days_left = left < 1 ? 1 : left > 7 ? 7 : left;
}

// Last week's winner, for the badge: -1 none.
int sim_div_winner(void) {
    load();
    return S.last_week == week_of(today()) ? S.last_winner : -1;
}

// ---- every controller read (squad_local.c)
void sim_div_test_init(void);   // sim_div_test.c (test knobs)
void sim_div_test_poll(Cpu *c);
void sim_div_on_input(Cpu *c) {
    static unsigned long reads;
    if (++reads % 60) return;   // about once a second
    int sim = sim_online_available() && sim_online_active();
    if (!sim && !blade_feature()) return;   // Classic BLADE alone still counts the player's play (below)
    load();
    if (per_save()) {
        follow_ranks();
        if (mod_state_current()) sync_in();
    }
    static int init;
    if (!init && state_ready()) { init = 1; sim_div_test_init(); }   // the test knobs set the loaded save's ledger
    if (!rt_world_loaded()) { have_base = 0; return; }
    read_tables(c);
    cur_cpu = c;
    if (!sim) {   // Classic BLADE without simulated online: the play statistics only, no squad, perks or week
        poll_stats(c);
        save(0);
        if (per_save() && state_ready()) store();
        cur_cpu = NULL;
        return;
    }
    // ranks reached before (a save from before ranks, or the mod turned on): taken as reached, their gifts as paid
    if (ranks_on || !per_save())
        for (int d = 0; d < DIVS; d++)
            if (!S.rank[d]) S.rank[d] = rank_of(S.pts[d]), S.gift[d] = S.gift[d] ? S.gift[d] : S.rank[d], dirty = 1;
    // on joining a squad, where you stand: the division, its rank and the points to the next one
    static int was_counting, last_div = -1;
    int now_counting = counting();
    // ... and again after a division change: the new division's own points and rank, kept from before
    int div_now = player_div();
    int changed = now_counting && was_counting && last_div >= 0 && div_now != last_div;
    if (changed) rt_log("sim div: division changed: %s -> %s (%.0f and %.0f points kept)", div_names[last_div],
                        div_names[div_now], S.pts[last_div], S.pts[div_now]);
    last_div = div_now;
    if (now_counting && (!was_counting || changed)) {
        int d = player_div(), r = sim_div_rank(d);
        char top[40], line[80];
        snprintf(top, sizeof top, "Rank %d %s", r, div_short[d]);
        if (!r) snprintf(top, sizeof top, "%s", div_short[d]), snprintf(line, sizeof line, "%.0f division points", S.pts[d]);
        else if (r < RANKS) snprintf(line, sizeof line, "%.0f points, %.0f to rank %d", S.pts[d], rank_pts[r] - S.pts[d], r + 1);
        else snprintf(line, sizeof line, "%.0f points, the top rank", S.pts[d]);
        notice(top, line);
    }
    was_counting = now_counting;
    poll_stats(c);
    poll_activity();
    poll_share();
    poll_supply(c);
    poll_week(c);
    poll_mastery();
    sim_div_support_poll(c);
    sim_div_test_poll(c);
    save(0);
    if (per_save() && state_ready()) store();
    cur_cpu = NULL;
}

void sim_div_set_day_offset(int days) { day_test_offset = days; }
void sim_div_test_points(int d, double p) {   // test knob XCX_SIM_DIVPOINTS: set a division's points (ranks follow)
    load();
    if (d < 0 || d >= DIVS) return;
    S.pts[d] = p, S.rank[d] = ranks_on || !per_save() ? rank_of(p) : 0, S.gift[d] = S.rank[d], dirty = 1;
    rt_log("sim div: test: %s at %.0f points, rank %d", div_names[d], p, S.rank[d]);
}
void sim_div_test_week(int d, double pts) {   // last week not announced; d (0..7) earned pts in it (the prize)
    S.last_week = 0, S.week = week_of(today()) - 1, dirty = 1;
    if (d >= 0 && d < DIVS) S.week_pts[d] = pts;
}
const char *sim_div_name(int d) { return d >= 0 && d < DIVS ? div_names[d] : "?"; }

// The Player List's division icon (record +0x374, 1..8). MNU_MyUnion has a "fever" variant of each division's icon
// (rows 9..16): the weekly winner's members could show it. Whether the row's icon takes 9..16 is not checked yet,
// so it waits for XCX_SIM_DIV_FEVERICON=1 (a value the game doesn't expect can break a screen).
int sim_div_icon(int d) {
    static int fever_icon = -1;
    if (fever_icon < 0) { const char *e = cfg_get("XCX_SIM_DIV_FEVERICON"); fever_icon = e && *e == '1'; }
    if (d < 0 || d >= DIVS) return 0;
    return fever_icon && sim_living() && sim_div_winner() == d ? d + 9 : d + 1;
}
void sim_div_test_winner(int d) {   // test knob XCX_SIM_DIV_WINNER: last week's winner, announced already
    load();
    S.last_week = week_of(today()), S.last_winner = d, S.week = S.last_week, dirty = 1;
    rt_log("sim div: test: last week's winner %s", sim_div_name(d));
}
