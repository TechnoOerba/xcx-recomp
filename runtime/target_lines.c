// Target lines (XCX_TARGET_LINES, the Game tab's row): off | on_you | enemies | all. While the party fights, an arc
// from each fighter to its current target, colored by side, so a crowded fight reads at a glance; on_you shows only
// the enemies whose target is the character the player controls (or their Skell), enemies every enemy's arc and none
// of the party's (the party's short arcs beside their target can read as busy). This file reads the fighters;
// ui/menu.cpp draws the arcs (target_lines_draw) with the scene camera from scene_camera.c. Plain memory reads, no game
// code is called; off reads nothing. XCX DE 2.0.0 only (the addresses below).
//
// The game's actor registry is the static object at [main+0x1d557a8] (main+0x1f5750 collects its handles for the
// battle AI's natives, GetEnemyNumInBattle main+0x3d3750 among them): 32 group pointers from +0x70, a group's kind
// mask at +0x84 (one bit, 1 << its index: 0x04 party members on foot, 0x10 Skells, 0x20 enemies) and its actor
// handles in a ring list at +0x20 (a sentinel node; a node's next at +0, the handle at +0x10). A handle resolves
// through the handle table at [main+0x1d55130] as main+0x1a2dc does (index = handle >> 19, 0x18 bytes an entry from
// +0x10: the object, then the serial handle & 0x7ffff at +0x20; a handle with bit 31 set takes 12 index bits and the
// table's second block, 0x1a028 bytes in). An actor's position is at +0x50; its current target is the handle at
// +0x138 (main+0x4e13c, which the AI's target natives use; 0 = none); bit 5 of the halfword at +0xb6 is set while it
// is in a fight. Measured in game on a suid fight.
// The leader: the party's slot 0 at [main+0x1d55110], the actor handle at +0x10, or +0xc when +0x16 is set
// (runtime/dev_warp.c player()).
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "target_lines.h"
#include <string.h>

extern const char rt_game_name[];

#define MAIN 0x7000000000ull
#define REGISTRY_GOT 0x1d557a8u
#define HANDLES_GOT 0x1d55130u
#define PARTY_GOT 0x1d55110u
#define GROUPS 32
#define GROUP_PARTY 0x04u
#define GROUP_SKELL 0x10u
#define GROUP_ENEMY 0x20u
#define PER_GROUP 512       // a group's ring is walked this far at most (a torn list mid-change cannot loop)

static int rd(uint64_t a, void *out, uint64_t n) { return a && a < RT_ADDRESS_LIMIT && plat_mem_read(a, out, n); }
static uint64_t rd64(uint64_t a) {
    uint64_t v = 0;
    return rd(a, &v, 8) ? v : 0;
}
static uint32_t rd32(uint64_t a) {
    uint32_t v = 0;
    return rd(a, &v, 4) ? v : 0;
}

// Each read below is a system call (about 0.25 us on Windows), so a frame reads whole blocks: the entry's object and
// serial in one read, an actor's position, flags and target in one, a ring node's next and handle in one.
static uint64_t actor_of(uint64_t table, uint32_t h) {
    if (!table || !(h & 0x7ffffu)) return 0;
    uint64_t e = h & 0x80000000u ? table + 0x1a028 + (uint64_t)((h >> 19) & 0xfff) * 0x18
                                 : table + (uint64_t)(h >> 19) * 0x18;
    struct { uint64_t obj; uint32_t pad[2], serial; } en;   // entry +0x10: the object, +0x20: the serial
    return rd(e + 0x10, &en, 0x14) && en.serial == (h & 0x7ffffu) ? en.obj : 0;
}

int rt_target_lines_available(void) { return !strcmp(rt_game_name, "2.0.0"); }

// 0 off, 1 on_you, 2 enemies, 3 all; the setting is read again only when the settings change
int rt_target_lines_mode(void) {
    static unsigned ver = ~0u;
    static int mode;
    if (cfg_version() != ver) {
        ver = cfg_version();
        const char *v = cfg_value("XCX_TARGET_LINES");
        mode = !rt_target_lines_available() ? 0
               : !strcmp(v, "all")          ? 3
               : !strcmp(v, "enemies")      ? 2
               : !strcmp(v, "on_you")       ? 1
                                            : 0;
    }
    return mode;
}

typedef struct { uint64_t act; uint32_t group; float pos[3]; int fighting; uint32_t target; } Fighter;

// The actor's +0x50..+0x13c in one read: the position at +0x50, the flags at +0xb6 (bit 5: in a fight), the target
// handle at +0x138.
static int fighter_read(uint64_t act, uint32_t group, Fighter *f) {
    uint8_t b[0xec];
    if (!rd(act + 0x50, b, sizeof b)) return 0;
    uint16_t fl;
    memcpy(f->pos, b, 12), memcpy(&fl, b + 0x66, 2), memcpy(&f->target, b + 0xe8, 4);
    f->act = act, f->group = group, f->fighting = (fl >> 5) & 1;
    return f->pos[0] == f->pos[0] && f->pos[1] == f->pos[1] && f->pos[2] == f->pos[2];   // not NaN
}

