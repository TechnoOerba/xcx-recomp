// Squad tasks with no server: start a squad task (a BLADE mission, SCL_SquadMissionList row)
// locally while the player is in a simulated online squad (sim_online.c).
//
// The game's squad task manager (an object M at *(*(main+0x1d55e30)), updated every frame by main+0x17c898 from the
// game loop) is normally fed by the online layer: a task document arrives from the server and main+0x17e26c(M, doc)
// applies it. That function fills M from the mission row (main+0x17c090: the five targets, from table index 183),
// works out each target's remaining count (the document's count minus the player's own not yet acknowledged ones,
// kept in the squad session object at M+0xe8, from +0x1bc), stores the start and end times, and when the document's
// state code is 2 starts the task (main+0x17e750: M+0x18 = 2). Offline, M+0xe8 is empty and nothing ever arrives.
//
// Tasks run while the player is in a simulated squad (Connect to Server, then a squad choice; sim_online_joined), or
// always with the test knob XCX_SQUAD_TASKS=1 (no connecting). Either turns on the squad_local patch set and starts
// a task ten seconds later (counted from joining, once the world is loaded); leaving the squad ends the running one
// (state code 3) and then turns the patch set off.
// about ten seconds after the world loads, from the controller-read thread (like world_probe.c's jump), it picks a
// mission row, builds that document and an empty session object here (state 2, so the frame update keeps them),
// puts the session at M+0xe8 and calls main+0x17e26c. The row's five targets and their counts and its time limit come
// from the game's own tables through the game's own readers (main+0x34bbb0 table by index, main+0x3ddbcc a cell by
// column name and row): SCL_SquadMissionList (183) TargetType<n> / SquadTarget<n> / LimitTime / OrderCondition, the
// count in SCL_SquadTargetEnemy (184) or SCL_SquadTargetItem (185). The pick: random among the rows whose
// OrderCondition is 0 (assumption: the others, condition 5809, are gated on progress the hook does not check yet).
// Schedule: one task an hour, back to back; a task completed early leaves the rest of its hour free, a task that runs
// out is followed at once. XCX_SQUAD_TASK=<row>[:<c1>,...,<c5>] forces the row (and the counts), XCX_SQUAD_MINUTES the
// time limit. Logs M's state, times and slot counts every five seconds ("squad local:").
//
// The clock: the Navigation Panel's Squad Tasks tab gets its time left from main+0x17d810, which takes "now" from the
// online session (main+0x3bd044, the server's time) and uses 0 when there is none. So after the start, every
// controller read stores M's start and end relative to now (start - now, end - now, in ms): with "now" 0 the panel
// shows the real time left. At the end time the document is applied again with state code 3 (ended).
//
// Counting: with the squad_local patch set the game's own kill and pickup handlers count down M's slots and add each
// kill to the session's own count (+0x1bc + 8 * slot), the kills the server has not acknowledged yet. Online, the
// server's next document carries the squad's remaining counts and main+0x17e26c marks a task cleared when its count
// there is 0. Here the hook plays the server: when the own counts change it takes them off the document's counts,
// zeroes them (acknowledged) and applies the document again. All five cleared ends the task (state code 3).
//
// Test knob XCX_SQUAD_FAKE_KILLS=<slot>:<n>[,<slot>:<n>...]: from 20 s after the start, one call a second of the
// game's slot counter main+0x17c550(M, slot 1-5, tickets 3), the call a real kill or pickup of that slot's target makes,
// n times per slot in order. It tests the counting, clearing and reward path without a fight.
// Document layout (from main+0x17e26c): +0x10 u16 mission row, +0x18 u64 instance, +0x28 u32 state code (1 ready,
// 2 started, 3 ended), +0x30/+0x38/+0x40/+0x48/+0x50 u32 the five remaining counts, +0x60/+0x68 i64 start/end (ms).
// M: +0x18 state, slots at +0x34 + 0x16*i (+0 on, +2 cleared, +0x10 remaining), +0xa4 length (s), +0xac cleared
// bits, +0xcc cleared count, +0xd0/+0xd8 start/end (ms).
#include "cfg.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int rt_world_loaded(void);   // romfs_mods.c

