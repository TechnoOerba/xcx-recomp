// The squad executor: asks the chooser (squad_exec.h) what a member of the squad does next and carries it out inside the game's own AI calls.
// - A member is asked about six times a second, and when the game's AI wants its first art of a fight, so that an order takes the place of that
//   one. Its later requests go by the last answer, or ask when that is old.
// - Of the orders, the first that can happen now is carried out: an art goes into the game's own queue.
// - A waiting act is looked at every battle step: used, still queued, or thrown away by the game. Nobody is asked meanwhile.
// - The game's own arts are held back for a member who has a chooser. Everything else stays the game's: where they walk, whom they fight,
//   revives, Overdrive.
// Members on foot only, never the character the player controls, nor another game's in co-op.
#include "squad_exec.h"
#include "cfg.h"
#include "cpu.h"
#include "host.h"
#include "test_hooks.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

int coop_players_elsewhere(uint64_t actor);   // coop_players.h, which needs the generated layout.h

#define MS 1000000ull
enum { PLACES = 4 };
#define ASK_NS (155 * MS)          // ten battle steps at 60 frames a second, five at 30
#define WAIT_NS (4000 * MS)        // a queued act not begun by then is given up

typedef struct { uint8_t tag, outcome, owner; uint64_t ns; } Recent;

typedef struct {
    uint64_t ai, actor;
    uint16_t row;
    uint8_t fighting, asked, driven;   // in a fight; asked in it; the chooser took this member at the last question
    uint8_t weapon[2], owner;          // owner: who chose for it last (SquadChooser)
    uint64_t next_ns, step_ns;         // when the next question is due; the last battle step
    int pend, slot, art, tag, recent_at;   // the art in the game's queue
    int again;                         // 1: queued into the slot that was still the current act
    uint64_t pend_ns;
    Recent recent[SQUAD_RECENT];
    int recent_n, used, thrown;
} Drive;

static Drive drives[PLACES];
static _Atomic(SquadChooser *) chooser;
static atomic_int ending;
static int follower = -1, busy;
static struct { uint64_t n, by_request, view_ns, choose_ns, max_ns, over, last_ns; } cost;
static int counting, tracing;   // XCX_SQUAD_PERF: 1 the cost, 2 each new answer and what the game itself asks for too

static uint32_t rd32(uint64_t a) { return a ? *(volatile uint32_t *)(uintptr_t)a : 0; }

// ---- The art in the queue
static int is_current(const Drive *d, int slot) { return rd32(d->ai + SQUAD_AI_ACT) == SQUAD_ACT_ART && (int)rd32(d->ai + SQUAD_AI_ACT_SLOT) == slot; }

static void queue(Cpu *c, Drive *d, int slot, int art, int tag, uint64_t now) {
    d->again = is_current(d, slot);
    squad_ai_queue(c, d->ai, SQUAD_ACT_ART, (uint32_t)slot, 90, 0);
    d->pend = 1, d->slot = slot, d->art = art, d->tag = tag, d->pend_ns = now;
    d->recent_at = d->recent_n++ % SQUAD_RECENT;
    d->recent[d->recent_at] = (Recent){(uint8_t)tag, SQUAD_QUEUED, d->owner, now};
    if (tracing) rt_log("squad choice: pc %d tag %d queues slot %d (art %d)", d->row, tag, slot, art);
}

static int is_queued(const Drive *d) { return rd32(d->ai + SQUAD_AI_QUEUED) == SQUAD_ACT_ART && (int)rd32(d->ai + SQUAD_AI_QUEUED_SLOT) == d->slot; }

// Every battle step while an art of ours waits. 1: it still does, and nothing else may be asked.
static int waiting(Drive *d, uint64_t now) {
    // used: its recharge began, or it is the current act and the queue moved on. The act of an art stays after it, so for the same slot again
    // another act in the queue means that one took its place
    const int spent = squad_ai_recast(d->actor, d->art) == 0;
    const int queued = is_queued(d), current = is_current(d, d->slot) && !(d->again && rd32(d->ai + SQUAD_AI_QUEUED));
    if (spent || (current && !queued)) {
        d->used++, d->recent[d->recent_at].outcome = SQUAD_USED;
        if (tracing)
            rt_log("squad choice: pc %d tag %d used: slot %d %s (%.2f s after; %d used, %d thrown)", d->row, d->tag, d->slot, spent ? "is recharging" : "is the current act",
                   (double)(now - d->pend_ns) / 1e9, d->used, d->thrown);
    } else {
        if (queued && now - d->pend_ns < WAIT_NS) return 1;
        d->thrown++, d->recent[d->recent_at].outcome = SQUAD_THROWN;
        if (tracing)
            rt_log("squad choice: pc %d tag %d thrown away (act %u slot %u, queue %u)", d->row, d->tag, rd32(d->ai + SQUAD_AI_ACT), rd32(d->ai + SQUAD_AI_ACT_SLOT),
                   rd32(d->ai + SQUAD_AI_QUEUED));
        if (queued) *(volatile uint32_t *)(uintptr_t)(d->ai + SQUAD_AI_QUEUED) = 0;   // given up: it must not start under a later answer
    }
    d->next_ns = now + ASK_NS;
    return d->pend = 0;
}

