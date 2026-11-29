// Host check of runtime/sim_vars.c (chat variables): filling, skipping a line that can't be filled, number forms, the
// rationing and replies, with a stand-in world. Run by tests/sim_vars_test.py. No game files.
#include <stdio.h>
#include <string.h>

#include "../runtime/sim_vars.c"

// ---- the stand-in world: BLADE 1 Oskar (rounds), 2 Teodor (exact), 3 Mags, 4 Sable (lowercase); no Nemesis up, no friend in the squad
static int nemesis_up;
int sim_vars_world(const char *name, int who, char *out, size_t cap, double *num) {
    static const char *const names[] = {"-", "Oskar", "Teodor", "Mags", "Sable"};
    if (!strcmp(name, "you")) return snprintf(out, cap, "Elma"), 1;
    if (!strcmp(name, "yourlevel")) return *num = 34, 2;
    if (!strcmp(name, "area")) return snprintf(out, cap, "Primordia"), 1;
    if (who < 1 || who > 4) return 0;
    if (!strcmp(name, "name")) return snprintf(out, cap, "%s", names[who]), 1;
    if (!strcmp(name, "kills")) return *num = who == 1 ? 4108 : who == 2 ? 6233 : 38, 2;
    if (!strcmp(name, "level")) return *num = 40 + who, 2;
    if (!strcmp(name, "other")) return snprintf(out, cap, "%s", names[who == 3 ? 1 : 3]), 1;
    if (!strcmp(name, "friend")) return 0;
    if (!strcmp(name, "nemesisrp")) return nemesis_up ? (snprintf(out, cap, "30%%"), 3) : 0;
    return 0;
}
int sim_vars_world_precise(int who) { return who == 2; }
int sim_vars_world_lowercase(int who) { return who == 4; }   // Sable types in lowercase

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *fill(const char *text, int who, int their) {
    static char out[512];
    SimVarsCtx c = {who, their};
    if (!sim_vars_fill(text, &c, out, sizeof out)) return NULL;
    return out;
}
#define SAME(a, b) ((a) && !strcmp((a), (b)))

