// Simulated online's Rankings (Online > Rankings): the game's own
// leaderboard screen, filled from the pool's BLADEs with you placed among them by your real play statistics.
//
// The screen: the Ranking List shows SCL_RankingList's rows (45: eight time attacks, then 37 boards in SortID order).
// A on one opens a range picker (Top 100 World, Your Ranking World, Top 100 Friends, Your Ranking Friends) and then the
// table (Rank, Avatar Name, Class, Weapons, Result; RT Status, Y Follow, X Toggle Names). Its fetch, main+0x6b41e0
// (x0 = the screen object o): o+0x13c the view (0..3), o+0x140 the board (SCL_RankingList's row, u16), o+0x3a0 the status (0 waiting, 1
// done, 2 failed). Online it asks Nintendo's leaderboard service through the online manager (main+0x4c25a0: none
// offline, so status 2 and an empty table) and its reply's callback (main+0x6c1f4c) copies the results into the global
// list at main+0x273b458 (begin, end, capacity end; main+0x4c81c8 assigns a range) and sets the status to 1. The rows
// (main+0x6b4480) are made from that list: 0x398-byte entries, a u32 rank at +0, the result (u64) at +8, then at +0x10
// the 0x388-byte player block the Player List's entries use (sim_online.c fill_record: name, ids, avatar, class,
// gear, division, online bit).
//
// Here sim_ranking_fetch answers it at once in a squad: the board's results for the whole pool and you.
// - Boards: the 37 statistic boards are RankID 1..37 in SortID order; SCL_CountStatsList's RankID names the play
//   statistic behind each (enemies killed, missions, miranium mined, fast travel ...): your value is that statistic
//   (game data + 0x90C28). Eight weapon "Fan" boards and four others have no statistic: only the BLADEs are on them.
//   The time attacks (RankCategory 3..10) are best clear times, lower first; yours are not read yet.
// - The BLADEs: each pool BLADE on Mira has a value per board from a typical value (an active level-60 BLADE after a
//   few hundred hours, the table below: our assumption, to tune), its level, how much it plays and a spread of its
//   own, deterministic per BLADE and board; counts grow with the days since the roster began (sim_roster_days), so the
//   standings move slowly.
// - Views: Top 100 = the first 100; Your Ranking = the 50 above you to the 49 below; Friends = the BLADEs you follow
//   and you. Ranks are places in that set (ties share one).
// - Nemesis RP claimed (RankID 2), while Global Nemesis is ours: each BLADE's RP over the events it fought and yours
//   (sim_nemesis_rank_value).
// - Division Points (Living Mira): the Fearless Hunter board (online missions cleared unequipped, which nothing offline
//   counts; MNU_Ranking_ms row 46, retitled in sim_text.c) lists the BLADEs of your division by their points in it,
//   and you by your own (sim_div.c's ledger: points count with or without the Division ranks mod).
#include "cfg.h"
#include "host.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAMEDATA_PTR 0x1DC1408ull
#define STATS 0x90C28u
#define RESULTS_VEC 0x273b458ull   // main+: the ranking results (begin, end, capacity end)
#define ASSIGN_FN 0x4c81c8ull      // main+: assign a range to that list (list, first, last, count)
#define SELF_BLOCK_FN 0x4e73a4ull  // main+: the player's own online block (dst)
#define TABLE_HASH_FN 0x3dd6e0ull
#define CELL_FN 0x3ddbccull
#define T_RANKLIST 0x817A1C8Au
#define T_COUNTSTATS 0x35F98B69u
enum { ENTRY = 0x398, BLOCK = 0x388, POOL = 512, MAXE = 520, NBOARDS = 37, NTA = 8 };
#define NEMESIS_RID 2   // RankID of Nemesis RP claimed: while the Nemesis is ours, its events fill it (sim_nemesis.c)
#define DIVISION_BOARD_NAME 46u   // SCL_RankingList Name (MNU_Ranking_ms row) of the board Living Mira uses for division points

