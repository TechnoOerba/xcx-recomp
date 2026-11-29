// The division card's data (sim_div_card.h). The game's Change Division screen calls its per-frame update with the
// screen object (main+0x72e460, a watch point the generator adds: recomp/sim_hooks.py); the highlighted row is
// *(u32)(o + 0x114) + *(u32)(o + 0x118), as the screen's own panel fill (main+0x72eb6c) reads it. The rows are the
// eight divisions in the game's order. The card is shown in Living Mira only, and only while that update ran in the
// last CARD_MS milliseconds (the screen is open).
#include "host.h"
#include "sim_div_card.h"
#include "platform/platform.h"
#include "cfg.h"
#include <stdlib.h>
#include <string.h>

#define CARD_MS 150
int sim_div_card_data(int d, double *pts, double *from, double *to, int *rank, int *ranks_on);   // sim_div.c
void sim_div_week(int d, double *mine, double *total, double *above, int *days_left);                // sim_div.c

static volatile uint64_t seen_ms, dialog_ms;

void sim_div_card_dialog(void) { dialog_ms = plat_now_ms(); }
static volatile int seen_row;

void sim_div_card_screen(uint64_t o) {
    if (!o) return;
    uint32_t top = *(const volatile uint32_t *)(uintptr_t)(o + 0x114), cur = *(const volatile uint32_t *)(uintptr_t)(o + 0x118);
    seen_row = (int)(top + cur);
    uint64_t now = plat_now_ms();
    // test knob XCX_SIM_DIV_CARD_TRACE=1: every u32 of the screen object from +0x100 to +0x200 that changes, and gaps
    // between updates over 100 ms (what tells a dialog or the cursor's move apart)
    static int trace = -1;
    if (trace < 0) { const char *e = cfg_get("XCX_SIM_DIV_CARD_TRACE"); trace = e && *e == '1'; }
    if (trace) {
        static uint32_t last[64];
        static uint64_t last_o;
        if (seen_ms && now - seen_ms > 100) rt_log("sim div card trace: no update for %llu ms", (unsigned long long)(now - seen_ms));
        for (int i = 0; i < 64; i++) {
            uint32_t v = *(const volatile uint32_t *)(uintptr_t)(o + 0x100 + 4 * (uint64_t)i);
            if (last_o == o && v != last[i]) rt_log("sim div card trace: +0x%x %u -> %u", 0x100 + 4 * i, last[i], v);
            last[i] = v;
        }
        last_o = o;
    }
    seen_ms = now;
}

// The perks by division: ranks 2, 4, 6, 8, 10.
static const char *const perks[8][5] = {
    {"Supply: their item + credits", "+10% tickets on all five tasks (for now)", "Support: HP restored over time",
     "Heads-up before a Nemesis appears", "+5% probe revenue as credits"},
    {"Supply: their item + a battle item", "+10% tickets on hunt targets", "Support: ranged attacks stronger",
     "+10% Reward Tickets in the fight", "+5% EXP from indigens"},
    {"Supply: their item + tyrant materials", "+10% tickets on tough targets", "Support: melee attacks stronger",
     "+60 tickets at the Nemesis claim (for now)", "One more drop roll from tyrants (10%)"},
    {"Supply: their item + salvage", "+10% tickets on gathering targets", "Support: better drops",
     "+60 tickets at the Nemesis claim (for now)", "One more item from treasure (10%)"},
    {"Supply: their item + a rare collectible", "+10% tickets on plant and animal targets", "Support: more critical hits",
     "+60 tickets at the Nemesis claim (for now)", "A second collectible (5%)"},
    {"Supply: their item + miranium", "+10% tickets on mineral targets", "Support: less damage taken",
     "+10% Material Tickets from the fight", "+5% miranium from probes"},
    {"Supply: their item + an augment", "+10% tickets on material targets", "Support: more manufacturer points",
     "+60 tickets at the Nemesis claim (for now)", "+10% credits when selling gear"},
    {"Supply: their item + affinity items", "+5% tickets on every target", "Support: TP over time",
     "One more Nemesis attempt (11)", "+10% affinity, +10% quest credits"},
};

// Which perks act today (the card says "coming" for the rest, so it never promises what the game doesn't do): 1 acts
// (or a same-size stand-in, its text says "for now"), 0 not built yet. Rank 6 (Division Support) waits for the game's
// add-buff call (sim_div_support.c); five rank 10 signatures wait for their hooks.
static const unsigned char perk_live[8][5] = {
    {1, 1, 0, 1, 1}, {1, 1, 0, 1, 0}, {1, 1, 0, 1, 0}, {1, 1, 0, 1, 0},
    {1, 1, 0, 1, 0}, {1, 1, 0, 1, 1}, {1, 1, 0, 1, 0}, {1, 1, 0, 1, 1},
};
int sim_div_support_live(void);   // sim_div_support.c: the buff is applied in game
int sim_div_mastered(int d);      // sim_div.c

