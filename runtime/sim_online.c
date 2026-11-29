// Simulated online. The game believes it is online and in a squad while nothing reaches
// a network. It sits at the game's own online manager (main+0x4dd000..0x4f8000), above Nintendo's online library,
// which stays asleep: patch set sim_online (XCX_SIM_ONLINE, recomp/patches-upd.txt) sends a few of the manager's
// functions to the host functions here. Each redirected function starts with
//     adrp x16, <patch page>; ldr x16, [x16, #slot]; br x16
// and the slot holds the synthetic guest address of the host function (hostfn_register), written at boot before the
// guest runs. The host function returns to the game function's caller (x30 is untouched by the br).
//
// State: "logged in" whenever the set is on (Connect to Server then builds the online HUD); "joined" once the player
// picks a squad (Quick Assignment's request, main+0x4de270), after which the manager's "connected" queries say yes.
// Leaving: back at the title (the world unloads); the game's own disconnect is still to find. Squad tasks run while
// joined (squad_local.c asks sim_online_joined).
//
// The switch: XCX_SIM_ONLINE (xcx.ini sim_online, the F1 menu's Game tab, Simulated online; default on). Off leaves the
// game's online code as shipped. Read at start only, like the game's text file our wording goes in (sim_text.c), so a
// run is wholly simulated or wholly as shipped, never half of each.
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "sim_cards.h"
#include "ui_text.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

int rt_world_loaded(void);   // romfs_mods.c

enum { SIM_SLOTS = 0x400, SIM_NSLOTS = 32 };   // patch page +0x400..+0x4ff: host function addresses
_Static_assert(SIM_SLOTS + 8 * SIM_NSLOTS <= 0x1000, "the simulated online slots must fit on the patch page");

static int joined, sim_set = -1, join_on_load, leave_after_s, connected_seen;
static unsigned long calls[SIM_NSLOTS];
static uint64_t joined_at;

static uint64_t now_s(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec;
}

static void join(const char *how) {
    if (!joined) rt_log("sim online: joined a squad (%s)", how);
    joined = 1, joined_at = now_s();
    // In a division's squad (yours, or one you visit) the feed tells you its passcode, the way back to it after a
    // visit. A passcode join shows it on the game's Private Squad Details screen already, and so do
    // private and friends' squads. Living Mira only: in Classic there are no division squads.
    int mode = sim_roster_mode();
    char code[8], line[40];
    if (sim_living() && sim_owns(OPT_PASSCODE) && (mode == 0 || mode == 3) && strcmp(how, "play in private squad")) {
        sim_roster_squad_passcode(code);
        if (code[0]) {
            snprintf(line, sizeof line, "%s\nPasscode %s", sim_roster_division_name(sim_roster_squad_division()), code);
            sim_notice_queue(SIM_NOTICE_PASSCODE, line);
        }
    }
}

static void leave(const char *why) {
    if (joined) rt_log("sim online: left the squad (%s)", why);
    joined = 0, connected_seen = 0;
    sim_roster_set_mode(0, -1);
}

static void log_call(int slot, const char *what, Cpu *c) {
    if (calls[slot]++ < 3)
        rt_log("sim online: %s (x0 %#llx, from main+%#llx)", what, (unsigned long long)c->x[0],
               (unsigned long long)(c->x[30] - ldr_module(0)->base));
}

// Player id spaces: our BLADEs are made-up private addresses 10.77.hi.lo (hi.lo: the
// pool index, see fill_record). 10.78.0.0/16 is kept for real players an external owner (co-op) adds, so the two
// never collide and the save's follow list stays readable whoever is present: an id of neither kind is the game's own,
// and one whose owner is gone reads as a player who is offline. A parsed id (main+0xbad78c) is u16 0x200, a port, then
// the four address bytes; the tagged form in a record is 0x41, the address, then the port.
enum { ID_NET = 10, ID_BLADES = 77, ID_REAL = 78 };
static int parsed_is_blade(const uint8_t *id) {
    return id[0] == 0 && id[1] == 2 && id[4] == ID_NET && id[5] == ID_BLADES;
}

// main+0x4e3ae4 (online manager, logged in): network up, client library connected, game session ready. The site is
// the function's second instruction (main+0x4e3ae8), after its frame push (stp x29, x30, [sp, #-0x20]!), so the
// first instruction stays the game's: a checked entry hook there (jmars125/xcx-recomp#142 hooks this function) runs
// first and this answers when it doesn't. The push only stored x29 and x30, so popping it is sp + 0x20.
static void sim_logged_in(Cpu *c) {
    c->sp += 0x20;
    int ours = sim_owns(OPT_CONNECT);
    log_call(0, ours ? "logged in? yes" : "logged in? no (Connect to Server is not ours)", c);
    if (ours) connected_seen = 1;   // Connect to Server got this far: the online screens may ask for the Nemesis
    c->x[0] = (uint64_t)ours;
}

// main+0x4dd310 (online state, connected) and main+0x4dd3b8 (connected and the logged-in user matches).
static void sim_connected(Cpu *c) {
    log_call(1, joined ? "connected? yes" : "connected? no (not in a squad yet)", c);
    c->x[0] = joined;
}
static void sim_user_ok(Cpu *c) {
    log_call(2, joined ? "logged-in user? yes" : "logged-in user? no (not in a squad yet)", c);
    c->x[0] = joined;
}

// main+0x4dd3f8 (online state): seconds until the squad session ends (its end time minus now; 0 without one). The
// per-frame online update (main+0x15ae60) posts the game's "squad will be disbanded" notices at an hour and at five
// minutes left. While joined: a week, so the squad stays (the squad's real lifetime is a decision still open).
static void sim_squad_seconds_left(Cpu *c) {
    log_call(7, joined ? "squad time left: a week" : "squad time left: none", c);
    c->x[0] = joined ? 7ull * 24 * 3600 : 0;
}

// main+0x4de270 (online manager, x8 = the result's shared pointer): Quick Assignment's matchmaking request. No
// request object; the squad screen's next step only asks "connected?", which now says yes.
static int friend_join_pending;   // Play with Friends goes on through the same matchmaking step
static int in_private;            // in your private squad (Create Private Squad)

static void sim_quick_assignment(Cpu *c) {
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    if (!sim_owns(friend_join_pending ? OPT_FRIENDS : OPT_QUICK)) {   // no request: the next "connected?" says no
        friend_join_pending = 0;
        log_call(3, "quick assignment request: not ours", c);
        return;
    }
    if (!friend_join_pending) sim_roster_set_mode(0, -1), in_private = 0;   // your division's (unless a friend's)
    friend_join_pending = 0;
    join("quick assignment");
    log_call(3, "quick assignment request", c);
}

// Sessions. A feature asks the online manager to open a named session once it is connected (online missions:
// main+0x1659dc -> 0x165a20 -> main+0x4ef090 (x0 the online state, x1 the name, x8 the result's shared pointer)) and
// keeps it (the feature's +0x38). A stand-in is a zeroed block with state +0x140 = 2 (live); its readers that only look
// at fields work on it as they are; the ones that reach into Nintendo's library are redirected here.
enum { SESS_SIZE = 0x400, SESS_MAX = 8 };
static _Alignas(16) uint8_t sessions[SESS_MAX][SESS_SIZE];
static int nsessions;

static void sim_open_session(Cpu *c) {
    uint64_t out = c->x[8], s = 0;
    const char *name = (const char *)(uintptr_t)c->x[1];
    if (nsessions < SESS_MAX) {
        uint8_t *b = sessions[nsessions++];
        memset(b, 0, SESS_SIZE);
        uint32_t live = 2;
        memcpy(b + 0x140, &live, 4);
        s = (uint64_t)(uintptr_t)b;
    }
    uint64_t pair[2] = {s, 0};   // no control block: the shared pointer never frees it
    memcpy((void *)(uintptr_t)out, pair, 16);
    rt_log("sim online: open session %d (name %#llx, from main+%#llx): %#llx", nsessions, (unsigned long long)c->x[1],
           (unsigned long long)(c->x[30] - ldr_module(0)->base), (unsigned long long)s);
    (void)name;
}

