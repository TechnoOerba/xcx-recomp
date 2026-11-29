// Simulated online's own notices: the card feed (sim_cards.h; the look: ui/menu.cpp
// sim_cards_draw).
//
// Rules:
// - A card stays up by how long it takes to read: 3.5 s plus 55 ms a character, between 4.5 and 11 s.
// - At most three on screen: a fourth sends the oldest on its way. A card with a reply under it stays as long as the
//   reply does, so a reply never hangs under nothing.
// - A typing card waits under the line it answers until the reply comes (it turns into the reply), is dropped (the
//   replier left), or 20 s pass.
// - While the cards are hidden the clocks stop. In a cutscene or a movie new chat cards are dropped (a remark about a
//   moment long gone); other news waits and shows afterwards. In our menu or with the HUD hidden everything waits.
#include "sim_cards.h"

#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "platform/platform.h"

enum { RING = 16, SHOWN_MAX = 3, IN_MS = 250, OUT_MS = 350, TYPING_MS = 20000 };

static PlatMutex lock = PLAT_MUTEX_INIT;
static SimCard ring[RING];
static int nring;            // cards in ring[], oldest first
static uint32_t next_id = 1;
static int hidden;           // 0 shown, 1 waiting (menu, HUD), 2 cutscene or movie
static uint64_t hidden_at;

int sim_cards_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("XCX_SIM_CARDS"); on = !(e && *e == '0'); }   // test knob: 0 = the game's notices
    return on;
}

static uint64_t read_ms(const char *text) {
    uint64_t ms = 3500 + 55 * (uint64_t)strlen(text);
    return ms < 4500 ? 4500 : ms > 11000 ? 11000 : ms;
}

static int leaving(const SimCard *c, uint64_t now) { return now >= c->until_ms; }

static void drop_gone(uint64_t now) {   // cards that have finished leaving
    int k = 0;
    for (int i = 0; i < nring; i++)
        if (now < ring[i].until_ms + OUT_MS) ring[k++] = ring[i];
    nring = k;
}

static SimCard *find(uint32_t id) {
    for (int i = 0; i < nring; i++)
        if (ring[i].id == id) return &ring[i];
    return NULL;
}

// a new card goes up: the oldest card on screen without a reply still due under it leaves once three are up
static void make_room(uint64_t now) {
    int up = 0;
    for (int i = 0; i < nring; i++) up += !leaving(&ring[i], now);
    for (int i = 0; i < nring && up >= SHOWN_MAX; i++) {
        if (leaving(&ring[i], now)) continue;
        ring[i].until_ms = now;
        up--;
        for (int j = 0; j < nring; j++)   // its replies go with it
            if (ring[j].parent == ring[i].id && !leaving(&ring[j], now)) ring[j].until_ms = now, up--;
    }
}

static void fill_who(SimCard *c, int who) {
    const char *name = NULL;
    int div = -1;
    c->who = who;
    c->division = -1;
    if (who >= 0 && sim_roster_member(who, &name, &div)) {
        if (name && !c->name[0]) snprintf(c->name, sizeof c->name, "%s", name);
        c->division = div;
        c->friend_ = sim_roster_is_friend(who);
    }
}

static const char *kind_word(int k) {
    static const char *const w[SIM_CARD_KINDS] = {"chat", "joined", "left", "friend", "achievement", "task", "nemesis",
                                                  "division", "squad", "scouted"};
    return k >= 0 && k < SIM_CARD_KINDS ? w[k] : "?";
}

uint32_t sim_card_post(int kind, int who, uint32_t parent, const char *name, const char *sub, const char *text) {
    uint64_t now = plat_now_ms();
    plat_mutex_lock(&lock);
    if (hidden == 2 && kind == SIM_CARD_CHAT) {   // said during a cutscene: let it go
        plat_mutex_unlock(&lock);
        rt_log("sim card: dropped in a cutscene: %s: %s", name ? name : "?", text ? text : "");
        return 0;
    }
    uint64_t at = hidden ? hidden_at : now;   // while hidden the clocks stop at hidden_at
    drop_gone(at);
    SimCard *c = NULL;
    if (who >= 0)   // the reply a typing card was waiting for
        for (int i = 0; i < nring && !c; i++)
            if (ring[i].typing && ring[i].who == who && ring[i].parent == parent && !leaving(&ring[i], at)) c = &ring[i];
    if (!c) {
        make_room(at);
        if (nring == RING) memmove(ring, ring + 1, sizeof ring[0] * (RING - 1)), nring--;
        c = &ring[nring++];
        memset(c, 0, sizeof *c);
        c->id = next_id++;
        c->shown_ms = at;
    }
    c->kind = kind, c->parent = parent, c->typing = 0;
    snprintf(c->name, sizeof c->name, "%s", name ? name : "");
    snprintf(c->sub, sizeof c->sub, "%s", sub ? sub : "");
    snprintf(c->text, sizeof c->text, "%s", text ? text : "");
    fill_who(c, who);
    c->own_logo = who < 0 && kind == SIM_CARD_DIVISION;
    c->until_ms = at + read_ms(c->text);
    SimCard *p = parent ? find(parent) : NULL;
    if (p && p->until_ms < c->until_ms) p->until_ms = c->until_ms;   // the line it answers stays with it
    uint32_t id = c->id;
    rt_log("sim card %u: %s %s%s%s: %s", id, kind_word(kind), c->name, parent ? " (reply to " : "",
           parent ? "a card)" : "", c->text);
    plat_mutex_unlock(&lock);
    return id;
}

