// runtime/squad_exec.c without the game: the game's AI objects are plain memory here, its calls are stubs. What happens to an order once it
// is queued, and what the game's own requests get. Built and run by tests/squad_exec_test.py.
#include <stdarg.h>
#include <stdio.h>
#include "../runtime/squad_exec.c"

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t ai[0x400] __attribute__((aligned(16))), actor[0x400] __attribute__((aligned(16)));
static uint64_t clock_ns = 1000000000000ull;
static uint32_t objections, blocked, logged;   // blocked: palette slots with an objection of their own
static int recast = 1, tp = 3000, asked_n, active, elsewhere, take = 1, sees = 1, inside;
static SquadAnswer answer;
static SquadSelf seen;
static const SquadFollower *hook;
static SquadMember m;
int g_test_hooks = 1;

#define AT(p, off) (*(uint32_t *)((p) + (off)))
uint64_t kern_now_ns(void) { return clock_ns += 1000; }   // no two reads alike, as in the game
void rt_log(const char *fmt, ...) { (void)fmt, logged++; }
const char *cfg_get(const char *k) { return strcmp(k, "XCX_SQUAD_PERF") ? NULL : "2"; }   // the counters and the trace run along
int squad_ai_follow(const SquadFollower *f) { hook = f; return 0; }
void squad_ai_active(int id, int on) { (void)id, active = on; }
void squad_ai_queue(Cpu *c, uint64_t a, int act, uint32_t a2, uint32_t a3, uint32_t a4) {
    (void)c, (void)a, (void)a3, (void)a4;
    AT(ai, SQUAD_AI_QUEUED) = (uint32_t)act, AT(ai, SQUAD_AI_QUEUED_SLOT) = a2;
}
int squad_ai_recast(uint64_t a, int art) { (void)a, (void)art; return recast; }
int squad_view(Cpu *c, const SquadMember *q, const uint8_t w[2], SquadFight *f, SquadSelf *s) {
    (void)w;
    memset(f, 0, sizeof *f);
    if (inside) hook->tick(c, &m), hook->reserve(c, &m, SQUAD_ACT_ART, 1);   // game code that a read calls comes back in
    f->foes = 2, f->foe[0].handle = 101, f->foe[1].handle = 102;
    for (int i = 0; i < SQUAD_SLOTS; i++)   // art 57 costs TP
        s->slot[i] = (SquadSlot){.art = (uint16_t)(50 + i), .tp = i == 7 ? 1000 : 0, .objections = (uint16_t)(blocked >> i & 1 ? SQUAD_OUT_OF_REACH : objections), .charge = (int8_t)recast};
    s->me = q->pos, f->mate[q->pos].tp = (int16_t)tp;
    return sees;
}
void squad_view_weapons(const SquadMember *q, uint8_t out[2]) { (void)q, out[0] = out[1] = 1; }
int coop_players_elsewhere(uint64_t a) { (void)a; return elsewhere; }

static int chooser_stub(const SquadFight *f, SquadSelf *s, SquadAnswer *out) { (void)f; if (take > 0) squad_choice_recent(s, take); asked_n++, seen = *s, *out = answer; return take; }
static void ticks(int n) { while (n--) clock_ns += 17300000, hook->tick(NULL, &m); }   // 57.8 a second: a question every tenth
static void later(void) { clock_ns += ASK_NS; }
static void answers(int n, SquadOrder a, SquadOrder b) { memset(&answer, 0, sizeof answer); answer.n = (uint8_t)n, answer.order[0] = a, answer.order[1] = b; }
static void fresh(void) {
    memset(ai, 0, sizeof ai), memset(actor, 0, sizeof actor), memset(drives, 0, sizeof drives);
    m = (SquadMember){.ai = (uint64_t)(uintptr_t)ai, .actor = (uint64_t)(uintptr_t)actor, .row = 12, .pos = 1, .kind = SQUAD_ON_FOOT, .fighting = 1};
    objections = blocked = 0, recast = 1, tp = 3000, asked_n = elsewhere = inside = 0, take = sees = 1;
    answers(0, (SquadOrder){0}, (SquadOrder){0});
}
static int request(int act, int arg) { return hook->reserve(NULL, &m, act, (uint32_t)arg); }
static void begins(int slot) { AT(ai, SQUAD_AI_QUEUED) = 0, AT(ai, SQUAD_AI_ACT) = SQUAD_ACT_ART, AT(ai, SQUAD_AI_ACT_SLOT) = (uint32_t)slot; }
static const SquadOrder NONE, ART2 = {.tag = 3, .kind = ORDER_ART, .foe = -1, .slots = 1 << 2}, ART5 = {.tag = 4, .kind = ORDER_ART, .foe = -1, .slots = 1 << 5};