// ---- moments (sim_div_card.h): a small queue, the game's thread at the back, the overlay at the front
#define MOMENTS 4
static SimDivMoment queue[MOMENTS];
static int q_head, q_count;
static volatile long q_lock;
static void q_enter(void) { while (__atomic_exchange_n(&q_lock, 1, __ATOMIC_ACQUIRE)) {} }
static void q_leave(void) { __atomic_store_n(&q_lock, 0, __ATOMIC_RELEASE); }
static void q_push(const SimDivMoment *m) {
    q_enter();
    if (q_count == MOMENTS) q_head = (q_head + 1) % MOMENTS, q_count--;   // the oldest gives way
    queue[(q_head + q_count) % MOMENTS] = *m;
    q_count++;
    q_leave();
}
static int moments_on(void) {   // tests: XCX_SIM_MOMENTS=0 turns them off
    const char *e = cfg_get("XCX_SIM_MOMENTS");
    return !(e && *e == '0');
}
void sim_div_moment_rankup(int d, int rank, unsigned gift, const char *next) {
    if (!moments_on() || d < 0 || d > 7 || rank < 2 || rank > 10) return;
    SimDivMoment m;
    memset(&m, 0, sizeof m);
    m.kind = SIM_MOMENT_RANKUP, m.length_ms = rank >= 10 ? 6000 : 3800, m.division = d, m.rank = rank, m.gift = gift;
    if (next) snprintf(m.next, sizeof m.next, "%s", next);
    if (rank % 2 == 0) m.perk = perks[d][rank / 2 - 1], m.perk_live = perk_live[d][rank / 2 - 1] ||
                                                        (rank == 6 && sim_div_support_live());
    q_push(&m);
    rt_log("sim div moment: rank-up banner (%s rank %d%s)", sim_div_name(d), rank, m.perk ? m.perk_live ? ", perk" : ", perk coming" : "");
}
void sim_div_moment_week(const int order[8], const double totals[8], int me, int place, double mine, unsigned tickets,
                         unsigned credits) {
    if (!moments_on()) return;
    SimDivMoment m;
    memset(&m, 0, sizeof m);
    m.kind = SIM_MOMENT_WEEK, m.length_ms = 12000, m.me = me, m.place = place, m.mine = mine;
    m.tickets = tickets, m.credits = credits;
    for (int i = 0; i < 8; i++) m.order[i] = order[i], m.totals[i] = totals[i];
    q_push(&m);
    rt_log("sim div moment: weekly results (place %d)", place);
}
int sim_div_moment_now(SimDivMoment *out, float *t) {
    if (!q_count || !sim_online_active()) return 0;
    uint64_t now = plat_now_ms();
    // a moment queued while a save loads waits until the world has been loaded 10 seconds (its clock starts then)
    static uint64_t world_since;
    if (!rt_world_loaded()) { world_since = 0; return 0; }
    if (!world_since) world_since = now;
    if (now - world_since < 10000) return 0;   // (the loading screen lasts some 7 s after the world loads)
    q_enter();
    int got = 0;
    while (q_count) {
        SimDivMoment *m = &queue[q_head];
        if (!m->start_ms) {
            m->start_ms = now;
            rt_log("sim div moment: on screen (%s)", m->kind == SIM_MOMENT_WEEK ? "weekly results" : "rank-up");
        }
        if (now - m->start_ms < m->length_ms) { *out = *m, *t = (float)(now - m->start_ms) / 1000.0f, got = 1; break; }
        q_head = (q_head + 1) % MOMENTS, q_count--;
    }
    q_leave();
    return got;
}

int sim_div_card_now(SimDivCard *out) {
    uint64_t now = plat_now_ms(), seen = seen_ms;
    int row = seen_row;
    static int shown;
    if (!seen || now - seen > CARD_MS || row < 0 || row > 7 || !sim_online_active() || !sim_living()) return shown = 0;
    if (dialog_ms && now - dialog_ms < CARD_MS) return 0;   // a dialog over the screen (the change's confirmation)
    memset(out, 0, sizeof *out);
    out->division = row;
    out->current = sim_roster_own_division() == row;
    sim_div_card_data(row, &out->points, &out->from, &out->to, &out->rank, &out->ranks_on);
    out->week_place = sim_div_place(row);
    sim_div_week(row, &out->week_mine, &out->week_total, &out->week_above, &out->week_days_left);
    out->last_winner = sim_div_winner() == row;
    static const int support[11] = {0, 0, 0, 0, 0, 0, 3, 3, 4, 4, 5};   // SCL_UnionBuffLv's likeliest level per rank
    out->support_level = out->ranks_on && out->rank >= 6 ? support[out->rank] : 0;
    out->name = sim_div_name(row);
    for (int k = 0; k < 5; k++) out->perks[k] = perks[row][k], out->perk_live[k] = perk_live[row][k];
    if (sim_div_support_live()) out->perk_live[2] = 1;
    if (out->ranks_on && out->rank >= 6 && !out->perk_live[2]) out->support_level = 0;   // nothing to show a level of
    out->mastered = out->ranks_on && out->rank >= 10;
    for (int k = 0; k < 8; k++) out->masteries += out->ranks_on && sim_div_mastered(k);
    if (!shown) rt_log("sim div card: shown (ranks %s), %s highlighted", out->ranks_on ? "on" : "off", out->name);
    shown = 1;
    return 1;
}