// main+0x4f69d4 (session ready to start its exchange?): no, the feature stays idle for now.
static void sim_session_ready(Cpu *c) {
    log_call(5, "session ready? no", c);
    c->x[0] = 0;
}

static int followed_fill(Cpu *c, uint64_t o);

// main+0x6b1ae0 (the Player List starts fetching the followed players' records into its list at +0x360): online a
// fetch job fills it and sets +0x3a0 to 1; with no job the game sets 2 (failed: "You are not following any players").
// Here the records are ours (followed_fill), so in a squad the fetch is done at once; out of one it fails as the game
// does offline. The routine's own bookkeeping is kept: its flag at +0x105 cleared.
static void sim_followed_fetch(Cpu *c) {
    uint64_t o = c->x[0];
    int on = sim_owns(OPT_SOCIAL);   // also before joining: Play with Friends lists friends from these records
    log_call(8, on ? "followed players fetch: done (ours)" : "followed players fetch: failed (simulated online off)", c);
    memcpy((void *)(uintptr_t)(o + 0x368), (const void *)(uintptr_t)(o + 0x360), 8);
    *(uint8_t *)(uintptr_t)(o + 0x105) = 0;
    int n = on ? followed_fill(c, o) : 0;
    if (on) rt_log("sim online: Followed Players: %d BLADEs", n);
    *(uint32_t *)(uintptr_t)(o + 0x3a0) = on ? 1 : 2;
}

// main+0x4e44fc (is this player a friend? online: the platform friend list's set, *(*(x0+0x58)+0x20), asked through
// main+0x46f944): the Friend List tab keeps the rows it says yes to, and rows show the friend icon. x1 is a parsed id
// (main+0xbad78c): an address one is u16 0x200, a port, then the four address bytes; ours are 10.77.hi.lo (the pool
// index, see fill_record) and are friends when followed back (sim_roster_is_friend). Anyone else: the game's own.
static void sim_is_friend(Cpu *c) {
    const uint8_t *id = (const uint8_t *)(uintptr_t)c->x[1];
    if (sim_owns(OPT_SOCIAL) && parsed_is_blade(id)) {
        log_call(9, "is a friend? (one of ours)", c);
        c->x[0] = (uint64_t)sim_roster_is_friend(id[6] << 8 | id[7]);
        return;
    }
    uint64_t o = c->x[0], a = *(const uint64_t *)(uintptr_t)(o + 0x58);
    uint64_t set = a ? *(const uint64_t *)(uintptr_t)(a + 0x20) : 0, x1 = c->x[1];
    Cpu saved = *c;
    uint64_t r = set ? rt_call(c, ldr_module(0)->base + 0x46f944ull, 2, set, x1, 0ull) : 0;
    *c = saved;
    c->x[0] = r & 1;
}

// main+0x4dfc7c (Play with Friends: ask to join a friend's squad; x0 the online manager, x1 the friend's parsed id;
// returns the request's number, +0xd90 + 1): online it sends the request, marks it waiting (+0xd88 = -1) and the reply
// (main+0x4dfe3c) fills in the request number (+0xd10), a result block (+0xd40, its first byte set) and a status
// (+0xd88: 0 joined, 5 timed out). The Squad Select screen (main+0x6af0c0) polls main+0x4dfdc4 and, on 0, goes on to
// the matchmaking step Quick Assignment uses (state 7, sim_quick_assignment). For one of our BLADEs (an address id
// 10.77.hi.lo) the reply is posted at once: joined, into a squad with them. Anyone else: no reply, so it times out.
static void sim_join_friend(Cpu *c) {
    uint64_t mgr = c->x[0];
    const uint8_t *id = (const uint8_t *)(uintptr_t)c->x[1];
    log_call(10, "join a friend's squad", c);
    uint64_t *num = (uint64_t *)(uintptr_t)(mgr + 0xd90), rid = ++*num;
    c->x[0] = rid;
    if (!sim_owns(OPT_FRIENDS) || !(parsed_is_blade(id))) {
        *(int32_t *)(uintptr_t)(mgr + 0xd88) = 5;   // nobody answers: timed out
        return;
    }
    int host = id[6] << 8 | id[7];
    const char *name = "?";
    int div;
    sim_roster_member(host, &name, &div);
    memset((void *)(uintptr_t)(mgr + 0xd40), 0, 0x40);
    *(uint8_t *)(uintptr_t)(mgr + 0xd40) = 1;
    *(uint64_t *)(uintptr_t)(mgr + 0xd10) = rid;
    *(int32_t *)(uintptr_t)(mgr + 0xd88) = 0;   // joined
    sim_roster_set_mode(1, host);
    friend_join_pending = 1;
    rt_log("sim online: Play with Friends: %s's squad", name);
}

// main+0x4de770 (Create Private Squad, from the online HUD's squad screen: x0 the online manager, x8 the result's shared
// pointer; online a request through Nintendo's library, offline it reaches a session object that is not there): like
// Quick Assignment's request, it hands back nothing and you are in your own private squad.
static uint64_t standin_job(void);

static uint64_t failed_job(void);

static void sim_create_private(Cpu *c) {
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    if (!sim_owns(OPT_CREATE)) {   // the game's offline answer: the request fails
        *(uint64_t *)(uintptr_t)out = failed_job();
        log_call(12, "create private squad request: not ours", c);
        return;
    }
    *(uint64_t *)(uintptr_t)out = standin_job();   // the screen polls it (its +0xb8): done
    rt_log("sim online: private squad made, passcode %s", sim_roster_private_create(1));
    sim_roster_set_mode(2, -1);   // your own private squad
    in_private = 1;
    friend_join_pending = 0;
    join("create private squad");
    log_call(12, "create private squad request", c);
}

// main+0x4deba0 (Play with Friends, after a joined reply: join the friend's session with the reply's block; x8 the
// result's shared pointer): you are in the squad, and the job handed back says so.
// A finished job for the squad screens to poll (they keep it and ask its status, vtable +0x20; 1: done): every method
// is main+0xc8860, which this patch set makes "return 1" (the online manager is up); no control block, so nothing frees
// it.
static uint64_t standin_job(void) {
    static uint64_t vtable[16], job[8];
    const RtLoaded *m = ldr_module(0);
    for (int k = 0; k < 16; k++) vtable[k] = m->base + 0xc8860ull;
    job[0] = (uint64_t)(uintptr_t)vtable;
    return (uint64_t)(uintptr_t)job;
}

// A job that is done but failed. The screens ask its +0x20 first as "finished?" (non-zero) and then as the status (1:
// joined), so it answers 2 (sim_job_failed); its other methods say 0 (main+0x15e25c, "return 0").
static uint64_t failed_status_fn;
static void sim_job_failed(Cpu *c) { c->x[0] = 2; }
static uint64_t failed_job(void) {
    static uint64_t vtable[16], job[8];
    const RtLoaded *m = ldr_module(0);
    for (int k = 0; k < 16; k++) vtable[k] = m->base + 0x15e25cull;
    vtable[4] = failed_status_fn;
    job[0] = (uint64_t)(uintptr_t)vtable;
    return (uint64_t)(uintptr_t)job;
}

// The passcode the screen hands over: its text buffer (built from the keyboard's answer by main+0x718a30).
static void guest_string(uint64_t s, char *out, size_t cap) { snprintf(out, cap, "%s", (const char *)(uintptr_t)s); }