#define M_PTR_SLOT 0x1d55e30ull   // main+: address of the pointer to M
#define APPLY_FN 0x17e26cull      // main+: apply a task document to M
#define COUNT_FN 0x17c550ull      // main+: count one for a slot (M, slot, tickets)
#define TICKET_FN 0x15d7ecull     // main+: add Material Tickets (object, amount, 1), as COUNT_FN does per count
#define TICKET_OBJ 0x1d55a20ull   // main+: address of the pointer to the pointer to TICKET_FN's object
#define TABLE_FN 0x34bbb0ull      // main+: a data table by its index in the game's table list
#define CELL_FN 0x3ddbccull       // main+: a cell (table, column name, row id)
#define T_MISSION 183u
#define T_ENEMY 184u
#define T_ITEM 185u
#define N_MISSIONS 25u

static _Alignas(16) uint8_t sess[0x400];
static _Alignas(16) uint8_t doc[0x100];
static int cfg_read, wanted, done;
static unsigned row, counts[5], minutes = 60, forced_row, forced_counts, forced_minutes;
static int kinds[5];              // each slot's target: 0 enemies, 1 collectibles (squad mates' focus, sim_roster.c)
static unsigned tough[5];         // each slot's TRTicket amount: how tough the target is (squad mates' picks)
static unsigned bonus_one, bonus_all;   // MCRTicketS / MCRTicketG: tickets for a target cleared / all five
static unsigned paid;             // bonuses paid for this task: bit i a target, bit 5 all five
static unsigned own_slot[5];      // the player's own counts per target this task (division points, sim_div.c)
static uint64_t contrib_at;       // when squad mates last chipped in (ms)
static uint64_t next_at, instance;
static unsigned long reads, loaded_at;

static uint64_t t_start, t_end;
static int ended;
static uint32_t own_last;
static int fk_slot[8], fk_n[8], fk_count, fk_i, fk_done_n;
static unsigned long fk_next;

static uint32_t own_sum(uint64_t M) {
    uint64_t e8;
    memcpy(&e8, (const uint8_t *)(uintptr_t)M + 0xe8, 8);
    if (!e8) return 0;
    uint32_t sum = 0, v;
    for (int i = 0; i < 5; i++) memcpy(&v, (const uint8_t *)(uintptr_t)e8 + 0x1bc + 8 * i, 4), sum += v;
    return sum;
}

static void apply(Cpu *c, uint64_t M, uint32_t code, const char *why) {
    memcpy(doc + 0x28, &code, 4);
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    rt_log("squad local: applying the document (state %u): %s", code, why);
    rt_call(c, m->base + APPLY_FN, 2, M, (uint64_t)(uintptr_t)doc);
    *c = saved;
}

// Material Tickets to the player through the game's own call (COUNT_FN pays its per-count tickets the same way).
static void tickets(Cpu *c, unsigned n, const char *why) {
    const RtLoaded *m = ldr_module(0);
    uint64_t p = m ? *(const uint64_t *)(uintptr_t)(m->base + TICKET_OBJ) : 0;
    uint64_t obj = p ? *(const uint64_t *)(uintptr_t)p : 0;
    if (!n || !obj) {
        rt_log("squad local: bonus (%s) not paid: %s", why, !n ? "no amount in the mission row" : "no ticket object");
        return;
    }
    Cpu saved = *c;
    rt_call(c, m->base + TICKET_FN, 3, obj, (uint64_t)n, (uint64_t)1);
    *c = saved;
    rt_log("squad local: bonus: %u Material Tickets (%s)", n, why);
}

// For other pieces of simulated online (sim_nemesis.c: the Global Nemesis payout).
void squad_local_pay_tickets(Cpu *c, unsigned n, const char *why) { tickets(c, n, why); }

static uint64_t now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static uint64_t call(Cpu *c, uint64_t fn, int n, uint64_t a, uint64_t b, uint64_t d) {
    const RtLoaded *m = ldr_module(0);
    Cpu saved = *c;
    uint64_t r = rt_call(c, m->base + fn, n, a, b, d);
    *c = saved;
    return r;
}