int main(void) {
    char s[64], bad[64];
    // number forms
    sim_vars_exact(4108, s, sizeof s); CHECK(!strcmp(s, "4,108"), "%s", s);
    sim_vars_exact(1234567, s, sizeof s); CHECK(!strcmp(s, "1,234,567"), "%s", s);
    sim_vars_exact(7, s, sizeof s); CHECK(!strcmp(s, "7"), "%s", s);
    sim_vars_round(4108, s, sizeof s); CHECK(!strcmp(s, "4,000"), "%s", s);
    sim_vars_round(38, s, sizeof s); CHECK(!strcmp(s, "30"), "rounded down: %s", s);
    sim_vars_round(7, s, sizeof s); CHECK(!strcmp(s, "7"), "%s", s);
    sim_vars_round(350, s, sizeof s); CHECK(!strcmp(s, "300"), "%s", s);
    sim_vars_round(46210, s, sizeof s); CHECK(!strcmp(s, "40,000"), "%s", s);

    // filling, each speaker their own way
    const char *r = fill("I'm at {kills} kills.", 1, -1);
    CHECK(SAME(r, "I'm at 4,000 kills."), "rounding speaker: %s", r ? r : "(skipped)");
    r = fill("I'm at {kills} kills.", 2, -1);
    CHECK(SAME(r, "I'm at 6,233 kills."), "exact speaker: %s", r ? r : "(skipped)");
    r = fill("{kills=} exactly.", 1, -1);
    CHECK(SAME(r, "4,108 exactly."), "forced exact: %s", r ? r : "(skipped)");
    r = fill("Past {kills~}.", 2, -1);
    CHECK(SAME(r, "Past 6,000."), "forced round: %s", r ? r : "(skipped)");
    r = fill("Level {level}.", 1, -1);
    CHECK(SAME(r, "Level 41."), "a level is never rounded: %s", r ? r : "(skipped)");
    CHECK(!fill("Level {level~}.", 1, -1), "no rounded form for a level");
    r = fill("Nice pull, {you}. Welcome to {area}.", 1, -1);
    CHECK(SAME(r, "Nice pull, Elma. Welcome to Primordia."), "%s", r ? r : "(skipped)");
    r = fill("A {brace without end", 1, -1);
    CHECK(SAME(r, "A {brace without end"), "a lone brace is text: %s", r ? r : "(skipped)");

    // a line that can't be filled is skipped
    CHECK(!fill("{friend}, look at this.", 1, -1), "no friend here: skipped");
    CHECK(!fill("It's down to {nemesisrp}.", 1, -1), "no Nemesis up: skipped");
    nemesis_up = 1;
    r = fill("It's down to {nemesisrp}.", 1, -1);
    CHECK(SAME(r, "It's down to 30%."), "%s", r ? r : "(skipped)");
    CHECK(!fill("{their.kills}? Cute.", 1, -1), "their. outside a reply: skipped");
    CHECK(!fill("{nosuch} here.", 1, -1), "unknown: skipped");

    // replies: the speaker it answers, and the same {other}
    r = fill("{their.kills}? Cute. I'm at {kills}.", 2, 1);
    CHECK(SAME(r, "4,108? Cute. I'm at 6,233."), "their numbers in the replier's way (Teodor: exact): %s", r ? r : "(skipped)");
    r = fill("{their.name=}", 2, 1);
    CHECK(!r, "a form on a word: unknown");
    r = fill("{other}, you seeing this?", 1, -1);
    CHECK(SAME(r, "Mags, you seeing this?"), "%s", r ? r : "(skipped)");
    r = fill("{other} never sees anything.", 3, 1);   // Mags's world would pick Oskar; the reply keeps Mags
    CHECK(SAME(r, "Mags never sees anything."), "a reply names the same {other}: %s", r ? r : "(skipped)");

    // a lowercase typer: every value lowercase, but their own name as it is
    r = fill("{name} here. hi {you}, nice work in {area}", 4, -1);
    CHECK(SAME(r, "Sable here. hi elma, nice work in primordia"), "lowercase typer: %s", r ? r : "(skipped)");
    r = fill("{their.name}? sure", 4, 1);
    CHECK(SAME(r, "oskar? sure"), "someone else's name lowercase: %s", r ? r : "(skipped)");

    // a number range: picked each time, within the ends, not a variable by name
    sim_vars_seed(12345);
    int lo_seen = 99, hi_seen = 0, bad_pick = 0;
    for (int i = 0; i < 400; i++) {
        r = fill("I found {23-72} new things.", 1, -1);
        int n = 0;
        if (!r || sscanf(r, "I found %d new things.", &n) != 1 || n < 23 || n > 72) bad_pick = 1;
        if (n < lo_seen) lo_seen = n;
        if (n > hi_seen) hi_seen = n;
    }
    CHECK(!bad_pick, "every pick within 23-72");
    CHECK(lo_seen == 23 && hi_seen == 72, "both ends come up: %d-%d", lo_seen, hi_seen);
    CHECK(!sim_vars_unknown("{23-72} and {0-5}", bad, sizeof bad), "ranges are known");
    CHECK(sim_vars_unknown("{72-23}", bad, sizeof bad), "a backwards range is unknown");
    CHECK(sim_vars_unknown("{5-}", bad, sizeof bad) && sim_vars_unknown("{-5}", bad, sizeof bad), "half a range");
    CHECK(sim_vars_unknown("{their.1-5}", bad, sizeof bad) && sim_vars_unknown("{1-5~}", bad, sizeof bad), "no forms");
    sim_vars_reset();
    sim_vars_said("{kills} kills.", 100);
    CHECK(sim_vars_allowed("I found {23-72} new things.", 100), "a range isn't rationed as a number");

    // the load check
    CHECK(sim_vars_unknown("Hi {you}, {nope}!", bad, sizeof bad) && !strcmp(bad, "{nope}"), "unknown found: %s", bad);
    CHECK(!sim_vars_unknown("Hi {you}, {kills~} and {their.level}.", bad, sizeof bad), "all known");
    CHECK(sim_vars_unknown("{their.you}", bad, sizeof bad), "their. only on the speaker's things");
    CHECK(sim_vars_unknown("{yourlevel~}", bad, sizeof bad), "forms only on tallies");

    // rationing: your name once in 20 minutes
    sim_vars_reset();
    uint64_t t = 100000;
    CHECK(sim_vars_allowed("Hey {you}.", t), "first name line");
    sim_vars_said("Hey {you}.", t);
    CHECK(!sim_vars_allowed("Again, {you}.", t + 600), "10 minutes later: not yet");
    CHECK(sim_vars_allowed("No name here.", t + 600), "other lines go on");
    CHECK(sim_vars_allowed("Again, {you}.", t + 1200), "20 minutes later: yes");
    // a number at most one line in six
    sim_vars_reset();
    CHECK(sim_vars_allowed("{kills} kills.", t), "first number line");
    sim_vars_said("{kills} kills.", t);
    int waited = 0;
    while (!sim_vars_allowed("Level {level}.", t) && waited < 20) sim_vars_said("plain line", t), waited++;
    CHECK(waited == 5, "five plain lines between number lines, got %d", waited);
    sim_vars_said("Level {level}.", t);
    CHECK(!sim_vars_allowed("{yourlevel} already?", t), "right after a number line: no");

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