// main+0x4de9b0 (Play in Private Squad: join the squad with this passcode; x0 the online manager, x1 the passcode, x8
// the result's shared pointer): your own passcode is your private squad; a friend's is their squad (with them, your
// online friends and your division within ten levels); a division's is that division's squad (a visit; your own
// division's takes you home); any other: the job fails ("could not join").
static void sim_join_passcode(Cpu *c) {
    char code[16];
    guest_string(c->x[1], code, sizeof code);
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    if (!sim_owns(OPT_PASSCODE)) {
        *(uint64_t *)(uintptr_t)out = failed_job();
        log_call(14, "join by passcode: not ours", c);
        return;
    }
    // division squads and friends' shared passcodes are Living Mira's; in Classic only your own works
    int owner = sim_living() ? sim_roster_passcode_owner(code) : -1;
    int div = sim_living() ? sim_roster_code_division(code) : -1;
    log_call(14, "join by passcode", c);
    if (sim_roster_private_matches(code)) {
        sim_roster_set_mode(2, -1), in_private = 1;
        rt_log("sim online: passcode %s: your private squad", code);
    } else if (owner >= 0) {
        const char *name = "?";
        int div;
        sim_roster_member(owner, &name, &div);
        sim_roster_set_mode(1, owner), in_private = 0;
        rt_log("sim online: passcode %s: %s's private squad", code, name);
    } else if (div >= 0) {
        int home = div == sim_roster_own_division();
        sim_roster_set_mode(home ? 0 : 3, home ? -1 : div), in_private = 0;
        rt_log("sim online: passcode %s: the %s squad (%s)", code, sim_roster_division_name(div), home ? "home" : "a visit");
    } else {
        rt_log("sim online: passcode %s: no such squad", code);
        *(uint64_t *)(uintptr_t)out = failed_job();
        return;
    }
    *(uint64_t *)(uintptr_t)out = standin_job();
    friend_join_pending = 0;
    join("play in private squad");
}

// main+0x4dd368 (the squad's passcode, x8 a text buffer; empty when the squad has none): the passcode of the squad
// you are in (sim_roster_squad_passcode: private, a friend's, or a division's); none while not in a squad.
static void sim_squad_passcode(Cpu *c) {
    char *out = (char *)(uintptr_t)c->x[8];
    char code[8] = "";
    if (joined) sim_roster_squad_passcode(code);
    snprintf(out, 16, "%s", code);
    log_call(13, "squad passcode", c);
}

static void sim_join_session(Cpu *c) {
    // The screen keeps the reply as a job (its +0x4e8) and, in its state 8, asks the job's status: joined.
    uint64_t out = c->x[8];
    memset((void *)(uintptr_t)out, 0, 16);
    if (!sim_owns(OPT_FRIENDS)) {
        *(uint64_t *)(uintptr_t)out = failed_job();
        friend_join_pending = 0;
        log_call(11, "join a friend's session: not ours", c);
        return;
    }
    *(uint64_t *)(uintptr_t)out = standin_job();
    in_private = 0;
    friend_join_pending = 0;
    join("play with friends");
    log_call(11, "join a friend's session", c);
}

// main+0x4f7210 (session per-frame update; reaches into Nintendo's library): nothing to do.
static void sim_session_update(Cpu *c) { log_call(6, "session update", c); }

// ---- Who owns each Online option. The Online row (xcx.ini online_mode)
// picks a mode at start: Off (the game's online as shipped), Simulated (every option ours: the behavior before the
// row), Co-op (an add-on owns every option) or Hybrid (Join Your Division ours; Play with Friends and the private
// squads the add-on's). The mode fills a table of owners, and each host function here asks it first (sim_owns); an
// option that isn't ours gets the game's offline answer (a request that fails, a "no"), so an add-on that hooks the
// screens above can take it. Co-op and Hybrid need a co-op add-on, which no build has yet: they fall back to Simulated
// with a log line. Older ini files have only sim_online (0/1): an unset online_mode follows it. The test knob
// XCX_ONLINE_OWNERS (option:owner pairs, "friends:game,create:ext") overrides single options, for tests.
static int mode_now = -1;
static unsigned char owners[OPT_COUNT];
static int ext_session;
static const char *const opt_names[OPT_COUNT] = {"connect", "quick", "friends", "create", "passcode", "members",
                                                 "social", "feed", "tasks", "nemesis", "scout"};
static const char *const own_names[] = {"game", "sim", "ext"};
static const char *const mode_names[] = {"off", "simulated", "coop", "hybrid"};

int online_coop_available(void) { return 0; }   // no co-op add-on in this build; its registration will say

static void online_owners_init(void) {
    const char *m = cfg_get("XCX_ONLINE_MODE");
    int mode = -1;
    for (int i = 0; m && *m && i < 4; i++)
        if (!strcmp(m, mode_names[i])) mode = i;
    if (mode < 0) mode = rt_patch_enabled(sim_set) ? ONLINE_SIMULATED : ONLINE_OFF;   // an older ini's sim_online
    if ((mode == ONLINE_COOP || mode == ONLINE_HYBRID) && !online_coop_available()) {
        rt_log("sim online: online mode %s needs the co-op add-on, which is not present: simulated", mode_names[mode]);
        mode = ONLINE_SIMULATED;
    }
    mode_now = mode;
    for (int o = 0; o < OPT_COUNT; o++)
        owners[o] = mode == ONLINE_SIMULATED ? OWN_SIM : mode == ONLINE_COOP ? OWN_EXT : OWN_GAME;
    if (mode == ONLINE_HYBRID) {
        for (int o = 0; o < OPT_COUNT; o++) owners[o] = OWN_SIM;   // connect, members, social, feed, tasks: ours
        owners[OPT_FRIENDS] = owners[OPT_CREATE] = owners[OPT_PASSCODE] = OWN_EXT;
    }
    const char *k = cfg_get("XCX_ONLINE_OWNERS");   // test knob: "friends:game,create:ext"
    if (k && *k) {
        char buf[256];
        snprintf(buf, sizeof buf, "%s", k);
        for (char *t = strtok(buf, ", "); t; t = strtok(NULL, ", ")) {
            char *colon = strchr(t, ':');
            if (!colon) continue;
            *colon = 0;
            for (int o = 0; o < OPT_COUNT; o++)
                for (int w = 0; w < 3; w++)
                    if (!strcmp(t, opt_names[o]) && !strcmp(colon + 1, own_names[w])) owners[o] = (unsigned char)w;
        }
    }
    // The patch set runs while any option is ours; Off and Co-op leave the game's code as shipped.
    int any = 0;
    for (int o = 0; o < OPT_COUNT; o++) any |= owners[o] == OWN_SIM;
    rt_patch_switch(sim_set, any);
    char line[256];
    size_t n = (size_t)snprintf(line, sizeof line, "sim online: online mode %s:", mode_names[mode]);
    for (int o = 0; o < OPT_COUNT && n < sizeof line; o++)
        n += (size_t)snprintf(line + n, sizeof line - n, " %s=%s", opt_names[o], own_names[owners[o]]);
    rt_log("%s", line);
}

int online_mode(void) { return mode_now < 0 ? ONLINE_OFF : mode_now; }
int online_owner(int opt) { return mode_now < 0 || opt < 0 || opt >= OPT_COUNT ? OWN_GAME : owners[opt]; }
int sim_owns(int opt) { return sim_online_active() && online_owner(opt) == OWN_SIM; }

// Who holds the squad session: ours (joined through one of our options) or an external owner's, which says so
// through online_ext_session. Every "are we in a squad" question should go through here as owners mix.
int online_session(void) { return joined ? SESSION_SIM : ext_session ? SESSION_EXT : SESSION_NONE; }
void online_ext_session(int on) {
    if (ext_session != !!on) rt_log("sim online: external session %s", on ? "began" : "ended");
    ext_session = !!on;
}

static const struct { int slot; const char *name; GuestFn fn; } fns[] = {
    {0, "sim online: logged in", sim_logged_in},
    {1, "sim online: connected", sim_connected},
    {2, "sim online: logged-in user", sim_user_ok},
    {3, "sim online: quick assignment", sim_quick_assignment},
    {4, "sim online: open session", sim_open_session},
    {5, "sim online: session ready", sim_session_ready},
    {6, "sim online: session update", sim_session_update},
    {7, "sim online: squad time left", sim_squad_seconds_left},
    {8, "sim online: followed players fetch", sim_followed_fetch},
    {9, "sim online: is a friend", sim_is_friend},
    {10, "sim online: join a friend", sim_join_friend},
    {11, "sim online: join a friend's session", sim_join_session},
    {12, "sim online: create private squad", sim_create_private},
    {13, "sim online: squad passcode", sim_squad_passcode},
    {14, "sim online: join by passcode", sim_join_passcode},
    {15, "sim online: ranking fetch", sim_ranking_fetch},
};

