// Simulated online: being scouted. Online, your avatar was
// registered (automatically, by System > Settings > Online > Auto-register Avatar, on by default; or by hand at the
// Scout Console's Manage Avatar Registration, which works as shipped offline) and other players hired it now and
// then; each time you got the game's "Avatar Scouted" notice, and credits and items waited for you in Online >
// Rewards > Scout Rewards for seven days.
//
// Here the squad's BLADEs do the hiring: while you are in a squad, now and then one of the squad mates online who is
// not far above your level (a player hires an avatar that helps them) scouts yours. You get the game's notice with
// their name and portrait, and the rewards: credits by your level and one collectible. The game fills its Scout
// Rewards page from the server's records, whose format offline play doesn't have, so the rewards are
// paid at once instead of waiting there. Your tally (times scouted, and who) lives in <profile>/sim-online/
// scout-owner.txt (mod data in a sidecar, never the save).
//
// Pace (an assumption): about once every 45 minutes in a squad in Living Mira, every 90 in Classic,
// more often the more squad mates are online. Test knob XCX_SIM_SCOUT_OWNER_EVERY=<seconds>: a fixed pace.
#include "cfg.h"
#include "host.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define GAMEDATA_G 0x1dc1408ull
#define ITEM_ADD_FN 0x13e8bcull   // add one item (type, id, &out u32): the game's own, as the rank rewards use
enum { ITEM_COLLECTIBLE = 0x1b, NOTICE_AVATAR_SCOUTED = 43, POOL = 512, KEEP = 40 };

typedef struct { int64_t t; int who; uint32_t clc, credits; } Scouting;
static Scouting hist[KEEP];
static int nhist, loaded;
static uint64_t times;
static int64_t next_at;
static uint64_t rng = 0x5C0075A11ull;

static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }
static int plausible(uint64_t p) { return p > 0x10000 && p < 0x8000000000ull; }
static uint64_t next_rand(void) {
    rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
    return rng;
}

static void side_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/scout-owner.txt", cfg && cfg->profile ? cfg->profile : ".");
}
static void side_load(void) {
    char p[600], line[200];
    side_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        long long t;
        int who;
        unsigned clc, cr;
        unsigned long long n;
        if (sscanf(line, "times %llu", &n) == 1) times = n;
        else if (sscanf(line, "scouted %lld %d %u %u", &t, &who, &clc, &cr) == 4 && nhist < KEEP)
            hist[nhist++] = (Scouting){t, who, clc, cr};
    }
    fclose(f);
}
static void side_save(void) {
    char p[600];
    side_path(p, sizeof p);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "# Simulated online: your avatar scouted by the squad's BLADEs (runtime/sim_scout_owner.c)\n");
    fprintf(f, "times %llu\n", (unsigned long long)times);
    for (int i = 0; i < nhist; i++) fprintf(f, "scouted %lld %d %u %u\n", (long long)hist[i].t, hist[i].who, hist[i].clc, hist[i].credits);
    fclose(f);
}

// The chat engine's thank-you lines (sim_chat.c): a weak stand-in, so the Scout Console builds
// without the chat engine; 0 = no line, the fallback above is used.
__attribute__((weak)) int sim_chat_scout_thanks(const char *member, uint32_t credits, const char *item, int count, char *out, int cap) {
    (void)member, (void)credits, (void)item, (void)count, (void)out, (void)cap;
    return 0;
}

uint64_t sim_scout_owner_times(void) { if (!loaded) side_load(), loaded = 1; return times; }

// The next scouting: an exponential wait around the pace, shorter with more squad mates online.
static void plan_next(int64_t now, int online) {
    const char *k = cfg_get("XCX_SIM_SCOUT_OWNER_EVERY");
    if (k && *k) { next_at = now + atoi(k); return; }
    double mean = (sim_living() ? 45.0 : 90.0) * 60.0 * 6.0 / (online > 0 ? online + 5.0 : 6.0);
    double u = (double)(next_rand() >> 11) / 9007199254740992.0;
    next_at = now + (int64_t)(-log(1.0 - u * 0.999) * mean) + 60;
}

// Every controller read (squad_local.c): while you are in a squad and scouting is ours.
void sim_scout_owner_poll(Cpu *c) {
    if (!rt_world_loaded() || !sim_owns(OPT_SCOUT) || !sim_online_joined()) return;
    if (!loaded) side_load(), loaded = 1;
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? rd64(m->base + GAMEDATA_G) : 0;
    if (!plausible(g)) return;
    int64_t now = (int64_t)time(NULL);
    if (!next_at) { plan_next(now, sim_roster_online_now()); return; }
    if (now < next_at) return;   // the scan below only when a scouting is due (this runs every controller read)
    plan_next(now, sim_roster_online_now());
    static int ids[POOL];
    int n = 0;
    unsigned you = *(const uint8_t *)(uintptr_t)(g + 0xf8 + 0x7a);
    for (int id = 0; id < POOL; id++) {   // squad mates online, not more than 20 levels above you
        const char *name;
        int div;
        if (sim_roster_member(id, &name, &div) && sim_roster_is_online(id) && sim_build_level(id) <= (int)you + 20) ids[n++] = id;
    }
    if (!n || !you) return;
    rng ^= (uint64_t)now * 0x9E3779B97F4A7C15ull;
    int who = ids[next_rand() % (uint64_t)n];
    const char *name;
    int div;
    sim_roster_member(who, &name, &div);
    uint32_t clc = 1 + (uint32_t)(next_rand() % 300), credits = you * 100;
    Cpu saved = *c;   // rt_call leaves caller-saved registers changed
    uint32_t out = 0;
    rt_call(c, m->base + ITEM_ADD_FN, 3, (uint64_t)ITEM_COLLECTIBLE, (uint64_t)clc, (uint64_t)(uintptr_t)&out);
    *c = saved;
    uint32_t funds;
    memcpy(&funds, (const void *)(uintptr_t)(g + 0x1b5cc), 4);
    funds = funds > 999999999u - credits ? 999999999u : funds + credits;
    memcpy((void *)(uintptr_t)(g + 0x1b5cc), &funds, 4);
    times++;
    if (nhist == KEEP) memmove(hist, hist + 1, sizeof hist - sizeof *hist), nhist--;
    hist[nhist++] = (Scouting){now, who, clc, credits};
    side_save();
    char line[200], said[160];   // the card: their name and portrait over the line (sim_online.c notices)
    if (!sim_chat_scout_thanks(name, credits, NULL, 0, said, sizeof said))   // their own thanks, in their voice (sim_chat.c)
        snprintf(said, sizeof said, "Thanks for the help out there! Sent you %u credits and a little something.", credits);
    snprintf(line, sizeof line, "%s\n%s", name, said);
    sim_notice_queue_from(NOTICE_AVATAR_SCOUTED, line, who);   // the game's "Avatar Scouted" title
    rt_log("sim scout owner: %s scouted your avatar (%llu times now): %u credits, collectible %u", name,
           (unsigned long long)times, credits, clc);
}
