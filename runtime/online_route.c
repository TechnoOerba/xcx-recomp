// Who serves each Online option (docs/sim-online/coop.md): the routing table simulated online and a co-op add-on
// share. The Online row (xcx.ini online_mode) picks a mode at start: Off (the game's online as shipped), Simulated
// (every option simulated online's), Co-op (the add-on serves what it registered) or Hybrid (the add-on serves what it
// registered, simulated online the rest). The mode fills a table of owners once, at start; simulated online's host
// functions ask it first (sim_online.c sim_owns), and an option that isn't theirs gets the game's offline answer, so
// the add-on's own hooks of those screens can take it.
//
// A co-op add-on says it is present with online_addon_register, before the table is filled: from its mod's load
// (main.c starts the mods, rt_mods_start, and waits for them before rt_boot) or from native code before rt_boot.
// sim_online_init (rt_boot) fills the table; a registration after that is logged and ignored. Without an add-on, Co-op
// and Hybrid run as Simulated, with a log line. Older ini files have only sim_online (0/1): an unset online_mode
// follows it. The test knob XCX_ONLINE_OWNERS (option:owner pairs, "friends:game,create:ext") overrides single
// options, for tests.
#include "cfg.h"
#include "host.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int mode_now = -1;
static unsigned char owners[OPT_COUNT];
static const char *const opt_names[OPT_COUNT] = {"connect", "quick", "friends", "create", "passcode", "members",
                                                 "social", "feed", "tasks", "nemesis", "scout"};
static const char *const own_names[] = {"game", "sim", "ext"};
static const char *const mode_names[] = {"off", "simulated", "coop", "hybrid"};

// The options simulated online answers in this build. An option not listed stays the game's in every mode (its host
// functions give the game's offline answers): each part of simulated online lists the options it serves, so a build
// with only some parts never routes an option to code that isn't there. Here every part is in.
static const unsigned char answered[OPT_COUNT] = {
    [OPT_CONNECT] = 1, [OPT_QUICK] = 1, [OPT_FRIENDS] = 1, [OPT_CREATE] = 1, [OPT_PASSCODE] = 1, [OPT_MEMBERS] = 1,
    [OPT_SOCIAL] = 1, [OPT_FEED] = 1, [OPT_TASKS] = 1, [OPT_NEMESIS] = 1, [OPT_SCOUT] = 1,
};

// The co-op add-on, as registered: a copy, with the fields the add-on's struct didn't have left zero.
static OnlineAddon addon;
static int addon_on;

int online_addon_register(const OnlineAddon *a) {
    if (!a || a->size < offsetof(OnlineAddon, options) + sizeof a->options) {
        rt_log("online: an add-on registration without its options (size %u) was ignored", a ? a->size : 0u);
        return 0;
    }
    const char *nm = a->size >= offsetof(OnlineAddon, name) + sizeof a->name && a->name ? a->name : "an add-on";
    if (mode_now >= 0) {
        rt_log("online: %s registered after the Online mode applied: ignored (register before the game starts)", nm);
        return 0;
    }
    if (addon_on) {
        rt_log("online: %s registered while %s is: ignored (one add-on at a time)", nm, addon.name ? addon.name : "an add-on");
        return 0;
    }
    memset(&addon, 0, sizeof addon);
    memcpy(&addon, a, a->size < sizeof addon ? a->size : sizeof addon);
    addon.size = sizeof addon;
    unsigned all = (1u << OPT_COUNT) - 1;
    if (addon.options & ~all) rt_log("online: %s named options this build doesn't have (%#x): left out", nm, addon.options & ~all);
    addon.options &= all;
    addon_on = 1;
    char line[200];
    size_t n = (size_t)snprintf(line, sizeof line, "online: add-on %s registered, serving", nm);
    for (int o = 0; o < OPT_COUNT && n < sizeof line; o++)
        if (addon.options & 1u << o) n += (size_t)snprintf(line + n, sizeof line - n, " %s", opt_names[o]);
    rt_log("%s%s", line, addon.options ? "" : " nothing");
    return 1;
}

const OnlineAddon *online_addon(void) { return addon_on ? &addon : NULL; }
int online_coop_available(void) { return addon_on; }

int online_route_apply(int sim_default) {
    const char *m = cfg_get("XCX_ONLINE_MODE");
    int mode = -1;
    for (int i = 0; m && *m && i < 4; i++)
        if (!strcmp(m, mode_names[i])) mode = i;
    if (mode < 0) mode = sim_default ? ONLINE_SIMULATED : ONLINE_OFF;   // an older ini's sim_online
    if ((mode == ONLINE_COOP || mode == ONLINE_HYBRID) && !online_coop_available()) {
        rt_log("sim online: online mode %s needs the co-op add-on, which is not present: simulated", mode_names[mode]);
        mode = ONLINE_SIMULATED;
    }
    mode_now = mode;
    // Co-op: the add-on's options are its own, the rest the game's (the add-on's hooks show the offline note on a card
    // it hasn't built). Hybrid: the add-on's options are its own, the rest simulated online's.
    for (int o = 0; o < OPT_COUNT; o++) {
        int ext = (mode == ONLINE_COOP || mode == ONLINE_HYBRID) && addon_on && (addon.options & 1u << o);
        owners[o] = ext ? OWN_EXT : mode == ONLINE_SIMULATED || mode == ONLINE_HYBRID ? OWN_SIM : OWN_GAME;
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
    for (int o = 0; o < OPT_COUNT; o++)
        if (owners[o] == OWN_SIM && !answered[o]) owners[o] = OWN_GAME;
    int any = 0;
    for (int o = 0; o < OPT_COUNT; o++) any |= owners[o] == OWN_SIM;
    char line[256];
    size_t n = (size_t)snprintf(line, sizeof line, "sim online: online mode %s:", mode_names[mode]);
    for (int o = 0; o < OPT_COUNT && n < sizeof line; o++)
        n += (size_t)snprintf(line + n, sizeof line - n, " %s=%s", opt_names[o], own_names[owners[o]]);
    rt_log("%s", line);
    return any;
}

int online_mode(void) { return mode_now < 0 ? ONLINE_OFF : mode_now; }
int online_owner(int opt) { return mode_now < 0 || opt < 0 || opt >= OPT_COUNT ? OWN_GAME : owners[opt]; }
