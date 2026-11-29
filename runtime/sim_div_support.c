// Division Support (simulated online, Living Mira): the rank 6 perk is the
// Wii U's own support system, still in the DE's data. With division mates in your region, every few seconds the game
// rolled a chance set by how many (SCL_UnionSupportProbability: 0 for none up to 12% for thirty), and a hit gave the
// player the division's own buff (SCL_SupportBuff -> BTL_BuffList BUF_UNION_SUPPORT01..08, effects BTL_BufEffList
// BUF_EFF_*4) for a while, then a cooldown (CoolTime). Its level (1..5) follows the division rank (SCL_UnionBuffLv: the
// chance of each level per rank).
//
// On the Wii U (the Xeno Series Wiki's Division Support page) the buff came at random moments during a fight, went to
// the player's own character only, and lasted the rest of that fight, except HP and TP Support, which run out on
// their own; it did not work in New Los Angeles (no fights there). A second route, asking a scouted avatar met in the
// field for its support (level V or VI for an hour), needs avatars in the world and is not built.
//
// Here: the online mates in your squad are each in a region of their own (a stable pick per mate and half hour: a third
// of them near you, since a squad works the same targets). Each division with mates near gives its own buff, as on the
// Wii U; your own division at rank 6 opens the perk. While the leader fights (the game's IsBattle,
// leader_in_battle below), each such division rolls every ROLL_S seconds by its own mates' count; a hit puts its buff
// on until the fight ends, once per fight.
// HP and TP Support end by their own Life (300) and may come again after COOL_S seconds. The units of the game's own
// interval and cooldown columns are not known: ROLL_S and COOL_S are our assumption.
//
// The buff goes on the party leader through the game's own add-buff call (found 2026-11-27; sim_div_support_apply
// below), with the level the rank rolled, and is taken off when the fight ends: the six lasting rows have no Life of
// their own, so the game never ends them. The DE draws the buff's level by the leader's HP in battle; its icon art is
// gone (a blank icon).
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TABLE_HASH_FN 0x3dd6e0ull
#define CELL_FN 0x3ddbccull
#define T_SUPPORT_PROB 0x481CBB8Du   // SCL_UnionSupportProbability: row n+1 = n mates near, UnionSupportProbability (%)
#define T_SUPPORT_BUFF 0xBB9328FBu   // SCL_SupportBuff: row id d+1 = division d+1 (UNI_01..08, Union 1..8 in
                                     // the game's division order), UnionBuff (BTL_BuffList row), CoolTime
#define T_BUFF_LV 0xDBB5217Cu        // SCL_UnionBuffLv: row = rank, BuffProbability_Lv1..5 (cumulative %)

enum { ROLL_S = 5, HOLD_S = 3600, COOL_S = 30, NEAR_MAX = 31 };

static const char *const buff_words[8] = {"HP restored over time", "ranged damage up", "melee damage up",
    "better drops", "critical rate up", "damage taken down", "more manufacturer points", "TP when arts hit"};
static unsigned prob[NEAR_MAX + 1] = {0, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 5, 5, 5, 5, 7, 7, 7, 7, 8, 8, 8, 8, 10, 10,
                                      10, 10, 11, 11, 11, 12};
static unsigned buff_row[8] = {225, 226, 227, 228, 229, 230, 231, 232};
static unsigned lv_cum[10][5] = {{100, 100, 100, 100, 100}, {70, 100, 100, 100, 100}, {5, 100, 100, 100, 100},
    {0, 70, 100, 100, 100}, {0, 20, 100, 100, 100}, {0, 0, 70, 100, 100}, {0, 0, 20, 100, 100}, {0, 0, 0, 70, 100},
    {0, 0, 0, 20, 100}, {0, 0, 0, 0, 100}};
static int read_done;
static uint64_t next_roll;

static uint64_t gcall(Cpu *c, uint64_t fn, int n, uint64_t a, uint64_t b, uint64_t d) {
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    uint64_t r = rt_call(c, m->base + fn, n, a, b, d);
    *c = saved;
    return r;
}
static unsigned cell(Cpu *c, uint64_t t, const char *col, unsigned id) {
    static char names[8][40];
    static unsigned nn;
    char *nm = names[nn++ % 8];
    snprintf(nm, sizeof names[0], "%s", col);
    return (unsigned)gcall(c, CELL_FN, 3, t, (uint64_t)(uintptr_t)nm, id);
}

