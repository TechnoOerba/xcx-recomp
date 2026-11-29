// Chat variables: the engine (sim_vars.h). "{name}" is a variable from the list below. A personal tally (kills,
// tyrants, days) is said the speaker's own way (sim_vars_world_precise): exact, or rounded down to a round number,
// bare, so the line's own words hedge it ("past {kills}", "over {kills}"); "~" or "=" after the name forces one way.
// Levels, ranks and live counts (squad size, task, attempts) are always exact. "{their.name}" is the speaker a reply
// answers. Rationing: a line with {you} at most once in 20 minutes, a line with a number at
// most one in six (squad-wide). {friend} and {other} pick a name once; a reply that names them again gets the same one.
// "{23-72}" is a number picked between the two each time the line is said, for a count that isn't a live value ("I
// found {23-72} new things"); it is not rationed as a number. A speaker who types in lowercase (a cast's "typing:
// lowercase") says every filled value in lowercase too, except their own name.
#include "sim_vars.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { V_NUM = 1, V_SPEAKER = 2, V_YOU = 4, V_PICK = 8, V_TALLY = 16 };   // a number; the speaker's own (their.
static const struct { const char *name; int flags; } known[] = {   // allowed); your name; a name picked once per
                                                                    // exchange; a personal tally (rounded or not)
    {"you", V_YOU}, {"yourdiv", 0}, {"yourlevel", V_NUM}, {"yourclass", 0}, {"yourrank", V_NUM}, {"area", 0},
    {"daytime", 0}, {"weather", 0}, {"yourlast", 0},
    {"name", V_SPEAKER}, {"level", V_NUM | V_SPEAKER}, {"class", V_SPEAKER}, {"div", V_SPEAKER},
    {"rank", V_NUM | V_SPEAKER}, {"days", V_NUM | V_SPEAKER | V_TALLY}, {"kills", V_NUM | V_SPEAKER | V_TALLY},
    {"tyrants", V_NUM | V_SPEAKER | V_TALLY}, {"tasks", V_NUM | V_SPEAKER}, {"melee", V_SPEAKER}, {"ranged", V_SPEAKER},
    {"where", V_SPEAKER}, {"away", V_SPEAKER},
    {"friend", V_PICK}, {"other", V_PICK}, {"online", V_NUM}, {"topdiv", 0}, {"nemesis", 0}, {"nemesisrp", V_NUM},
    {"attempts", V_NUM}, {"task", 0}, {"taskleft", V_NUM},
    // a BLADE from the Scout Console's registry known for one thing (sim_scout_registry_hint, the scout side)
    {"registry.exp_farmer", 0}, {"registry.bonjelium", 0}, {"registry.treasure", 0}, {"registry.timeattack", 0},
    {"registry.lowlevel", 0},
    {"#range", 0},   // "{lo-hi}" (token below): never written by name
};
enum { NKNOWN = sizeof known / sizeof *known, K_RANGE = NKNOWN - 1, YOU_GAP_S = 20 * 60, NUMBER_EVERY = 6,
       RANGE_MAX = 999999 };

// "lo-hi" with 0 <= lo < hi <= RANGE_MAX, digits only: 1 and the two ends, else 0.
static int range_of(const char *name, long *lo, long *hi) {
    char *e;
    if (!isdigit((unsigned char)name[0])) return 0;
    *lo = strtol(name, &e, 10);
    if (*e != '-' || !isdigit((unsigned char)e[1])) return 0;
    *hi = strtol(e + 1, &e, 10);
    return !*e && *lo < *hi && *hi <= RANGE_MAX;
}

// One "{...}" at p (p at the '{'): the name (without "their." and the form), whether it is "their.", the form ('~', '='
// or 0) and the end (after the '}'). Returns the known[] index, -1 unknown, -2 not a variable (no closing brace).
static int token(const char *p, char *name, size_t cap, int *their, int *form, const char **end) {
    const char *close = strchr(p, '}');
    if (!close) return -2;
    const char *s = p + 1;
    *their = !strncmp(s, "their.", 6);
    if (*their) s += 6;
    size_t n = (size_t)(close - s);
    *form = 0;
    if (n && (s[n - 1] == '~' || s[n - 1] == '=')) *form = s[n - 1], n--;
    if (n >= cap) n = cap - 1;
    memcpy(name, s, n), name[n] = 0;
    *end = close + 1;
    long lo, hi;
    if (range_of(name, &lo, &hi)) return *their || *form ? -1 : K_RANGE;
    for (int i = 0; i < K_RANGE; i++)
        if (!strcmp(name, known[i].name)) {
            if (*their && !(known[i].flags & V_SPEAKER)) return -1;   // only the speaker's own things have a "their."
            if (*form && !(known[i].flags & V_TALLY)) return -1;   // only a tally has two ways to be said
            return i;
        }
    return -1;
}

int sim_vars_unknown(const char *text, char *bad, size_t cap) {
    for (const char *p = strchr(text, '{'); p; p = strchr(p + 1, '{')) {
        char name[48];
        int their, form;
        const char *end;
        int k = token(p, name, sizeof name, &their, &form, &end);
        if (k == -1) return snprintf(bad, cap, "%.*s", (int)(strcspn(p, "}") + 1), p), 1;
    }
    return 0;
}

void sim_vars_exact(double v, char *out, size_t cap) {
    long long n = llround(v);
    char d[32];
    snprintf(d, sizeof d, "%lld", n < 0 ? -n : n);
    size_t len = strlen(d), o = 0;
    char buf[48];
    if (n < 0) buf[o++] = '-';
    for (size_t i = 0; i < len; i++) {
        if (i && (len - i) % 3 == 0) buf[o++] = ',';
        buf[o++] = d[i];
    }
    buf[o] = 0;
    snprintf(out, cap, "%s", buf);
}