static unsigned cell(Cpu *c, unsigned table, const char *col, unsigned id) {
    static char names[16][24];   // column names in host memory the guest reads (the address space is shared)
    static unsigned nn;
    char *nm = names[nn++ % 16];
    snprintf(nm, sizeof names[0], "%s", col);
    uint64_t t = call(c, TABLE_FN, 1, table, 0, 0);
    if (!t) return 0;
    return (unsigned)(call(c, CELL_FN, 3, t, (uint64_t)(uintptr_t)nm, id) & 0xffff);
}

// The same, for other files (sim_looks.c reads the avatar creator's tables with it).
unsigned squad_local_cell(Cpu *c, unsigned table, const char *col, unsigned id) { return cell(c, table, col, id); }

// A cell's whole value (a text cell's is where its text is), or 0.
uint64_t squad_local_cell64(Cpu *c, unsigned table, const char *col, unsigned id) {
    static char nm[24];
    snprintf(nm, sizeof nm, "%s", col);
    uint64_t t = call(c, TABLE_FN, 1, table, 0, 0);
    return t ? call(c, CELL_FN, 3, t, (uint64_t)(uintptr_t)nm, id) : 0;
}

// Fill row, counts and minutes for a mission row from the tables (what is not forced).
static void read_row(Cpu *c) {
    if (!forced_row) {
        unsigned ok[N_MISSIONS], n = 0;
        for (unsigned r = 1; r <= N_MISSIONS; r++)
            if (cell(c, T_MISSION, "OrderCondition", r) == 0 && cell(c, T_MISSION, "LimitTime", r)) ok[n++] = r;
        uint64_t x = now_ms() ^ (instance * 0x9E3779B97F4A7C15ull);   // splitmix64: the wall clock is the only seed
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull, x = (x ^ (x >> 27)) * 0x94D049BB133111EBull, x ^= x >> 31;
        unsigned pick = n ? (unsigned)(x % n) : 0;
        if (n > 1 && ok[pick] == row) pick = (pick + 1) % n;   // not the same mission twice in a row
        row = n ? ok[pick] : 1;
    }
    for (int i = 0; i < 5; i++) {
        char a[24], b2[24];
        snprintf(a, sizeof a, "TargetType%d", i + 1), snprintf(b2, sizeof b2, "SquadTarget%d", i + 1);
        unsigned type = cell(c, T_MISSION, a, row), tgt = cell(c, T_MISSION, b2, row);
        kinds[i] = type != 0;
        snprintf(a, sizeof a, "TRTicket%d", i + 1);
        tough[i] = cell(c, T_MISSION, a, row);
        if (!forced_counts) counts[i] = tgt ? cell(c, type ? T_ITEM : T_ENEMY, "Count", tgt) : 0;
    }
    // the completion bonuses online paid every squad member (a player guide's ranges match these two columns)
    bonus_one = cell(c, T_MISSION, "MCRTicketS", row), bonus_all = cell(c, T_MISSION, "MCRTicketG", row);
    rt_log("squad local: bonuses: %u a target, %u all five", bonus_one, bonus_all);
    if (!forced_minutes) {
        minutes = cell(c, T_MISSION, "LimitTime", row);
        if (!minutes) minutes = 60;
    }
    rt_log("squad local: mission row %u: counts %u %u %u %u %u, %u minutes", row, counts[0], counts[1], counts[2],
           counts[3], counts[4], minutes);
}

static int squad_set = -2;

// 1 when this build has the squad_local patch set (the 2.0.0 update): the menu shows its row only then.
int rt_squad_available(void) {
    if (squad_set == -2) squad_set = rt_patch_set("squad_local");
    return squad_set >= 0;
}

static uint64_t find_m(void) {
    const RtLoaded *m = ldr_module(0);
    if (!m) return 0;
    uint64_t p = *(const uint64_t *)(uintptr_t)(m->base + M_PTR_SLOT);
    return p ? *(const uint64_t *)(uintptr_t)p : 0;
}

