// Simulated online: the BLADE Scout Console. Online, BLADE Scouting listed other players' avatars to hire for some hours; here it lists BLADEs of the
// simulated cast, and the game's own screens do the rest: the list, the hire, the party member, the hours, the
// release and its refund.
//
// The console (event RENTAL_001 at the BLADE Concourse) runs the field script's console function, which calls the
// script native menu.rentalChar (main+0x3f2230): the menu manager (*(main+0x1dc1410)) opens the scout flow through
// main+0x92911c when the online checks main+0xc8908, main+0xc880c and main+0xc8960 say yes (the last one asks
// "connected?", which sim_online.c answers yes in a squad) and otherwise shows its "not connected" message.
//
// BLADE Scouting's list is a mode of the Player List screen (object o): its search, main+0x6b3c90, empties the list
// (o+0x340 begin, +0x348 end), reads the search page's choices (+0x128 the Filter: 0 All Players, 1 Friend List,
// 2 Followed Players; +0x12c level, +0x130 class, +0x134 / +0x138 the weapons) and asks Nintendo's server through the
// online module (main+0x48e324 / 0x48d6b0 / 0x48db60 by Filter); a job polls the reply (main+0x6c0b00) and hands its
// records, 0x388-byte player blocks, to main+0x6b6e30, which makes the list's 0x428-byte rows from them; +0x3a0 is the
// search's state (0 waiting, 1 done, 2 failed). Offline the search fails at once. sim_scout_search answers it with
// BLADEs of the cast: their blocks are the ones the Player List gets (sim_online_blade_block: their own name, look,
// level, class, gear, arts and profile line), turned into rows by the game's own main+0x6b6e30.
//
// The hire is the game's: the list's party step (main+0x6afae8) calls main+0x48cb84 -> main+0x48cc60 with the row,
// the seconds bought and the price; it decodes the row's packed avatar into a free hire slot (game data +0xb840, three
// of 0x3b8 bytes) and the party takes it as kind 3. Its three calls to Nintendo's side are skipped by patch sites
// (recomp/patches-upd.txt, sim_online set). What the server supplied, ours:
// - the price (cost_params): coefficient * level^2 / divisor an hour, both from Nintendo's parameter block;
// - the network time the hours are counted in (sim_network_time; the SDK's network clock aborts offline);
// - the hire's start (hire_starts), which the server's rental record set.
// Hires live where the game keeps them, in its save, and run out or are released as online.
// A co-op add-on's squad (online_ext_session(1), Hybrid) takes the hire slots for its players: while it is on, the
// search lists nobody (so nothing new is hired), hire starts are left alone and scout rank-ups pay nothing from us.
#include "cfg.h"
#include "host.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define GAMEDATA_G 0x1dc1408ull
#define PARAMS_G 0x1d56a90ull
#define FN_LIST_ROWS 0x6b6e30ull   // (o, &{begin, end} of 0x388-byte blocks): the list's rows
enum { SIM_SLOTS = 0x400, SLOT_SEARCH = 31, SLOT_TIME = 30, BLOCK = 0x388, LIST_MAX = 24, POOL_MAX = 512 };
enum { HIRE_OFF = 0xb840, HIRE_SIZE = 0x3b8, HIRES = 3 };
// The price: main+0x48c934 (Cost per Hour in the list and at the hire) and main+0x48c988 (the refund for unused time
// at release) both work out coefficient * level^2 / divisor from the parameter block, +0xc and +0x10 of *(obj+0x30),
// obj = **(main+0x1d56a90); offline both are 0 and every hire is free. The live DE server's figures, read off its real
// list: 10 * level^2 an hour. Both functions are ours (sim_scout_price,
// sim_scout_refund, slots 29 and 28) so Living Mira can add its level-gap curve; Classic is the game's figure.
enum { COST_COEF = 10, COST_DIV = 1, SLOT_PRICE = 29, SLOT_REFUND = 28, SLOT_RANKUP = 27, FREE_BAND = 10 };