// Whether the arcs may show now: the setting is on and the player's own character fights (one actor read, so the
// overlay can ask every frame whether to draw at all: ui/menu.cpp target_lines_live).
int rt_target_lines_live(void) {
    if (!rt_target_lines_mode()) return 0;
    uint64_t table = rd64(MAIN + HANDLES_GOT), party = rd64(MAIN + PARTY_GOT);
    if (!table || !party) return 0;
    uint8_t alt = 0;
    rd(party + 0x16, &alt, 1);
    uint64_t leader = actor_of(table, rd32(party + (alt ? 0xc : 0x10)));
    uint16_t fl = 0;
    return leader && rd(leader + 0xb6, &fl, 2) && ((fl >> 5) & 1);
}

// The fighters the last full walk of the registry found: their handles and groups. A full walk reads every loaded
// actor (about 45 near a fight, 3 reads each: about 47 us), so it runs every WALK_NS; the frames between read only
// these (2 reads each, and 1 for each one's target). A fighter that joins shows from the next walk, inside the arc's
// 500 ms draw-on.
#define WALK_NS 250000000ull
enum { MAXF = 96 };
static struct { uint32_t handle, group; } FL[MAXF];
static int nfl;
static uint64_t walk_ns;

static int walk(uint64_t reg, uint64_t table, Fighter *f) {
    static int told_ring, told_full;
    int nf = 0;
    uint64_t grps[GROUPS];
    if (!rd(reg + 0x70, grps, sizeof grps)) return 0;
    for (int g = 0; g < GROUPS && nf < MAXF; g++) {
        uint32_t mask = grps[g] ? rd32(grps[g] + 0x84) : 0;
        if (!(mask & (GROUP_PARTY | GROUP_SKELL | GROUP_ENEMY))) continue;
        uint64_t head = rd64(grps[g] + 0x20);
        int k = 0;
        struct { uint64_t next, pad; uint32_t handle; } node;   // +0: the next node, +0x10: the handle
        for (uint64_t nd = head ? rd64(head) : 0; nd && nd != head && k < PER_GROUP && nf < MAXF; nd = node.next, k++) {
            if (!rd(nd, &node, 0x14)) break;
            uint64_t act = actor_of(table, node.handle);
            if (act && fighter_read(act, mask, &f[nf]) && f[nf].fighting)
                FL[nf].handle = node.handle, FL[nf].group = mask, nf++;
        }
        if (k == PER_GROUP && !told_ring)
            told_ring = 1,
            rt_log("target lines: a group's list reached %d actors; any past them get no arc", PER_GROUP);
        if (nf == MAXF && !told_full)
            told_full = 1, rt_log("target lines: %d fighters at once, the most it keeps; any more get no arc", MAXF);
    }
    return nf;
}

// The arcs to draw now: party and enemies in this fight with a target that is in it too (mode 3), only the enemies
// (mode 2), or only enemies whose target is the leader (mode 1). Returns the count (at most max); 0 outside fights,
// with the setting off, or while a cutscene or movie plays. Overlay thread only (the walk's list is static).
int rt_target_lines(int mode, RtTargetLine *out, int max) {
    if (mode <= 0 || max <= 0) return 0;
    if (movie_playing()) return 0;
    uint32_t event = 0;   // the game's event state: 2 or more while a cutscene plays (frame_rate.c xcx_cutscene)
    if (rd(MAIN + 0x1fefaf4, &event, 4) && event >= 2) return 0;
    uint64_t reg = rd64(MAIN + REGISTRY_GOT), table = rd64(MAIN + HANDLES_GOT), party = rd64(MAIN + PARTY_GOT);
    if (!reg || !table || !party) return 0;
    uint8_t alt = 0;
    rd(party + 0x16, &alt, 1);
    uint64_t leader = actor_of(table, rd32(party + (alt ? 0xc : 0x10)));
    Fighter f[MAXF];
    // the lines are battle HUD: only while the player's own character fights (a few reads outside fights)
    if (!leader || !fighter_read(leader, GROUP_PARTY, &f[0]) || !f[0].fighting) return nfl = 0, 0;
    int nf = 0;
    const uint64_t now = plat_now_ns();
    if (!nfl || now - walk_ns >= WALK_NS) nfl = nf = walk(reg, table, f), walk_ns = now;
    else
        for (int i = 0; i < nfl; i++) {   // between walks: the fighters found, still fighting
            uint64_t act = actor_of(table, FL[i].handle);
            if (act && fighter_read(act, FL[i].group, &f[nf]) && f[nf].fighting) nf++;
        }
    int n = 0;
    for (int i = 0; i < nf && n < max; i++) {
        if (!f[i].target) continue;
        uint64_t t = actor_of(table, f[i].target);
        int j = 0;
        while (j < nf && f[j].act != t) j++;
        if (j == nf || j == i) continue;   // the target is not in this fight (or is itself)
        int enemy = (f[i].group & GROUP_ENEMY) != 0, on_you = enemy && t == leader;
        if ((mode == 1 && !on_you) || (mode == 2 && !enemy)) continue;
        RtTargetLine *l = &out[n++];
        memcpy(l->from, f[i].pos, sizeof l->from), memcpy(l->to, f[j].pos, sizeof l->to);
        l->from_skell = (f[i].group & GROUP_SKELL) != 0, l->to_skell = (f[j].group & GROUP_SKELL) != 0;
        l->kind = on_you ? RT_TL_ON_YOU : enemy ? RT_TL_ENEMY : RT_TL_PARTY;
        l->id = (uint32_t)(f[i].act >> 4) ^ (uint32_t)(t << 7);
    }
    return n;
}
