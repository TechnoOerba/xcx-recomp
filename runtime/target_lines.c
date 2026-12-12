// Target lines (XCX_TARGET_LINES, the Game tab's row): off | on_you | enemies | all. While the party fights, an arc
// from each fighter to its current target, colored by side, so a crowded fight reads at a glance; on_you shows only
// the enemies whose target is the character the player controls (or their Skell), enemies every enemy's arc and none
// of the party's (the party's short arcs beside their target can read as busy). This file picks the arcs from the
// fighters battle_actors.c reads; ui/menu.cpp draws them (target_lines_draw) with the scene camera from
// scene_camera.c. No game code is called; off reads nothing. XCX DE 2.0.0 only.
#include "battle_actors.h"
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "target_lines.h"
#include <string.h>

#define MAIN 0x7000000000ull

int rt_target_lines_available(void) { return battle_actors_available(); }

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

// Whether the arcs may show now: the setting is on and the player's own character fights (a few reads, so the overlay
// can ask every frame whether to draw at all: ui/menu.cpp target_lines_live).
int rt_target_lines_live(void) { return rt_target_lines_mode() && battle_actor_fights(battle_actor_leader()); }

// The arcs to draw now: party and enemies in this fight with a target that is in it too (mode 3), only the enemies
// (mode 2), or only enemies whose target is the leader (mode 1). Returns the count (at most max); 0 outside fights,
// with the setting off, or while a cutscene or movie plays. Overlay thread only (the fighters are kept).
int rt_target_lines(int mode, RtTargetLine *out, int max) {
    // Finding the fighters reads every loaded actor (about 45 near a fight: about 47 us), so it runs every WALK_NS and
    // the frames between read only the ones found. A fighter that joins shows from the next walk, inside the arc's
    // 500 ms draw-on.
    const uint64_t WALK_NS = 250000000ull;
    enum { MAXF = 96 };
    static BattleActor f[MAXF];
    static int nf, told_full;
    static uint64_t walk_ns;
    if (mode <= 0 || max <= 0) return 0;
    if (movie_playing()) return 0;
    uint32_t event = 0;   // the game's event state: 2 or more while a cutscene plays (frame_rate.c xcx_cutscene)
    if (plat_mem_read(MAIN + 0x1fefaf4, &event, 4) && event >= 2) return 0;
    // the lines are battle HUD: only while the player's own character fights (a few reads outside fights)
    const uint64_t leader = battle_actor_leader(), now = plat_now_ns();
    if (!battle_actor_fights(leader)) return nf = 0, 0;
    if (!nf || now - walk_ns >= WALK_NS) nf = battle_actors(f, MAXF, 1), walk_ns = now;
    else nf = battle_actors_refresh(f, nf);
    if (nf == MAXF && !told_full)
        told_full = 1, rt_log("target lines: %d fighters at once, the most it keeps; any more get no arc", MAXF);
    int n = 0;
    for (int i = 0; i < nf && n < max; i++) {
        if (!f[i].target) continue;
        int j = 0;
        while (j < nf && f[j].handle != f[i].target) j++;
        if (j == nf || j == i) continue;   // the target is not in this fight (or is itself)
        int enemy = f[i].side == ACTOR_ENEMY, on_you = enemy && f[j].act == leader;
        if ((mode == 1 && !on_you) || (mode == 2 && !enemy)) continue;
        RtTargetLine *l = &out[n++];
        memcpy(l->from, f[i].pos, sizeof l->from), memcpy(l->to, f[j].pos, sizeof l->to);
        l->from_skell = f[i].side == ACTOR_SKELL, l->to_skell = f[j].side == ACTOR_SKELL;
        l->kind = on_you ? RT_TL_ON_YOU : enemy ? RT_TL_ENEMY : RT_TL_PARTY;
        l->from_id = f[i].handle, l->to_id = f[j].handle;
    }
    return n;
}