// After rt_patches_init, before hostfn_seal (boot.c).
void sim_online_init(void) {
    uint8_t *page = rt_patch_page();
    if (!page || (sim_set = rt_patch_set("sim_online")) < 0) return;
    online_owners_init();   // the Online row's mode; switches the set to match (Off and Co-op: the game's code)
    sim_nemesis_init();     // the Nemesis screen patches follow its owner
    sim_recruit_init();     // Accept and Recruit: simulated BLADEs answer the call (sim_recruit.c, slot 16)
    sim_scout_init();       // the Scout Console's search: the cast's BLADEs (sim_scout.c, slot 31)
    const char *j = cfg_get("XCX_SIM_JOINED");   // test knob: in a squad as soon as the world loads
    join_on_load = j && *j && strcmp(j, "0");
    const char *l = cfg_get("XCX_SIM_LEAVE_AFTER");   // test knob: leave the squad this many seconds after joining
    leave_after_s = l && *l ? atoi(l) : 0;
    failed_status_fn = hostfn_register("sim online: failed job status", sim_job_failed);
    for (size_t i = 0; i < sizeof fns / sizeof *fns; i++) {
        uint64_t a = hostfn_register(fns[i].name, fns[i].fn);
        memcpy(page + SIM_SLOTS + 8 * fns[i].slot, &a, 8);
    }
}

int sim_online_joined(void) { return joined; }
int sim_online_connected(void) { return joined || connected_seen; }   // logged in by Connect to Server, or in a squad

// ---- the game's top-left notices (the online update posts its squad-disband notice this way, main+0x15af5c..)
// NOTICE_FN(notice, str1, str2, 0, 0, &out, caption, args): notice = a row of the MNU_SocialInfo table (1-based; the
// DE's own are 33..82: 33 Joined Squad, 34 Left Squad, 36 Achievement Unlocked (Other Player), 37 Division Rewards
// Available, 48 New Squad Tasks Commenced, 49..52 1st..4th Squad Task Completed, 53 All Squad Tasks Completed, 59..67 /
// 71..79 Global Nemesis RP down to 90..10%, 81/82 the disband warnings); a row whose TextCaption is 1 shows the string
// `caption` (NOTICE_FN measures it, so it must not be null for those). str1/str2: optional short strings (up to 62).
// args: the first 0x48 bytes of an avatar block (pack_avatar: a name, its length at +0x20, the look from +0x24), from
// which the notice draws its portrait; the game's own calls pass a blank one (the name "null", length 4, the three
// hundreds at +0x45), which draws the same default face every time.
#define NOTICE_FN 0x164a78ull

static int notice_avatar(int who, uint8_t *out);

int sim_notice(Cpu *c, unsigned msg, const char *name) { return sim_notice_from(c, msg, name, -1); }

static int notice_post(Cpu *c, unsigned msg, const char *name, int who, uint64_t num);
// who: the BLADE of the pool the notice is about (its portrait), or -1
int sim_notice_from(Cpu *c, unsigned msg, const char *name, int who) { return notice_post(c, msg, name, who, 0); }

// num: the notice's number argument (the game's Global Nemesis notices pass the remaining attempts there,
// main+0x4b1768 from the holder update, and their Remaining Attempts row shows it)
static int notice_post(Cpu *c, unsigned msg, const char *name, int who, uint64_t num) {
    const RtLoaded *m = ldr_module(0);
    if (!m) return 0;
    static _Alignas(16) uint8_t args[0x50];
    static uint64_t out;
    memset(args, 0, sizeof args);
    snprintf((char *)args, 28, "null");
    uint64_t four = 4ull << 32;
    memcpy(args + 28, &four, 8);
    args[69] = args[70] = args[71] = 'd';
    if (who >= 0) notice_avatar(who, args);   // the portrait: that BLADE's own look
    out = 0;
    Cpu saved = *c;
    // name: a player's name, or two lines "first\nsecond" for the notices that show two (the BLADE ones)
    static char cap[160], cap2[160];
    snprintf(cap, sizeof cap, "%s", name && *name ? name : "");
    char *nl = strchr(cap, '\n');
    if (nl) *nl = 0, snprintf(cap2, sizeof cap2, "%s", nl + 1);
    else snprintf(cap2, sizeof cap2, "%s", cap);
    uint64_t s1 = name && *name ? (uint64_t)(uintptr_t)cap : 0;   // the first short string: a player's name
    rt_call(c, m->base + NOTICE_FN, 8, (uint64_t)msg, s1, 0ull, num, 0ull, (uint64_t)(uintptr_t)&out,
            (uint64_t)(uintptr_t)cap2, (uint64_t)(uintptr_t)args);
    *c = saved;
    if (who >= 0) rt_log("sim online: notice %u for %s (BLADE %d)", msg, name && *name ? name : "-", who);
    else rt_log("sim online: notice %u for %s at %llu ms", msg, name && *name ? name : "-", (unsigned long long)plat_now_ms());
    return 1;
}

// The feed: notices wait in a small queue and go up one at a time, a few seconds apart, from the controller read
// (squad_local.c calls sim_notice_pump), so a burst of squad news doesn't pile up on screen. Only while in a squad.
enum { NQ = 16 };
static struct { unsigned msg; char name[160]; int who; uint64_t num; } queue[NQ];
static int qhead, qlen;
static uint64_t next_post;

void sim_notice_queue(unsigned msg, const char *name) { sim_notice_queue_from(msg, name, -1); }

static void queue_post(unsigned msg, const char *name, int who, uint64_t num);
void sim_notice_queue_from(unsigned msg, const char *name, int who) { queue_post(msg, name, who, 0); }
void sim_notice_queue_num(unsigned msg, uint64_t num) { queue_post(msg, "", -1, num); }

static void queue_post(unsigned msg, const char *name, int who, uint64_t num) {
    if (!joined || !sim_owns(OPT_FEED)) return;
    if (qlen == NQ) return;   // full: drop the news rather than flood the screen
    int i = (qhead + qlen++) % NQ;
    queue[i].msg = msg;
    snprintf(queue[i].name, sizeof queue[i].name, "%s", name ? name : "");
    queue[i].who = who;
    queue[i].num = num;
    sim_chat_notice(msg);   // squad task news may get a talker's line (sim_chat.c)
}

