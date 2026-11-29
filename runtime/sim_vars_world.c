// Chat variables: the values from the game and from simulated online (sim_vars.h). Each returns 0 when there is no
// value now, which skips the line. Derived numbers (a member's kills, tyrants, days, rank, whereabouts) come from
// the member's own seed, level and time on Mira, so a member says the same number in every line and it grows between
// meetings.
#include "bdat_merge.h"
#include "cfg.h"
#include "host.h"
#include "sim_cast.h"
#include "sim_vars.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int rt_world_loaded(void);                     // romfs_mods.c
uint64_t sim_chat_away_s(int id);              // sim_chat.c
int squad_local_task_left(unsigned *counts);   // squad_local.c
void sim_vars_world_poll(void);               // sim_vars_world.c: the last enemy defeated, every second
const uint8_t *sim_bdat_table(const uint8_t *b, size_t n, uint32_t hash, size_t *len);   // sim_build.c
int sim_bdat_cell(const uint8_t *t, size_t len, unsigned r, unsigned col, uint32_t *v);
const char *sim_bdat_text(const uint8_t *tt, size_t lt, uint32_t id);

#define GAME_DATA 0x1dc1408ull    // the game data object; its avatar block at +0xf8 (sim_online.c pack_avatar)
#define CLOCK 0x1FEFC38ull        // the game's clock: +0x30 f32 = hour * 1800 + minute * 30
#define REGION_PTR 0x1df5968ull   // the current region: *(this) + 0xb0 (mod_state.c)

// The last tyrant you defeated and when ({yourlast}, kept half an hour; sim_vars_world_poll below sets it).
enum { LAST_KILL_S = 30 * 60 };
static char last_notable[96];
static uint64_t last_notable_at;