typedef struct { uint64_t x[32], nzcv; __uint128_t v[32]; } Regs;
static void regs_save(const Cpu *c, Regs *r) { memcpy(r->x, c->x, sizeof r->x), memcpy(r->v, c->v, sizeof r->v), r->nzcv = c->nzcv; }
static void regs_load(Cpu *c, const Regs *r) { memcpy(c->x, r->x, sizeof r->x), memcpy(c->v, r->v, sizeof r->v), c->nzcv = r->nzcv; }
static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }
static int plausible(uint64_t p) { return p > 0x10000 && p < 0x8000000000ull; }

// The scout rank-up's Material Tickets (main+0x1629b0, per rank gained): ceil((level^2 * A / 100 + B) / D[rank]),
// A = block +0x28, B = +0x3c, D[0..3] = +0x2c.. (getters main+0x479cc0 / 0x479d58 / 0x479cfc). The DE pays 83, 166 and
// 496 for a Lv 99 scout's three rank-ups (the wiki's figures; players report about 720-745 a scout): A 5, B 6 and
// D 6 / 3 / 1 give exactly that, and the game's own sum carries it to every level (Lv 50: 22, 44, 131; Lv 10: 2, 4,
// 11). Ours (the server's figures unknown).
enum { TICKET_A = 5, TICKET_B = 6 };
static const uint32_t ticket_d[4] = {6, 6, 3, 1};

// The price and ticket figures in the parameter block, when it is there and empty (the server never filled it).
static void cost_params(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t gp = m ? rd64(m->base + PARAMS_G) : 0, obj = plausible(gp) ? rd64(gp) : 0;
    uint64_t s = plausible(obj) ? rd64(obj + 0x30) : 0;
    static uint64_t logged;
    if (!plausible(s)) return;
    uint32_t coef, div;
    memcpy(&coef, (const void *)(uintptr_t)(s + 0xc), 4), memcpy(&div, (const void *)(uintptr_t)(s + 0x10), 4);
    if (div) return;
    coef = COST_COEF, div = COST_DIV;
    memcpy((void *)(uintptr_t)(s + 0xc), &coef, 4), memcpy((void *)(uintptr_t)(s + 0x10), &div, 4);
    uint32_t a = TICKET_A, b = TICKET_B;
    memcpy((void *)(uintptr_t)(s + 0x28), &a, 4), memcpy((void *)(uintptr_t)(s + 0x3c), &b, 4);
    memcpy((void *)(uintptr_t)(s + 0x2c), ticket_d, sizeof ticket_d);
    if (logged != s) logged = s, rt_log("sim scout: hire price set (%u * level^2 / %u an hour), rank tickets (level^2 * %u / 100 + %u) / %u, %u, %u",
                                        coef, div, a, b, ticket_d[1], ticket_d[2], ticket_d[3]);
}

// The parameter block's coefficient and divisor (0, 0 when it is missing or empty).
static void cost_figures(uint32_t *coef, uint32_t *div) {
    const RtLoaded *m = ldr_module(0);
    uint64_t gp = m ? rd64(m->base + PARAMS_G) : 0, obj = plausible(gp) ? rd64(gp) : 0;
    uint64_t s = plausible(obj) ? rd64(obj + 0x30) : 0;
    *coef = *div = 0;
    if (plausible(s)) memcpy(coef, (const void *)(uintptr_t)(s + 0xc), 4), memcpy(div, (const void *)(uintptr_t)(s + 0x10), 4);
}

// Your avatar's level (game data +0xf8 + 0x7a, as sim_roster.c reads it); 0 without a save.
static unsigned your_level(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? rd64(m->base + GAMEDATA_G) : 0;
    return plausible(g) ? *(const uint8_t *)(uintptr_t)(g + 0xf8 + 0x7a) : 0;
}

