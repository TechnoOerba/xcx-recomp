// Simulated online: the scout registry. Online, BLADE Scouting listed every registered avatar, most of them from players who were not playing
// then; their registrations stayed as they were until those players registered again. The registry is that part of
// the world: frozen avatars, searched by the Scout Console together with the 512 squad BLADEs (sim_roster.c), but
// never in squads, chat, rankings or a Nemesis fight. It holds plain avatars at every level and class, the frozen
// low-level alts of players who gave up early, and the specialists players hunted for (EXP Up farmers, Bonjelium
// givers, treasure hunters, time-attack builds).
//
// Data: tools/data/sim-online/registry.txt (embedded; generated from our design data)
// and the [registry <key>] sections of turned-on content packs (sim_cast.c lists the packs; a pack's
// entry with a key the registry has replaces it, a new key adds one). Fields: name, level (1-99), class (#row,
// CHR_ClassInfo 1-16), body (female/male), division (1-8, the row's icon), gear (usual / starter / endgame),
// augments (none, light T, steady T, geared T, full T, exp, exp-treasure, treasure T, tank T, healer T: a kit and
// its tier 1-20, sim_registry_augments), reward (none, or precious N: the precious resource at scout rank 3; else
// rolled from the key), hint (exp_farmer, bonjelium, treasure, timeattack, lowlevel: the chat engine's tips).
//
// Ids: registry entry i is BLADE id SIM_REGISTRY_BASE + i, after the pool's; the built-in entries keep their file
// order, packs' new entries follow sorted by key, so turning a pack on or off moves no built-in entry (the game's
// follow list keeps our ids: sim_online.c blade_of). Everything about an entry comes from its key (looks, the
// generator's skills and arts, its reward roll): the same in every save, so players can share finds.
#include "cfg.h"
#include "host.h"
#include "sim_cast.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
static const char builtin_registry[] = {
#embed "../tools/data/sim-online/registry.txt"
    , 0
};
#pragma clang diagnostic pop

enum { REG_MAX = 1024, KEY_CAP = 72, NAME_CAP = 16 };
enum { KIT_NONE, KIT_LIGHT, KIT_STEADY, KIT_GEARED, KIT_FULL, KIT_EXP, KIT_EXP_TREASURE, KIT_TREASURE, KIT_TANK,
       KIT_HEALER, KIT_COUNT };
static const char *const kit_names[KIT_COUNT] = {"none", "light", "steady", "geared", "full", "exp", "exp-treasure",
                                                 "treasure", "tank", "healer"};
static const char *const hint_names[] = {"", "exp_farmer", "bonjelium", "treasure", "timeattack", "lowlevel"};

typedef struct {
    char key[KEY_CAP], name[NAME_CAP];
    uint8_t lv, cls, female, div, gear, kit, tier, hint, no_rare, rare;
} Reg;
static Reg reg[REG_MAX];
static int nreg, loaded;

static uint64_t fnv(const char *s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 0x100000001b3ull;
    return h;
}
static char *trim(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}
static int word_of(const char *v, const char *const *names, int n) {
    for (int i = 0; i < n; i++)
        if (!strcmp(v, names[i])) return i;
    return -1;
}

static void field(Reg *e, const char *k, char *v, const char *where) {
    int n = atoi(v[0] == '#' ? v + 1 : v);
    if (!strcmp(k, "name")) {
        if (*v && strlen(v) < NAME_CAP) snprintf(e->name, sizeof e->name, "%s", v);
    } else if (!strcmp(k, "level")) {
        if (n >= 1 && n <= 99) e->lv = (uint8_t)n;
    } else if (!strcmp(k, "class")) {
        if (n >= 1 && n <= 16) e->cls = (uint8_t)n;
    } else if (!strcmp(k, "body")) e->female = !strcmp(v, "female");
    else if (!strcmp(k, "division")) {
        if (n >= 1 && n <= 8) e->div = (uint8_t)n;
    } else if (!strcmp(k, "gear")) e->gear = !strcmp(v, "starter") ? 1 : !strcmp(v, "endgame") ? 2 : 0;
    else if (!strcmp(k, "augments")) {
        char *sp = strchr(v, ' ');
        if (sp) *sp++ = 0;
        int kit = word_of(v, kit_names, KIT_COUNT), t = sp ? atoi(sp) : 20;
        if (kit >= 0) e->kit = (uint8_t)kit, e->tier = (uint8_t)(t < 1 ? 1 : t > 20 ? 20 : t);
        else rt_log("sim registry: %s: no augment kit '%s' (kept)", where, v);
    } else if (!strcmp(k, "reward")) {
        if (!strcmp(v, "none")) e->no_rare = 1, e->rare = 0;
        else if (!strncmp(v, "precious ", 9) && atoi(v + 9) >= 1 && atoi(v + 9) <= 15) e->rare = (uint8_t)atoi(v + 9), e->no_rare = 0;
    } else if (!strcmp(k, "hint")) {
        int h = word_of(v, hint_names, (int)(sizeof hint_names / sizeof *hint_names));
        if (h > 0) e->hint = (uint8_t)h;
    } else rt_log("sim registry: %s: no field '%s' (skipped)", where, k);
}

