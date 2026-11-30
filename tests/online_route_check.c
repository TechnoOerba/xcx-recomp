// Host check of runtime/online_route.c (the Online options' routing table and the co-op add-on registration): a fake
// add-on registers, and each Online mode routes its options. Run by tests/online_route_test.py. No game files.
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/online_route.c"

// ---- stubs for what online_route.c reaches
static const char *mode_setting, *owners_setting;
const char *cfg_get(const char *key) {
    if (!strcmp(key, "XCX_ONLINE_MODE")) return mode_setting;
    if (!strcmp(key, "XCX_ONLINE_OWNERS")) return owners_setting;
    return NULL;
}
static char last_log[512];
void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_log, sizeof last_log, fmt, ap);
    va_end(ap);
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s (log: %s)\n", __FILE__, __LINE__, #c, last_log); fails++; } } while (0)

static void reset(const char *mode) {   // a fresh start: no add-on, the table not filled
    mode_now = -1, addon_on = 0;
    memset(&addon, 0, sizeof addon);
    mode_setting = mode, owners_setting = NULL;
}

static int fake_create(char *passcode, int passcode_cap) { snprintf(passcode, (size_t)passcode_cap, "ABC123"); return 1; }
static int fake_join(const char *passcode) { return !strcmp(passcode, "ABC123"); }
static int fake_friends(void) { return 1; }
static int left;
static void fake_leave(void) { left++; }

static const unsigned PRIVATE = 1u << OPT_FRIENDS | 1u << OPT_CREATE | 1u << OPT_PASSCODE;
static OnlineAddon fake(void) {
    OnlineAddon a = {sizeof(OnlineAddon), "test add-on", PRIVATE, fake_create, fake_join, fake_friends, fake_leave};
    return a;
}

int main(void) {
    // No add-on: Co-op and Hybrid run as Simulated; nothing to hand out.
    reset("coop");
    CHECK(!online_coop_available() && !online_addon());
    CHECK(online_route_apply(1) == 1);
    CHECK(online_mode() == ONLINE_SIMULATED);
    for (int o = 0; o < OPT_COUNT; o++) CHECK(online_owner(o) == OWN_SIM);

    // Accepted: the copy holds every field, the handlers work through online_addon().
    reset("coop");
    OnlineAddon a = fake();
    CHECK(online_addon_register(&a) == 1);
    CHECK(online_coop_available());
    const OnlineAddon *got = online_addon();
    CHECK(got && got != &a && got->options == PRIVATE && !strcmp(got->name, "test add-on"));
    char code[8];
    CHECK(got && got->create(code, sizeof code) == 1 && got->join(code) == 1 && got->friends() == 1);
    if (got) got->leave();
    CHECK(left == 1);

    // One add-on at a time.
    OnlineAddon b = fake();
    b.name = "second";
    CHECK(online_addon_register(&b) == 0 && !strcmp(online_addon()->name, "test add-on"));

    // Co-op: what it registered is its own, the rest the game's; nothing of ours runs.
    CHECK(online_route_apply(1) == 0);
    CHECK(online_mode() == ONLINE_COOP);
    for (int o = 0; o < OPT_COUNT; o++) CHECK(online_owner(o) == (PRIVATE & 1u << o ? OWN_EXT : OWN_GAME));

    // Late: once the table is filled, a registration is logged and ignored.
    reset("coop");
    CHECK(online_route_apply(1) == 1 && online_mode() == ONLINE_SIMULATED);   // no add-on yet: Simulated
    a = fake();
    CHECK(online_addon_register(&a) == 0 && !online_coop_available() && strstr(last_log, "after the Online mode"));
    CHECK(online_mode() == ONLINE_SIMULATED);

    // Hybrid: what it registered is its own, the rest ours. Only what it registered goes to it.
    reset("hybrid");
    a = fake();
    a.options = 1u << OPT_FRIENDS;
    CHECK(online_addon_register(&a) == 1);
    CHECK(online_route_apply(1) == 1 && online_mode() == ONLINE_HYBRID);
    for (int o = 0; o < OPT_COUNT; o++) CHECK(online_owner(o) == (o == OPT_FRIENDS ? OWN_EXT : OWN_SIM));

    // Simulated and Off: a registered add-on serves nothing.
    reset("simulated");
    a = fake();
    CHECK(online_addon_register(&a) == 1 && online_route_apply(1) == 1);
    for (int o = 0; o < OPT_COUNT; o++) CHECK(online_owner(o) == OWN_SIM);
    reset("off");
    a = fake();
    CHECK(online_addon_register(&a) == 1 && online_route_apply(1) == 0);
    for (int o = 0; o < OPT_COUNT; o++) CHECK(online_owner(o) == OWN_GAME);

    // Size: an add-on built with a shorter struct (up to options) is read that far; its handlers read as NULL.
    reset("coop");
    a = fake();
    a.size = (unsigned)(offsetof(OnlineAddon, options) + sizeof a.options);
    CHECK(online_addon_register(&a) == 1);
    got = online_addon();
    CHECK(got && got->options == PRIVATE && !got->create && !got->join && !got->friends && !got->leave);
    CHECK(got && got->size == sizeof(OnlineAddon));

    // ... one without its options, or none at all, is refused.
    reset("coop");
    a = fake();
    a.size = (unsigned)offsetof(OnlineAddon, options);
    CHECK(online_addon_register(&a) == 0 && !online_coop_available());
    CHECK(online_addon_register(NULL) == 0 && !online_coop_available());

    // ... one built with a longer struct (a later version) is read up to the fields this build knows.
    reset("coop");
    struct { OnlineAddon a; void *later; } big = {fake(), &big};
    big.a.size = sizeof big;
    CHECK(online_addon_register(&big.a) == 1 && online_addon()->leave == fake_leave);

    // Options this build doesn't have are left out.
    reset("coop");
    a = fake();
    a.options = PRIVATE | 1u << 30;
    CHECK(online_addon_register(&a) == 1 && online_addon()->options == PRIVATE);

    // The test knob still overrides single options after the add-on's routing.
    reset("hybrid");
    a = fake();
    CHECK(online_addon_register(&a) == 1);
    owners_setting = "create:game";
    online_route_apply(1);
    CHECK(online_owner(OPT_CREATE) == OWN_GAME && online_owner(OPT_FRIENDS) == OWN_EXT && online_owner(OPT_QUICK) == OWN_SIM);

    // An older ini (no online_mode) follows sim_online.
    reset(NULL);
    CHECK(online_route_apply(0) == 0 && online_mode() == ONLINE_OFF);
    reset(NULL);
    CHECK(online_route_apply(1) == 1 && online_mode() == ONLINE_SIMULATED);

    if (fails) return 1;
    printf("ok: online_route.c registration and routing\n");
    return 0;
}