static void read_tables(Cpu *c) {
    if (read_done) return;
    read_done = 1;
    uint64_t t = gcall(c, TABLE_HASH_FN, 1, T_SUPPORT_PROB, 0, 0), b = gcall(c, TABLE_HASH_FN, 1, T_SUPPORT_BUFF, 0, 0),
             l = gcall(c, TABLE_HASH_FN, 1, T_BUFF_LV, 0, 0);
    if (t) for (int n = 0; n <= NEAR_MAX; n++) prob[n] = cell(c, t, "UnionSupportProbability", (unsigned)n + 1) & 0xff;
    if (b) for (int d = 0; d < 8; d++) { unsigned v = cell(c, b, "UnionBuff", (unsigned)d + 1) & 0xffff; if (v) buff_row[d] = v; }
    if (l)
        for (int r = 0; r < 10; r++)
            for (int k = 0; k < 5; k++) {
                char col[32];
                snprintf(col, sizeof col, "BuffProbability_Lv%d", k + 1);
                lv_cum[r][k] = cell(c, l, col, (unsigned)r + 1) & 0xff;
            }
    rt_log("sim div support: tables %s %s %s; 10 near: %u%%, rank 6 level 3 chance %u%%; rows %u %u %u %u %u %u %u %u",
           t ? "prob" : "-", b ? "buff" : "-", l ? "levels" : "-", prob[10], lv_cum[5][2], buff_row[0], buff_row[1],
           buff_row[2], buff_row[3], buff_row[4], buff_row[5], buff_row[6], buff_row[7]);
}

static uint64_t mix(uint64_t x) {
    x ^= x >> 30, x *= 0xBF58476D1CE4E5B9ull, x ^= x >> 27, x *= 0x94D049BB133111EBull, x ^= x >> 31;
    return x;
}

// How many online mates of division div in your squad are in your region now (a stable pick per mate and half hour).
static int near_now(int div) {
    const char *names[64];
    int divs[64], ids[64], n = sim_roster_squad(names, divs, ids, 64), near = 0;
    uint64_t slot = (uint64_t)time(NULL) / 1800;
    for (int k = 0; k < n; k++)
        if (divs[k] == div && mix((uint64_t)ids[k] * 0x9E3779B97F4A7C15ull ^ slot) % 3 == 0) near++;
    const char *f = cfg_get("XCX_SIM_DIV_NEAR");   // test knob: force the count
    if (f && *f) near = atoi(f);
    return near > NEAR_MAX ? NEAR_MAX : near;
}

static int level_for(int rank, uint64_t r) {
    unsigned x = (unsigned)(r % 100);
    int row = rank < 1 ? 0 : rank > 10 ? 9 : rank - 1;
    for (int k = 0; k < 5; k++) if (x < lv_cum[row][k]) return k + 1;
    return 5;
}

// Division Support acts in game (the division card shows it as "coming" until then).
int sim_div_support_live(void) { return 1; }

// Putting a buff on the party leader, the way the game's own field buffs do (main+0x24bc08, main+0x74e08):
//   the unit: an object in the game's handle table (*(main+0x1d55130), 0x18-byte entries, the object at +0x10) whose
//     position (+0x50) is the leader's and whose +0x200 is a battle part (main+0x2007b0(part, 0x26) says yes);
//   its buffs: the part's +0x358 (main+0x1ce934), 63 slots of 0x88 bytes from +0x10, one per BuffGrp;
//   main+0x55544(buffs, row, level, 0): 0 refuses, 2 replaces what the slot holds, others add;
//   main+0x55954(buffs, request): request +0 row, +8 level, +0x10 the unit's position, +0x20 1 to replace, +0x28 the
//     time when the row's Life column is 0, the rest 0. BTL_BuffList's cache (main+0x586d0(cache, row)) gives the rest.
#define LEADER_POS 0x1f97ea0ull   // main + this: the party leader's position (world_probe.c)
#define HANDLES_PTR 0x1d55130ull
#define IS_KIND_FN 0x2007b0ull
#define BUFFS_OF_FN 0x1ce934ull
#define BUFF_CHECK_FN 0x55544ull
#define BUFF_ADD_FN 0x55954ull
#define BUFF_RELEASE_FN 0x55b80ull
#define HANDLE_MAX 8192