// Cost per Hour of a scout of level lv. The game's figure (coefficient * level^2 / divisor); in Living Mira, when
// scouting is ours, times 1 + ((gap - 10) / 12)^2 for a scout more than ten levels above you, so a far-above
// hire is a real decision early and the extra fades as you level.
static uint32_t price_of(unsigned lv, double *mult) {
    uint32_t coef, div;
    cost_figures(&coef, &div);
    *mult = 1.0;
    if (!div) return 0;
    double p = (double)coef * lv * lv / div;
    unsigned you = your_level();
    if (sim_owns(OPT_SCOUT) && sim_living() && you && (int)lv - (int)you > FREE_BAND) {
        double g = ((int)lv - (int)you - FREE_BAND) / 12.0;
        *mult = 1.0 + g * g;
        p *= *mult;
    }
    return p >= 4294967295.0 ? 0xffffffffu : (uint32_t)(p + 0.5);
}

// main+0x48c934(x0: a list row or hire slot, its avatar's level at +0x92)'s entry (patch site, sim_online set).
static void sim_scout_price(Cpu *c) {
    unsigned lv = *(const uint8_t *)(uintptr_t)(c->x[0] + 0x92);
    double mult;
    uint32_t p = price_of(lv, &mult);
    static uint8_t seen[128];
    static unsigned seen_you;
    if (your_level() != seen_you) memset(seen, 0, sizeof seen), seen_you = your_level();
    if (lv < 128 && !seen[lv]) seen[lv] = 1, rt_log("sim scout: price Lv %u (you Lv %u): %u an hour (x%.2f)", lv, seen_you, p, mult);
    c->x[0] = p;
}

// main+0x48c988(w0: seconds left, x1: the hire, level at +0x92)'s entry: the refund at release, the game's own sum
// (price / 3600 * seconds, in single precision, rounded up) on today's price (after you level up, a little
// less than the share you paid, never more).
static void sim_scout_refund(Cpu *c) {
    uint32_t secs = (uint32_t)c->x[0];
    unsigned lv = *(const uint8_t *)(uintptr_t)(c->x[1] + 0x92);
    double mult;
    uint32_t p = price_of(lv, &mult), r = 0;
    if (p) {
        float f = (float)p / 3600.0f * (float)secs;
        r = (uint32_t)ceilf(f);
    }
    rt_log("sim scout: refund Lv %u, %u s left: %u", lv, secs, r);
    c->x[0] = r;
}

// A hire's hours run from its start, hire slot +0x378 (bit 63 set = known, then POSIX seconds): the game's check
// (main+0x15db60, a load's step after the party rebuild, and later) releases it once the network time reaches start +
// the seconds bought (+0x358); without bit 63 it takes the start as 0, so the hire has run out. The refund at release
// (main+0x48c988) counts what is left the same way. The hire stores 0 there; online the server's rental record
// (main+0x161f74, through the frame update at main+0x1586fc) sets it. Offline nothing does, and a saved hire was gone
// at the next load. A hire with no start gets the time it is first seen, a moment after the hire.
static void hire_starts(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? rd64(m->base + GAMEDATA_G) : 0;
    if (!plausible(g)) return;
    for (int k = 0; k < HIRES; k++) {
        uint64_t sl = g + HIRE_OFF + (uint64_t)k * HIRE_SIZE;
        uint32_t used, secs;
        uint64_t start;
        memcpy(&used, (const void *)(uintptr_t)sl, 4), memcpy(&start, (const void *)(uintptr_t)(sl + 0x378), 8);
        if (!used || start) continue;
        start = 1ull << 63 | (uint64_t)time(NULL);
        memcpy((void *)(uintptr_t)(sl + 0x378), &start, 8);
        memcpy(&secs, (const void *)(uintptr_t)(sl + 0x358), 4);
        rt_log("sim scout: %.32s's hire runs %u s from now (hire slot %d)", (const char *)(uintptr_t)(sl + 4), secs, k);
    }
}