static int zeros(const uint8_t *p, size_t n) {
    while (n && !p[n - 1]) n--;
    return !n;
}

// ---- Orders. 1: carried out, the question is settled; 0: the next order.
static int carry(Cpu *c, Drive *d, const SquadFight *f, const SquadSelf *s, const SquadOrder *o, uint64_t now) {
    if (!o->tag || o->foe < -1 || !zeros(o->zero, sizeof o->zero)) return 0;   // a chooser may answer anything
    if (o->foe >= 0 && o->foe != f->mate[s->me].target) return 0;
    if (o->kind == ORDER_ATTACK) return 1;
    for (int slot = 0; o->kind == ORDER_ART && slot < SQUAD_SLOTS; slot++) {
        const SquadSlot *q = &s->slot[slot];
        if (!(o->slots >> slot & 1) || !q->art || q->objections || !q->charge) continue;
        if (q->tp && f->mate[s->me].tp < q->tp) continue;   // (the game takes a TP art below its cost and drops it)
        return queue(c, d, slot, q->art, o->tag, now), 1;
    }
    return 0;
}

static void count(uint64_t t0, uint64_t t1, uint64_t t2, int request) {
    cost.n++, cost.by_request += (uint64_t)request, cost.view_ns += t1 - t0, cost.choose_ns += t2 - t1;
    cost.over += t2 - t0 > 400000;   // (400 us: what 99 of 100 stay under on a Steam Deck)
    if (t2 - t0 > cost.max_ns) cost.max_ns = t2 - t0;
    if (!cost.last_ns) cost.last_ns = t0;
    if (t2 - cost.last_ns < 10000 * MS) return;
    rt_log("squad choice cost: %.1f s: %llu questions (%llu at the game's request), view mean %.1f us, choice mean %.2f us, longest %.1f us, %llu over 400 us",
           (double)(t2 - cost.last_ns) / 1e9, (unsigned long long)cost.n, (unsigned long long)cost.by_request, (double)cost.view_ns / (double)cost.n / 1e3,
           (double)cost.choose_ns / (double)cost.n / 1e3, (double)cost.max_ns / 1e3, (unsigned long long)cost.over);
    memset(&cost, 0, sizeof cost);
    cost.last_ns = t2;
}

// What a member is told to do now, each time that changes: "3 art 14" is the order of tag 3, for the palette slots 0x14.
static void say_answer(const Drive *d, const SquadAnswer *a) {
    static char last[PLACES][400];
    char now[400] = "", *was = last[d - drives];
    int at = snprintf(now, sizeof now, "pc %d:", d->row);
    for (int i = 0; i < a->n && i < SQUAD_ORDERS && at < (int)sizeof now - 40; i++)
        at += snprintf(now + at, sizeof now - (size_t)at, "%s %d %s %x", i ? "," : "", a->order[i].tag,
                       a->order[i].kind == ORDER_ART ? "art" : a->order[i].kind == ORDER_ATTACK ? "attack" : "?", a->order[i].slots);
    if (strcmp(now, was)) rt_log("squad answer: %s %.3f s", now, (double)kern_now_ns() / 1e9), snprintf(was, sizeof now, "%s", now);
}

void squad_choice_recent(SquadSelf *s, int who) {
    const Drive *d = &drives[s->me % PLACES];
    const uint64_t now = kern_now_ns();
    memset(s->recent, 0, sizeof s->recent);
    for (int i = 0, k = 0, n = d->recent_n < SQUAD_RECENT ? d->recent_n : SQUAD_RECENT; i < n; i++) {
        const Recent *r = &d->recent[(d->recent_n - 1 - i) % SQUAD_RECENT];
        const uint64_t age = (now - r->ns) / MS;
        if (r->owner == who) s->recent[k++] = (SquadRecent){r->tag, r->outcome, (uint16_t)(age > 65535 ? 65535 : age)};
    }
}