// Typical value per RankID 1..37 for an active level-60 BLADE (our assumption, tune in play). 0: rare (counts in
// single digits, many BLADEs at 0).
static const double typical[NBOARDS + 1] = {0,
    15000, 400000,                                                     // 1 enemies killed, 2 Nemesis RP claimed
    80000, 80000, 80000, 80000, 80000, 80000, 80000, 80000,            // 3-10 max weapon damage per manufacturer
    2000000, 30, 20000, 400, 300, 600, 50000000, 3000, 1500000,        // 11 HP healed .. 19 maximum damage
    20, 1, 3, 15,                                                      // 20 single-digit HP .. 23 swimsuits
    300, 500, 80, 1200, 8000, 3000000, 400, 3000, 150, 150, 120, 2000, 1500, 3000};   // 24 revived .. 37 fast travel
static const int is_max[NBOARDS + 1] = {0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1};

// Top Talent: Number of times scouted (SCL_RankingList Name 60): your value is how often the squad scouted your avatar.
enum { TOP_TALENT_NAME = 60 };
static struct { int read, n, ta; unsigned key[64], cat[64], sort[64], rank_id[64]; } B;
static unsigned stat_of_rank[NBOARDS + 1];

static uint64_t gcall(Cpu *c, uint64_t fn, int n, uint64_t a, uint64_t b, uint64_t d) {
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    uint64_t r = rt_call(c, m->base + fn, n, a, b, d);
    *c = saved;
    return r;
}
static unsigned cell(Cpu *c, uint64_t t, const char *col, unsigned row) {
    static char names[8][32];
    static unsigned nn;
    char *nm = names[nn++ % 8];
    snprintf(nm, sizeof names[0], "%s", col);
    return (unsigned)gcall(c, CELL_FN, 3, t, (uint64_t)(uintptr_t)nm, row);
}

// The boards, once: rows 1..45 of SCL_RankingList, the statistic boards numbered 1..37 by SortID.
static void read_boards(Cpu *c) {
    if (B.read) return;
    B.read = 1;
    uint64_t t = gcall(c, TABLE_HASH_FN, 1, T_RANKLIST, 0, 0), s = gcall(c, TABLE_HASH_FN, 1, T_COUNTSTATS, 0, 0);
    for (unsigned r = 1; t && r <= 64 && B.n < 64; r++) {
        unsigned name = cell(c, t, "Name", r) & 0xffff, cat = cell(c, t, "RankCategory", r) & 0xffff;
        if (!name && !cat) break;
        B.key[B.n] = name, B.cat[B.n] = cat, B.sort[B.n] = cell(c, t, "SortID", r) & 0xffff, B.rank_id[B.n] = 0, B.n++;
    }
    // statistic boards (category 1000+) by SortID: RankID 1..
    for (int k = 1; k <= NBOARDS; k++) {
        int best = -1;
        for (int i = 0; i < B.n; i++)
            if (B.cat[i] >= 1000 && !B.rank_id[i] && (best < 0 || B.sort[i] < B.sort[best])) best = i;
        if (best < 0) break;
        B.rank_id[best] = (unsigned)k;
    }
    for (unsigned r = 1; s && r <= 400; r++) {
        unsigned rid = cell(c, s, "RankID", r) & 0xff, st = cell(c, s, "StatsID", r) & 0xffff;
        if (!st) break;
        if (rid >= 1 && rid <= NBOARDS) stat_of_rank[rid] = st;
    }
    int with = 0;
    for (int k = 1; k <= NBOARDS; k++) with += stat_of_rank[k] != 0;
    rt_log("sim rank: %d boards from SCL_RankingList%s; a play statistic behind %d of the %d statistic boards", B.n,
           t ? "" : " (not found)", with, NBOARDS);
}

// The board for the screen's key: SCL_RankingList's row (1-based; the time attacks are rows 38..45): index into B.
static int board_of(unsigned key) { return key >= 1 && (int)key <= B.n ? (int)key - 1 : -1; }

static uint64_t mix(uint64_t x) {
    x ^= x >> 30, x *= 0xBF58476D1CE4E5B9ull, x ^= x >> 27, x *= 0x94D049BB133111EBull, x ^= x >> 31;
    return x;
}
static double unit(uint64_t k) { return (double)(mix(k) >> 11) / 9007199254740992.0; }
static double normal(uint64_t k) {   // a standard normal from two uniforms
    double u = unit(k) * 0.999999 + 0.0000005, v = unit(k ^ 0x5bd1e995);
    return sqrt(-2.0 * log(u)) * cos(6.283185307179586 * v);
}