static void pool_rewards(int id, uint32_t *rrr, uint32_t *clc);

static uint64_t rng = 0xA5C0C0DE5EEDull;
static uint64_t next_rand(void) {
    rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
    return rng;
}

// Up to want BLADEs of the cast for one search, in a random order: everyone in the pool may come up, whatever their
// level (level 99 avatars and low-level ones both on offer), filtered by
// the search page's Filter (1 Friend List: followed back; 2 Followed Players).
// The Search Criteria: Lv (0 any, 1 Lv 1-9, n Lv (n-1)*10 to (n-1)*10+9), Class (0 any, else an index of
// the game's picker, whose class rows are its table at main+0x17fc3a2), Melee (0 any, m: near weapon type 6+m) and
// Ranged (0 any, r: far weapon type r; Multiguns, 7, no class carries). A BLADE's class is the one its build gives it.
static int filter_ok(int id, unsigned lv, unsigned cls, unsigned near, unsigned far) {
    if (lv) {
        int l = sim_build_level(id), lo = lv == 1 ? 1 : (int)(lv - 1) * 10, hi = (int)(lv - 1) * 10 + 9;
        if (l < lo || l > hi) return 0;
    }
    if (!cls && !near && !far) return 1;
    static _Alignas(64) uint8_t b[BLOCK];
    if (!sim_online_blade_block(b, id)) return 0;
    int row = b[0x48 + 0x4b], n = 0, f = 0;
    if (cls) {
        const RtLoaded *m = ldr_module(0);
        uint16_t want = 0;
        if (m && cls < 17) memcpy(&want, (const void *)(uintptr_t)(m->base + 0x17fc3a2ull + 2 * cls), 2);
        if (row != want) return 0;
    }
    if ((near || far) && !sim_build_class_weapons(row, &n, &f)) return 0;
    return (!near || n == (int)near + 6) && (!far || f == (int)far);
}

static int search_pick(int *ids, int want, unsigned kind, unsigned lv, unsigned cls, unsigned near, unsigned far) {
    static int pool[POOL_MAX + 1024];
    int n = 0;
    for (int id = 0; id < POOL_MAX; id++) {
        const char *name;
        int div;
        if (!sim_roster_member(id, &name, &div)) continue;
        if ((kind == 1 && !sim_roster_is_friend(id)) || (kind == 2 && !sim_roster_is_followed(id))) continue;
        if (!filter_ok(id, lv, cls, near, far)) continue;
        pool[n++] = id;
    }
    // the scout registry (sim_registry.c): frozen avatars, searched with the squad's; followed or not, never friends
    for (int id = SIM_REGISTRY_BASE; id < SIM_REGISTRY_BASE + sim_registry_count() && n < POOL_MAX + 1024; id++) {
        const char *name;
        int div;
        if (!sim_roster_member(id, &name, &div) || kind == 1 || (kind == 2 && !sim_roster_is_followed(id))) continue;
        if (!filter_ok(id, lv, cls, near, far)) continue;
        pool[n++] = id;
    }
    for (int i = n - 1; i > 0; i--) {
        int j = (int)(next_rand() % (uint64_t)(i + 1)), t = pool[i];
        pool[i] = pool[j], pool[j] = t;
    }
    // test knob XCX_SIM_SCOUT_ORDER=low|high: lowest (highest) level first, so a test knows which BLADE it hires
    const char *ord = cfg_get("XCX_SIM_SCOUT_ORDER");
    int dir = ord && !strcmp(ord, "low") ? 1 : ord && !strcmp(ord, "high") ? -1 : 0;
    for (int i = 1; dir && i < n; i++)
        for (int j = i; j > 0 && dir * (sim_build_level(pool[j - 1]) - sim_build_level(pool[j])) > 0; j--) {
            int t = pool[j];
            pool[j] = pool[j - 1], pool[j - 1] = t;
        }
    // test knob XCX_SIM_SCOUT_FIRST=<registry key>[,<key>...]: those avatars first, in that order (tests hire them)
    const char *first = cfg_get("XCX_SIM_SCOUT_FIRST");
    int front = 0;
    for (const char *q = first; q && *q && front < n; q = strchr(q, ','), q = q ? q + 1 : NULL) {
        char k[72];
        size_t l = strcspn(q, ",");
        snprintf(k, sizeof k, "%.*s", (int)(l < sizeof k ? l : sizeof k - 1), q);
        int id = sim_registry_find(k);
        for (int i = front; id >= 0 && i < n; i++)
            if (pool[i] == id) { pool[i] = pool[front], pool[front++] = id; break; }
    }
    if (n > want) n = want;
    memcpy(ids, pool, (size_t)n * sizeof *ids);
    return n;
}