static uint64_t rd64(uint64_t a) {
    uint64_t v = 0;
    if (!a || a >= RT_ADDRESS_LIMIT || !plat_mem_read(a, &v, 8)) return 0;
    return v;
}
static int is_battle_part(Cpu *c, uint64_t part) {
    if (!part || part >= RT_ADDRESS_LIMIT || (part & 7) || !plat_mem_readable(part, 0x400)) return 0;
    uint64_t vt = rd64(part);
    if (!vt || !rd64(vt + 0x10)) return 0;
    return (int)(gcall(c, IS_KIND_FN, 2, part, 0x26, 0) & 1);
}

static int leader_unit_idx = -1;
// The party leader's unit (0 when not found): checked against the leader's position each time.
static uint64_t leader_unit(Cpu *c) {
    const RtLoaded *m = ldr_module(0);
    float me[3];
    if (!m || !plat_mem_read(m->base + LEADER_POS, me, 12)) return 0;
    uint64_t tab = rd64(m->base + HANDLES_PTR);
    if (!tab) return 0;
    for (int pass = 0; pass < 2; pass++) {
        int from = pass ? 0 : leader_unit_idx, to = pass ? HANDLE_MAX : leader_unit_idx + 1, found = 0, first = -1;
        if (!pass && leader_unit_idx < 0) continue;
        for (int i = from; i < to; i++) {
            uint64_t e = tab + (uint64_t)i * 0x18 + 0x10;
            if (!plat_mem_readable(e, 8)) break;
            uint64_t o = rd64(e);
            float p[3];
            if (!o || (o & 7) || !plat_mem_readable(o, 0x208) || !plat_mem_read(o + 0x50, p, 12)) continue;
            if (fabsf(p[0] - me[0]) > 0.5f || fabsf(p[1] - me[1]) > 0.5f || fabsf(p[2] - me[2]) > 0.5f) continue;
            if (!is_battle_part(c, rd64(o + 0x200))) continue;
            if (first < 0) first = i;
            found++;
            if (!pass) return o;
        }
        if (pass) {
            if (first >= 0 && first != leader_unit_idx)
                rt_log("sim div support: the leader's unit is handle %d (%d units at the leader's position)", first, found);
            leader_unit_idx = first;
            return first < 0 ? 0 : rd64(tab + (uint64_t)first * 0x18 + 0x10);
        }
    }
    return 0;
}

static int buff_group(unsigned row) {
    // BTL_BuffList BuffGrp of BUF_UNION_SUPPORT01..08 (rows 225..232), the slot the buff takes.
    return row >= 225 && row <= 232 ? 49 + (int)(row - 225) : -1;
}

static void log_slot(const char *when, uint64_t buffs, int g) {
    if (g < 0) return;
    uint32_t w[12] = {0};
    plat_mem_read(buffs + 0x10 + (uint64_t)g * 0x88, w, sizeof w);
    float f[12];
    memcpy(f, w, sizeof f);
    rt_log("sim div support: slot %d %s: %08x %08x %08x %08x | %08x %08x(%.2f) %08x(%.2f) %08x(%.2f) | %08x %08x %08x(%.2f)",
           g, when, w[0], w[1], w[2], w[3], w[4], w[5], f[5], w[6], f[6], w[7], f[7], w[8], w[9], w[10], f[10]);
    uint32_t e[12] = {0};
    plat_mem_read(buffs + 0x10 + (uint64_t)g * 0x88 + 0x2c, e, sizeof e);
    rt_log("sim div support: slot %d %s effects: %08x %08x %08x | %08x %08x %08x | %08x %08x %08x | %08x %08x %08x", g,
           when, e[0], e[1], e[2], e[3], e[4], e[5], e[6], e[7], e[8], e[9], e[10], e[11]);
}

static _Alignas(16) uint8_t req[0x40];
// Per giving division (0..7): the buffs holding its buff while it lasts (0: none), its row and level, whether its
// lasting buff came in this fight, and its cooldown after a timed one ran out.
static uint64_t on_buffs[8], cool_until[8];
static unsigned on_row[8];
static int on_level[8], done[8], trace = -1;

static uint64_t slot_of(uint64_t buffs, int g) { return buffs + 0x10 + (uint64_t)g * 0x88; }
static unsigned slot_row(uint64_t buffs, int g) {
    uint32_t v = 0;
    plat_mem_read(slot_of(buffs, g) + 4, &v, 4);
    return v;
}