// A BLADE's value on a board (rid 1..37 statistic boards, ta 3..10 time attacks in milliseconds); 0: none.
static uint64_t blade_value(int id, int rid, int ta) {
    if (!sim_build_arrived(id)) return 0;
    int lv = sim_build_level(id);
    if (lv < 1) lv = 1;
    uint64_t k = (uint64_t)id * 0x9E3779B97F4A7C15ull ^ (uint64_t)(rid * 131 + ta * 7919);
    double play = exp(0.55 * normal(k ^ 0x1234));   // how much this BLADE plays (and fights) beside its level
    double lvf = lv / 60.0;
    if (ta) {   // a time attack: needs level 30+, best times from about 0:25 to several minutes
        if (lv < 30 || unit(k ^ 0x77) < 0.35) return 0;
        double s = 140.0 / (lvf * lvf) / pow(play, 0.4) * exp(0.25 * normal(k ^ 0x99)) + 20.0 * (1 + ta % 3);
        return (uint64_t)(s * 1000.0);   // milliseconds (the Result column shows mm:ss.cc)
    }
    double typ = typical[rid];
    double days = sim_roster_days(), grow = 1.0 + (days > 0 ? days : 0) / 365.0 * 0.5;
    if (is_max[rid]) {   // a best single hit: grows with level and gear, little with time
        double v = typ * pow(lvf, 2.2) * exp(0.3 * normal(k ^ 0x55));
        return lv < 10 ? 0 : (uint64_t)v;
    }
    double v = typ * pow(lvf, 1.6) * play * grow * exp(0.35 * normal(k ^ 0x33));
    if (typ < 10) v = typ * play * unit(k ^ 0x44) * 3.0 * lvf;   // rare boards: whole small numbers, mostly 0
    return v < 1 ? 0 : (uint64_t)llround(v);
}

static uint32_t own_stat(unsigned st) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? *(const uint64_t *)(uintptr_t)(m->base + GAMEDATA_PTR) : 0;
    if (!g || st < 512 || st > 815) return 0;
    return *(const uint32_t *)(uintptr_t)(g + STATS + (st - 512) * 4);
}

typedef struct { int id; uint64_t v; } Row;   // id -1: you
static int asc_flag;
static int by_value(const void *a, const void *b) {
    const Row *x = a, *y = b;
    if (x->v != y->v) return asc_flag ? (x->v < y->v ? -1 : 1) : (x->v > y->v ? -1 : 1);
    return x->id - y->id;
}

static _Alignas(16) uint8_t entries[MAXE * ENTRY];

