// Simulated online: Accept and Recruit. BLADEs of the simulated
// cast answer the call and fight the online mission beside you, the way the Scout Console's hired avatars join a party.
//
// How the game holds a hired avatar:
// - Game data G = *(main+0x1dc1408). Three hire slots at G+0xb840, 0x3b8 bytes each (+0 in use, +4 name).
// - The party: four 8-byte entries at G+0x1b5dc, byte 0 the kind (1 your avatar, 2 a story character, 3 a hired
//   avatar), byte 1 the id (for a hire, its slot).
// - The hire (main+0x48cc60) decodes a scout list item's packed avatar (item + 0x48) with main+0x4e7b3c into a record
//   (made by main+0xd5dc), stores it with main+0x34b0c0(slot, record) and sets the slot's own fields. We do the same
//   steps with the item the Player List already gets for a BLADE (sim_online_blade_block: their own look, level,
//   class, gear and arts), so the game builds the party member from data it made itself.
// - main+0x34c570 rebuilds the live party from the entries.
//
// When: Accept and Recruit at the Network Console calls the console handler main+0x88edc0 with w2 = 0 (Accept with
// This Party: 1). Patch sites (sim_online set, recomp/patches-upd.txt) send both on as This Party, Accept and Recruit
// first through main+0x15caa0 (the recruiting sequence's start, called from nowhere else), whose entry comes here:
// sim_recruit_accept fields up to three recruits (your party's other three places), then the game starts the
// mission with them (Nintendo's matchmaking, which Accept and Recruit used, stays asleep). The attempt's end (sim_nemesis.c)
// asks for the party back: your own party and hire slots, as they were, a short while later. Nothing of the recruits
// reaches the save unless the game saves during the attempt (it does not in the arena).
//
// A co-op add-on's squad (online_ext_session(1), Hybrid) takes the hire slots for its players: while it is on, nobody
// answers the call, and recruits already in the party head home the moment it begins (sim_recruit_ext_session).
//
// Who answers: your squad mates who are online first, then your division, then the wider cast, never twice.
#include "cfg.h"
#include "host.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define GAMEDATA_G 0x1dc1408ull
#define HIRE_OFF 0xb840ull
#define HIRE_SIZE 0x3b8u
#define PARTY_OFF 0x1b5dcull
#define FN_RECORD_INIT 0xd5dcull     // a character record's constructor
#define FN_DECODE 0x4e7b3cull        // packed avatar -> record
#define FN_STORE 0x34b0c0ull         // (slot, record): into a hire slot
#define FN_PARTY_REBUILD 0x34c570ull // the live party from the entries
enum { HIRES = 3, SLOT_ACCEPT = 16, SIM_SLOTS = 0x400, BLOCK = 0x388, RECORD = 0x400 };
enum { POOL_MAX = 512 };

static int fielded, restore_at_set, fielded_ids[HIRES], fielded_n, rebuild_due;
static unsigned fielded_slots;   // the hire slots field() wrote (bit k: slot k and party entry k + 1)
static char fielded_names[HIRES][40];
static int64_t restore_at;
static uint8_t saved_party[4 * 8], saved_hires[HIRES][HIRE_SIZE];

static int64_t now_s(void) { return (int64_t)time(NULL); }

// An attempt left before its end (the game's battle report never comes): the recruits go home once a fight could no
// longer be going on, LEAVE_AFTER after they came and no boss hit for QUIET (the fight's own clock is 8:00; the map
// name in the game's state block does not change between the console and the arena). Test knob
// XCX_SIM_RECRUIT_LEAVE=<seconds>: a shorter wait, for the test.
enum { LEAVE_AFTER = 12 * 60, QUIET = 5 * 60 };
static int64_t fielded_at;

static uint64_t game_data(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = 0;
    if (m) memcpy(&g, (const void *)(uintptr_t)(m->base + GAMEDATA_G), 8);
    return g > 0x10000 && g < 0x8000000000ull ? g : 0;
}

// rt_call leaves the callee's caller-saved registers changed, and both callers (the poll, a host function inside
// the game's input read; the patch site, mid-function) carry on with theirs afterwards.
typedef struct { uint64_t x[32], nzcv; __uint128_t v[32]; } Regs;
static void regs_save(const Cpu *c, Regs *r) { memcpy(r->x, c->x, sizeof r->x), memcpy(r->v, c->v, sizeof r->v), r->nzcv = c->nzcv; }
static void regs_load(Cpu *c, const Regs *r) { memcpy(c->x, r->x, sizeof r->x), memcpy(c->v, r->v, sizeof r->v), c->nzcv = r->nzcv; }