// The party leader's buffs (0 when the leader's unit is not found).
static uint64_t leader_buffs(Cpu *c) {
    uint64_t unit = leader_unit(c);
    return unit ? gcall(c, BUFFS_OF_FN, 1, rd64(unit + 0x200), 0, 0) : 0;
}

// 1 when division k's buff was put on the party leader.
static int sim_div_support_apply(Cpu *c, int k, unsigned buff, int level, int seconds) {
    uint64_t unit = leader_unit(c);
    if (!unit) { rt_log("sim div support: the leader's unit was not found"); return 0; }
    uint64_t buffs = gcall(c, BUFFS_OF_FN, 1, rd64(unit + 0x200), 0, 0);
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    uint64_t r = rt_call(c, m->base + BUFF_CHECK_FN, 4, buffs, (uint64_t)buff, (uint64_t)level, 0ull) & 0xffffffffu;
    *c = saved;
    if (!r) { rt_log("sim div support: the game refused buff row %u level %d", buff, level); return 0; }
    memset(req, 0, sizeof req);
    uint32_t row = buff, t = (uint32_t)seconds;
    memcpy(req + 0x00, &row, 4);
    req[0x08] = (uint8_t)level;
    plat_mem_read(unit + 0x50, req + 0x10, 12);
    req[0x20] = r == 2;
    memcpy(req + 0x28, &t, 4);
    int g = buff_group(buff);
    if (trace) log_slot("before", buffs, g);
    gcall(c, BUFF_ADD_FN, 2, buffs, (uint64_t)(uintptr_t)req, 0);
    if (trace) log_slot("after", buffs, g);
    if (g < 0 || slot_row(buffs, g) != buff) {
        rt_log("sim div support: buff row %u did not take (slot %d holds row %u)", buff, g, g < 0 ? 0 : slot_row(buffs, g));
        return 0;
    }
    on_buffs[k] = buffs, on_row[k] = buff, on_level[k] = level;
    return 1;
}

// The end of our buff: the game's own slot release (main+0x55b80: effects, icon) and the slot reset main+0x55954 does
// before it fills a slot. The support rows (Life 0) never run out on their own.
static void sim_div_support_end(Cpu *c, int k, const char *why) {
    uint64_t buffs = on_buffs[k];
    unsigned row = on_row[k];
    on_buffs[k] = 0;
    int g = buff_group(row);
    if (!buffs || g < 0 || leader_buffs(c) != buffs || slot_row(buffs, g) != row) {
        rt_log("sim div support: buff row %u gone already (%s)", row, why);
        return;
    }
    uint64_t s = slot_of(buffs, g);
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    rt_call(c, m->base + BUFF_RELEASE_FN, 4, buffs, s, (uint64_t)row, 1ull);
    *c = saved;
    uint8_t z[0x88];
    memset(z, 0, sizeof z);
    z[0x0c] = 1;   // the level byte the game resets to
    memcpy((void *)(uintptr_t)s, z, sizeof z);
    rt_log("sim div support: buff row %u ended (%s)", row, why);
}

// Whether the party leader is fighting: the game's own IsBattle script command (main+0x3d8330) reads the unit's +0x1e0
// part (main+0x2007b0(part, 0x10) checks its kind) and says yes when that part's state (+0x34) is 1 or 3 (2 in the
// field; seen 2 -> 1 when a fight starts, run 143713).
static int leader_in_battle(Cpu *c) {
    uint64_t unit = leader_unit(c);
    if (!unit) return 0;
    uint64_t part = rd64(unit + 0x1e0);
    int ok = part && !(part & 7) && plat_mem_readable(part, 0x40);
    uint64_t vt = ok ? rd64(part) : 0;
    ok = ok && vt && rd64(vt + 0x10);
    int kind = ok ? (int)(gcall(c, IS_KIND_FN, 2, part, 0x10, 0) & 1) : -1;
    uint32_t st = 0;
    if (ok) plat_mem_read(part + 0x34, &st, 4);
    if (trace) {
        static uint64_t lu, lp;
        static int lk = -2;
        static uint32_t ls = 0xffffffffu;
        if (unit != lu || part != lp || kind != lk || st != ls)
            rt_log("sim div support: battle check: unit %llx part %llx kind %d state %u", (unsigned long long)unit,
                   (unsigned long long)part, kind, st);
        lu = unit, lp = part, lk = kind, ls = st;
    }
    return kind == 1 && (st == 1 || st == 3);
}