// main+0x6b3c90's entry (patch site, sim_online set): Begin Search. x0 the Player List object; returns to its caller,
// which polls +0x3a0.
static void sim_scout_search(Cpu *c) {
    uint64_t o = c->x[0];
    Regs r;
    regs_save(c, &r);
    uint32_t kind, lv, cls, far, near;
    memcpy(&kind, (const void *)(uintptr_t)(o + 0x128), 4), memcpy(&lv, (const void *)(uintptr_t)(o + 0x12c), 4);
    memcpy(&cls, (const void *)(uintptr_t)(o + 0x130), 4), memcpy(&near, (const void *)(uintptr_t)(o + 0x134), 4);
    memcpy(&far, (const void *)(uintptr_t)(o + 0x138), 4);
    memcpy((void *)(uintptr_t)(o + 0x348), (const void *)(uintptr_t)(o + 0x340), 8);   // the list emptied
    int ext = online_ext_on(), on = sim_owns(OPT_SCOUT) && !ext, n = 0, from_reg = 0;
    if (ext) rt_log("sim scout: a co-op squad holds the hire slots; nobody listed");
    if (on) {
        static _Alignas(64) uint8_t blocks[LIST_MAX][BLOCK];
        rng ^= (uint64_t)time(NULL) * 0x2545F4914F6CDD1Dull;
        int ids[LIST_MAX], want = search_pick(ids, LIST_MAX, kind, lv, cls, near, far);
        for (int k = 0; k < want; k++)
            if (sim_online_blade_block(blocks[n], ids[k])) {
                from_reg += ids[k] >= SIM_REGISTRY_BASE;
                if (lv || cls || near || far)   // a filtered search: each row, for the tests
                    rt_log("sim scout: listed %.32s Lv %u class %u", (const char *)blocks[n] + 0x18, blocks[n][0x48 + 0x4a], blocks[n][0x48 + 0x4b]);
                uint32_t rrr, clc;
                pool_rewards(ids[k], &rrr, &clc);
                memcpy(blocks[n] + 0x35c, &rrr, 4), memcpy(blocks[n] + 0x360, &clc, 4);
                n++;
            }
        uint64_t vec[2] = {(uint64_t)(uintptr_t)blocks, (uint64_t)(uintptr_t)blocks + (uint64_t)n * BLOCK};
        rt_call(c, ldr_module(0)->base + FN_LIST_ROWS, 2, o, (uint64_t)(uintptr_t)vec);
    }
    regs_load(c, &r);
    *(uint32_t *)(uintptr_t)(o + 0x3a0) = on ? 1 : 2;
    rt_log("sim scout: search (kind %u, level %u, class %u, weapons %u/%u): %d BLADEs (%d from the registry)", kind, lv, cls, near, far, n, from_reg);
}

// main+0x4e80d4(&seconds)'s entry (patch site, sim_online set): the game's network time, POSIX seconds, and whether
// it has one. The hires' hours are counted in it (every frame while one is in the party, and at load); the SDK's
// network clock aborts offline.
static void sim_network_time(Cpu *c) {
    int64_t t = (int64_t)time(NULL);
    memcpy((void *)(uintptr_t)c->x[0], &t, 8);
    c->x[0] = 1;
}