// The [registry] sections of one file. pack: NULL for the built-in file.
static void parse(const char *src, const char *pack) {
    size_t len = strlen(src);
    char *text = malloc(len + 1);
    if (!text) return;
    memcpy(text, src, len + 1);
    Reg *cur = NULL;
    char where[96];
    for (char *s = text, *next; s && *s; s = next) {
        next = strchr(s, '\n');
        if (next) *next++ = 0;
        char *l = trim(s);
        if (!*l || *l == '#') continue;
        if (*l == '[') {
            cur = NULL;
            char *close = strchr(l, ']');
            if (!close) continue;
            *close = 0;
            char *kind = trim(l + 1), *key = strchr(kind, ' ');
            if (!key || strcmp((*key++ = 0, kind), "registry")) continue;
            key = trim(key);
            char full[KEY_CAP];
            snprintf(full, sizeof full, "%s%s%s", pack ? pack : "", pack ? "." : "", key);
            for (int i = 0; i < nreg && !cur; i++)
                if (!strcmp(reg[i].key, key) || !strcmp(reg[i].key, full)) cur = &reg[i];   // a pack replaces it
            if (!cur && nreg < REG_MAX) {
                cur = &reg[nreg++];
                memset(cur, 0, sizeof *cur);
                snprintf(cur->key, sizeof cur->key, "%s", full);
                cur->lv = 1, cur->cls = 1, cur->div = 1;
            }
            snprintf(where, sizeof where, "%s", full);
            continue;
        }
        char *colon = strchr(l, ':');
        if (!cur || !colon) continue;
        *colon = 0;
        field(cur, trim(l), trim(colon + 1), where);
    }
    free(text);
}

static void load(void) {
    if (loaded) return;
    loaded = 1;
    parse(builtin_registry, NULL);
    int builtin = nreg;
    for (int i = 0; i < sim_cast_packs(); i++)
        for (int f = 0; f < sim_cast_pack_files(i); f++) parse(sim_cast_pack_file(i, f), sim_cast_pack_id(i));
    int named = 0;
    for (int i = 0; i < nreg; i++) named += reg[i].name[0] != 0;
    rt_log("sim registry: %d avatars (%d built in, %d from packs)", named, builtin, nreg - builtin);
}

static const Reg *entry(int id) {
    load();
    int i = id - SIM_REGISTRY_BASE;
    return i >= 0 && i < nreg && reg[i].name[0] ? &reg[i] : NULL;
}

int sim_registry_count(void) { load(); return nreg; }
// The id of the entry with this key (built-in, or a pack's full key), or -1.
int sim_registry_find(const char *key) {
    load();
    for (int i = 0; key && i < nreg; i++)
        if (!strcmp(reg[i].key, key)) return SIM_REGISTRY_BASE + i;
    return -1;
}
int sim_registry_member(int id, const char **name, int *div) {
    const Reg *e = entry(id);
    if (!e) return 0;
    *name = e->name, *div = e->div;
    return 1;
}
int sim_registry_key(int id, uint64_t *key, int *sex_hint) {
    const Reg *e = entry(id);
    if (!e) return 0;
    *key = fnv(e->key) ^ 0x5C0075EEDull, *sex_hint = e->female ? 2 : 1;
    return 1;
}
// Level, class and gear for the build generator (sim_build.c), as a standout's.
int sim_registry_look(int id, SimStandoutLook *st) {
    const Reg *e = entry(id);
    if (!e) return 0;
    memset(st, 0, sizeof *st);
    st->lv = e->lv, st->cls = e->cls, st->gear = e->gear, st->female = e->female;
    return 1;
}
int sim_registry_level(int id) { const Reg *e = entry(id); return e ? e->lv : 0; }