void sim_ranking_fetch(Cpu *c) {
    uint64_t o = c->x[0];
    const RtLoaded *m = ldr_module(0);
    unsigned view = *(const uint32_t *)(uintptr_t)(o + 0x13c), key = *(const uint16_t *)(uintptr_t)(o + 0x140);
    uint64_t *vec = (uint64_t *)(uintptr_t)(m->base + RESULTS_VEC);
    memcpy((void *)(uintptr_t)(o + 0x348), (const void *)(uintptr_t)(o + 0x340), 8);   // the rows' list: emptied
    *(uint32_t *)(uintptr_t)(o + 0x3a0) = 0;
    vec[1] = vec[0];
    if (!sim_online_active() || !sim_online_joined()) {   // as the game offline: failed
        *(uint32_t *)(uintptr_t)(o + 0x3a0) = 2;
        rt_log("sim rank: board %u view %u: not in a squad (failed, as offline)", key, view);
        return;
    }
    read_boards(c);
    int b = board_of(key);
    int rid = b >= 0 ? (int)B.rank_id[b] : 0, ta = 0;
    if (b >= 0 && !rid && B.cat[b] < 1000) ta = (int)B.cat[b];   // a time attack (categories 3..10)
    int mydiv = sim_roster_own_division(), division = b >= 0 && B.key[b] == DIVISION_BOARD_NAME && sim_living() && mydiv >= 0;
    asc_flag = ta != 0;
    static Row rows[POOL + 1];
    int n = 0, friends = view >= 2;
    for (int id = 0; id < POOL; id++) {
        if (friends && !sim_roster_is_followed(id)) continue;
        uint64_t v = 0;
        if (division) {   // a BLADE of your division: its points in it (about rank 6 for an active level-60 BLADE)
            const char *nm;
            int d;
            if (!sim_roster_member(id, &nm, &d) || d != mydiv || !sim_build_arrived(id)) continue;
            int lv = sim_build_level(id) < 1 ? 1 : sim_build_level(id);
            uint64_t k = (uint64_t)id * 0x9E3779B97F4A7C15ull ^ 0xD1u;
            double days = sim_roster_days(), grow = 1.0 + (days > 0 ? days : 0) / 365.0 * 0.5;
            v = (uint64_t)llround(30000.0 * pow(lv / 60.0, 1.6) * exp(0.55 * normal(k ^ 0x1234)) * grow *
                                  exp(0.35 * normal(k ^ 0x33)));
        } else if (rid == NEMESIS_RID && sim_owns(OPT_NEMESIS)) {   // the Nemesis board: sim_nemesis.c's events
            v = sim_nemesis_rank_value(id);
        } else if (rid || ta) {
            v = blade_value(id, rid, ta);
        }
        if (v) rows[n].id = id, rows[n++].v = v;
    }
    uint64_t mine = division ? (uint64_t)llround(sim_div_points_of(mydiv))
                  : rid == NEMESIS_RID && sim_owns(OPT_NEMESIS) ? sim_nemesis_rank_value(-1)
                  : b >= 0 && B.key[b] == TOP_TALENT_NAME && sim_owns(OPT_SCOUT) ? sim_scout_owner_times()   // sim_scout_owner.c
                  : rid && stat_of_rank[rid] ? own_stat(stat_of_rank[rid]) : 0;
    int have_me = mine > 0;
    if (have_me) rows[n].id = -1, rows[n++].v = mine;
    qsort(rows, (size_t)n, sizeof *rows, by_value);
    int me = -1;
    for (int i = 0; i < n; i++) if (rows[i].id < 0) me = i;
    int from = 0, to = n < 100 ? n : 100;
    if (view == 1 || view == 3) {   // your ranking: the 50 above you to the 49 below (empty when you have no value)
        if (me < 0) from = to = 0;
        else from = me - 50 < 0 ? 0 : me - 50, to = from + 100 > n ? n : from + 100;
    }
    int k = 0;
    unsigned place = 1;
    for (int i = 0; i < n && k < MAXE; i++) {
        if (i && rows[i].v != rows[i - 1].v) place = (unsigned)i + 1;
        if (i < from || i >= to) continue;
        uint8_t *e = entries + (size_t)k * ENTRY;
        memset(e, 0, ENTRY);
        memcpy(e, &place, 4);
        memcpy(e + 8, &rows[i].v, 8);
        if (rows[i].id < 0) {   // you: the block the game registers for you online, with an id of your own
            gcall(c, SELF_BLOCK_FN, 1, (uint64_t)(uintptr_t)(e + 0x10), 0, 0);
            // Offline your account id is the empty kind, and the table shows an entry with an empty id as "No avatar
            // data registered": a private address of your own instead (10.79.255.255: not the pool's 10.77.x nor 10.78.x).
            static const uint8_t you_id[7] = {0x41, 10, 79, 0xff, 0xff, 0x30, 0x39};
            if (!(e[0x10 + 4] & 7)) memcpy(e + 0x10 + 4, you_id, sizeof you_id);
        }
        else if (!sim_online_blade_block(e + 0x10, rows[i].id)) continue;
        k++;
    }
    if (k) {   // the game's own assignment into the results list (its allocator): list, first, last, count
        Cpu saved = *c;
        rt_call(c, m->base + ASSIGN_FN, 4, m->base + RESULTS_VEC, (uint64_t)(uintptr_t)entries,
                (uint64_t)(uintptr_t)(entries + (size_t)k * ENTRY), (uint64_t)k);
        *c = saved;
    }
    *(uint32_t *)(uintptr_t)(o + 0x3a0) = 1;
    rt_log("sim rank: results list %llu entries (o %#llx)", (unsigned long long)((vec[1] - vec[0]) / ENTRY),
           (unsigned long long)o);
    rt_log("sim rank: board %u (%s %d%s) view %u: %d rows of %d, you %s%u (value %llu)", key, ta ? "time attack" : "RankID",
           ta ? ta : rid, division ? ", division points" : "", view, k, n, me >= 0 ? "#" : "unranked ", me >= 0 ? (unsigned)me + 1 : 0u, (unsigned long long)mine);
}