// Scout ranks. The game grows a hire's scout EXP and rank itself as the party earns EXP (main+0x6a9c0: hire slot
// +0x34c the EXP, +0x355 the rank, out of BTL_Growlist's LevelExpRental for the scout's level), then hands the rank-up
// to main+0x15b6c0(rental manager, hire slot, new rank), which looks for the server's rental record of that slot (the
// manager's 0x168-byte list at +0x28, +0x30 the count, the slot at record +8) and runs the rewards, main+0x1629b0(record,
// rank): for each rank gained the Material Tickets (cost_params' figures) with the game's notice, and at the second
// rank the collectible in slot +0x384, at the third the precious resource in +0x380 (the list row's +0x360 / +0x35c,
// from the player block). Offline the list is empty and nothing is paid. Ours: a record that names the slot. Global
// Nemesis recruits (sim_recruit.c, the first hire slots while fielded) earn no scout rewards, as online.
#define FN_RANKUP 0x1629b0ull
static void sim_scout_rankup(Cpu *c) {
    uint64_t mgr = c->x[0];
    int k = (int)(uint32_t)c->x[1];
    uint32_t rank = (uint32_t)c->x[2];
    const RtLoaded *m = ldr_module(0);
    Regs r;
    regs_save(c, &r);
    if (m && sim_owns(OPT_SCOUT) && !online_ext_on()) {
        int ids[3], n = sim_recruit_fielded(ids);
        uint64_t g = rd64(m->base + GAMEDATA_G), sl = plausible(g) ? g + HIRE_OFF + (uint64_t)k * HIRE_SIZE : 0;
        if (k < n) rt_log("sim scout: hire slot %d is a Nemesis recruit: no scout rewards (rank %u)", k, rank);
        else if (sl && k >= 0 && k < HIRES) {
            static _Alignas(16) uint8_t rec[0x168];
            memset(rec, 0, sizeof rec);
            memcpy(rec + 8, &k, 4);
            unsigned lv = *(const uint8_t *)(uintptr_t)(sl + 0x7e), was = *(const uint8_t *)(uintptr_t)(sl + 0x355);
            uint32_t rrr, clc;
            memcpy(&rrr, (const void *)(uintptr_t)(sl + 0x380), 4), memcpy(&clc, (const void *)(uintptr_t)(sl + 0x384), 4);
            rt_log("sim scout: %.32s (Lv %u) scout rank %u -> %u (EXP %u; collectible %u, precious resource %u)",
                   (const char *)(uintptr_t)(sl + 4), lv, was, rank, *(const uint32_t *)(uintptr_t)(sl + 0x34c), clc, rrr);
            for (unsigned q = was + 1; q <= rank && q < 4; q++)
                rt_log("sim scout: rank %u pays %u Material Tickets", q, (unsigned)ceil((lv * lv * TICKET_A / 100 + TICKET_B) / (double)ticket_d[q]));
            rt_call(c, m->base + FN_RANKUP, 2, (uint64_t)(uintptr_t)rec, (uint64_t)rank);
        }
    } else if (m && plausible(mgr)) {   // the game's own: the server's record of that slot
        uint64_t list = rd64(mgr + 0x28), n = rd64(mgr + 0x30);
        for (uint64_t i = 0; plausible(list) && i < n; i++) {
            int32_t at;
            memcpy(&at, (const void *)(uintptr_t)(list + i * 0x168 + 8), 4);
            if (at != -1 && at == k) { rt_call(c, m->base + FN_RANKUP, 2, list + i * 0x168, (uint64_t)rank); break; }
        }
    }
    regs_load(c, &r);
}