static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint64_t next_rand(void) {
    rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
    return rng;
}

static int taken(const int *ids, int n, int id) {
    for (int i = 0; i < n; i++)
        if (ids[i] == id) return 1;
    return 0;
}

// Up to want BLADEs: online squad mates, then your division, then anyone, shuffled within each group.
static int pick(int *ids, int want) {
    int n = 0;
    const char *names[32];
    int divs[32], sq[32];
    int ns = sim_roster_squad(names, divs, sq, 32);
    for (int tries = 0; tries < 4 * ns && n < want && ns > 0; tries++) {
        int id = sq[next_rand() % (uint64_t)ns];
        if (sim_roster_is_online(id) && !taken(ids, n, id)) ids[n++] = id;
    }
    int own = sim_roster_own_division();
    for (int tries = 0; tries < 4096 && n < want; tries++) {
        int id = (int)(next_rand() % POOL_MAX), div;
        const char *name;
        if (!sim_roster_member(id, &name, &div) || taken(ids, n, id)) continue;
        if (own >= 0 && div != own && tries < 2048) continue;   // your division first, then anyone
        ids[n++] = id;
    }
    return n;
}

static int field(Cpu *c) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = game_data();
    if (!m || !g || fielded) return 0;
    uint64_t b = m->base;
    rng ^= (uint64_t)now_s() * 0x2545F4914F6CDD1Dull;
    int ids[HIRES];
    int n = pick(ids, HIRES);
    if (!n) return 0;
    memcpy(saved_party, (const void *)(uintptr_t)(g + PARTY_OFF), sizeof saved_party);
    memcpy(saved_hires, (const void *)(uintptr_t)(g + HIRE_OFF), sizeof saved_hires);
    static _Alignas(64) uint8_t block[BLOCK + 0x78], rec[RECORD];
    fielded_n = 0, fielded_slots = 0;
    char who[160] = "";
    for (int k = 0; k < n; k++) {
        if (!sim_online_blade_block(block, ids[k])) continue;
        memset(rec, 0, sizeof rec);
        rt_call(c, b + FN_RECORD_INIT, 1, (uint64_t)(uintptr_t)rec);
        rt_call(c, b + FN_DECODE, 2, (uint64_t)(uintptr_t)block + 0x48, (uint64_t)(uintptr_t)rec);
        rt_call(c, b + FN_STORE, 2, (uint64_t)k, (uint64_t)(uintptr_t)rec);
        uint64_t sl = g + HIRE_OFF + (uint64_t)k * HIRE_SIZE;
        uint32_t one = 1;
        memcpy((void *)(uintptr_t)sl, &one, 4);                  // in use (the hire's own fields)
        *(uint8_t *)(uintptr_t)(sl + 0x354) = 1;
        memcpy((void *)(uintptr_t)(sl + 0x35c), block + 0x354, 8);
        uint8_t *e = (uint8_t *)(uintptr_t)(g + PARTY_OFF + (uint64_t)(k + 1) * 8);
        e[0] = 3, e[1] = (uint8_t)k;
        fielded_slots |= 1u << k;
        size_t l = strlen(who);
        snprintf(who + l, sizeof who - l, "%s%s", l ? ", " : "", (const char *)(uintptr_t)(sl + 4));
        snprintf(fielded_names[fielded_n], sizeof fielded_names[0], "%s", (const char *)(uintptr_t)(sl + 4));
        fielded_ids[fielded_n++] = ids[k];
        static const char *const answer[] = {"Answered your call. On my way!", "Answered your call. Let's take it down.",
                                             "Answered your call. Count me in!"};
        char line[96];
        snprintf(line, sizeof line, "%s\n%s", fielded_names[fielded_n - 1], answer[next_rand() % 3]);
        sim_notice_queue_from(44, line, ids[k]);   // the feed's Squad Chat notice, with their portrait (sim_chat.c)
    }
    rt_call(c, b + FN_PARTY_REBUILD, 0);
    fielded = 1, restore_at_set = 0;
    fielded_at = now_s();
    rt_log("sim recruit: %d answered the call: %s", n, who);
    return n;
}

