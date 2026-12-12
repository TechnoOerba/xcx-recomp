// runtime/battle_actors.c and runtime/target_lines.c on a fake game memory, for tests/target_lines_test.py: the actor
// registry's walk, handles with their serials (on foot and the second block), the leader on foot and in a Skell, which
// arcs each value of the setting gives, and fighters that join, fall or change target between two walks. No game files.
#include <stdio.h>
#include "../runtime/battle_actors.c"
#include "../runtime/target_lines.c"

static int fails, checks;
#define WANT(cond, ...)                                                                                               \
    do {                                                                                                              \
        checks++;                                                                                                     \
        if (!(cond)) fails++, printf("FAIL line %d: ", __LINE__), printf(__VA_ARGS__), puts("");                      \
    } while (0)

// ---- the fake memory: one heap block; the module's few words are answered by address
enum {
    HEAP_SIZE = 0x200000, TABLE = 0x1000, REG = 0x60000, PARTY_OBJ = 0x61000, GROUP0 = 0x62000, NODES = 0x70000,
    ACTORS = 0x100000, BODIES = 0x180000,
};
#define HEAP 0x400000000ull
static uint8_t heap[HEAP_SIZE];
static uint32_t event_state;
static int reads, movie;
static uint64_t now = 1000000000ull;
static unsigned version;
static const char *setting = "off";
const char rt_game_name[] = "2.0.0";

static void w64(uint32_t o, uint64_t v) { memcpy(heap + o, &v, 8); }
static void w32(uint32_t o, uint32_t v) { memcpy(heap + o, &v, 4); }

int plat_mem_read(uint64_t a, void *out, size_t n) {
    reads++;
    uint64_t v = 0;
    if (a == MAIN + REGISTRY_GOT) v = HEAP + REG;
    else if (a == MAIN + HANDLES_GOT) v = HEAP + TABLE;
    else if (a == MAIN + PARTY_GOT) v = HEAP + PARTY_OBJ;
    else if (a == MAIN + 0x1fefaf4) v = event_state;
    else {
        if (a < HEAP || a - HEAP > HEAP_SIZE || n > HEAP_SIZE - (a - HEAP)) return 0;
        memcpy(out, heap + (a - HEAP), n);
        return 1;
    }
    memcpy(out, &v, n);
    return 1;
}
uint64_t plat_now_ns(void) { return now; }
int movie_playing(void) { return movie; }
unsigned cfg_version(void) { return version; }
const char *cfg_value(const char *name) { return !strcmp(name, "XCX_TARGET_LINES") ? setting : ""; }
void rt_log(const char *fmt, ...) { (void)fmt; }

// ---- actors: index i lives at ACTORS + i * 0x400; block: the handle table's second block (bit 31 set)
typedef struct { uint32_t h, at; } Who;
static uint32_t nact, nnode;
static uint32_t entry_of(uint32_t h) {
    return h & 0x80000000u ? TABLE + 0x1a028 + ((h >> 19) & 0xfff) * 0x18 : TABLE + (h >> 19) * 0x18;
}
static Who actor(int group, int block, float x) {
    const uint32_t i = ++nact, serial = 0x100 + i, h = (block ? 0x80000000u : 0) | i << 19 | serial;
    const uint32_t at = ACTORS + i * 0x400, node = NODES + ++nnode * 0x20;
    const uint32_t head = NODES - 0x1000 + (uint32_t)group * 0x20;
    w64(entry_of(h) + 0x10, HEAP + at), w32(entry_of(h) + 0x20, serial);
    const float p[3] = {x, 1, 2};
    memcpy(heap + at + 0x50, p, sizeof p);
    const uint32_t grp = GROUP0 + (uint32_t)group * 0x100;
    if (!*(uint64_t *)(heap + REG + 0x70 + 8 * group)) {
        w64(REG + 0x70 + 8 * (uint32_t)group, HEAP + grp), w32(grp + 0x84, 1u << group), w64(grp + 0x20, HEAP + head);
        w64(head, HEAP + head);   // empty: the sentinel names itself
    }
    uint64_t first;
    memcpy(&first, heap + head, 8);
    w64(node, first), w32(node + 0x10, h), w64(head, HEAP + node);
    return (Who){h, at};
}
// its model part and the two points of its body: the middle, height over the feet, and the top, 4 m over the middle
static void body(Who a, float height) {
    const uint32_t m = BODIES + (a.at - ACTORS);
    float p[3];
    memcpy(p, heap + a.at + 0x50, sizeof p), p[1] += height;
    w64(a.at + 0xa0, HEAP + m), w64(m + 0x1f0, HEAP + m + 0x200), memcpy(heap + m + 0x250, p, sizeof p);
    p[1] += 4, memcpy(heap + m + 0x230, p, sizeof p);
}
static void fights(Who a, int on) { heap[a.at + 0xb6] = on ? 0x20 : 0; }
static void target(Who a, uint32_t h) { w32(a.at + 0x138, h); }
static void drive(Who a, int foot) {
    heap[PARTY_OBJ + 0x16] = (uint8_t)foot, w32(PARTY_OBJ + (foot ? 0xc : 0x10), a.h);
}
static void set(const char *v) { setting = v, version++; }