// A BLADE's scout rewards, fixed with its registration: the collectible at scout rank 2 and the precious
// resource at rank 3. Online the server rolled them when the player registered; a squad-pool BLADE registers again
// at every ten levels and about every 30 days, so its roll comes from its look key, its level band and its
// 30-day period. Precious resources (item ids are ITM_RareRscList's rows in table order: 4 Enduron Lead, 15 Bonjelium,
// run scout s3c) by the game's own lottery weights, 30 for row 1 down to 2 for row 15 (Bonjelium about once in 120);
// from Lv 60 a scout always carries one, below that one in ten (the game's RareRscHitRatio 10) and only the common ones
// (rows 1-7). Collectibles (ITM_CollectList rows): any of the 300.
static const uint8_t rare_rsc_weight[16] = {0, 30, 28, 26, 24, 22, 20, 18, 16, 14, 12, 10, 8, 6, 4, 2};
static uint64_t mixk(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull, x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
static void reward_roll(uint64_t key, unsigned lv, int rare_ok, uint32_t *rrr, uint32_t *clc) {
    *clc = 1 + (uint32_t)(mixk(key ^ 0xC011EC7ull) % 300);
    *rrr = 0;
    uint64_t u = mixk(key ^ 0x9EC105ull);
    if (!rare_ok || (lv < 60 && u % 10)) return;
    unsigned sum = 0;
    for (int i = 1; i < 16; i++) sum += lv >= 60 || rare_rsc_weight[i] >= 18 ? rare_rsc_weight[i] : 0;
    unsigned pick = (unsigned)(mixk(key ^ 0x5EED5ull) % sum);
    for (int i = 1; i < 16; i++) {
        unsigned w = lv >= 60 || rare_rsc_weight[i] >= 18 ? rare_rsc_weight[i] : 0;
        if (pick < w) { *rrr = (uint32_t)i; return; }
        pick -= w;
    }
}
static void pool_rewards(int id, uint32_t *rrr, uint32_t *clc) {
    uint64_t key;
    int hint;
    sim_roster_look_key(id, &key, &hint);
    uint32_t rare;
    int no_rare;
    if (sim_registry_reward(id, &rare, &no_rare)) {   // a registry avatar: rolled once from its key, the same everywhere
        reward_roll(key, (unsigned)sim_registry_level(id), !no_rare, rrr, clc);
        if (rare) *rrr = rare;
        return;
    }
    unsigned lv = (unsigned)sim_build_level(id);
    double days = sim_roster_days();
    uint64_t period = (uint64_t)((days > 0 ? days : 0) / 30.0 + (double)(mixk(key) % 30) / 30.0);
    reward_roll(key ^ (uint64_t)(lv / 10) << 40 ^ period << 48, lv, 1, rrr, clc);
}

// After rt_patches_init, before hostfn_seal (sim_online_init).
void sim_scout_init(void) {
    uint8_t *page = rt_patch_page();
    if (!page) return;
    uint64_t a = hostfn_register("sim scout: scout search", sim_scout_search);
    memcpy(page + SIM_SLOTS + 8 * SLOT_SEARCH, &a, 8);
    a = hostfn_register("sim scout: network time", sim_network_time);
    memcpy(page + SIM_SLOTS + 8 * SLOT_TIME, &a, 8);
    a = hostfn_register("sim scout: price", sim_scout_price);
    memcpy(page + SIM_SLOTS + 8 * SLOT_PRICE, &a, 8);
    a = hostfn_register("sim scout: refund", sim_scout_refund);
    memcpy(page + SIM_SLOTS + 8 * SLOT_REFUND, &a, 8);
    a = hostfn_register("sim scout: rank up", sim_scout_rankup);
    memcpy(page + SIM_SLOTS + 8 * SLOT_RANKUP, &a, 8);
}

// Every controller read (squad_local.c), in the world: the price figures and the hires' starts.
void sim_scout_poll(Cpu *c) {
    (void)c;
    if (!rt_world_loaded() || !sim_owns(OPT_SCOUT)) return;
    cost_params();
    if (!online_ext_on()) hire_starts();   // a co-op squad's players in the slots keep the start the add-on gave them
}