// The scout rewards of a registry avatar (sim_scout.c): a precious resource it names, none for the frozen alts,
// else 0 here and sim_scout.c rolls one from the key. The collectible always comes from the roll.
int sim_registry_reward(int id, uint32_t *rare, int *no_rare) {
    const Reg *e = entry(id);
    if (!e) return 0;
    *rare = e->rare, *no_rare = e->no_rare;
    return 1;
}

// The chat engine's tips (its {registry.<role>} variable): a registry avatar of that role, picked once a day
// from the key, named only when a player at your level could hire it there (its level within reach of a search the
// tip is about: the farmers and givers from Lv 50, the low-level ones always). 1 and the name, or 0.
int sim_scout_registry_hint(const char *role, char *out, int cap) {
    load();
    int h = word_of(role, hint_names, (int)(sizeof hint_names / sizeof *hint_names));
    if (h <= 0 || !out || cap < 2) return 0;
    int ids[REG_MAX], n = 0;
    for (int i = 0; i < nreg; i++)
        if (reg[i].hint == h && reg[i].name[0]) ids[n++] = i;
    if (!n) return 0;
    const Reg *e = &reg[ids[(uint64_t)time(NULL) / 86400 % (uint64_t)n]];
    snprintf(out, (size_t)cap, "%s", e->name);
    return 1;
}

// ---- augments. A ground gear slot of the avatar (0x34 bytes: +0 the item's row; +0x0e.. three augment slots of four
// bytes, 0xffffffff = no slot) gets the kit's augments, rows of BTL_ItemSkill_inner (1-based; each family runs
// twenty tiers, I to XX, from its first row). Families: EXP Up 3372, Treasure Sensor 3533, physical / beam / ether
// attack up 1584 / 1604 / 1624, critical rate 1263, back attack 1744, aura duration 2432, arts recast 2532, HP
// on counters 2024, taunt counters 2064, HP on revive 3352, healing on attack 1984.
enum { AUG_EXP = 3372, AUG_TREASURE = 3533 };
static const uint16_t battle_families[] = {1584, 1604, 1624, 1263, 1744, 2432, 2532};
static const uint16_t tank_families[] = {2024, 2064, 3352};
static const uint16_t healer_families[] = {1984, 3352, 2432};
static uint64_t mixk(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull, x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
static void put_aug(uint8_t *avatar, int slot, int k, uint32_t row) {
    uint8_t *s = avatar + 0x50 + 0x34 * slot;
    if (!s[0] && !s[1]) return;   // no piece there
    memcpy(s + 0x0e + 4 * k, &row, 4);
}

// A kit on an avatar: kit, tier 1-20, key for the choices. Slots 0-1 weapons, 2-6 the ground armor.
void sim_build_kit(uint8_t *avatar, int kit, int tier, uint64_t key) {
    if (kit <= KIT_NONE || kit >= KIT_COUNT) return;
    tier = tier < 1 ? 1 : tier > 20 ? 20 : tier;
    for (int slot = 0; slot < 7; slot++) {
        int armour = slot >= 2, per;
        uint64_t x = mixk(key ^ (uint64_t)slot * 0x100);
        switch (kit) {
        case KIT_LIGHT: per = x % 2 ? 1 : 0; break;
        case KIT_STEADY: per = 1; break;
        case KIT_GEARED: per = 2 + (int)(x % 2); break;
        default: per = 3; break;
        }
        for (int k = 0; k < per; k++) {
            uint64_t y = mixk(x + (uint64_t)k);
            uint32_t row;
            if ((kit == KIT_EXP || kit == KIT_EXP_TREASURE) && armour) row = AUG_EXP + 19;
            else if (kit == KIT_EXP_TREASURE && !armour) row = AUG_TREASURE + 19;
            else if (kit == KIT_TREASURE && armour) row = AUG_TREASURE + (uint32_t)tier - 1;
            else if (kit == KIT_TANK) row = tank_families[y % 3] + (uint32_t)tier - 1;
            else if (kit == KIT_HEALER) row = healer_families[y % 3] + (uint32_t)tier - 1;
            else {
                int t = tier - (int)(y >> 8) % 3;   // a little spread below the kit's tier
                row = battle_families[y % (sizeof battle_families / sizeof *battle_families)] + (uint32_t)(t < 1 ? 1 : t) - 1;
            }
            put_aug(avatar, slot, k, row);
        }
    }
}

void sim_registry_augments(int id, uint8_t *avatar) {
    const Reg *e = entry(id);
    if (e) sim_build_kit(avatar, e->kit, e->tier, fnv(e->key) ^ 0xA06ull);
}