static RtTargetLine L[64];
// the arcs a frame later, and after the next walk
static int arcs(void) {   // as the overlay's frame asks (ui/menu.cpp)
    now += 16000000;
    return rt_target_lines_live() ? rt_target_lines(rt_target_lines_mode(), L, 64) : 0;
}
static int arcs_walk(void) { return now += 300000000, arcs(); }
static int kinds(int n, int kind) {
    int c = 0;
    for (int i = 0; i < n; i++) c += L[i].kind == kind;
    return c;
}

int main(void) {
    const Who cross = actor(2, 0, 1), elma = actor(2, 0, 2), skell = actor(4, 1, 3);
    const Who foe = actor(5, 1, 10), foe2 = actor(5, 1, 20), idle = actor(5, 1, 30), prop = actor(7, 0, 40);
    drive(cross, 1);
    target(cross, foe.h), target(elma, foe.h), target(foe, cross.h), target(foe2, elma.h);

    reads = 0;
    WANT(rt_target_lines_mode() == 0 && !rt_target_lines_live() && reads == 0, "off read the game %d times", reads);
    set("all");
    WANT(!rt_target_lines_live() && arcs() == 0, "arcs outside a fight");

    // the player attacks from out of reach: only they fight so far
    fights(cross, 1);
    int n = arcs();
    WANT(n == 1 && L[0].from_id == cross.h && L[0].to_id == foe.h, "the first attack: %d", n);
    target(foe, 0), n = arcs();
    WANT(n == 1, "the first attack on an enemy with no target: %d", n);
    set("enemies");
    WANT(arcs() == 0, "the first attack, only enemies");
    set("all");
    target(cross, foe2.h), n = arcs();
    WANT(n == 1 && L[0].to_id == foe2.h, "the first attack goes to another enemy: %d", n);
    target(cross, elma.h);
    WANT(arcs() == 0, "a target on the player's side");
    target(cross, foe.h), target(foe, cross.h);

    fights(elma, 1), fights(foe, 1), fights(foe2, 1), fights(prop, 1), target(prop, cross.h);
    n = arcs_walk();
    WANT(rt_target_lines_live() && n == 4, "all: %d arcs", n);
    WANT(kinds(n, RT_TL_PARTY) == 2 && kinds(n, RT_TL_ENEMY) == 1 && kinds(n, RT_TL_ON_YOU) == 1, "all: kinds");
    for (int i = 0; i < n; i++)
        if (L[i].kind == RT_TL_ON_YOU)
            WANT(L[i].from[0] == 10 && L[i].to[0] == 1 && L[i].from_id == foe.h && L[i].to_id == cross.h,
                 "on you: ends");
    set("enemies"), n = arcs();
    WANT(n == 2 && !kinds(n, RT_TL_PARTY), "enemies: %d", n);
    set("on_you"), n = arcs();
    WANT(n == 1 && L[0].kind == RT_TL_ON_YOU, "on_you: %d", n);
    set("sometimes");
    WANT(rt_target_lines_mode() == 0, "an unknown word is off");
    set("all");
    WANT(rt_target_lines(3, L, 2) == 2, "max arcs");

    // between two walks: targets, deaths and gone actors are seen at once, a new fighter at the next walk
    arcs_walk();
    target(foe2, cross.h), n = arcs();
    WANT(kinds(n, RT_TL_ON_YOU) == 2, "a target change between walks");
    fights(foe2, 0), n = arcs();
    WANT(n == 3, "a fallen enemy keeps its arc: %d", n);
    fights(foe2, 1);
    WANT(arcs() == 4, "a fighter missed for one frame is back at the next");
    fights(foe2, 0);
    target(idle, cross.h), fights(idle, 1);
    WANT(arcs() == 3 && arcs_walk() == 4, "a new fighter: the next walk");
    w32(entry_of(idle.h) + 0x20, 0x777), n = arcs();   // its table slot went to another actor
    WANT(n == 3, "a stale handle still resolves: %d", n);
    target(elma, foe2.h);
    WANT(arcs() == 2, "a target outside the fight");
    target(elma, elma.h);
    WANT(arcs() == 2, "its own target");
    target(elma, foe.h);
    fights(foe, 0), n = arcs();
    WANT(n == 0 || (n == 1 && L[0].to_id != foe.h), "the player's target fell: %d", n);
    fights(cross, 0), arcs(), fights(cross, 1), n = arcs();
    WANT(n >= 1 && kinds(n, RT_TL_PARTY) >= 1, "the next fight with the same enemy: %d", n);
    // it leaves this fight too, and the player's own ends later: attacked again, it has its arc at once
    fights(elma, 0), fights(foe, 1), arcs_walk(), fights(foe, 0);
    WANT(arcs() == 0 && arcs_walk() == 0, "the target left the fight");
    fights(cross, 0), arcs(), fights(cross, 1), n = arcs();
    WANT(n == 1 && L[0].to_id == foe.h, "the same enemy attacked again: %d", n);
    // it falls while another value of the setting is on
    fights(foe, 1), set("enemies"), arcs_walk(), fights(foe, 0), arcs(), set("all");
    WANT(arcs() == 0, "a target that fell before the change to All");
    fights(elma, 1), fights(foe, 1), arcs_walk();

    // the leader in a Skell: their own actor there, the pilot's on foot out of it
    fights(cross, 0), drive(skell, 0), fights(skell, 1), target(skell, foe.h), target(foe, skell.h);
    n = arcs_walk();
    WANT(rt_target_lines_live() && n == 3 && kinds(n, RT_TL_ON_YOU) == 1, "in a Skell: %d", n);
    for (int i = 0; i < n; i++) {
        // no model part: 5 m up for a Skell, 1.2 m for anyone else
        WANT(L[i].from[1] == (L[i].from_id == skell.h ? 6.0f : 2.2f), "an end without a body point: %g", L[i].from[1]);
        WANT(L[i].to[1] == (L[i].to_id == skell.h ? 6.0f : 2.2f), "an end without a body point: %g", L[i].to[1]);
    }

    body(foe, 10), body(skell, 4.5f), n = arcs();
    WANT(n == 3, "arcs with body points: %d", n);
    for (int i = 0; i < n; i++) {
        WANT(L[i].from_id != foe.h || L[i].from[1] == 12, "a big enemy's chest: %g", L[i].from[1]);
        WANT(L[i].to_id != skell.h || L[i].to[1] == 6.5f, "a Skell's chest: %g", L[i].to[1]);
    }
    body(foe, 300), n = arcs();
    WANT(n == 3, "arcs with body points: %d", n);
    for (int i = 0; i < n; i++) WANT(L[i].from_id != foe.h || L[i].from[1] == 2.2f, "a point far from its feet");
    body(foe, 0.0f / 0.0f), n = arcs();
    for (int i = 0; i < n; i++) WANT(L[i].from_id != foe.h || L[i].from[1] == 2.2f, "a point that is no number");

    event_state = 2;
    WANT(arcs() == 0, "a cutscene");
    event_state = 0, movie = 1;
    WANT(arcs() == 0, "a movie");
    movie = 0;
    const float nan3[3] = {0.0f / 0.0f, 0, 0};
    memcpy(heap + elma.at + 0x50, nan3, sizeof nan3);
    WANT(arcs_walk() == 2, "a position that is no number");
    fights(skell, 0);
    WANT(arcs() == 0 && !rt_target_lines_live(), "the fight is over");

    // a list that never comes back to its head ends at the cap
    BattleActor all[16];
    WANT(battle_actors(all, 16, 0) == 4 && battle_actors(all, 3, 0) == 3, "the walk: four readable, then its maximum");
    const uint32_t last = NODES + 0x20;   // the first node made is the last of its ring
    w64(last, HEAP + last);
    reads = 0;
    battle_actors(all, 16, 1);
    WANT(reads < 8 * PER_GROUP, "a looping list: %d reads", reads);

    printf("%s: %d checks, %d failure(s)\n", fails ? "FAILED" : "ok", checks, fails);
    return fails != 0;
}