// For the chat's {taskleft}: while a squad task runs (state 2), the targets still open and the counts left over them.
int squad_local_task_left(unsigned *counts) {
    uint64_t M = find_m();
    if (!M) return 0;
    const uint8_t *b = (const uint8_t *)(uintptr_t)M;
    uint32_t st;
    memcpy(&st, b + 0x18, 4);
    if (st != 2) return 0;
    int open = 0;
    *counts = 0;
    for (int i = 0; i < 5; i++) {
        const uint8_t *s = b + 0x34 + 0x16 * i;
        uint16_t rem;
        memcpy(&rem, s + 0x10, 2);
        if (s[0] && !s[2] && rem) open++, *counts += rem;
    }
    return open;
}

static void log_m(const char *what, uint64_t M) {
    const uint8_t *b = (const uint8_t *)(uintptr_t)M;
    uint32_t st, len, bits, ncl;
    uint64_t t0, t1, e8;
    memcpy(&st, b + 0x18, 4), memcpy(&len, b + 0xa4, 4), memcpy(&bits, b + 0xac, 4), memcpy(&ncl, b + 0xcc, 4);
    memcpy(&t0, b + 0xd0, 8), memcpy(&t1, b + 0xd8, 8), memcpy(&e8, b + 0xe8, 8);
    uint32_t own[5] = {0};
    if (e8) for (int i = 0; i < 5; i++) memcpy(&own[i], (const uint8_t *)(uintptr_t)e8 + 0x1bc + 8 * i, 4);
    char sl[160];
    size_t n = 0;
    for (int i = 0; i < 5; i++) {
        const uint8_t *s = b + 0x34 + 0x16 * i;
        uint16_t rem;
        memcpy(&rem, s + 0x10, 2);
        n += (size_t)snprintf(sl + n, sizeof sl - n, " %d:%s%u%s", i + 1, s[0] ? "" : "off/", rem, s[2] ? "/clear" : "");
    }
    long long left = t_end ? ((long long)t_end - (long long)now_ms()) / 1000 : 0;
    rt_log("squad local: %s: M %#llx state %u len %u s cleared %#x (%u) start %lld end %lld (%lld s left) session %#llx "
           "own %u %u %u %u %u;%s",
           what, (unsigned long long)M, st, len, bits, ncl, (long long)t0, (long long)t1, left, (unsigned long long)e8,
           own[0], own[1], own[2], own[3], own[4], sl);
}