// Simulated online's own notices (sim_cards.c): each of the feed's notices as a card. name is a
// player's name, or "first\nsecond" for the two-line ones (a title and a line); num is the Global Nemesis notices'
// attempts left. The rows are the game's MNU_SocialInfo ones the feed posts (see NOTICE_FN above, sim_nemesis.c
// row_active and friends).
static void notice_card(unsigned msg, const char *name, int who, uint64_t num) {
    char top[160] = "", line[400] = "", sub[64] = "", t[160];
    const char *nl = name ? strchr(name, '\n') : NULL;
    if (nl) snprintf(top, sizeof top, "%.*s", (int)(nl - name), name), snprintf(line, sizeof line, "%s", nl + 1);
    else snprintf(top, sizeof top, "%s", name ? name : "");
    int kind = SIM_CARD_SQUAD, att = (int)num;
    switch (msg) {
    case 33:
        kind = SIM_CARD_JOINED;
        snprintf(line, sizeof line, "%s", menu_text(UI_CARD_JOINED_LINE));
        if (who >= 0) {   // level and class (building their record now, if the Player List hasn't yet, names the class)
            static _Alignas(16) uint8_t look[0x50];
            if (!*sim_build_class_name(who)) notice_avatar(who, look);
            const char *cl = sim_build_class_name(who);
            snprintf(sub, sizeof sub, menu_text(UI_CARD_LEVEL), sim_build_level(who));
            if (*cl) snprintf(sub + strlen(sub), sizeof sub - strlen(sub), "  %s", cl);
        }
        break;
    case 34: kind = SIM_CARD_LEFT, snprintf(line, sizeof line, "%s", menu_text(UI_CARD_LEFT_LINE)); break;
    case 36: kind = SIM_CARD_ACHIEVEMENT, snprintf(line, sizeof line, "%s", menu_text(UI_CARD_ACHIEVEMENT_LINE)); break;
    case 47: kind = SIM_CARD_FRIEND, snprintf(line, sizeof line, "%s", menu_text(UI_CARD_FRIEND_LINE)); break;
    case 44: kind = SIM_CARD_CHAT; break;
    case 42: kind = SIM_CARD_DIVISION; break;
    case 43: kind = SIM_CARD_SCOUTED; break;   // Avatar Scouted (the scout console posts it; the line is its thank-you)
    case 48:
        kind = SIM_CARD_TASK, who = -1;
        snprintf(top, sizeof top, "%s", menu_text(UI_CARD_TASKS_NEW)), snprintf(line, sizeof line, "%s", menu_text(UI_CARD_TASKS_NEW_LINE));
        break;
    case 49: case 50: case 51: case 52:
        kind = SIM_CARD_TASK, who = -1;
        snprintf(top, sizeof top, menu_text(UI_CARD_TASK_DONE), (int)msg - 48);
        snprintf(line, sizeof line, "%s", menu_text(UI_CARD_TASK_DONE_LINE));
        break;
    case 53:
        kind = SIM_CARD_TASK, who = -1;
        snprintf(top, sizeof top, "%s", menu_text(UI_CARD_TASKS_ALL)), snprintf(line, sizeof line, "%s", menu_text(UI_CARD_TASKS_ALL_LINE));
        break;
    case 57: case 69:
        kind = SIM_CARD_NEMESIS, who = -1;
        snprintf(top, sizeof top, "%s", menu_text(UI_CARD_NEM_UP)), snprintf(line, sizeof line, menu_text(UI_CARD_NEM_ATTEMPTS), att);
        break;
    case 68: case 80:
        kind = SIM_CARD_NEMESIS, who = -1;
        snprintf(top, sizeof top, "%s", menu_text(UI_CARD_NEM_DOWN)), snprintf(line, sizeof line, "%s", menu_text(UI_CARD_NEM_DOWN_LINE));
        break;
    default:
        if ((msg >= 59 && msg <= 67) || (msg >= 71 && msg <= 79)) {   // RP down to 90..10%
            int tenth = (int)msg - (msg >= 71 ? 70 : 58);
            kind = SIM_CARD_NEMESIS, who = -1;
            snprintf(top, sizeof top, "%s", menu_text(UI_CARD_NEM_RP));
            snprintf(line, sizeof line, menu_text(UI_CARD_NEM_RP_LINE), 100 - 10 * tenth, att);
        }
        break;
    }
    if (!line[0] && !nl) {   // a one-string notice we have no words for: its name as the line, under the kind
        snprintf(t, sizeof t, "%s", top);
        snprintf(line, sizeof line, "%s", t);
        top[0] = 0;
    }
    sim_card_post(kind, who, 0, who >= 0 && kind != SIM_CARD_CHAT ? NULL : top, sub, line);
    char one[160];   // the line tests look for, on one line ("first / second")
    snprintf(one, sizeof one, "%s", name && *name ? name : "-");
    for (char *b = strchr(one, '\n'); b; b = strchr(b, '\n')) *b = '/';
    rt_log("sim online: notice %u for %s (as a card)", msg, one);
}

static void portraits_pump(Cpu *c);
void sim_notice_pump(Cpu *c) {
    sim_chat_poll();   // the talkers' lines go into this queue too
    if (rt_world_loaded()) portraits_pump(c);   // faces for our own notices (sim_portrait)
    if (!joined) {
        qlen = 0;
        return;
    }
    if (!qlen || now_s() < next_post || !rt_world_loaded()) return;
    if (sim_cards_on()) notice_card(queue[qhead].msg, queue[qhead].name, queue[qhead].who, queue[qhead].num);
    else notice_post(c, queue[qhead].msg, queue[qhead].name, queue[qhead].who, queue[qhead].num);
    qhead = (qhead + 1) % NQ, qlen--;
    next_post = now_s() + 5;
}

// ---- squad members (the Player List): the online state S = *(*(*(*(main+0x1d558e0)) + 0x78) + 0xce0) (the Player
// List's own route, main+0x6b28b4..: main+0x4de54c reads +0xce0) holds them as a vector of 0x3d8-byte records at
// S+0x10d8 (begin), +0x10e0 (end), +0x10e8 (capacity end); the Player List (main+0x6b2830) builds its rows from it. A
// record's block at +0x50 has the layout the game uses for the player's own avatar when it registers it online
// (main+0x4e73a4): a version (13) at +0x00, ids at +0x04, a name at +0x18, and the avatar at +0x48 (made from the
// game data's avatar, +0xf8, by main+0x4e742c: name, look, class, gear), then +0x354 and +0x374. Without the avatar
// the row says "No avatar data registered".
// While in a squad the vector is ours (the squad's current members, refreshed every few seconds); on leaving the
// game's own (empty) one is put back.
#define ONLINE_G 0x1d558e0ull
enum { MREC = 0x3d8, MMAX = 32 };
static _Alignas(16) uint8_t members[MMAX][MREC];
static uint64_t members_s, members_old[3];
static uint64_t members_at;

static uint64_t online_state(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t p = m ? *(const uint64_t *)(uintptr_t)(m->base + ONLINE_G) : 0;
    uint64_t g = p ? *(const uint64_t *)(uintptr_t)p : 0;
    uint64_t o = g ? *(const uint64_t *)(uintptr_t)(g + 0x78) : 0;
    return o ? *(const uint64_t *)(uintptr_t)(o + 0xce0) : 0;
}

// The squad member's avatar, as main+0x4e742c packs the player's own (dst = record block + 0x48): for now a copy of
// the player's, with the squad member's name.
static int pack_avatar(uint8_t *d, const char *name) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? *(const uint64_t *)(uintptr_t)(m->base + 0x1dc1408ull) : 0;
    if (!g) return 0;
    // Test knob XCX_SIM_HEADGEAR=1: Options > Visual > Show Headgear on (game data +0x4c) before the records are
    // built, so picture runs show the squad's head gear (squad members follow that option; the test saves have it off)
    const char *hg = cfg_get("XCX_SIM_HEADGEAR");
    if (hg && *hg == '1') *(uint8_t *)(uintptr_t)(g + 0x4c) = 1;
    const uint8_t *s = (const uint8_t *)(uintptr_t)(g + 0xf8);
    float f;
    memset(d, 0, 0x30c);
    int n = snprintf((char *)d, 0x20, "%s", name);
    n = n > 0x1f ? 0x1f : n;
    memcpy(d + 0x20, &n, 4);
    memcpy(d + 0x24, s + 0x44, 6);       // three u16
    memcpy(d + 0x2a, s + 0x4a, 4);
    d[0x2e] = s[0x4e], d[0x2f] = s[0x50], d[0x30] = s[0x52], d[0x31] = s[0x54];
    memcpy(&f, s + 0x68, 4), d[0x32] = (uint8_t)(int)(f * 100.0f);
    d[0x33] = s[0x56];
    memcpy(d + 0x34, s + 0x58, 16);      // eight u16
    d[0x44] = s[0x57];
    for (int k = 0; k < 3; k++) memcpy(&f, s + 0x6c + 4 * k, 4), d[0x45 + k] = (uint8_t)(int)(f * 100.0f);
    d[0x48] = s[0x78], d[0x49] = s[0x79], d[0x4a] = s[0x7a];
    d[0x4b] = s[0x2f0];
    memcpy(d + 0x4c, s + 0x7c, 4);
    memcpy(d + 0x50, s + 0x80, 0x270);   // twelve gear slots of 0x34 bytes
    for (int k = 0; k < 12; k++) memset(d + 0x54 + 0x34 * k, 0, 4);
    memcpy(d + 0x2c0, s + 0x2f4, 0x1e);
    memcpy(d + 0x2e0, s + 0x314, 4);
    memcpy(d + 0x2e4, s + 0x318, 0x28);
    return 1;
}