// The hire slots and party entries field() wrote, as they were before; the others are left as they are now.
static void put_back(uint64_t g) {
    for (int k = 0; k < HIRES; k++)
        if (fielded_slots & 1u << k) {
            memcpy((void *)(uintptr_t)(g + HIRE_OFF + (uint64_t)k * HIRE_SIZE), saved_hires[k], HIRE_SIZE);
            memcpy((void *)(uintptr_t)(g + PARTY_OFF + (uint64_t)(k + 1) * 8), saved_party + (k + 1) * 8, 8);
        }
    fielded = 0, restore_at_set = 0, fielded_slots = 0;
}

static void restore(Cpu *c) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = game_data();
    if (!m || !g || !fielded) return;
    put_back(g);
    rt_call(c, m->base + FN_PARTY_REBUILD, 0);
    rt_log("sim recruit: the recruits left; your party is back");
}

// online_ext_session(1) (sim_online.c): a co-op add-on's squad began, and its players take the hire slots. The
// recruits' slots and party entries go back now, before the add-on writes a slot; the party is rebuilt at the next
// poll, which has the game thread's registers (rt_call needs them).
void sim_recruit_ext_session(void) {
    uint64_t g = game_data();
    if (!fielded || !g) return;
    put_back(g);
    rebuild_due = 1;
    rt_log("sim recruit: a co-op squad began; the recruits head home");
}

// main+0x15caa0's entry, called by the console handler on Accept and Recruit only (patch site main+0x88ede4); it
// returns into the handler, which goes on as for Accept with This Party.
static void sim_recruit_accept(Cpu *c) {
    Regs r;
    regs_save(c, &r);
    int ext = online_ext_on(), n = sim_owns(OPT_NEMESIS) && !ext ? field(c) : 0;
    regs_load(c, &r);
    if (ext) rt_log("sim recruit: a co-op squad holds the hire slots; the mission starts with your party");
    else if (!n) rt_log("sim recruit: nobody answered; the mission starts with your party");
}

// The recruits in the party now (party entries 1..n, in order), for the attempt's shares; 0 when none.
int sim_recruit_fielded(int *ids) {
    if (!fielded) return 0;
    for (int k = 0; k < fielded_n; k++) ids[k] = fielded_ids[k];
    return fielded_n;
}
const char *sim_recruit_name(int k) { return k >= 0 && k < fielded_n ? fielded_names[k] : "?"; }

// sim_nemesis.c, at the attempt's end: the party comes back once the result screen has had its time.
void sim_recruit_attempt_over(void) {
    if (fielded) restore_at = now_s() + 20, restore_at_set = 1;
}

void sim_recruit_poll(Cpu *c) {
    if (rebuild_due) {   // the recruits went home when a co-op squad began (sim_recruit_ext_session)
        const RtLoaded *m = ldr_module(0);
        Regs r;
        regs_save(c, &r);
        if (m && game_data()) rt_call(c, m->base + FN_PARTY_REBUILD, 0);
        regs_load(c, &r);
        rebuild_due = 0;
        rt_log("sim recruit: the recruits left; your party is back");
    }
    if (!fielded) return;
    static int64_t leave = -1;
    if (leave < 0) {
        const char *e = cfg_get("XCX_SIM_RECRUIT_LEAVE");
        leave = e && atoi(e) > 0 ? atoi(e) : 0;
    }
    int64_t t = now_s(), quiet = sim_nemesis_boss_quiet();
    if (!restore_at_set && (leave ? t - fielded_at >= leave
                                  : t - fielded_at >= LEAVE_AFTER && (quiet < 0 || quiet >= QUIET))) {
        restore_at = t, restore_at_set = 1;
        rt_log("sim recruit: no attempt ended %lld s after they came; they head home", (long long)(t - fielded_at));
    }
    if (!restore_at_set || now_s() < restore_at) return;
    Regs r;
    regs_save(c, &r);
    restore(c);
    regs_load(c, &r);
}

// At the title (sim_nemesis.c): the save that loads next brings its own party and hire slots; nothing to write back.
void sim_recruit_forget(void) {
    if (fielded) rt_log("sim recruit: back at the title; the recruits are gone with the world");
    fielded = 0, restore_at_set = 0, fielded_n = 0, fielded_slots = 0, rebuild_due = 0;
}

// After rt_patches_init, before hostfn_seal (sim_online_init).
void sim_recruit_init(void) {
    uint8_t *page = rt_patch_page();
    if (!page) return;
    uint64_t a = hostfn_register("sim recruit: accept and recruit", sim_recruit_accept);
    memcpy(page + SIM_SLOTS + 8 * SLOT_ACCEPT, &a, 8);
}