void squad_local_on_input(Cpu *c) {
    if (!cfg_read) {
        cfg_read = 1;
        const char *e = cfg_get("XCX_SQUAD_TASK");
        if (e && *e) {
            int k = sscanf(e, "%u:%u,%u,%u,%u,%u", &row, &counts[0], &counts[1], &counts[2], &counts[3], &counts[4]);
            forced_row = k >= 1 && row >= 1 && row <= N_MISSIONS;
            forced_counts = k == 6;
        }
        const char *mm = cfg_get("XCX_SQUAD_MINUTES");
        if (mm && *mm) minutes = (unsigned)atoi(mm), forced_minutes = minutes > 0;
        const char *fk = cfg_get("XCX_SQUAD_FAKE_KILLS");
        for (const char *q = fk; q && *q && fk_count < 8;) {
            int sl, n, used = 0;
            if (sscanf(q, "%d:%d%n", &sl, &n, &used) != 2) break;
            fk_slot[fk_count] = sl, fk_n[fk_count++] = n;
            q += used;
            if (*q == ',') q++;
        }
    }
    sim_online_poll();
    sim_notice_test(c);
    sim_notice_pump(c);
    sim_div_on_input(c);   // divisions: the points ledger and its perks (sim_div.c)
    sim_nemesis_poll(c);   // Global Nemesis: the record, notices, the fall (sim_nemesis.c)
    sim_scout_poll(c);     // the Scout Console (sim_scout.c)
    sim_scout_owner_poll(c);   // your avatar scouted by squad BLADEs (sim_scout_owner.c)
    if (sim_online_active()) sim_looks_init(c), sim_build_init(c);   // also before joining (Play with Friends)
    static unsigned seen = ~0u;
    static int knob;   // test knob: XCX_SQUAD_TASKS=1 runs tasks without connecting
    unsigned ver = cfg_version();
    if (ver != seen) {   // the knob may have changed (xcx.ini)
        seen = ver;
        const char *k = cfg_get("XCX_SQUAD_TASKS");
        knob = k && *k && strcmp(k, "0");
    }
    if (rt_squad_available()) {   // in a squad, checked every read: joining and leaving bump no setting
        int want = knob || (sim_online_active() && sim_online_joined());
        if (want && !wanted) {
            rt_patch_switch(squad_set, 1);
            wanted = 1, done = 0, ended = 0, own_last = 0, next_at = 0, loaded_at = 0;
            rt_log("squad local: on (%s; row %s, %s)", knob ? "XCX_SQUAD_TASKS" : "in a squad",
                   forced_row ? "forced" : "picked from the tables",
                   forced_minutes ? "forced time limit" : "the row's time limit");
        } else if (!want && wanted) {
            uint64_t M = find_m();
            uint32_t st = 0;
            if (M) memcpy(&st, (const uint8_t *)(uintptr_t)M + 0x18, 4);
            if (done && !ended && M && st == 2) {   // end the running task while the patch set still lets it
                apply(c, M, 3, "turned off");
                log_m("off", M);
            }
            rt_patch_switch(squad_set, 0);
            wanted = 0, done = 0, ended = 0, next_at = 0;
            rt_log("squad local: off");
        }
    }
    if (!wanted) return;
    reads++;
    if (!rt_world_loaded()) { loaded_at = 0; return; }
    if (!loaded_at) loaded_at = reads;
    uint64_t M = find_m();
    if (done && ended && next_at && now_ms() >= next_at) {   // the next task of the schedule
        done = 0, ended = 0, own_last = 0, next_at = 0;
        loaded_at = reads - 600;
    }
    if (!done) {
        if (reads - loaded_at < 600 || !M) return;   // ~10 s at 60 reads a second
        done = 1;
        log_m("before", M);
        read_row(c);
        uint64_t t0 = now_ms(), t1 = t0 + (uint64_t)minutes * 60000u;
        t_start = t0, t_end = t1;
        uint32_t two = 2;
        memset(sess, 0, sizeof sess), memset(doc, 0, sizeof doc);
        memcpy(sess + 0x140, &two, 4);
        uint16_t r = (uint16_t)row;
        uint64_t inst = ++instance;
        memcpy(doc + 0x10, &r, 2), memcpy(doc + 0x18, &inst, 8), memcpy(doc + 0x28, &two, 4);
        for (int i = 0; i < 5; i++) memcpy(doc + 0x30 + 8 * i, &counts[i], 4);
        memcpy(doc + 0x60, &t0, 8), memcpy(doc + 0x68, &t1, 8);
        uint8_t *b = (uint8_t *)(uintptr_t)M;
        uint64_t sp = (uint64_t)(uintptr_t)sess, zero = 0;
        memcpy(b + 0xe8, &sp, 8), memcpy(b + 0xf0, &zero, 8);
        apply(c, M, 2, "start");
        if (sim_online_joined()) sim_notice_queue(48, NULL);   // New Squad Tasks Commenced
        log_m("after", M);
        contrib_at = 0, paid = 0;
        memset(own_slot, 0, sizeof own_slot);
        return;
    }
    if (!M) return;
    uint8_t *b = (uint8_t *)(uintptr_t)M;
    uint32_t st;
    memcpy(&st, b + 0x18, 4);
    uint64_t now = now_ms();
    if (st == 2) {   // the panel's clock: times relative to now (see the top)
        int64_t rs = (int64_t)t_start - (int64_t)now, re = (int64_t)t_end - (int64_t)now;
        memcpy(b + 0xd0, &rs, 8), memcpy(b + 0xd8, &re, 8);
    }
    if (!ended && st == 2) {
        uint32_t own = own_sum(M);
        if (own != own_last) {   // acknowledge: own counts off the document's remaining counts, then apply
            uint64_t e8;
            memcpy(&e8, b + 0xe8, 8);
            for (int i = 0; i < 5 && e8; i++) {
                uint8_t *o = (uint8_t *)(uintptr_t)e8 + 0x1bc + 8 * i;
                uint32_t v, d;
                memcpy(&v, o, 4), memcpy(&d, doc + 0x30 + 8 * i, 4);
                own_slot[i] += v;
                d = v >= d ? 0 : d - v;
                memcpy(doc + 0x30 + 8 * i, &d, 4);
                v = 0;
                memcpy(o, &v, 4);
            }
            own_last = 0;
            apply(c, M, 2, "own counts acknowledged");
            log_m("counted", M);
        }
        // squad mates online chip in every half minute (sim_roster.c): their counts come off the document's
        // remaining counts, as the server's totals would, then the document is applied again
        if (sim_online_joined()) {
            if (!contrib_at) contrib_at = now;
            else if (now - contrib_at >= 30000) {
                double dt = (double)(now - contrib_at) / 1000.0;
                sim_roster_feed();
                contrib_at = now;
                unsigned left[5], add[5];
                for (int i = 0; i < 5; i++) memcpy(&left[i], doc + 0x30 + 8 * i, 4);
                if (sim_roster_contribute(dt, instance, left, kinds, tough, add)) {
                    for (int i = 0; i < 5; i++) {
                        uint32_t d = left[i] - (add[i] < left[i] ? add[i] : left[i]);
                        memcpy(doc + 0x30 + 8 * i, &d, 4);
                    }
                    apply(c, M, 2, "squad mates");
                    log_m("squad mates", M);
                }
            }
        }
        uint32_t ncl, on = 0;
        memcpy(&ncl, b + 0xcc, 4);
        for (int i = 0; i < 5; i++) on += b[0x34 + 0x16 * i] != 0;
        // the bonuses the server paid online, once each: a target cleared (by anyone), then all five
        for (int i = 0; i < 5; i++)
            if (b[0x34 + 0x16 * i] && b[0x34 + 0x16 * i + 2] && !(paid >> i & 1)) {
                paid |= 1u << i;
                unsigned extra = bonus_one * (unsigned)sim_div_task_extra(kinds[i], tough[i], 0) / 100u;
                tickets(c, bonus_one + extra, extra ? "target cleared, with the division's task perk" : "target cleared");
                if (own_slot[i]) sim_div_task(0);
                int nth = __builtin_popcount(paid & 31);   // the game's own notices: 1st..4th Squad Task Completed
                if (sim_online_joined() && nth <= 4) sim_notice_queue(48 + (unsigned)nth, NULL);
            }
        if (on && ncl >= on && !(paid >> 5 & 1)) {
            paid |= 1u << 5;
            unsigned extra = bonus_all * (unsigned)sim_div_task_extra(0, 0, 1) / 100u;
            tickets(c, bonus_all + extra, extra ? "all five cleared, with the division's task perk" : "all five cleared");
            unsigned mine = 0;
            for (int k = 0; k < 5; k++) mine += own_slot[k];
            if (mine) sim_div_task(1);
            if (sim_online_joined()) sim_notice_queue(53, NULL);   // All Squad Tasks Completed
        }
        if (on && ncl >= on) {
            ended = 1;
            apply(c, M, 3, "all tasks cleared");
            log_m("complete", M);
            next_at = t_end;   // the rest of the hour is free
        }
    }
    if (!ended && now >= t_end) {
        ended = 1;
        apply(c, M, 3, "time up");
        log_m("ended", M);
        next_at = now + 5000;   // the next one at once (after the end banner)
    }
    if (fk_i < fk_count && st == 2 && reads - loaded_at > 600 + 1200 && reads >= fk_next) {
        fk_next = reads + 60;
        const RtLoaded *m = ldr_module(0);
        Cpu saved = *c;
        rt_call(c, m->base + COUNT_FN, 3, M, (uint64_t)fk_slot[fk_i], (uint64_t)3);
        *c = saved;
        rt_log("squad local: fake kill: slot %d (%d of %d)", fk_slot[fk_i], fk_done_n + 1, fk_n[fk_i]);
        if (++fk_done_n >= fk_n[fk_i]) fk_i++, fk_done_n = 0;
        log_m("fake", M);
    }
    if ((reads - loaded_at) % 300 == 0) log_m("now", M);
}