// Test knob XCX_SIM_LOOK=<change>[,<change>...];...: row i gets the i-th group of changes to its avatar block.
// A change is <off>:<size>:<value> (offset in the avatar, hex; size 1 or 2; a value of +n or -n is relative to the
// player's). The row is named after its first change, to learn which field is which.
static void look_probe(uint8_t *avatar, int i) {
    const char *e = cfg_get("XCX_SIM_LOOK");
    if (!e || !*e) return;
    for (int k = 0; k < i && e; k++) e = strchr(e, ';'), e = e ? e + 1 : NULL;
    if (!e || !*e) return;
    char name[0x20] = "";
    for (int first = 1; e && *e && *e != ';'; first = 0) {
        unsigned off = 0, size = 0;
        char vs[16] = "";
        if (sscanf(e, "%x:%u:%15[^;,]", &off, &size, vs) != 3 || off + size > 0x30c || (size != 1 && size != 2)) return;
        unsigned cur = size == 2 ? (unsigned)avatar[off] | (unsigned)avatar[off + 1] << 8 : avatar[off];
        int rel = vs[0] == '+' || vs[0] == '-';
        unsigned val = rel ? cur + (unsigned)atoi(vs) : (unsigned)atoi(vs);
        avatar[off] = (uint8_t)val;
        if (size == 2) avatar[off + 1] = (uint8_t)(val >> 8);
        if (first) snprintf(name, sizeof name, "%x=%u(%u)", off, val & (size == 2 ? 0xffff : 0xff), cur);
        e = strpbrk(e, ",;");
        e = e && *e == ',' ? e + 1 : NULL;
    }
    int n = snprintf((char *)avatar, 0x20, "%s", name);
    memcpy(avatar + 0x20, &n, 4);
    memcpy(avatar - 0x30, avatar, 0x20);   // the name the list and Status show (block +0x18)
    rt_log("sim online: look probe row %d: %s", i, name);
}

static int look_probe_count(void) {
    const char *e = cfg_get("XCX_SIM_LOOK");
    if (!e || !*e) return 0;
    int n = 1;
    for (; *e; e++) n += *e == ';';
    return n;
}

// One squad member's record (0x3d8 bytes) for BLADE id of the pool; i is its place in the list (the look probe's).
static void fill_record(uint8_t *r, int id, const char *name, int div, int i) {
    uint8_t *b = r + 0x50;
    memset(r, 0, MREC);
    uint32_t version = 13;
    // +0x04 is a tagged value (first byte: type in the low 3 bits, length above; main+0xbad78c reads it). The row
    // shows the avatar only when it differs from the game's own (main+0x491a74; offline that one is the empty
    // type, so ours can't be empty). 0x41 = an address and port (4 + 2 bytes): a made-up private one per BLADE
    // of the pool, so each is stable and different.
    memcpy(b, &version, 4);
    uint8_t tag[7] = {0x41, ID_NET, ID_BLADES, (uint8_t)(id >> 8), (uint8_t)id, 0x30, (uint8_t)(0x39 + (id & 0x3f))};
    memcpy(b + 4, tag, sizeof tag);
    snprintf((char *)b + 0x18, 0x30, "%s", name);
    pack_avatar(b + 0x48, name);
    if (look_probe_count()) look_probe(b + 0x48, i);   // test knob: the player's look with one change
    else {
        uint64_t key;
        int hint;
        sim_roster_look_key(id, &key, &hint);
        sim_look_put(b + 0x48, key, hint);   // their own look (sim_looks.c), once the creator's lists are read
        SimStandoutLook so;
        if (sim_roster_standout(id, &so) >= 0) sim_look_style(b + 0x48, &so);   // a standout's look (Living Mira)
        sim_look_lineup(b + 0x48, i);   // test knob XCX_SIM_FACES: a face lineup
    }
    uint64_t st = 0x100000057ull;   // the profile line main+0x4e73a4 starts with (a phrase and the star)
    memcpy(b + 0x354, &st, 8);
    b[0x374] = (uint8_t)sim_div_icon(div);   // the division (1..8, game data order): the row's division icon
    if (!look_probe_count()) {   // level, class, gear, arts and profile line of their own (sim_build.c)
        uint64_t key;
        int hint;
        sim_roster_look_key(id, &key, &hint);
        sim_build_put(b, key ^ 0xB1D5EEDull, id);
    }
    // A friend shares their private squad's passcode: it is the Player Nickname that X (Toggle Names)
    // shows (+0x18, where an online player's account name would be); the Avatar Name column keeps the avatar's name.
    // Living Mira only: in Classic the nickname stays the BLADE's name. Only while Play in Private Squad is
    // ours: in Hybrid co-op owns that card, where our codes lead nowhere.
    if (sim_living() && sim_owns(OPT_PASSCODE) && sim_roster_is_friend(id)) {
        char code[8];
        sim_roster_blade_passcode(id, code);
        snprintf((char *)b + 0x18, 0x30, "Passcode %s", code);
    }
}

// The first 0x48 bytes of BLADE who's avatar block (its name and look), for a notice's portrait (sim_notice_from).
static int notice_avatar(int who, uint8_t *out) {
    const char *name;
    int div;
    static uint8_t r[MREC];
    if (!sim_roster_member(who, &name, &div)) return 0;
    fill_record(r, who, name, div, 0);
    memcpy(out, r + 0x50 + 0x48, 0x48);
    return 1;
}

// Portraits for our own notices: the game's notice portrait is one cell of its 1792x1008 face atlases (16 cells of 112 px a row), picked
// by the hairstyle and recolored with two colors from the look. Its portrait pane asks two of the game's functions for
// them, and we ask the same ones for each BLADE once: main+0x56c5f0 makes the portrait description (0x68 bytes) from
// the first 0x48 bytes of an avatar block, main+0x54b450 turns it into a frame (the atlas cell) and main+0x54b4f8 into
// the two colors (RGBA floats). Filled on the game thread (sim_notice_pump, which may call game code); read by the
// overlay through sim_portrait.
#define PORTRAIT_DESC 0x56c5f0ull
#define PORTRAIT_FRAME 0x54b450ull
#define PORTRAIT_COLORS 0x54b4f8ull
enum { PORTRAITS = 512 };
static struct { volatile int state; int frame; float c1[4], c2[4]; } portrait[PORTRAITS];   // state: 0 not asked,
                                                                                            // 1 wanted, 2 ready, 3 none
int sim_portrait(int who, int *frame, float c1[4], float c2[4]) {
    if (who < 0 || who >= PORTRAITS) return 0;
    if (portrait[who].state == 0) portrait[who].state = 1;   // the next pump makes it
    if (portrait[who].state != 2) return 0;
    *frame = portrait[who].frame;
    memcpy(c1, portrait[who].c1, sizeof portrait[who].c1), memcpy(c2, portrait[who].c2, sizeof portrait[who].c2);
    return 1;
}

static void portrait_make(Cpu *c, int who) {
    const RtLoaded *m = ldr_module(0);
    static _Alignas(16) uint8_t av[0x50], desc[0x80];
    static _Alignas(16) float c1[4], c2[4];
    if (!m || !notice_avatar(who, av)) {
        portrait[who].state = 3;
        return;
    }
    memset(desc, 0, sizeof desc);
    Cpu saved = *c;
    rt_call(c, m->base + PORTRAIT_DESC, 2, (uint64_t)(uintptr_t)desc, (uint64_t)(uintptr_t)av);
    uint64_t frame = rt_call(c, m->base + PORTRAIT_FRAME, 1, (uint64_t)(uintptr_t)desc);
    rt_call(c, m->base + PORTRAIT_COLORS, 3, (uint64_t)(uintptr_t)desc, (uint64_t)(uintptr_t)c1, (uint64_t)(uintptr_t)c2);
    *c = saved;
    portrait[who].frame = (int)(uint32_t)frame;
    memcpy(portrait[who].c1, c1, sizeof c1), memcpy(portrait[who].c2, c2, sizeof c2);
    portrait[who].state = 2;
    rt_log("sim online: portrait %d: frame %d, colors %.3f %.3f %.3f %.3f / %.3f %.3f %.3f %.3f", who, portrait[who].frame,
           c1[0], c1[1], c1[2], c1[3], c2[0], c2[1], c2[2], c2[3]);
}