// One question. request: the game's AI wants an art now. 1: an art of ours was queued.
static int ask(Cpu *c, Drive *d, const SquadMember *m, int request) {
    SquadChooser *const fn = atomic_load(&chooser);
    static SquadFight f;   // the game thread's
    static SquadSelf s;
    static SquadAnswer a;
    const uint64_t now = kern_now_ns();
    const uint32_t queued = rd32(d->ai + SQUAD_AI_QUEUED);
    if (!fn || busy) return 0;
    if (queued == SQUAD_ACT_OVERDRIVE || queued == SQUAD_ACT_REVIVE) return 0;   // the player's command or the game's own: an order would take its place
    d->next_ns = now + ASK_NS;
    busy = 1;   // (the game code that the reads call must not come back here)
    memset(&s, 0, sizeof s), memset(&a, 0, sizeof a);
    if (!d->asked) squad_view_weapons(m, d->weapon);
    d->asked = 1;
    if (squad_view(c, m, d->weapon, &f, &s)) {
        const uint64_t t1 = counting ? kern_now_ns() : 0;
        int who = fn(&f, &s, &a);
        if (who > 0 && !zeros(a.zero, sizeof a.zero)) {
            static int said;
            if (!said++) rt_log("squad choice: an answer has bytes this game doesn't know where they must be 0 (SquadAnswer.zero): it counts as a pass");
            who = 0;
        }
        if (counting) count(now, t1, kern_now_ns(), request);
        if (who < 0) return busy = 0;
        if (who > 0) d->owner = (uint8_t)who;
        if (who > 0 && tracing) say_answer(d, &a);
        d->driven = who > 0;
        for (int i = 0; who > 0 && i < a.n && i < SQUAD_ORDERS; i++)
            if (carry(c, d, &f, &s, &a.order[i], now)) break;
    } else {
        d->driven = 0;   // nothing to choose on: the game's own arts
    }
    busy = 0;
    return d->pend;
}

// ---- The hooks (squad_ai.h)
static Drive *drive_of(const SquadMember *m) {
    if (!m || m->kind != SQUAD_ON_FOOT || !m->pos || m->pos >= PLACES || m->controlled) return NULL;
    if (coop_players_elsewhere(m->actor)) return NULL;   // co-op: another game's player or companion, theirs to choose for
    Drive *d = &drives[m->pos];
    if (d->ai != m->ai || d->actor != m->actor || d->row != m->row) {
        memset(d, 0, sizeof *d);
        d->ai = m->ai, d->actor = m->actor, d->row = m->row;
        d->next_ns = kern_now_ns() + ASK_NS - (uint64_t)(m->pos - 1) * 50 * MS;   // the members ask in different steps
    }
    if (m->fighting && !d->fighting) d->fighting = 1, d->asked = d->driven = 0;
    return d;
}

// The battle stood still since the last step or request, or there was none: a pause is no time to wait, and the next request asks afresh.
static void step(Drive *d, uint64_t now) {
    const uint64_t gap = d->step_ns ? now - d->step_ns : 0;
    d->step_ns = now;
    if (gap > 250 * MS) d->next_ns += gap - 50 * MS, d->pend_ns += gap - 50 * MS, d->asked = 0;
}

static void on_tick(Cpu *c, const SquadMember *m) {
    if (atomic_exchange(&ending, 0)) {
        memset(drives, 0, sizeof drives);
        if (!atomic_load(&chooser)) {
            squad_ai_active(follower, 0);
            if (atomic_load(&chooser)) squad_ai_active(follower, 1);   // one came just now, on another thread
            return;
        }
    }
    Drive *d = drive_of(m);
    if (!d || (!m->fighting && !d->fighting)) return;
    const uint64_t now = kern_now_ns();
    step(d, now);
    if ((d->pend && waiting(d, now)) || now < d->next_ns) return;
    if (!m->fighting) d->fighting = d->driven = d->asked = 0;
    else ask(c, d, m, 0);
}

static int reserve(Cpu *c, const SquadMember *m, int act) {
    Drive *d = busy /* our own */ ? NULL : drive_of(m);
    if (!d || !m->fighting) return 0;
    step(d, kern_now_ns());   // the first request of a fight can come before its first step
    if (act == SQUAD_ACT_OVERDRIVE || act == SQUAD_ACT_REVIVE) return 0;   // before all of ours
    if (d->pend && is_queued(d)) return 1;   // ours still waits there
    if (act != SQUAD_ACT_ART) return 0;
    return (!d->pend && (!d->asked || kern_now_ns() >= d->next_ns) && ask(c, d, m, 1)) || d->driven;
}

// The trace: what the game's own AI asks for in a fight (an art, Overdrive), and whether it goes through.
static int on_reserve(Cpu *c, const SquadMember *m, int act, uint32_t arg) {
    const int drop = reserve(c, m, act);
    if (tracing && m && m->fighting && !busy && (act == SQUAD_ACT_ART || act == SQUAD_ACT_OVERDRIVE))
        rt_log("squad request: pc %d%s act %d slot %u %s %.3f s", m->row, m->kind == SQUAD_ON_FOOT ? "" : " (in a Skell)", act, arg, drop ? "is held back" : "goes through",
               (double)kern_now_ns() / 1e9);
    return drop;
}

void squad_choose(SquadChooser *fn) {
    static const SquadFollower me = {.tick = on_tick, .reserve = on_reserve};
    if (follower < 0) {
        const char *v = TEST_HOOKS_ON() ? cfg_get("XCX_SQUAD_PERF") : NULL;
        counting = v && *v && strcmp(v, "0"), tracing = v && !strcmp(v, "2");
        follower = squad_ai_follow(&me);
    }
    SquadChooser *const was = atomic_exchange(&chooser, fn);
    if (was || fn) atomic_store(&ending, 1);
    if (fn) squad_ai_active(follower, 1);
}