// As people say a tally, rounded down so "past" or "over" in the line stays true: under 20 exactly, then to the ten,
// the hundred, the thousand, and above 20,000 to the ten thousand (4,108 -> "4,000", 38 -> "30").
void sim_vars_round(double v, char *out, size_t cap) {
    double a = fabs(v);
    if (a < 20) return sim_vars_exact(v, out, cap);
    double step = a < 100 ? 10 : a < 1000 ? 100 : a < 20000 ? 1000 : 10000;
    double f = floor(a / step) * step;
    sim_vars_exact(v < 0 ? -f : f, out, cap);
}

static char picked_friend[64], picked_other[64];   // the names {friend} and {other} gave last, for a reply to reuse
static uint64_t range_state = 0x2545F4914F6CDD1Dull;   // the "{lo-hi}" picks (xorshift64*): the clock, or a test's seed
static int range_seeded;

void sim_vars_seed(uint64_t s) { range_state = s ? s : 0x2545F4914F6CDD1Dull, range_seeded = 1; }
static long range_pick(long lo, long hi) {
    if (!range_seeded) sim_vars_seed(range_state ^ (uint64_t)time(NULL) * 0x9E3779B97F4A7C15ull);
    range_state ^= range_state >> 12, range_state ^= range_state << 25, range_state ^= range_state >> 27;
    return lo + (long)((range_state * 0x2545F4914F6CDD1Dull >> 11) % (uint64_t)(hi - lo + 1));
}

int sim_vars_fill(const char *text, const SimVarsCtx *c, char *out, size_t cap) {
    char buf[512];
    size_t o = 0;
    char pf[64] = "", po[64] = "";
    int lower = c->who >= 0 && sim_vars_world_lowercase(c->who);
    for (const char *p = text; *p;) {
        if (*p != '{') {
            if (o + 1 < sizeof buf) buf[o++] = *p;
            p++;
            continue;
        }
        char name[48], val[128] = "";
        int their, form;
        const char *end;
        int k = token(p, name, sizeof name, &their, &form, &end);
        if (k == -2) {   // a lone brace is text
            if (o + 1 < sizeof buf) buf[o++] = *p;
            p++;
            continue;
        }
        if (k < 0) return 0;
        if (k == K_RANGE) {   // a fresh pick only when the line is said (out set), so a check doesn't use one up
            long lo, hi;
            range_of(name, &lo, &hi);
            sim_vars_exact(out ? range_pick(lo, hi) : lo, val, sizeof val);
            size_t n = strlen(val);
            if (o + n < sizeof buf) memcpy(buf + o, val, n), o += n;
            p = end;
            continue;
        }
        int who = their ? c->their : c->who;
        if (their && who < 0) return 0;   // "their." outside a reply
        double num = 0;
        int got;
        const char *picked = !strcmp(name, "friend") ? picked_friend : picked_other;
        if ((known[k].flags & V_PICK) && c->their >= 0 && *picked) {   // a reply: the same person as the line it answers
            snprintf(val, sizeof val, "%s", picked);
            got = 1;
        } else got = sim_vars_world(name, who, val, sizeof val, &num);
        if (!got) return 0;
        if (got == 2) {
            int exact = !(known[k].flags & V_TALLY) || form == '=' || (form != '~' && sim_vars_world_precise(c->who));
            if (exact) sim_vars_exact(num, val, sizeof val);
            else sim_vars_round(num, val, sizeof val);
        }
        if (!strcmp(name, "friend")) snprintf(pf, sizeof pf, "%s", val);
        if (!strcmp(name, "other")) snprintf(po, sizeof po, "%s", val);
        if (lower && !(!their && !strcmp(name, "name")))   // as they type it; their own name they always get right
            for (char *q = val; *q; q++) *q = (char)tolower((unsigned char)*q);
        size_t n = strlen(val);
        if (o + n < sizeof buf) memcpy(buf + o, val, n), o += n;
        p = end;
    }
    buf[o] = 0;
    if (!out) return 1;
    if (*pf) snprintf(picked_friend, sizeof picked_friend, "%s", pf);
    if (*po) snprintf(picked_other, sizeof picked_other, "%s", po);
    snprintf(out, cap, "%s", buf);
    return 1;
}

// What a line's variables are, for the rationing: bit 1 your name, bit 2 a number.
static int var_kinds(const char *text) {
    int r = 0;
    for (const char *p = strchr(text, '{'); p; p = strchr(p + 1, '{')) {
        char name[48];
        int their, form;
        const char *end;
        int k = token(p, name, sizeof name, &their, &form, &end);
        if (k < 0) continue;
        if (known[k].flags & V_YOU) r |= 1;
        if (known[k].flags & V_NUM) r |= 2;
    }
    return r;
}

static uint64_t you_at;          // the last line with your name
static int since_number = 1000;  // lines said since the last one with a number

int sim_vars_allowed(const char *text, uint64_t now) {
    int k = var_kinds(text);
    if ((k & 1) && you_at && now < you_at + YOU_GAP_S) return 0;
    if ((k & 2) && since_number < NUMBER_EVERY - 1) return 0;
    return 1;
}

void sim_vars_said(const char *text, uint64_t now) {
    int k = var_kinds(text);
    if (k & 1) you_at = now;
    since_number = (k & 2) ? 0 : since_number + 1;
}

void sim_vars_reset(void) {
    you_at = 0, since_number = 1000;
    picked_friend[0] = picked_other[0] = 0;
}