static uint64_t mix(uint64_t x) {   // splitmix64
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
static double unit(uint64_t x) { return (double)(mix(x) >> 11) / 9007199254740992.0; }   // 0..1

static const uint8_t *avatar(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m && rt_world_loaded() ? *(const uint64_t *)(uintptr_t)(m->base + GAME_DATA) : 0;
    return g ? (const uint8_t *)(uintptr_t)(g + 0xf8) : NULL;
}

// Your name: the avatar block starts with it (UTF-8, at most 0x40 bytes); anything unprintable is no name.
static int your_name(char *out, size_t cap) {
    const uint8_t *a = avatar();
    if (!a || !a[0]) return 0;
    size_t n = 0;
    while (n < 0x40 && a[n]) {
        if (a[n] < 0x20) return 0;
        n++;
    }
    if (n == 0x40) return 0;
    snprintf(out, cap, "%.*s", (int)n, (const char *)a);
    static int logged;
    if (!logged) logged = 1, rt_log("sim vars: your name \"%s\"", out);
    return 1;
}

// The region you are in, in our own words (the continents' names as the game shows them; player knowledge): the game's
// region ids (FLD_FieldNameList rows; enemies-and-spawns.md: zone 1501 Primordia = 2, 1601 = 4, ...).
static int region_id(void) {
    const RtLoaded *m = ldr_module(0);
    if (!m || !rt_world_loaded()) return -1;
    uint64_t r = *(const uint64_t *)(uintptr_t)(m->base + REGION_PTR);
    return r ? (int)*(const uint32_t *)(uintptr_t)(r + 0xb0) : -1;
}
static const char *region_name(int id) {
    switch (id) {
    case 1: return "New Los Angeles";
    case 2: return "Primordia";
    case 4: return "Noctilum";
    case 5: return "Oblivia";
    case 6: return "Sylvalum";
    case 7: return "Cauldros";
    default: return NULL;
    }
}
static int area(char *out, size_t cap) {
    int id = region_id();
    static int logged = -2;
    if (id != logged) logged = id, rt_log("sim vars: region %d (%s)", id, region_name(id) ? region_name(id) : "no name");
    const char *n = region_name(id);
    return n ? snprintf(out, cap, "%s", n), 1 : 0;
}

static int mira_hour(double *h) {
    const RtLoaded *m = ldr_module(0);
    if (!m || !rt_world_loaded()) return 0;
    float f = *(const float *)(uintptr_t)(m->base + CLOCK + 0x30);
    if (!(f >= 0 && f < 24 * 1800.0f)) return 0;
    *h = f / 1800.0;
    return 1;
}

// ---- a squad mate's own numbers, derived

static uint64_t seed_of(int who) {
    const char *name;
    int div;
    if (!sim_roster_member(who, &name, &div)) return 0;
    uint64_t h = 1469598103934665603ull;
    for (const char *p = name; *p; p++) h = (h ^ (uint8_t)*p) * 1099511628211ull;
    return h ^ (uint64_t)who << 40;
}
// Days on Mira: how far their level says they've played (about a level and a half a day), plus a head start of their
// own, plus the real days since the roster was made, so it grows between meetings.
static double days_of(int who, int level) {
    return level * 1.5 + unit(seed_of(who) ^ 0xD4) * 25 + sim_roster_days();
}
static double kills_of(int who, int level) {
    double d = days_of(who, level);
    return (level * level * 1.1 + d * 30) * (0.7 + 0.6 * unit(seed_of(who) ^ 0x4B));
}
static double tyrants_of(int who, int level) {
    if (level < 15) return floor(level / 5.0);
    return floor(kills_of(who, level) / (90 + 60 * unit(seed_of(who) ^ 0x7A)));
}
static int rank_of(int who, int level) {   // their rank in their division: grows with time on Mira, 1..10
    int r = 1 + (int)(days_of(who, level) / 12 + unit(seed_of(who) ^ 0x2C) * 2);
    return r > 10 ? 10 : r;
}

// Where they say they are this hour: a continent that fits their level, never yours (they'd be with you);
// Pathfinders keep to the wilds. The same answer for anyone who asks that hour.
static int where_of(int who, int level, char *out, size_t cap) {
    static const struct { int id, from; } by_level[] = {{1, 1}, {2, 1}, {4, 10}, {5, 20}, {6, 35}, {7, 45}};
    const char *name;
    int div, mine = region_id(), c[8], n = 0;
    if (!sim_roster_member(who, &name, &div)) return 0;
    for (size_t i = 0; i < sizeof by_level / sizeof *by_level; i++) {
        if (level < by_level[i].from || by_level[i].id == mine) continue;
        if (by_level[i].id == 1 && !strcmp(sim_div_name(div), "Pathfinders")) continue;
        c[n++] = by_level[i].id;
    }
    if (!n) return 0;
    uint64_t hour = (uint64_t)time(NULL) / 3600;
    return snprintf(out, cap, "%s", region_name(c[mix(seed_of(who) ^ hour) % (unsigned)n])), 1;
}

static int away_words(uint64_t s, char *out, size_t cap) {   // only a real absence: a day or more
    uint64_t d = s / 86400;
    if (!d) return 0;
    static const char *const words[] = {"", "a day", "two days", "three days", "four days", "five days", "six days"};
    if (d < 7) return snprintf(out, cap, "%s", words[d]), 1;
    if (d < 14) return snprintf(out, cap, "a week"), 1;
    if (d < 30) return snprintf(out, cap, "%llu weeks", (unsigned long long)(d / 7)), 1;
    if (d < 60) return snprintf(out, cap, "a month"), 1;
    return snprintf(out, cap, "%llu months", (unsigned long long)(d / 30)), 1;
}

// Someone in the squad now other than who (friends only, or anyone), picked by the clock.
static int squad_pick(int who, int friends, char *out, size_t cap) {
    const char *names[32];
    int divs[32], ids[32], n = sim_roster_squad(names, divs, ids, 32), c[32], m = 0;
    for (int i = 0; i < n; i++)
        if (ids[i] != who && (!friends || sim_roster_is_friend(ids[i]))) c[m++] = i;
    if (!m) return 0;
    return snprintf(out, cap, "%s", names[c[mix((uint64_t)time(NULL) ^ (uint64_t)who) % (unsigned)m]]), 1;
}

// The Scout Console's registry (sim_registry.c on the scout-console branch defines the real one): a name for a role
// ("exp_farmer", "bonjelium", "treasure", "timeattack", "lowlevel"), 0 when there is none. Without the registry no
// line naming one is said, and threads that need the console ("needs: scout", sim_chat.c) stay off.
__attribute__((weak)) int sim_scout_registry_hint(const char *role, char *out, int cap) {
    (void)role, (void)out, (void)cap;
    return 0;
}

int sim_vars_world(const char *v, int who, char *out, size_t cap, double *num) {
    if (!strncmp(v, "registry.", 9)) return sim_scout_registry_hint(v + 9, out, (int)cap) ? 1 : 0;
    const uint8_t *a = avatar();
    // you
    if (!strcmp(v, "you")) return your_name(out, cap);
    if (!strcmp(v, "yourdiv")) {
        int d = sim_roster_own_division();
        return d >= 0 ? snprintf(out, cap, "%s", sim_div_name(d)), 1 : 0;
    }
    if (!strcmp(v, "yourlevel")) return a && a[0x7a] ? (*num = a[0x7a], 2) : 0;
    if (!strcmp(v, "yourclass")) {
        const char *c = a ? sim_build_class_text(a[0x2f0]) : "";
        return *c ? snprintf(out, cap, "%s", c), 1 : 0;
    }
    if (!strcmp(v, "yourrank")) {
        int d = sim_roster_own_division();
        return d >= 0 ? (*num = sim_div_rank(d), 2) : 0;
    }
    if (!strcmp(v, "area")) return area(out, cap);
    if (!strcmp(v, "daytime")) {
        double h;
        if (!mira_hour(&h)) return 0;
        return snprintf(out, cap, "%s", h >= 5 && h < 12 ? "morning" : h >= 12 && h < 17 ? "afternoon" : h >= 17 && h < 21 ? "evening" : "night"), 1;
    }
    if (!strcmp(v, "yourlast"))   // the last tyrant you defeated, for half an hour
        return *last_notable && (uint64_t)time(NULL) < last_notable_at + LAST_KILL_S ? snprintf(out, cap, "%s", last_notable), 1 : 0;
    if (!strcmp(v, "weather") || !strcmp(v, "task") || !strcmp(v, "nemesis")) return 0;   // not read yet
    // the squad
    if (!strcmp(v, "friend")) return squad_pick(who, 1, out, cap);
    if (!strcmp(v, "other")) return squad_pick(who, 0, out, cap);
    if (!strcmp(v, "online")) {
        const char *names[32];
        int divs[32], ids[32], n = sim_roster_squad(names, divs, ids, 32);
        return n ? (*num = n + 1, 2) : 0;   // and you
    }
    if (!strcmp(v, "topdiv")) {
        for (int d = 0; d < 8; d++)
            if (sim_div_place(d) == 1) return snprintf(out, cap, "%s", sim_div_name(d)), 1;
        return 0;
    }
    if (!strcmp(v, "nemesisrp") || !strcmp(v, "attempts")) {
        int rp, att;
        if (!sim_nemesis_status(&rp, &att)) return 0;
        if (v[0] == 'a') return *num = att, 2;
        return snprintf(out, cap, "%d%%", rp), 3;
    }
    if (!strcmp(v, "taskleft")) {
        unsigned left;
        return squad_local_task_left(&left) ? (*num = left, 2) : 0;
    }
    // the speaker (or, for "their.", the one a reply answers)
    const char *name;
    int div;
    if (who < 0 || !sim_roster_member(who, &name, &div)) return 0;
    int level = sim_build_level(who);
    if (!strcmp(v, "name")) return snprintf(out, cap, "%s", name), 1;
    if (!strcmp(v, "div")) return snprintf(out, cap, "%s", sim_div_name(div)), 1;
    if (!level) return 0;
    if (!strcmp(v, "level")) return *num = level, 2;
    if (!strcmp(v, "class")) {
        const char *c = sim_build_class_name(who);
        return *c ? snprintf(out, cap, "%s", c), 1 : 0;
    }
    if (!strcmp(v, "rank")) return *num = rank_of(who, level), 2;
    if (!strcmp(v, "days")) return *num = floor(days_of(who, level)), 2;
    if (!strcmp(v, "kills")) return *num = floor(kills_of(who, level)), 2;
    if (!strcmp(v, "tyrants")) return *num = tyrants_of(who, level), 2;
    if (!strcmp(v, "tasks")) {
        int t = sim_roster_member_tasks(who);
        return t ? (*num = t, 2) : 0;
    }
    if (!strcmp(v, "where")) return where_of(who, level, out, cap);
    if (!strcmp(v, "away")) return away_words(sim_chat_away_s(who), out, cap);
    return 0;   // melee, ranged: not read yet
}

// The last enemy you defeated: the enemy-defeated handler's site (recomp/patches-upd.txt, set sim_online) keeps its id
// at patch page +0x7f0 and a running count at +0x7f4. Read every second from the chat's poll; each new one is logged.
enum { KILL_ID_PAGE = 0x7f0, KILL_COUNT_PAGE = 0x7f4 };
// The enemy list (common.bdat, table 0x674672B0): a row per enemy, the id the
// handler gets; column 3 its name (a row of the name table 0x23786F1B in us/common_ms.bdat, plus one), column 17 the
// Named flag (a tyrant: 227 of its 277 rows carry a "Name, the Title" name). Read once from the game's own files,
// kept as a flag and a name per enemy and the name table alone.
#define H_ENEMIES 0x674672B0u
#define H_ENEMY_NAMES 0x23786F1Bu
enum { COL_NAME = 3, COL_NAMED = 17 };
static uint8_t *enemy_named, *name_table;
static uint16_t *enemy_name;
static uint32_t n_enemies;
static size_t name_len;
static int enemies_read;
static void read_enemies(void) {
    enemies_read = 1;
    const char *mount = sim_text_mount();
    char why[200] = "";
    size_t nc = 0, nm = 0, lt = 0, ln = 0;
    uint8_t *cb = mount ? bdat_game_copy(mount, "bdat/common.bdat", &nc, why, sizeof why) : NULL;
    uint8_t *mb = mount ? bdat_game_copy(mount, "bdat/us/common_ms.bdat", &nm, why, sizeof why) : NULL;
    const uint8_t *t = cb ? sim_bdat_table(cb, nc, H_ENEMIES, &lt) : NULL, *nt = mb ? sim_bdat_table(mb, nm, H_ENEMY_NAMES, &ln) : NULL;
    uint32_t rows = 0;
    if (t) memcpy(&rows, t + 12, 4);
    if (t && nt && rows && (enemy_named = calloc(rows, 1)) && (enemy_name = calloc(rows, 2)) && (name_table = malloc(ln))) {
        for (uint32_t r = 0; r < rows; r++) {
            uint32_t v = 0;
            if (sim_bdat_cell(t, lt, r, COL_NAMED, &v)) enemy_named[r] = (uint8_t)v;
            if (sim_bdat_cell(t, lt, r, COL_NAME, &v)) enemy_name[r] = (uint16_t)v;
        }
        memcpy(name_table, nt, ln), name_len = ln, n_enemies = rows;
    }
    rt_log("sim vars: enemy list: %u enemies%s%s", n_enemies, *why ? ", " : "", why);
    free(cb), free(mb);
}

static uint32_t last_kill_count;
void sim_vars_world_poll(void) {
    const uint8_t *page = rt_patch_page();
    if (!page) return;
    uint32_t id, n;
    memcpy(&id, page + KILL_ID_PAGE, 4), memcpy(&n, page + KILL_COUNT_PAGE, 4);
    if (n == last_kill_count) return;
    last_kill_count = n;
    if (!enemies_read) read_enemies();
    int named = id < n_enemies && enemy_named[id];
    const char *name = id < n_enemies && enemy_name[id] ? sim_bdat_text(name_table, name_len, enemy_name[id]) : NULL;
    rt_log("sim vars: enemy defeated: id %u (%u so far)%s%s", id, n, named ? ", a tyrant: " : "", named && name ? name : "");
    if (named && name && *name) snprintf(last_notable, sizeof last_notable, "%s", name), last_notable_at = (uint64_t)time(NULL);
}

// Who says numbers exactly: a cast's "numbers: exact" (sim_cast.c), else they round as people do.
int sim_vars_world_precise(int who) {
    const char *key = sim_roster_standout_key(who);
    int k = key ? sim_cast_find(key) : -1;
    return k >= 0 && sim_cast_table()[k].numbers_exact;
}

// Who types in lowercase: a cast's "typing: lowercase" (sim_cast.c); their filled values follow (sim_vars.c).
int sim_vars_world_lowercase(int who) {
    const char *key = sim_roster_standout_key(who);
    int k = key ? sim_cast_find(key) : -1;
    return k >= 0 && sim_cast_table()[k].typing_lower;
}