int main(void) {
    Drive *d = &drives[1];
    squad_choose(NULL);
    CHECK(hook && !active, "the hooks are known and off without a chooser");
    squad_choose(chooser_stub);
    CHECK(active && !logged, "and go on with one, without a line in the log: it may be inside a question");
    fresh();
    hook->tick(NULL, NULL);   // (a foe's step; the first one after a change starts clean)
    ticks(9);
    CHECK(!asked_n, "not before its time");
    answers(2, ART2, ART5), ticks(1);
    CHECK(asked_n == 1 && d->pend && AT(ai, SQUAD_AI_QUEUED) == SQUAD_ACT_ART && AT(ai, SQUAD_AI_QUEUED_SLOT) == 2, "the first order goes into the queue");
    CHECK(request(SQUAD_ACT_ART, 6) == 1 && request(54, 0) == 1 && asked_n == 1, "nothing takes its place while it waits");
    CHECK(!request(SQUAD_ACT_OVERDRIVE, 0) && !request(SQUAD_ACT_OVERDRIVE, 80) && !request(SQUAD_ACT_REVIVE, 0), "but Overdrive and a revive go through");
    ticks(20);
    CHECK(asked_n == 1, "nobody asks meanwhile");
    begins(2), ticks(1);
    CHECK(!d->pend && d->used == 1, "used once it is the current act");
    ticks(10);
    CHECK(asked_n == 2 && seen.recent[0].tag == 3 && seen.recent[0].outcome == SQUAD_USED && seen.recent[0].age_ms > 300, "the next question tells");
    AT(ai, SQUAD_AI_QUEUED) = 54, AT(ai, SQUAD_AI_ACT) = 54, ticks(1);
    CHECK(d->thrown == 1 && !d->pend && AT(ai, SQUAD_AI_QUEUED) == 54, "another act in its place: thrown away, and that one stays");
    ticks(10);
    CHECK(seen.recent[0].outcome == SQUAD_THROWN && seen.recent[1].outcome == SQUAD_USED, "the newest first");

    fresh(), answers(1, ART2, NONE), ticks(10), recast = 0, ticks(1);
    CHECK(!d->pend && d->used == 1, "used once it recharges");
    fresh(), answers(1, ART2, NONE), ticks(10), answers(0, NONE, NONE), ticks(233);   // 4.03 s in the queue
    CHECK(d->thrown == 1 && !AT(ai, SQUAD_AI_QUEUED), "given up after four seconds, and out of the queue");
    fresh(), answers(1, ART2, NONE), ticks(10), ticks(230);
    CHECK(d->pend && !d->thrown, "and not before");

    fresh(), answers(1, ART2, NONE);
    CHECK(request(SQUAD_ACT_ART, 0) == 1 && asked_n == 1 && d->pend && d->slot == 2, "an order takes the place of the game's opening art");
    fresh(), request(SQUAD_ACT_ART, 0), answers(1, ART2, NONE);
    CHECK(request(SQUAD_ACT_ART, 0) == 1 && asked_n == 1, "soon after a question its requests go by the last answer");
    later();
    CHECK(request(SQUAD_ACT_ART, 0) == 1 && asked_n == 2 && d->pend, "and later one asks again");
    ticks(9);
    CHECK(asked_n == 2, "which counts for the battle step too");
    for (int k = 0; k < 2; k++) {
        fresh(), answers(1, ART2, NONE), AT(ai, SQUAD_AI_QUEUED) = k ? SQUAD_ACT_REVIVE : SQUAD_ACT_OVERDRIVE, ticks(20);
        CHECK(!asked_n && AT(ai, SQUAD_AI_QUEUED) == (k ? SQUAD_ACT_REVIVE : SQUAD_ACT_OVERDRIVE), "no order takes the place of the player's Overdrive command or a revive (%d)", k);
        AT(ai, SQUAD_AI_QUEUED) = 0, ticks(1);
        CHECK(asked_n == 1 && d->pend, "asked as soon as it is gone");
    }
    fresh();
    CHECK(request(SQUAD_ACT_ART, 0) == 1 && request(54, 0) == 0 && request(188, 0) == 0 && request(SQUAD_ACT_OVERDRIVE, 80) == 0,
          "no order: arts are held back; moves, revives and Overdrive are the game's");
    take = 0, later();
    CHECK(request(SQUAD_ACT_ART, 0) == 0, "passed: the game's own AI");
    take = 1, later(), request(SQUAD_ACT_ART, 0), take = -1, later();
    CHECK(request(SQUAD_ACT_ART, 0) == 1, "it could not be asked: as at the last answer");
    fresh(), sees = 0;
    CHECK(request(SQUAD_ACT_ART, 0) == 0 && !asked_n, "nothing to choose on: nobody is asked");

    // which order
    fresh(), answers(2, ART2, ART5), blocked = 1 << 2, ticks(10);
    CHECK(d->pend && d->slot == 5 && d->tag == 4, "the game objects to the first: the next order");
    fresh(), answers(1, (SquadOrder){.tag = 9, .kind = ORDER_ART, .foe = -1, .slots = 0x2c}, NONE), blocked = 1 << 2, ticks(10);
    CHECK(d->pend && d->slot == 3 && d->tag == 9, "the first slot of an order that can go off");
    fresh(), answers(2, (SquadOrder){.tag = 1, .kind = ORDER_ART, .foe = -1, .slots = 1 << 7}, ART5), tp = 999, ticks(10);
    CHECK(d->slot == 5, "too little TP");
    tp = 1000, begins(5), ticks(11);
    CHECK(d->slot == 7, "just enough");
    fresh(), answers(2, (SquadOrder){.tag = 1, .kind = ORDER_ATTACK, .foe = -1}, ART2), ticks(10);
    CHECK(asked_n == 1 && !d->pend && request(SQUAD_ACT_ART, 0) == 1, "auto-attacks only: the end of the list");
    for (int kind = 0; kind < 256; kind++) {
        if (kind == ORDER_ART || kind == ORDER_ATTACK) continue;
        fresh(), answers(2, (SquadOrder){.tag = 1, .kind = (uint8_t)kind, .foe = -1, .slots = 0xff}, ART2), ticks(10);
        CHECK(d->pend && d->slot == 2, "an unknown kind %d is passed over", kind);
    }
    fresh(), answers(2, (SquadOrder){.tag = 1, .kind = ORDER_ART, .foe = 1, .slots = 0xff}, ART2), ticks(10);
    CHECK(d->slot == 2 && d->tag == 3, "for a foe that is not the target");
    fresh(), answers(1, (SquadOrder){.tag = 1, .kind = ORDER_ART, .foe = 0, .slots = 0xff}, NONE), ticks(10);
    CHECK(d->pend && d->tag == 1, "for the one that is");
    fresh(), answers(1, (SquadOrder){.kind = ORDER_ART, .foe = -1, .slots = 0xff}, NONE), ticks(10);
    CHECK(!d->pend, "an order without a tag");
    fresh(), answers(1, ART2, NONE), answer.n = 255, ticks(10);
    CHECK(d->slot == 2, "more orders than there is room for");

    // who is asked
    fresh(), m.controlled = 1, ticks(40);
    CHECK(!asked_n && !request(SQUAD_ACT_ART, 0), "not the character the player controls");
    fresh(), m.pos = 0, ticks(40);
    CHECK(!asked_n && !request(SQUAD_ACT_ART, 0), "nor whoever has the leader's place");
    fresh(), elsewhere = 1, ticks(40);
    CHECK(!asked_n && !request(SQUAD_ACT_ART, 0), "nor another game's");
    fresh(), m.kind = SQUAD_ON_FOOT + 1, ticks(40);
    CHECK(!asked_n && !request(SQUAD_ACT_ART, 0), "nor one in a Skell");
    fresh(), m.fighting = 0, ticks(40);
    CHECK(!asked_n && !request(SQUAD_ACT_ART, 0), "nor out of a fight");
    fresh(), inside = 1, answers(1, ART2, NONE), ticks(10);
    CHECK(asked_n == 1 && d->slot == 2, "a question within a question is none");

    // another chooser takes over: it is not shown the tags of the one before
    fresh(), answers(1, ART2, NONE), ticks(10), begins(2), ticks(1), take = 2, answers(1, ART5, NONE), ticks(10);
    CHECK(d->pend && d->slot == 5 && !seen.recent[0].tag, "its order counts at once, and it is shown an empty list");
    begins(5), ticks(1), take = 1, answers(0, NONE, NONE), ticks(10);
    CHECK(seen.recent[0].tag == 3 && !seen.recent[1].tag, "the first one again: its own order only");

    // what must be 0 is 0
    SquadOrder odd = ART5;
    odd.zero[0] = 1, fresh(), answers(2, odd, ART2), ticks(10);
    CHECK(d->pend && d->slot == 2, "an order with something in zero is passed over");
    odd = ART5, odd.foe = -2, fresh(), answers(2, odd, ART2), ticks(10);
    CHECK(d->pend && d->slot == 2, "and one for foe -2");
    fresh(), answers(1, ART2, NONE), answer.zero[6] = 1, logged = 0, ticks(10);
    CHECK(!d->pend && !request(SQUAD_ACT_ART, 0) && logged, "an answer with something there is a pass, and said");

    // a pause
    fresh(), answers(1, ART2, NONE), ticks(10), clock_ns += 60000 * MS, ticks(1);
    CHECK(d->pend && !d->thrown, "an art that waits does so in battle time");
    // the same member's next fight, or the battle after a pause, begins with a request: the time between is no time to wait either
    for (int k = 0; k < 2; k++) {
        fresh(), ticks(10);
        if (!k) m.fighting = 0, ticks(1);
        clock_ns += 120000 * MS, m.fighting = 1, asked_n = 0;
        CHECK(request(SQUAD_ACT_ART, 0) == 1 && asked_n == 1, "asked at the request (%d)", k);
        answers(1, ART2, NONE), ticks(10);
        CHECK(asked_n == 2 && d->pend, "and %d times in all a moment later (%d)", asked_n, k);
        fresh(), ticks(10);
        if (!k) m.fighting = 0, ticks(1);
        clock_ns += 120000 * MS, m.fighting = 1, answers(1, ART2, NONE);
        CHECK(request(SQUAD_ACT_ART, 0) == 1 && d->pend, "an order at the request (%d)", k);
        ticks(3);
        CHECK(d->pend && !d->thrown && AT(ai, SQUAD_AI_QUEUED) == SQUAD_ACT_ART, "still waits a moment later (%d)", k);
    }
    // the slot of the art that is still the current act again, and a revive takes the queue
    fresh(), answers(1, ART2, NONE), ticks(10), begins(2), ticks(1);
    CHECK(d->used == 1, "used");
    ticks(10), AT(ai, SQUAD_AI_QUEUED) = SQUAD_ACT_REVIVE, ticks(1);
    CHECK(d->used == 1 && d->thrown == 1, "a second one that never began: %d used, %d thrown", d->used, d->thrown);
    // the fight can't be read for once: the game's own arts, not the answer before
    fresh(), ticks(10);
    CHECK(request(SQUAD_ACT_ART, 0) == 1, "held back");
    sees = 0, ticks(10);
    CHECK(request(SQUAD_ACT_ART, 0) == 0, "still held back with nothing to choose on");
    // nobody could be asked at the start of a fight: not at each request again
    fresh(), take = -1, request(SQUAD_ACT_ART, 0), request(SQUAD_ACT_ART, 0);
    CHECK(asked_n == 1, "asked %d times", asked_n);

    // the end
    fresh(), ticks(10);
    squad_choose(NULL);
    CHECK(active, "off at the next step, not on another thread");
    ticks(1);
    CHECK(!active && !d->ai, "off, and nothing is kept");
    CHECK(!request(SQUAD_ACT_ART, 0), "all is the game's");
    printf("squad_exec_check: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