static void portraits_pump(Cpu *c) {   // a few a call, so a new squad doesn't stall a frame
    const char *e = cfg_get("XCX_SIM_PORTRAIT_SQUAD");   // test knob: make the squad's portraits at once and log them
    int n = 0;
    if (e && *e == '1') {
        static int done;
        const char *names[32];
        int divs[32], ids[32];
        if (!done && sim_looks_ready() && sim_build_ready()) {
            int k = sim_roster_squad(names, divs, ids, 32);
            for (int i = 0; i < k; i++)
                if (ids[i] >= 0 && ids[i] < PORTRAITS && portrait[ids[i]].state == 0) portrait[ids[i]].state = 1;
            done = k > 0;
        }
    }
    for (int i = 0; i < PORTRAITS && n < 4; i++)
        if (portrait[i].state == 1) portrait_make(c, i), n++;
}

// Test knob XCX_SIM_ROSTER_DUMP=1: once the tables are read, every BLADE of the pool's record as the Player List
// would get it, one line each, to the log ("sim roster:" lines; test runs keep only the log) and to
// <profile>/sim-online/roster.csv, for a review page of the whole pool.
static void roster_dump(void) {
    static int done;
    const char *e = cfg_get("XCX_SIM_ROSTER_DUMP");
    const RtConfig *cfg = rt_config();
    if (done || !e || *e != '1' || !sim_looks_ready() || !sim_build_ready()) return;
    done = 1;
    char path[600] = "";
    FILE *f = NULL;
    if (cfg && cfg->profile) {
        snprintf(path, sizeof path, "%s/sim-online/roster.csv", cfg->profile);
        f = fopen(path, "w");
    }
    static const char head[] = "id,name,division,sex,face,hair,hair_opt,skin,lips,eyes,hair_colour,highlight,height,mole,"
                               "freckle,rouge,scar,paint,beard,voice,level,class,rank,ranged,melee,body,head,arm1,arm2,"
                               "legs,f_body,f_head,f_arm1,f_arm2,f_legs,arts,profile1,profile2,skills,souls";
    rt_log("sim roster: %s", head);
    if (f) fprintf(f, "%s\n", head);
    static uint8_t r[MREC];
    for (int id = 0;; id++) {
        const char *name;
        int div;
        if (!sim_roster_member(id, &name, &div)) break;
        fill_record(r, id, name, div, 0);
        const uint8_t *b = r + 0x50, *a = b + 0x48;
#define U16(p) ((unsigned)(p)[0] | (unsigned)(p)[1] << 8)
        char line[800];
        int o = snprintf(line, sizeof line, "%d,%s,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", id,
                         name, div + 1, a[0x30], U16(a + 0x24), U16(a + 0x26), U16(a + 0x28), U16(a + 0x34),
                         U16(a + 0x38), U16(a + 0x3a), U16(a + 0x3e), U16(a + 0x40), a[0x32], a[0x2a], a[0x2b], a[0x2c],
                         a[0x2d], a[0x2e], a[0x44], a[0x33], a[0x4a], a[0x4b], a[0x2c0]);
        for (int s = 0; s < 12 && o > 0 && o < (int)sizeof line; s++)
            o += snprintf(line + o, sizeof line - (size_t)o, ",%u", U16(a + 0x50 + 0x34 * s));
        for (int k = 0; k < 8 && o > 0 && o < (int)sizeof line; k++)
            o += snprintf(line + o, sizeof line - (size_t)o, "%c%u", k ? ' ' : ',', U16(a + 0x2c4 + 2 * k));
        uint32_t p1, p2;
        memcpy(&p1, b + 0x354, 4), memcpy(&p2, b + 0x358, 4);
        if (o > 0 && o < (int)sizeof line) o += snprintf(line + o, sizeof line - (size_t)o, ",%u,%u", p1, p2);
        // skills (level * 256 + row) and soul voices (four extra triggers, then sixteen lines)
        for (int k = 0; k < 5 && o > 0 && o < (int)sizeof line; k++)
            o += snprintf(line + o, sizeof line - (size_t)o, "%c%u", k ? ' ' : ',', U16(a + 0x2d4 + 2 * k));
        for (int k = 0; k < 20 && o > 0 && o < (int)sizeof line; k++)
            o += snprintf(line + o, sizeof line - (size_t)o, "%c%u", k ? ' ' : ',', U16(a + 0x2e4 + 2 * k));
#undef U16
        rt_log("sim roster: %s", line);
        if (f) fprintf(f, "%s\n", line);
    }
    if (f) fclose(f);
}

// ---- followed players (the Player List's Followed Players tab). Y on a squad member follows them: the game keeps
// its follow list in the save (game data +0xaa578 + 0x4b0: 100 ids of 0x12 bytes, written by main+0x46c3c0). Opening
// the tab fetches the followed players' records (main+0x6b1ae0) into a list of the Player List's (+0x360: 0x388-byte
// entries, the squad record from +0x50 on) and main+0x6b1d00 makes the rows from it. Offline nothing comes back, so
// sim_followed_fetch puts the followed BLADEs of the pool there (their ids carry the pool index, see fill_record).
#define FOLLOW_IDS 0xaaa28ull   // game data +: the follow list (0xaa578 + 0x4b0)
enum { FENTRY = 0x388, FMAX = 100 };

// The pool index in one of our ids (tag 0x41, 10.77.hi.lo), or -1.
static int blade_of(const uint8_t *id) {
    return id[0] == 0x41 && id[1] == ID_NET && id[2] == ID_BLADES ? id[3] << 8 | id[4] : -1;
}

// The followed BLADEs, from the save's follow list, into ids; their number.
static int followed_blades(int *ids) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? *(const uint64_t *)(uintptr_t)(m->base + 0x1dc1408ull) : 0;
    int n = 0;
    for (int k = 0; g && k < FMAX; k++) {
        int blade = blade_of((const uint8_t *)(uintptr_t)(g + FOLLOW_IDS + 0x12ull * (unsigned)k));
        if ((blade >= 0 && blade < 512) || (blade >= SIM_REGISTRY_BASE && blade < SIM_REGISTRY_BASE + sim_registry_count()))
            ids[n++] = blade;   // a pool BLADE, or a scout registry avatar followed from the Scout Console
    }
    const char *e = cfg_get("XCX_SIM_FRIENDS");   // test knob: these pool indexes are followed (and friends)
    for (const char *q = e; q && *q && n < FMAX; q = strchr(q, ','), q = q ? q + 1 : NULL) ids[n++] = atoi(q) & 511;
    return n;
}