void sim_card_typing(int who, uint32_t parent) {
    uint64_t now = plat_now_ms();
    plat_mutex_lock(&lock);
    uint64_t at = hidden ? hidden_at : now;
    SimCard *p = parent ? find(parent) : NULL;
    int have = 0;
    for (int i = 0; i < nring; i++) have |= ring[i].typing && ring[i].who == who && ring[i].parent == parent;
    if (hidden != 2 && p && !leaving(p, at) && !have) {
        drop_gone(at);
        make_room(at);
        if (nring == RING) memmove(ring, ring + 1, sizeof ring[0] * (RING - 1)), nring--;
        SimCard *c = &ring[nring++];
        memset(c, 0, sizeof *c);
        c->id = next_id++, c->kind = SIM_CARD_CHAT, c->parent = parent, c->typing = 1, c->shown_ms = at;
        fill_who(c, who);
        c->until_ms = at + TYPING_MS;
        p = find(parent);
        if (p && p->until_ms < c->until_ms) p->until_ms = c->until_ms;
        rt_log("sim card %u: typing %s", c->id, c->name);
    }
    plat_mutex_unlock(&lock);
}

void sim_card_drop_typing(int who) {
    uint64_t now = plat_now_ms();
    plat_mutex_lock(&lock);
    uint64_t at = hidden ? hidden_at : now;
    for (int i = 0; i < nring; i++)
        if (ring[i].typing && ring[i].who == who && !leaving(&ring[i], at)) ring[i].until_ms = at;
    plat_mutex_unlock(&lock);
}

void sim_cards_hidden(int h) {
    uint64_t now = plat_now_ms();
    plat_mutex_lock(&lock);
    if (h && !hidden) hidden_at = now;
    if (!h && hidden) {   // the clocks start again where they stopped
        uint64_t d = now - hidden_at;
        for (int i = 0; i < nring; i++) ring[i].shown_ms += d, ring[i].until_ms += d;
    }
    hidden = h;
    plat_mutex_unlock(&lock);
}

int sim_cards_snapshot(SimCard *out, float *in_t, float *out_t, int cap, uint64_t now) {
    plat_mutex_lock(&lock);
    if (hidden) {
        plat_mutex_unlock(&lock);
        return 0;
    }
    drop_gone(now);
    int n = 0;
    for (int i = 0; i < nring && n < cap; i++) {
        const SimCard *c = &ring[i];
        out[n] = *c;
        float a = (float)(now - c->shown_ms) / IN_MS, b = leaving(c, now) ? (float)(now - c->until_ms) / OUT_MS : -1;
        in_t[n] = a > 1 ? 1 : a < 0 ? 0 : a;
        out_t[n] = b < 0 ? 0 : b < 0.001f ? 0.001f : b > 1 ? 1 : b;   // leaving reads as leaving from its first moment
        n++;
    }
    plat_mutex_unlock(&lock);
    return n;
}

// For the overlay (C++, no host.h): 2 while a cutscene (the game's event state, main+0x1fefaf4, 2 or more: see
// frame_rate.c xcx_cutscene) or a pre-rendered movie plays, else 0.
int sim_cards_scene(void) {
    const RtLoaded *m = ldr_module(0);
    uint32_t state = m ? *(const volatile uint32_t *)(uintptr_t)(m->base + 0x1fefaf4ull) : 0;
    static uint32_t last;
    if (state != last) rt_log("sim cards: event state %u -> %u", last, state), last = state;   // which states hide the HUD
    if (state >= 2) return 2;
    return movie_playing() ? 2 : 0;
}