// The two support rows with a Life of their own (HP and TP Support): the game ends them, and they may come again later
// in the same fight; the other six last until the fight ends.
static int row_is_timed(unsigned row) { return row == 225 || row == 232; }

// Division k's mates near: XCX_SIM_DIV_NEAR (test knob) is "<n>" for every division or "<d>:<n>,..." (d 1..8) for some.
static int near_for(int k) {
    const char *f = cfg_get("XCX_SIM_DIV_NEAR");
    if (f && *f && strchr(f, ':')) {
        for (const char *p = f; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL)
            if (atoi(p) == k + 1) { int n = atoi(strchr(p, ':') + 1); return n > NEAR_MAX ? NEAR_MAX : n; }
        return 0;
    }
    return near_now(k);
}

void sim_div_support_poll(Cpu *c) {
    if (trace < 0) { const char *t = cfg_get("XCX_SIM_DIV_TRACE"); trace = t && *t == '1'; }
    int d = sim_div_perk(6);   // your own division at rank 6 opens the support of every division
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    uint64_t now = (uint64_t)ts.tv_sec;
    static uint64_t last_check;
    static int fighting;
    if (now == last_check) return;   // once a second is enough
    last_check = now;
    int live = d >= 0 && online_session() == SESSION_SIM && sim_online_active();
    int was = fighting;
    fighting = live && leader_in_battle(c);
    if (fighting != was) {
        if (trace) rt_log("sim div support: fight %s", fighting ? "started" : "over");
        if (fighting) {
            next_roll = now + ROLL_S;
            for (int k = 0; k < 8; k++) done[k] = 0, cool_until[k] = 0;
        }
    }
    int roll = live && fighting && now >= next_roll;
    if (roll) next_roll = now + ROLL_S;
    for (int k = 0; k < 8; k++) {
        if (on_buffs[k]) {
            if (!live) { sim_div_support_end(c, k, "support off"); continue; }
            if (!fighting) { sim_div_support_end(c, k, "fight over"); continue; }
            int g = buff_group(on_row[k]);
            if (leader_buffs(c) != on_buffs[k] || slot_row(on_buffs[k], g) != on_row[k]) {
                if (row_is_timed(on_row[k])) {
                    // HP or TP Support ran its own time: a cooldown, then this division rolls again
                    rt_log("sim div support: buff row %u ran out", on_row[k]);
                    on_buffs[k] = 0, cool_until[k] = now + COOL_S;
                    continue;
                }
                // a lasting row ended early (a load, a party change): put it back for the rest of the fight
                unsigned row = on_row[k];
                int lv = on_level[k];
                on_buffs[k] = 0;
                if (sim_div_support_apply(c, k, row, lv, HOLD_S) && trace) rt_log("sim div support: buff row %u put back", row);
            }
            if (trace && on_buffs[k] && roll) log_slot("on", on_buffs[k], g);
            continue;
        }
        if (!roll || done[k] || now < cool_until[k]) continue;
        read_tables(c);
        int n = near_for(k);
        uint64_t r = mix(now * 0x2545F4914F6CDD1Dull ^ (uint64_t)k);
        const char *force = cfg_get("XCX_SIM_DIV_SUPPORT_FORCE");   // test knob: every roll hits
        if (!n || (r % 100 >= prob[n] && !(force && *force == '1'))) continue;
        // the level follows your own division's rank (on the Wii U it followed the givers' BLADE level)
        int lv = level_for(sim_div_rank(d), r >> 20);
        unsigned row = buff_row[k];
        int ok = sim_div_support_apply(c, k, row, lv, HOLD_S);
        if (ok && !row_is_timed(row)) done[k] = 1;
        rt_log("sim div support: %s, level %d (%d %s mates near, %u%%): buff row %u%s", buff_words[k], lv, n,
               k == d ? "division" : "other-division", prob[n], row, ok ? ", on the leader" : " (not applied)");
        if (ok) {
            char line[96];
            snprintf(line, sizeof line, "Division Support\n%s (level %d)", buff_words[k], lv);
            sim_notice_queue(42u, line);
        } else {
            cool_until[k] = now + COOL_S;
        }
    }
}