// Fill the Player List's fetched-records list (object o, +0x360 begin, +0x368 end, +0x370 capacity end, +0x378 its
// allocator: vtable +0x10 allocate(size, align), +0x18 free(pointer)) with the followed BLADEs' records.
static int followed_fill(Cpu *c, uint64_t o) {
    int ids[FMAX], n = followed_blades(ids);
    sim_roster_follows(ids, n);   // who is followed now (friends are only while followed)
    uint64_t *v = (uint64_t *)(uintptr_t)(o + 0x360), alloc = v[3];
    if (!alloc) return 0;
    uint64_t vt = *(const uint64_t *)(uintptr_t)alloc, need = (uint64_t)n * FENTRY;
    if (n && v[2] - v[0] < need) {
        Cpu saved = *c;
        uint64_t buf = rt_call(c, *(const uint64_t *)(uintptr_t)(vt + 0x10), 3, alloc, need, 8ull);
        *c = saved;
        if (!buf) return 0;
        if (v[0]) {
            rt_call(c, *(const uint64_t *)(uintptr_t)(vt + 0x18), 2, alloc, v[0], 0ull);
            *c = saved;
        }
        v[0] = buf, v[2] = buf + need;
    }
    const char *sq_names[32];
    int sq_divs[32], sq_ids[32], sq = sim_roster_squad(sq_names, sq_divs, sq_ids, 32);
    static uint8_t r[MREC];
    int k = 0;
    for (int i = 0; i < n; i++) {
        const char *name;
        int div, online = 0;
        if (!sim_roster_member(ids[i], &name, &div)) continue;
        fill_record(r, ids[i], name, div, 0);
        for (int j = 0; j < sq && !online && joined; j++) online = sq_ids[j] == ids[i];
        online = online || sim_roster_is_online(ids[i]);
        if (online) {
            r[0x50 + 0x378] |= 1;   // Online in the row (main+0x6b1d00: entry +0x378 bit 0)
            uint64_t session = 0x5100000000ull + (uint64_t)ids[i];   // in a squad (entry +0x380: its session)
            memcpy(r + 0x50 + 0x380, &session, 8);
        }
        memcpy((void *)(uintptr_t)(v[0] + (uint64_t)k++ * FENTRY), r + 0x50, FENTRY);
    }
    v[1] = v[0] + (uint64_t)k * FENTRY;
    return k;
}

// A pool BLADE's 0x388-byte player block (the Player List's entry: name, ids, avatar, class, gear, division, online
// bit and session), for other screens that list BLADEs (sim_rank.c). 0 when id is not one of the pool.
int sim_online_blade_block(uint8_t *block, int id) {
    const char *name;
    int div;
    static uint8_t r[MREC];
    if (!sim_roster_member(id, &name, &div)) return 0;
    fill_record(r, id, name, div, 0);
    if (sim_roster_is_online(id)) {
        r[0x50 + 0x378] |= 1;
        uint64_t session = 0x5100000000ull + (uint64_t)id;
        memcpy(r + 0x50 + 0x380, &session, 8);
    }
    memcpy(block, r + 0x50, FENTRY);
    return 1;
}

static void members_update(void) {
    roster_dump();
    if (!joined) {
        if (members_s > 1) memcpy((void *)(uintptr_t)(members_s + 0x10d8), members_old, sizeof members_old);
        members_s = 0;
        return;
    }
    if (members_s == 1 || !rt_world_loaded() || now_s() < members_at) return;
    members_at = now_s() + 5;
    {
        int fids[FMAX], fn = followed_blades(fids);
        sim_roster_follows(fids, fn);
    }
    uint64_t S = online_state();
    if (!S) return;
    if (members_s != S) {   // first time: it must be the game's empty member list
        uint64_t v[3];
        memcpy(v, (void *)(uintptr_t)(S + 0x10d8), sizeof v);
        if (v[0] || v[1] || v[2]) {
            rt_log("sim online: the member list isn't empty (%#llx %#llx %#llx); left alone", (unsigned long long)v[0],
                   (unsigned long long)v[1], (unsigned long long)v[2]);
            members_s = 1;
            return;
        }
        memcpy(members_old, v, sizeof v);
        members_s = S;
    }
    const char *names[MMAX];
    int divs[MMAX], ids[MMAX], n = sim_roster_squad(names, divs, ids, MMAX);
    if (look_probe_count() && n > look_probe_count()) n = look_probe_count();
    // The Player List shows the vector last record first, so the squad goes in reversed: its first members (your
    // division's) head the list (seen 2026-11-24: 25 of 32 Interceptors, yet the first page showed the 7 others).
    for (int i = 0; i < n; i++) fill_record(members[n - 1 - i], ids[i], names[i], divs[i], i);
    uint64_t v[3] = {(uint64_t)(uintptr_t)members[0], (uint64_t)(uintptr_t)members[0] + (uint64_t)n * MREC,
                     (uint64_t)(uintptr_t)members[0] + (uint64_t)MMAX * MREC};
    memcpy((void *)(uintptr_t)(S + 0x10d8), v, sizeof v);
    static int logged_n = -1, logged_first = -1;
    if (n != logged_n || (n && ids[0] != logged_first)) {   // who is in it, in the list's order: name, division, level
        char lv[1600];
        int o = 0;
        for (int i = 0; i < n && o < (int)sizeof lv - 48; i++)
            o += snprintf(lv + o, sizeof lv - (size_t)o, "%s%s/%d/%d", i ? ", " : "", names[i], divs[i] + 1,
                          sim_build_level(ids[i]));
        logged_n = n, logged_first = n ? ids[0] : -1;
        rt_log("sim online: Player List: %d squad members (name/division 1-8/level: %s)", n, n ? lv : "-");
    }
}

// Test knob XCX_SIM_NOTICE=<message>:<name>,<message>:<name>,...: from 45 s after joining, one every 6 s.
void sim_notice_test(Cpu *c) {
    static int next;
    static uint64_t at;
    const char *e = cfg_get("XCX_SIM_NOTICE");
    if (!e || !*e || !joined) return;
    if (!at) at = now_s() + 45;
    if (now_s() < at) return;
    if (!strncmp(e, "squad:", 6)) {   // "squad:<message>[:<count>]": that notice about the Player List's top rows (6), once
        if (next) return;
        unsigned msg = 0;
        int want = 6;
        sscanf(e + 6, "%u:%d", &msg, &want);
        const char *names[MMAX];
        int divs[MMAX], ids[MMAX], n = sim_roster_squad(names, divs, ids, MMAX);
        for (int i = 0; i < n && i < want; i++) sim_notice_queue_from(msg, names[i], ids[i]);   // the list shows the squad in this order
        next = 1;
        return;
    }
    const char *q = e;
    for (int k = 0; k < next && q; k++) q = strchr(q, ','), q = q ? q + 1 : NULL;
    if (!q || !*q) return;
    unsigned msg = 0;
    char name[160] = "";
    sscanf(q, "%u:%159[^,@]", &msg, name);
    for (char *b = strchr(name, '|'); b; b = strchr(b, '|')) *b = '\n';   // two lines: "first|second"
    const char *at_ = strpbrk(q, ",@");
    int who = at_ && *at_ == '@' ? atoi(at_ + 1) : -1;   // "msg:name@n": about BLADE n of the pool (its portrait)
    if (sim_cards_on()) notice_card(msg, name, who, 0);   // as the feed would: a card
    else sim_notice_from(c, msg, name, who);
    next++, at = now_s() + 6;
}

int sim_online_available(void) { return sim_set >= 0; }

int sim_online_active(void) { return sim_set >= 0 && rt_patch_enabled(sim_set); }

// The Online world row: Living Mira is the default (it is the heart of the
// feature; Classic is one setting away). Classic is online as it was in the DE, where a division is only a badge. Living Mira makes your division your home: squads mostly of your
// division, division squads with passcodes you can visit, recruiting notices, follow-back by division, friends'
// passcodes. Read once, at the first ask, and
// kept for the run: our squad screen text is made at start-up, so a change waits for the next start like the switch.
int sim_living(void) {
    static int living = -1;
    if (living < 0) {
        const char *e = cfg_get("XCX_SIM_WORLD");
        living = !(e && !strcmp(e, "classic"));
        rt_log("sim online: online world: %s", living ? "Living Mira" : "Classic");
    }
    return living;
}

// Every controller read (ov_input.c through squad_local_on_input): leaving, and the test knobs.
void sim_online_poll(void) {
    if (sim_set < 0) return;
    members_update();
    if (!rt_patch_enabled(sim_set)) return;
    int loaded = rt_world_loaded();
    if ((joined || connected_seen) && !loaded) leave("back at the title");
    if (!joined && loaded && join_on_load) join_on_load = 0, join("XCX_SIM_JOINED");
    if (joined && leave_after_s > 0 && now_s() >= joined_at + (uint64_t)leave_after_s)
        leave_after_s = 0, leave("XCX_SIM_LEAVE_AFTER");
}
