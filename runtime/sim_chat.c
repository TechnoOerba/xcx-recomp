// Simulated online's squad chat (Living Mira): the standouts who talk
// ("talkers") say their lines in the feed, as the game's own top-left notice 44 (MNU_SocialInfo's "BLADE Scouted" row,
// two lines and a portrait) retitled "Squad Chat" (sim_text.c): the speaker's name, then the line.
//
// The lines are data: tools/data/sim-online/lines.txt, in the content packs' text format ("sim-online 1"), embedded
// here and read at the first look. Generated from our approved design (the generator is not in
// this repository); our own writing. A "|" in a line splits it into two notices (say below).
//
// When someone speaks:
// - A chat every 7-12 minutes at Steady Squad activity (10-16 Quiet, 4-8 Lively) with five or more talkers in the
//   squad, longer as they thin out (one talker: five times as long); about one gap in eight is a 20-30 minute lull.
//   An exchange (a line, then the other's reply 4-8 s later) counts as one chat.
// - Things that happen (you join, squad tasks start, a target clears, all five, you follow a talker, a talker follows
//   you back (a friendly talker's "I followed you" line, firstfollow, the first time), a talker arrives (a returner's
//   comeback line, return; a friend of yours arriving is noted by someone else, friendjoin), your level milestones,
//   coming back after days away, visits, a division change) get a
//   line 5-20 s later when the last chat was 3 or more minutes ago, and restart the timer; otherwise they pass.
//   Joining gets a round of welcomes (every friend in the squad, and one or two more), all five a cheer or two more.
// - Picking a division: once its scene is over, everyone of that division who is on welcomes you,
//   one after another; on a switch, a friend or regular from the old division then says goodbye.
// - Only talkers in your squad speak, except visit / home / back after days, which come from people you know in your
//   division who are online (friends, or faces you've played with), and the division welcome and goodbye.
// - A speaker's lines for one trigger all play before any of them repeats (kept across sessions), none twice in a
//   session; not the same voice twice in a row while another talker is here, except a friend or an echo. Echoes may
//   reuse a line in a session once their fitting ones are used up (memories still once each).
// - Lead talkers weigh double only in a squad of four or more talkers; echoes react to what happens more than others.
// Relationship stages, per talker: new, familiar after an hour in a squad together, friend (the game's friendship:
// followed and followed back), old friend once friends with ten hours together. Echo memories are now and then (about
// one chat in seven of an echo's): light ones to anyone, personal to friends, deep to old friends; numbered ones after
// the lower ones. Duo partners come from the cast (sim_roster_partner).
// Saved in <profile>/sim-online/chat.txt, keyed by the talker's id (a slug of the name, the packs' id).
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "sim_cast.h"
#include "sim_cards.h"
#include "sim_vars.h"
void sim_vars_world_poll(void);   // sim_vars_world.c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int rt_world_loaded(void);   // romfs_mods.c

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"   // the runtime builds as C17; clang has #embed in every mode
static const char builtin_lines[] = {
#embed "../tools/data/sim-online/lines.txt"
    , 0};
// Scouting tips: threads that teach the Scout Console, each held back to the level it helps at and
// to builds with the console's registry ("needs: ... scout").
static const char builtin_scout_tips[] = {
#embed "../tools/data/sim-online/scout-tips.txt"
    , 0};
#pragma clang diagnostic pop

#define NOTICE_CHAT 44u          // "BLADE Scouted", retitled Squad Chat (sim_text.c)
#define GAME_DATA 0x1dc1408ull   // the game data object (its avatar's level at +0xf8 + 0x7a)
#define CLOCK 0x1FEFC38ull       // the game's clock object: +0x30 f32 = hour * 1800 + minute * 30

// ---- the data

enum Trig {
    T_JOIN, T_TASKS, T_TARGET, T_HELPED, T_ALL5, T_FOLLOW, T_FRIEND, T_FRIENDJOIN, T_NIGHT, T_MORNING, T_LOW, T_HIGH,
    T_VISIT, T_HOME, T_BACK, T_DIVCHANGE, T_LEVELUP, T_YOURLEVEL, T_CLASSRANK, T_INGAME, T_RIVAL, T_SAMEDIV, T_DUO,
    T_ALONE, T_RETURN, T_FIRSTFOLLOW, T_IDLE, T_MEMORY, T_STAGE, T_NEWDIV, T_COUNT
};
static const char *const trig_names[T_COUNT] = {
    "join", "tasks", "target", "helped", "all5", "follow", "friend", "friendjoin", "night", "morning", "low", "high",
    "visit", "home", "back", "divchange", "levelup", "yourlevel", "classrank", "ingame", "rival", "samediv", "duo",
    "alone", "return", "firstfollow", "idle", "memory", "stage", "newdiv"};
enum { ST_ANY, ST_NEW, ST_FAMILIAR, ST_FRIEND, ST_OLD };
enum { D_NONE, D_LIGHT, D_PERSONAL, D_DEEP };
enum { MT_ANY, MT_DAWN, MT_DAY, MT_SUNSET, MT_NIGHT };

typedef struct {
    uint16_t who;                    // speaker index
    uint8_t trig, stage, depth, mira;
    uint16_t num;                    // memories: order; level lines: the level
    uint32_t hash;                   // who + text, for the saved played list
    const char *text;
    uint8_t played, session;         // ever (since the last cycle), this session
} Line;
typedef struct {
    char id[72];   // the standout's key (sim_cast.h), up to "<pack>/<key>"
    int pool;                        // pool slot (-1: not in this roster)
    const char *name;
    uint8_t regular, echo, rival, duo;
    int partner;                     // speaker index of a duo partner, -1
    int division;
    uint32_t minutes;                // in a squad together (saved)
    uint8_t stage_said;              // the highest stage whose stage line was said (saved)
    uint8_t samediv_said;            // (saved)
    uint64_t last_at;                // last line (this run)
    uint8_t in, was_in, followed, friend_, known;   // this look
    uint16_t next_memory;            // a numbered memory waiting to follow the one just told
    uint64_t met_at, met_before;     // the last minute in a squad together (saved); as it was at load ({away})
} Speaker;
typedef struct {
    uint16_t a, b;
    const char *la, *lb;
    uint32_t hash;
    uint8_t played, session;
} Exchange;

// Banter (real squads ask things, newbie questions, complaints, and others answer or throw it back):
// a thread is an opener and the replies it may get. "[thread <id>]", "open <key|any>: text", "reply <key|any>: text",
// optional "when: night". A reply for a key plays only when that talker is here; "any" goes to whoever is.
// "needs: level>=N scout" holds a thread back until you are that level (a tip that lands when it's useful, never
// early) and, with "scout", until the Scout Console's registry is there (sim_scout_registry_hint). A need this build
// can't check (chapter, skell, flags for now) keeps the thread off, so a pack written for later builds stays quiet.
typedef struct { int16_t who; const char *text; } Reply;   // who -1: anyone here
typedef struct {
    int16_t opener;    // speaker, -1 anyone here
    const char *open;
    uint16_t r0, nr;   // its replies in reps[]
    uint8_t night;     // only late at night (local 22-4)
    uint8_t need_level, need_scout, need_unknown;
    uint32_t hash;
    uint8_t played, session;
} Thread;

// Room for packs: a speaker for every standout the cast can hold (and a few ids nobody has), about four times the
// built-in lines, exchanges and threads.
enum { MAX_LINES = 4096, MAX_SPEAKERS = SIM_CAST_MAX + 32, MAX_EX = 512, MAX_THREADS = 512, MAX_REPLIES = 3072 };
static Line lines[MAX_LINES];
static Speaker spk[MAX_SPEAKERS];
static Exchange ex[MAX_EX];
static Thread th[MAX_THREADS];
static Reply reps[MAX_REPLIES];
static int nlines, nspk, nex, nth, nreps, loaded;
static char *text_store;   // the parsed copy of the data (the lines point into it)

static uint32_t fnv(const char *a, const char *b) {
    uint32_t h = 2166136261u;
    for (const char *p = a; p && *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    h = (h ^ 0x1f) * 16777619u;
    for (const char *p = b; p && *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    return h;
}

static int speaker(const char *id) {
    for (int i = 0; i < nspk; i++)
        if (!strcmp(spk[i].id, id)) return i;
    if (nspk == MAX_SPEAKERS) return -1;
    Speaker *s = &spk[nspk];
    memset(s, 0, sizeof *s);
    snprintf(s->id, sizeof s->id, "%s", id);
    s->pool = -1, s->partner = -1, s->division = -1;
    return nspk++;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

// One "<trigger> [modifiers]: text" row of a [lines] block.
static const char *parse_where = "lines.txt";   // for the log: the built-in lines or "<pack>: <file>"
static int parse_full;                           // rows dropped because a table was full (logged once per file)

static void parse_line(int who, char *key, char *text, int at) {
    if (nlines == MAX_LINES) { parse_full++; return; }
    Line l = {0};
    l.who = (uint16_t)who, l.text = text, l.trig = 255;
    int first = 1;
    for (char *w = strtok(key, " "); w; w = strtok(NULL, " "), first = 0) {
        if (first) {
            for (int t = 0; t < T_COUNT; t++)
                if (!strcmp(w, trig_names[t])) l.trig = (uint8_t)t;
            if (l.trig == 255) {
                rt_log("sim chat: %s line %d: unknown trigger '%s' (skipped)", parse_where, at, w);
                return;
            }
        } else if (!strcmp(w, "new")) l.stage = ST_NEW;
        else if (!strcmp(w, "familiar")) l.stage = ST_FAMILIAR;
        else if (!strcmp(w, "friend")) l.stage = ST_FRIEND;
        else if (!strcmp(w, "old")) l.stage = ST_OLD;
        else if (!strcmp(w, "light")) l.depth = D_LIGHT;
        else if (!strcmp(w, "personal")) l.depth = D_PERSONAL;
        else if (!strcmp(w, "deep")) l.depth = D_DEEP;
        else if (!strcmp(w, "dawn")) l.mira = MT_DAWN;
        else if (!strcmp(w, "day")) l.mira = MT_DAY;
        else if (!strcmp(w, "sunset")) l.mira = MT_SUNSET;
        else if (!strcmp(w, "night")) l.mira = MT_NIGHT;
        else if (*w >= '0' && *w <= '9') l.num = (uint16_t)atoi(w);
        else {
            rt_log("sim chat: %s line %d: unknown modifier '%s' (skipped)", parse_where, at, w);
            return;
        }
    }
    char bad[64];
    if (sim_vars_unknown(text, bad, sizeof bad)) {
        rt_log("sim chat: %s line %d: unknown variable %s (skipped)", parse_where, at, bad);
        return;
    }
    l.hash = fnv(spk[who].id, text);
    lines[nlines++] = l;
}

// The pack whose file parse() reads (NULL: the built-in lines). A key in a pack's file names its own characters
// without the "<pack>/" in front (sim_cast.c sim_cast_full_key).
static const char *parse_pack;
static int speaker_key(const char *k) {
    char full[96];
    sim_cast_full_key(parse_pack, k, full, sizeof full);
    if (parse_pack && sim_cast_find(full) < 0) {   // the built-in lines may name someone a pack removed: kept off
        rt_log("sim chat: %s: '%s' isn't in the cast (its rows skipped)", parse_where, k);
        return -2;   // not -1, which a thread row reads as "anyone here"
    }
    int w = speaker(full);
    return w < 0 ? -2 : w;
}
static int is_speaker(const char *k, int who) {
    char full[96];
    sim_cast_full_key(parse_pack, k, full, sizeof full);
    return !strcmp(full, spk[who].id);
}
// "replace: all" or "replace: <trigger> ..." in a [lines] block: that speaker's earlier lines (all, or those
// triggers') go, so a pack can rewrite what a character says.
static int parse_replaced;   // lines a pack's "replace:" dropped
static void replace_lines(int who, char *what) {
    int all = !strcmp(what, "all"), o = 0;
    uint8_t drop[T_COUNT] = {0};
    for (char *w = strtok(what, " "); w && !all; w = strtok(NULL, " "))
        for (int t = 0; t < T_COUNT; t++)
            if (!strcmp(w, trig_names[t])) drop[t] = 1;
    for (int i = 0; i < nlines; i++)
        if (!(lines[i].who == who && (all || drop[lines[i].trig]))) lines[o++] = lines[i];
    parse_replaced += nlines - o;
    nlines = o;
}

static void parse(const char *src) {
    size_t n = strlen(src);
    text_store = malloc(n + 1);
    if (!text_store) return;
    memcpy(text_store, src, n + 1);
    parse_full = 0;
    enum { NONE, LINES, EXCH, THREAD } block = NONE;
    int who = -1, at = 0;
    Exchange *e = NULL;
    Thread *t = NULL;
    for (char *p = text_store, *next;; p = next) {
        if (!p || !*p || *trim(p) == '[') {   // a thread is kept once it has an opener and a reply
            if (t && t->open && t->nr) nth++;
            else if (t) nreps = t->r0;
            t = NULL;
            if (!p || !*p) break;
        }
        next = strchr(p, '\n');
        if (next) *next++ = 0;
        at++;
        char *s = trim(p);
        if (!*s || *s == '#') continue;
        if (*s == '[') {
            char *close = strchr(s, ']');
            if (close) *close = 0;
            block = NONE, e = NULL;
            if (!strncmp(s + 1, "lines ", 6)) block = LINES, who = speaker_key(trim(s + 7));
            else if (!strncmp(s + 1, "exchange ", 9) && nex < MAX_EX) block = EXCH, e = &ex[nex], memset(e, 0, sizeof *e);
            else if (!strncmp(s + 1, "exchange ", 9) || (!strncmp(s + 1, "thread ", 7) && nth == MAX_THREADS)) parse_full++;
            else if (!strncmp(s + 1, "thread ", 7)) {
                block = THREAD, t = &th[nth], memset(t, 0, sizeof *t);
                t->opener = -2, t->r0 = (uint16_t)nreps, t->hash = fnv(parse_pack ? parse_pack : "", trim(s + 8));
            }
            continue;
        }
        char *colon = strchr(s, ':');
        if (!colon) continue;
        *colon = 0;
        char *key = trim(s), *val = trim(colon + 1);
        if (block == THREAD && t) {
            char *sp = strchr(key, ' ');
            const char *w = sp ? trim(sp + 1) : "";
            if (sp) *sp = 0;
            int ww = !strcmp(w, "any") ? -1 : *w ? speaker_key(w) : -3;
            if (!strcmp(key, "when")) t->night = !strcmp(val, "night");
            else if (!strcmp(key, "needs")) {
                for (char *n = strtok(val, " "); n; n = strtok(NULL, " ")) {
                    if (!strncmp(n, "level>=", 7)) t->need_level = (uint8_t)atoi(n + 7);
                    else if (!strcmp(n, "scout")) t->need_scout = 1;
                    else t->need_unknown = 1, rt_log("sim chat: %s line %d: need '%s' can't be checked yet "
                                                     "(thread kept off)", parse_where, at, n);
                }
            } else if (!strcmp(key, "open") && ww >= -1 && !t->open) t->opener = (int16_t)ww, t->open = val;
            else if (!strcmp(key, "reply") && ww >= -1 && nreps == MAX_REPLIES) parse_full++;
            else if (!strcmp(key, "reply") && ww >= -1)
                reps[nreps].who = (int16_t)ww, reps[nreps++].text = val, t->nr++;
            else rt_log("sim chat: %s line %d: '%s' isn't a thread row (skipped)", parse_where, at, key);
            continue;
        }
        if (block == LINES && who >= 0 && !strcmp(key, "replace")) replace_lines(who, val);
        else if (block == LINES && who >= 0) parse_line(who, key, val, at);
        else if (block == EXCH && e) {
            if (!strcmp(key, "with")) {
                char *b = strchr(val, ' ');
                if (!b) continue;
                *b = 0;
                int a = speaker_key(val), bb = speaker_key(trim(b + 1));
                if (a < 0 || bb < 0) { e = NULL; continue; }   // dropped: a speaker is missing
                e->a = (uint16_t)a, e->b = (uint16_t)bb;
            } else if (!strcmp(key, "when")) {
                if (strcmp(val, "idle")) rt_log("sim chat: %s line %d: exchanges are idle chat for now", parse_where, at);
            } else if (e->a != e->b && is_speaker(key, e->a) && !e->la) e->la = val;
            else if (is_speaker(key, e->b) && !e->lb) e->lb = val;
            if (e->la && e->lb && !e->hash) e->hash = fnv(e->la, e->lb), nex++;
        }
    }
    if (parse_full) rt_log("sim chat: %s: %d rows skipped, the chat's tables are full", parse_where, parse_full);
}

// ---- saved state: <profile>/sim-online/chat.txt

static uint64_t last_seen_saved;   // the last time we were in a squad (unix seconds)
static int division_saved = -2, level_saved = -1;
static int dirty;
static uint32_t *played_saved;   // hashes read before the lines were matched
static int nplayed_saved;

static void state_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/chat.txt", cfg && cfg->profile ? cfg->profile : ".");
}

static int fresh_state(void);

static void state_load(void) {
    char path[1300];
    state_path(path, sizeof path);
    uint64_t n = 0;
    char *t = fresh_state() ? NULL : (char *)plat_file_read(path, &n);
    int cap = 0;
    for (char *p = t; p && *p;) {
        char *next = strchr(p, '\n');
        if (next) *next++ = 0;
        char id[80];
        unsigned a = 0, b = 0, c = 0;
        unsigned long long u = 0;
        if (sscanf(p, "seen %llu", &u) == 1) last_seen_saved = u;
        else if (sscanf(p, "division %d", &division_saved) == 1) {
        } else if (sscanf(p, "level %d", &level_saved) == 1) {
        } else if (sscanf(p, "t %79s %u %u %u %llu", id, &a, &b, &c, &u) >= 2) {
            int k = speaker(id);
            if (k >= 0) spk[k].minutes = a, spk[k].stage_said = (uint8_t)b, spk[k].samediv_said = (uint8_t)c;
            if (k >= 0) spk[k].met_at = spk[k].met_before = u;
        } else if (sscanf(p, "p %x", &a) == 1) {
            if (nplayed_saved == cap) {
                cap = cap ? cap * 2 : 256;
                uint32_t *q = realloc(played_saved, (size_t)cap * 4);
                if (!q) break;
                played_saved = q;
            }
            played_saved[nplayed_saved++] = a;
        }
        p = next;
    }
    free(t);
    for (int k = 0; k < nplayed_saved; k++) {
        for (int i = 0; i < nlines; i++)
            if (lines[i].hash == played_saved[k]) lines[i].played = 1;
        for (int i = 0; i < nex; i++)
            if (ex[i].hash == played_saved[k]) ex[i].played = 1;
        for (int i = 0; i < nth; i++)
            if (th[i].hash == played_saved[k]) th[i].played = 1;
    }
    free(played_saved), played_saved = NULL;
}

static void state_save(void) {
    if (!dirty) return;
    dirty = 0;
    size_t cap = 256 + (size_t)nspk * 64 + (size_t)(nlines + nex + nth) * 12, o = 0;
    char *buf = malloc(cap);
    if (!buf) return;
    o += (size_t)snprintf(buf + o, cap - o, "# simulated online squad chat (sim_chat.c)\nseen %llu\ndivision %d\nlevel %d\n",
                          (unsigned long long)last_seen_saved, division_saved, level_saved);
    for (int k = 0; k < nspk; k++)
        if (spk[k].minutes || spk[k].stage_said || spk[k].samediv_said || spk[k].met_at)
            o += (size_t)snprintf(buf + o, cap - o, "t %s %u %u %u %llu\n", spk[k].id, spk[k].minutes, spk[k].stage_said,
                                  spk[k].samediv_said, (unsigned long long)spk[k].met_at);
    for (int i = 0; i < nlines; i++)
        if (lines[i].played) o += (size_t)snprintf(buf + o, cap - o, "p %08x\n", lines[i].hash);
    for (int i = 0; i < nex; i++)
        if (ex[i].played) o += (size_t)snprintf(buf + o, cap - o, "p %08x\n", ex[i].hash);
    for (int i = 0; i < nth; i++)
        if (th[i].played) o += (size_t)snprintf(buf + o, cap - o, "p %08x\n", th[i].hash);
    char path[1300], dir[1300];
    state_path(path, sizeof path);
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, plat_file_mkdir_p(dir);
    plat_file_write_atomic(path, buf, o);
    free(buf);
}

// ---- test knobs (sim_chat_knobs below; all off in a normal run)

static int knob_gap = -1;           // XCX_SIM_CHAT_GAP: seconds between chats (and react after half of it)
static const char *knob_say;        // XCX_SIM_CHAT_SAY: lines to say now, "<id>:<trigger>,..."
static const char *knob_vars;       // XCX_SIM_CHAT_VARS: lines of our own with variables, "<id>: text;<id>>: reply;..."
static int knob_fresh;              // XCX_SIM_CHAT_FRESH=1: start from no saved state (it is still written)
static void knobs_read(void);
static void knob_divwas(void);
static void knob_together(void);
static int fresh_state(void) { return knob_fresh; }

// ---- the world as the chat sees it

static uint64_t now_s(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec;
}

static uint64_t rng = 0x5C4A7u;
static uint32_t rnd(void) {   // xorshift; seeded from the clock at the first look
    rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
    return (uint32_t)(rng >> 16);
}
static int chance(double p) { return (rnd() % 10000u) < (unsigned)(p * 10000.0); }
static int between(int lo, int hi) { return lo + (int)(rnd() % (unsigned)(hi - lo + 1)); }

static int player_level(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? *(const uint64_t *)(uintptr_t)(m->base + GAME_DATA) : 0;
    return g ? *(const uint8_t *)(uintptr_t)(g + 0xf8 + 0x7a) : 0;
}

// Is the Scout Console's registry there (the scout-console branch's sim_registry.c; a weak stub in sim_vars_world.c
// says no)? Every role has entries in the built-in registry, so one answer is enough.
int sim_scout_registry_hint(const char *role, char *out, int cap);
static int scout_registry(void) {
    char n[64];
    return sim_scout_registry_hint("lowlevel", n, (int)sizeof n);
}

static int local_hour(void) {
    const char *e = cfg_get("XCX_SIM_HOUR");   // the roster's test knob: pretend the local hour is this
    if (e && *e) return atoi(e) % 24;
    time_t t = time(NULL);
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm.tm_hour;
}

// Mira's own clock, by the kind of light: dawn 5-7, day 7-17, sunset 17-19:30, night after; MT_ANY when unread.
static int mira_time(void) {
    const RtLoaded *m = ldr_module(0);
    if (!m || !rt_world_loaded()) return MT_ANY;
    float f = *(const float *)(uintptr_t)(m->base + CLOCK + 0x30);
    if (!(f >= 0 && f < 24 * 1800.0f)) return MT_ANY;
    double h = f / 1800.0;
    return h >= 5 && h < 7 ? MT_DAWN : h >= 7 && h < 17 ? MT_DAY : h >= 17 && h < 19.5 ? MT_SUNSET : MT_NIGHT;
}

// The game's event state (frame_rate.c xcx_cutscene): 0 in play, 2 or more while a cutscene runs.
#define EVENT_STATE 0x1fefaf4ull
static int in_cutscene(void) {
    const RtLoaded *m = ldr_module(0);
    return m && *(const uint32_t *)(uintptr_t)(m->base + EVENT_STATE) >= 2;
}

static int stage_of(const Speaker *s) {
    if (s->friend_) return s->minutes >= 600 ? ST_OLD : ST_FRIEND;
    return s->minutes >= 60 ? ST_FAMILIAR : ST_NEW;
}

// Match the lines' speakers to the roster's standouts, by their key (sim_cast.h).
static void match_roster(void) {
    for (int id = 0; id < 512; id++) {
        const char *key = sim_roster_standout_key(id), *name;
        int div;
        if (!key || !sim_roster_member(id, &name, &div)) continue;
        for (int k = 0; k < nspk; k++)
            if (!strcmp(spk[k].id, key)) spk[k].pool = id, spk[k].name = name, spk[k].division = div;
    }
    for (int k = 0; k < nspk; k++) {   // duos: the cast says who is whose partner
        int p = spk[k].pool >= 0 ? sim_roster_partner(spk[k].pool) : -1;
        for (int j = 0; p >= 0 && j < nspk; j++)
            if (spk[j].pool == p) spk[k].partner = j, spk[k].duo = 1;
    }
    int unmatched = 0;
    for (int k = 0; k < nspk; k++) unmatched += spk[k].pool < 0;
    rt_log("sim chat: %d lines, %d exchanges, %d speakers (%d not in this roster), %d threads", nlines, nex, nspk, unmatched,
           nth);
}

// Speaker kinds from what they say (the cast's own kinds come with the packs): echoes, rivals and lead talkers by their
// lines. Duo partners come from the cast (match_roster).
static void kinds(void) {
    for (int i = 0; i < nlines; i++) {
        Speaker *s = &spk[lines[i].who];
        if (lines[i].trig == T_MEMORY) s->echo = 1;
        if (lines[i].trig == T_RIVAL || lines[i].trig == T_SAMEDIV) s->rival = 1;
        if (lines[i].trig == T_YOURLEVEL || lines[i].trig == T_STAGE) s->regular = 1;   // the lead talkers
    }
}

// ---- choosing and saying

static uint64_t last_chat, next_chat, joined_at;   // joined_at: this squad (the log's times count from it)
static int last_speaker = -1;
static struct { int a; uint64_t at; const char *text; } reply;   // an exchange's second half, due at `at`

// A line in two parts ("first|second", for a thought that needs more room; the writing keeps these rare) goes up as two
// notices from the same speaker, the feed's few seconds apart, and counts as one chat.
// With simulated online's own notices (sim_cards.c) a line is a card: an exchange's reply goes under the exchange's
// first line, a thread's replies under its opener (other lines may come between), and a two-part line is one card
// (three lines have room for it).
static uint32_t exchange_card, thread_card;
enum { TYPING_LEAD_S = 8 };   // a reply's typing card shows from this long before the reply (sim_chat_poll)
static int exchange_who = -1, thread_who = -1;   // who said the exchange's first line / opened the thread (pool)
static int is_reply(const char *why) { return !strcmp(why, "reply") || !strcmp(why, "thread reply"); }
static uint32_t parent_for(const char *why) { return !strcmp(why, "reply") ? exchange_card : thread_card; }

// The chat variables (sim_vars.h): the pool id of the speaker a line answers, for "{their.}".
static int answers(const char *why) { return !strcmp(why, "reply") ? exchange_who : !strcmp(why, "thread reply") ? thread_who : -1; }
static int vars_ok(int who, int their, const char *text) {   // can it be said now: filled and within the rationing
    if (!strchr(text, '{')) return 1;
    SimVarsCtx c = {who >= 0 ? spk[who].pool : -1, their};
    return sim_vars_allowed(text, now_s()) && sim_vars_fill(text, &c, NULL, 0);
}

static void say(int who, const char *text_in, const char *why) {
    char buf[400], filled[400];
    const char *text = text_in;
    if (strchr(text_in, '{')) {   // the variables, filled now; one with no value skips the line
        SimVarsCtx c = {spk[who].pool, answers(why)};
        if (!sim_vars_fill(text_in, &c, filled, sizeof filled)) {
            rt_log("sim chat: %s (%s): skipped, a variable has no value now: %s", spk[who].id, why, text_in);
            if (is_reply(why)) sim_card_drop_typing(spk[who].pool);
            return;
        }
        text = filled;
    }
    sim_vars_said(text_in, now_s());
    const char *name = spk[who].name ? spk[who].name : spk[who].id, *bar = strchr(text, '|');
    if (sim_cards_on()) {
        if (sim_online_joined()) {
            snprintf(buf, sizeof buf, "%s", text);
            for (char *b = buf; *b; b++)
                if (*b == '|') *b = ' ';
            uint32_t id = sim_card_post(SIM_CARD_CHAT, spk[who].pool, is_reply(why) ? parent_for(why) : 0, name, NULL, buf);
            if (strstr(why, "exchange")) exchange_card = id;
            if (!strcmp(why, "thread open")) thread_card = id;
        }
    } else {
        snprintf(buf, sizeof buf, "%s\n%.*s", name, bar ? (int)(bar - text) : (int)strlen(text), text);
        sim_notice_queue_from(NOTICE_CHAT, buf, spk[who].pool);   // the speaker's own portrait
        if (bar) snprintf(buf, sizeof buf, "%s\n%s", name, bar + 1), sim_notice_queue_from(NOTICE_CHAT, buf, spk[who].pool);
    }
    if (strstr(why, "exchange")) exchange_who = spk[who].pool;
    if (!strcmp(why, "thread open")) thread_who = spk[who].pool;
    spk[who].last_at = now_s();
    last_speaker = who;
    rt_log("sim chat: %llus %s (%s): %s", (unsigned long long)(now_s() - joined_at), spk[who].id, why, text);
}

// May line l be said now (its stage, depth, time on Mira, order, level)? relax: a line said this session may come again
// (echoes, once their fitting lines are used up; : echoes get exceptions to the repeat rules).
static int fits(const Line *l, int stage, int mira, int level, int relax) {
    if (l->session && !relax) return 0;
    if (l->stage && l->stage != stage) return 0;
    if (l->depth == D_PERSONAL && stage < ST_FRIEND) return 0;
    if (l->depth == D_DEEP && stage < ST_OLD) return 0;
    if (l->mira && l->mira != mira) return 0;
    if (l->trig == T_MEMORY && l->num)   // numbered memories: after every lower one of the same speaker
        for (int i = 0; i < nlines; i++)
            if (lines[i].who == l->who && lines[i].trig == T_MEMORY && lines[i].num && lines[i].num < l->num &&
                !lines[i].played)
                return 0;
    if (l->trig == T_YOURLEVEL && l->num && level >= 0 && l->num != level) return 0;
    return 1;
}

// A line of speaker who for trigger t (stage-specific lines first, most of the time), or -1. A speaker's lines for one
// trigger (a handful, e.g. Oskar's greetings) all play before any of them repeats, and none twice in a session; an
// echo may say a non-memory line again once its fitting ones have played this session.
static int pick_line(int who, int t, int level) {
    int stage = stage_of(&spk[who]), mira = mira_time();
    if (t == T_MEMORY && spk[who].next_memory) {   // a follow-up right after the memory it follows
        for (int i = 0; i < nlines; i++)
            if (lines[i].who == who && lines[i].trig == T_MEMORY && lines[i].num == spk[who].next_memory &&
                !lines[i].played && fits(&lines[i], stage, mira, level, 0))
                return i;
    }
    int cand[256], n = 0, staged[256], ns = 0, any = 0;
    int passes = spk[who].echo && t != T_MEMORY ? 3 : 2;
    for (int pass = 0; pass < passes && !n; pass++) {
        n = ns = 0;
        for (int i = 0; i < nlines && n < 256; i++) {
            const Line *l = &lines[i];
            if (l->who != who || l->trig != t || !fits(l, stage, mira, level, pass == 2)) continue;
            if (!vars_ok(who, -1, l->text)) continue;
            any = 1;
            if (l->played && pass == 0) continue;
            cand[n++] = i;
            if (l->stage) staged[ns++] = i;
        }
        if (!n && any && pass == 0)   // all played: a new cycle for this speaker and trigger
            for (int i = 0; i < nlines; i++)
                if (lines[i].who == who && lines[i].trig == t) lines[i].played = 0;
    }
    if (!n) return -1;
    return ns && chance(0.6) ? staged[rnd() % (unsigned)ns] : cand[rnd() % (unsigned)n];
}

static void said(int i) {
    Line *l = &lines[i];
    l->played = l->session = 1, dirty = 1;
    Speaker *s = &spk[l->who];
    s->next_memory = 0;
    if (l->trig == T_MEMORY && l->num) {   // a lead whose follow-up is the next number: tell that next
        for (int k = 0; k < nlines; k++)
            if (lines[k].who == l->who && lines[k].trig == T_MEMORY && lines[k].num == l->num + 1) s->next_memory = l->num + 1;
    }
}

static int say_line(int who, int t, int level, const char *why) {
    if (who < 0 || !spk[who].name) return 0;
    int i = pick_line(who, t, level);
    if (i < 0) return 0;
    say(who, lines[i].text, why);
    said(i);
    return 1;
}

static int has(int who, int t) {
    for (int i = 0; i < nlines; i++)
        if (lines[i].who == who && lines[i].trig == t) return 1;
    return 0;
}

// How many talkers are in the squad now.
static int talkers_here(void) {
    int n = 0;
    for (int k = 0; k < nspk; k++) n += spk[k].in && spk[k].name;
    return n;
}

// The talkers in the squad. The last speaker is left out when someone else is there, unless they are a friend or an
// echo (a friend may speak twice in a row; echoes get exceptions).
static int in_squad(int *out) {
    int n = 0;
    for (int k = 0; k < nspk; k++)
        if (spk[k].in && spk[k].name) out[n++] = k;
    if (n > 1 && last_speaker >= 0 && !spk[last_speaker].friend_ && !spk[last_speaker].echo)
        for (int j = 0; j < n; j++)
            if (out[j] == last_speaker) out[j] = out[--n];
    return n;
}

// Is trigger t something that happens in the squad (an echo is keen to react to those)?
static int happening(int t) { return t == T_TARGET || t == T_ALL5 || t == T_TASKS || t == T_YOURLEVEL || t == T_JOIN; }

// Someone in the squad (or, for messages, someone you know who is online) to say trigger t; weighted: lead talkers
// twice when four or more talkers are here (in a small squad they'd crowd the others out), echoes one and a half
// (twice for things happening in the squad: they react rather than reminisce), anyone who spoke in the last 20
// minutes a quarter.
static int pick_speaker(int t, int messages) {
    int c[MAX_SPEAKERS], n = 0;
    if (!messages) n = in_squad(c);
    else {
        int own = sim_roster_own_division();
        for (int k = 0; k < nspk; k++)
            if (spk[k].name && k != last_speaker && spk[k].division == own && !spk[k].echo &&
                (spk[k].friend_ || spk[k].minutes >= 60) && (spk[k].in || sim_roster_is_online(spk[k].pool)))
                c[n++] = k;
    }
    double w[MAX_SPEAKERS], sum = 0;
    uint64_t now = now_s();
    int m = 0, crowd = talkers_here() >= 4;
    for (int j = 0; j < n; j++) {
        if (!has(c[j], t)) continue;
        Speaker *s = &spk[c[j]];
        double x = s->echo ? (happening(t) ? 2.0 : 1.5) : s->regular && crowd ? 2.0 : 1.0;
        if (s->last_at && now - s->last_at < 1200) x *= 0.25;
        c[m] = c[j], w[m++] = x, sum += x;
    }
    if (!m) return -1;
    double r = (rnd() % 100000u) / 100000.0 * sum;
    for (int j = 0; j < m; j++)
        if ((r -= w[j]) <= 0) return c[j];
    return c[m - 1];
}

// ---- events

typedef struct { int t, who, level; uint64_t at, until; } Event;
enum { NEV = 12 };
static Event events[NEV];
static int nevents;

static int prio(int t) {
    switch (t) {
    case T_NEWDIV: return 10;
    case T_BACK: case T_DIVCHANGE: return 9;
    case T_HOME: case T_VISIT: return 8;
    case T_FRIEND: case T_FOLLOW: return 7;
    case T_JOIN: case T_RETURN: return 6;
    case T_FRIENDJOIN: return 5;
    case T_ALL5: return 5;
    case T_YOURLEVEL: case T_SAMEDIV: return 4;
    case T_TARGET: return 3;
    case T_STAGE: return 2;
    default: return 1;
    }
}

// Event t, due in `delay` seconds, passing `life` seconds later if it can't be said by then.
static void event_in(int t, int who, int level, int delay, int life) {
    uint64_t now = now_s();
    for (int i = 0; i < nevents; i++)   // the same thing twice: once
        if (events[i].t == t && events[i].who == who) return;
    if (nevents == NEV) return;
    events[nevents++] = (Event){t, who, level, now + (uint64_t)delay, now + (uint64_t)(delay + life)};
}
static void event(int t, int who, int level) { event_in(t, who, level, between(5, 20), 90); }

static int react_after(void) { return knob_gap > 0 ? knob_gap / 2 : 180; }

// The next chat's gap in seconds, by Squad activity and by who is here (a few people in the middle of
// the night shouldn't chat every few minutes): the range is for five or more talkers in the squad and stretches as
// they thin out (one talker: five times as long, about an hour at Steady).
static int gap(void) {
    if (knob_gap > 0) return knob_gap;
    const char *e = cfg_get("XCX_SIM_ACTIVITY");
    int lo = 7, hi = 12;
    if (e && !strcmp(e, "quiet")) lo = 10, hi = 16;
    else if (e && !strcmp(e, "lively")) lo = 4, hi = 8;
    if (chance(1.0 / 8)) lo = 20, hi = 30;
    int g = between(lo * 60, hi * 60), n = talkers_here();
    return n >= 5 ? g : g * 5 / (n < 1 ? 1 : n);
}

static void chatted(void) {
    last_chat = now_s();
    int g = gap();
    next_chat = last_chat + (uint64_t)g;
    rt_log("sim chat: next chat in %d s (%d talkers here)", g, talkers_here());
}

// A round of replies to a big moment: when you join, some welcomes, always one from each friend in
// the squad; all five done gets a cheer or two more. The extra lines follow the first a few seconds apart and the round
// counts as one chat.
enum { NCHORUS = 8 };
static struct { int who, t; uint64_t at; const char *text; uint8_t away; } chorus[NCHORUS];   // text: a thread reply;
static int nchorus;                                                                            // away: needn't be here

static void chorus_add(int who, int t, const char *text, uint64_t at, int away) {
    if (nchorus == NCHORUS) return;
    chorus[nchorus].who = who, chorus[nchorus].t = t, chorus[nchorus].text = text, chorus[nchorus].at = at;
    chorus[nchorus++].away = (uint8_t)away;
}

static void chorus_for(int t, int first) {
    int c[MAX_SPEAKERS], n = 0, extra = 0;
    for (int k = 0; k < nspk; k++)
        if (spk[k].in && spk[k].name && k != first && has(k, t)) c[n++] = k;
    for (int j = n - 1; j > 0; j--) {   // shuffled, so the others aren't always the same ones
        int r = (int)(rnd() % (unsigned)(j + 1)), x = c[j];
        c[j] = c[r], c[r] = x;
    }
    uint64_t at = now_s() + 4;
    if (t == T_JOIN)   // every friend here
        for (int j = 0; j < n && nchorus < NCHORUS; j++)
            if (spk[c[j]].friend_) chorus_add(c[j], t, NULL, at, 0), at += 5, c[j] = -1;
    int others = talkers_here() >= 3 ? 2 : 1;   // besides the friends: one or two more, each half the time
    for (int j = 0; j < n && extra < others && nchorus < NCHORUS; j++)
        if (c[j] >= 0 && chance(0.5)) chorus_add(c[j], t, NULL, at, 0), at += 5, extra++;
}

// The next line of a round, when its moment comes (only if they are still here).
static int chorus_step(uint64_t now) {
    if (!nchorus || now < chorus[0].at) return 0;
    int who = chorus[0].who, t = chorus[0].t, away = chorus[0].away;
    const char *text = chorus[0].text;
    for (int j = 1; j < nchorus; j++) chorus[j - 1] = chorus[j];
    nchorus--;
    if (text && (spk[who].in || t == -2)) say(who, text, "thread reply");
    else if (text) sim_card_drop_typing(spk[who].pool);
    else if (!text && (spk[who].in || away))
        say_line(who, t, -1, t == T_JOIN ? "welcome" : t == T_NEWDIV ? "division welcome" : t == T_DIVCHANGE ? "goodbye" : "cheer");
    return 1;
}

// ---- banter: threads (an opener, then a few of the people here reply)

static int here(int k) { return k >= 0 && spk[k].in && spk[k].name; }

// May k start something now (a thread, an exchange): not right after their own line while others are here, unless a
// friend or an echo (the rule in_squad keeps for single lines).
static int may_start(int k) {
    return k != last_speaker || talkers_here() <= 1 || spk[k].friend_ || spk[k].echo;
}

static int thread_names(const Thread *t, int k) {   // a reply in thread t is written for speaker k
    for (int r = 0; r < t->nr; r++)
        if (reps[t->r0 + r].who == k) return 1;
    return 0;
}

// Who opens thread t now (or -1): its own opener when here; for "any", someone here the thread has no reply for.
static int thread_opener(const Thread *t) {
    if (t->opener >= 0) return here(t->opener) && may_start(t->opener) ? t->opener : -1;
    int c[MAX_SPEAKERS], n = 0;
    for (int k = 0; k < nspk; k++)
        if (here(k) && may_start(k) && !thread_names(t, k)) c[n++] = k;
    return n ? c[rnd() % (unsigned)n] : -1;
}

// Its "needs:": your level, the Scout Console's registry; a need this build can't check keeps it off.
static int thread_needs_met(const Thread *t) {
    if (t->need_unknown || (t->need_level && player_level() < t->need_level)) return 0;
    return !t->need_scout || scout_registry();
}

// May thread t start now: not this session, its hour, an opener here and at least one reply someone here can give?
static int thread_ok(const Thread *t, int *opener) {
    if (t->session) return 0;
    int h = local_hour();
    if (t->night && !(h >= 22 || h <= 4)) return 0;
    if (!thread_needs_met(t)) return 0;
    if ((*opener = thread_opener(t)) < 0) return 0;
    if (!vars_ok(*opener, -1, t->open)) return 0;
    int others = 0;
    for (int k = 0; k < nspk; k++) others += here(k) && k != *opener;
    for (int r = 0; r < t->nr; r++) {
        int w = reps[t->r0 + r].who;
        if ((w >= 0 && w != *opener && here(w)) || (w == -1 && others)) return 1;
    }
    return 0;
}

// Thread i goes up: its opener now, then one to three replies 6-12 s apart, from the people here (a reply written for
// someone only from them; "any" from someone else here). force: the opener speaks even if not here (test knob).
static void thread_run(int i, int opener, int force) {
    Thread *t = &th[i];
    if (opener < 0 && force) opener = t->opener >= 0 ? t->opener : -1;
    if (opener < 0) return;
    say(opener, t->open, "thread open");
    t->played = t->session = 1, dirty = 1;
    int cand[64], nc = 0;
    for (int r = 0; r < t->nr && nc < 64; r++) {   // replies written for someone here first, then "any" ones
        int w = reps[t->r0 + r].who;
        if (w >= 0 && w != opener && (here(w) || force)) cand[nc++] = r;
    }
    for (int j = nc - 1; j > 0; j--) {
        int x = (int)(rnd() % (unsigned)(j + 1)), y = cand[j];
        cand[j] = cand[x], cand[x] = y;
    }
    int named = nc;
    for (int r = 0; r < t->nr && nc < 64; r++)
        if (reps[t->r0 + r].who == -1) cand[nc++] = r;
    for (int j = nc - 1; j > named; j--) {
        int x = named + (int)(rnd() % (unsigned)(j - named + 1)), y = cand[j];
        cand[j] = cand[x], cand[x] = y;
    }
    int want = 1 + chance(0.55) + chance(0.3), used[4] = {opener, -1, -1, -1}, nu = 1;
    uint64_t at = now_s();
    for (int j = 0; j < nc && nu <= want && nchorus < NCHORUS; j++) {
        int w = reps[t->r0 + cand[j]].who;
        if (w == -1) {   // anyone here who hasn't spoken in this thread and has no reply of their own in it
            int c[MAX_SPEAKERS], n = 0;
            for (int k = 0; k < nspk; k++) {
                int dup = 0;
                for (int u = 0; u < nu; u++) dup |= used[u] == k;
                if (here(k) && !dup && !thread_names(t, k)) c[n++] = k;
            }
            if (!n) continue;
            w = c[rnd() % (unsigned)n];
        }
        int dup = 0;
        for (int u = 0; u < nu; u++) dup |= used[u] == w;
        if (dup) continue;
        at += (uint64_t)between(6, 12);
        chorus_add(w, force ? -2 : -1, reps[t->r0 + cand[j]].text, at, 0);
        used[nu++] = w;
    }
}

// A thread now (ambient chat): one that fits who is here, those not played yet first (all played: they start over).
static int thread_start(void) {
    int c[MAX_THREADS], op[MAX_THREADS], n = 0, un = 0;
    for (int i = 0; i < nth; i++) {
        int o;
        if (thread_ok(&th[i], &o)) c[n] = i, op[n++] = o, un += !th[i].played;
    }
    if (!n) return 0;
    if (!un)
        for (int j = 0; j < n; j++) th[c[j]].played = 0;
    int pick[MAX_THREADS], np = 0;
    for (int j = 0; j < n; j++)
        if (!th[c[j]].played) pick[np++] = j;
    int j = pick[rnd() % (unsigned)np];
    thread_run(c[j], op[j], 0);
    return 1;
}

// The talkers of division div who are on (in the squad first, then online elsewhere) and have lines for t; known: only
// friends and faces you've played with. Shuffled within each group.
static int div_people(int div, int t, int known, int *out) {
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        int from = n;
        for (int k = 0; k < nspk; k++) {
            Speaker *s = &spk[k];
            if (!s->name || s->echo || s->division != div || !has(k, t)) continue;
            if (known && !s->friend_ && s->minutes < 60) continue;
            if (pass == 0 ? !s->in : s->in || !sim_roster_is_online(s->pool)) continue;
            out[n++] = k;
        }
        for (int j = n - 1; j > from; j--) {
            int r = from + (int)(rnd() % (unsigned)(j - from + 1)), x = out[j];
            out[j] = out[r], out[r] = x;
        }
    }
    return n;
}

// You picked a division (old: the one before, -1 none): everyone of it who is on welcomes you, the first now and the
// rest 5-8 s apart (up to seven in all); on a switch, a friend (else a regular) from the old one then says goodbye.
static int div_welcome(int old) {
    int own = sim_roster_own_division(), c[MAX_SPEAKERS], n = div_people(own, T_NEWDIV, 0, c), first = -1;
    division_saved = own, dirty = 1;   // said or not (nobody on), this change is done
    rt_log("sim chat: division welcome for %s: %d on (before: %s)", sim_roster_division_name(own), n,
           old >= 0 ? sim_roster_division_name(old) : "none");
    uint64_t at = now_s();
    for (int j = 0; j < n && j < NCHORUS; j++) {
        if (first < 0) {
            if (say_line(c[j], T_NEWDIV, -1, "division welcome")) first = c[j];
            continue;
        }
        at += (uint64_t)between(5, 8);
        chorus_add(c[j], T_NEWDIV, NULL, at, 1);
    }
    if (old >= 0 && old != own) {
        int b[MAX_SPEAKERS], nb = div_people(old, T_DIVCHANGE, 1, b), bye = -1;
        for (int j = 0; j < nb && bye < 0; j++)
            if (spk[b[j]].friend_) bye = b[j];
        if (bye < 0 && nb) bye = b[0];
        if (bye >= 0) {
            if (first < 0) first = say_line(bye, T_DIVCHANGE, -1, "goodbye") ? bye : -1;
            else chorus_add(bye, T_DIVCHANGE, NULL, at + (uint64_t)between(6, 10), 1);
        }
    }
    return first >= 0;
}

// An event's line: 1 when one was said.
static int say_event(const Event *e) {
    int who = e->who;
    switch (e->t) {
    case T_JOIN:   // you joined (who -1: a talker in the squad greets you, then a round), or a talker arrived
        if (who < 0) {
            who = pick_speaker(T_JOIN, 0);
            if (!say_line(who, T_JOIN, -1, "you joined")) return 0;
            chorus_for(T_JOIN, who);
            return 1;
        }
        return say_line(who, T_JOIN, -1, "arrived");
    case T_ALL5:
        if (!say_line(pick_speaker(T_ALL5, 0), T_ALL5, -1, "all5")) return 0;
        chorus_for(T_ALL5, last_speaker);
        return 1;
    case T_FRIEND:   // a talker with a line for following you (a friendly one) says that at their follow-back
        if (say_line(who, T_FIRSTFOLLOW, -1, "firstfollow")) return 1;
        return say_line(who, T_FRIEND, -1, "friend");
    case T_RETURN:   // a returner arriving: back after a long time away; their comeback lines once used, a greeting
        if (say_line(who, T_RETURN, -1, "return")) return 1;
        return say_line(who, T_JOIN, -1, "arrived");
    case T_FRIENDJOIN: {   // a friend of yours arrived: someone else here notes it
        uint8_t was = who >= 0 ? spk[who].in : 0;
        if (who >= 0) spk[who].in = 0;
        int w = pick_speaker(T_FRIENDJOIN, 0);
        if (who >= 0) spk[who].in = was;
        return say_line(w, T_FRIENDJOIN, -1, "friendjoin");
    }
    case T_FOLLOW:
    case T_STAGE:
    case T_SAMEDIV:
        return say_line(who, e->t, -1, trig_names[e->t]);
    case T_VISIT: case T_HOME: case T_DIVCHANGE: case T_BACK: {
        int w = e->t == T_BACK ? pick_speaker(T_BACK, 0) : -1;   // back: the squad first, then people you know
        if (w < 0 || (!spk[w].friend_ && spk[w].minutes < 60)) w = pick_speaker(e->t, 1);
        if (e->t == T_HOME && w < 0) w = pick_speaker(T_HOME, 0);
        if (say_line(w, e->t, -1, trig_names[e->t])) return 1;
        if (e->t == T_DIVCHANGE) return 0;
        // nobody you know is on to say it: the squad you joined greets you as usual
        Event j = {T_JOIN, -1, -1, 0, 0};
        return say_event(&j);
    }
    case T_NEWDIV:
        return div_welcome(e->level);
    case T_YOURLEVEL: {
        int c[MAX_SPEAKERS], n = in_squad(c);
        for (int j = 0; j < n; j++) {   // someone with a line for this very level
            int i = pick_line(c[j], T_YOURLEVEL, e->level);
            if (i >= 0 && lines[i].num == e->level) return say(c[j], lines[i].text, "your level"), said(i), 1;
        }
        return 0;
    }
    default:
        return say_line(pick_speaker(e->t, 0), e->t, -1, trig_names[e->t]);
    }
}

// An ambient chat (the timer ran out): an exchange now and then, else someone in the squad says what suits.
static void ambient(void) {
    int c[MAX_SPEAKERS], n = in_squad(c);
    if (!n) return;
    // banter: about three chats in ten are a thread when one fits who is here
    if (chance(0.3) && thread_start()) {
        chatted();
        return;
    }
    // an exchange: a quarter of the chats when a pair is here (both in the squad)
    int ec[MAX_EX], ne = 0;
    for (int i = 0; i < nex; i++)
        if (here(ex[i].a) && here(ex[i].b) && may_start(ex[i].a) && !ex[i].session && vars_ok(ex[i].a, -1, ex[i].la) &&
            vars_ok(ex[i].b, spk[ex[i].a].pool, ex[i].lb))
            ec[ne++] = i;
    if (ne && chance(0.25)) {
        int un[MAX_EX], nu = 0;
        for (int j = 0; j < ne; j++)
            if (!ex[ec[j]].played) un[nu++] = ec[j];
        if (!nu)
            for (int j = 0; j < ne; j++) ex[ec[j]].played = 0, un[nu++] = ec[j];
        Exchange *x = &ex[un[rnd() % (unsigned)nu]];
        say(x->a, x->la, "exchange");
        x->played = x->session = 1, dirty = 1;
        reply.a = x->b, reply.text = x->lb, reply.at = now_s() + (uint64_t)between(4, 8);
        chatted();
        return;
    }
    int who = pick_speaker(T_IDLE, 0), any = who >= 0;
    if (!any) {   // nobody has idle lines: anyone with anything that suits below
        who = c[rnd() % (unsigned)n];
    }
    Speaker *s = &spk[who];
    int hour = local_hour(), level = player_level(), mira = mira_time();
    int theirs = sim_build_level(s->pool);
    int order[8], no = 0;   // what suits now, most fitting first; each tried with its chance
    double p[8];
    // an echo's memories: now and then, not most of what it says (random memories felt like being
    // talked at; echoes mostly react to what happens, with a nod to their old world)
    if (s->echo) order[no] = T_MEMORY, p[no++] = 0.15;
    if (s->rival && sim_roster_mode() == 3 && sim_roster_squad_division() == s->division) order[no] = T_RIVAL, p[no++] = 0.4;
    if (s->duo && s->partner >= 0 && spk[s->partner].in) order[no] = T_DUO, p[no++] = 0.3;
    if (s->duo && s->partner >= 0 && !spk[s->partner].in) order[no] = T_ALONE, p[no++] = 0.3;
    if (hour >= 22 || hour <= 4) order[no] = T_NIGHT, p[no++] = 0.35;
    if (hour >= 5 && hour <= 8) order[no] = T_MORNING, p[no++] = 0.35;
    if (mira != MT_ANY) order[no] = T_INGAME, p[no++] = 0.15;
    if (level && level < 20) order[no] = T_LOW, p[no++] = 0.2;
    else if (level && theirs && level >= theirs + 15) order[no] = T_HIGH, p[no++] = 0.15;
    for (int j = 0; j < no; j++)
        if (chance(p[j]) && say_line(who, order[j], level, trig_names[order[j]])) { chatted(); return; }
    if (say_line(who, T_IDLE, level, "idle")) { chatted(); return; }
    for (int j = 0; j < no; j++)   // no idle lines left this session: whatever suits
        if (say_line(who, order[j], level, trig_names[order[j]])) { chatted(); return; }
    next_chat = now_s() + 60;   // nothing to say: look again in a minute
}

// ---- the look, every second while in a squad

static int was_joined, was_mode = -1;
static uint64_t look_at, minute_at, save_at, scene_at;   // scene_at: the last second a cutscene was running
static int knob_next;
static uint64_t knob_at;
static uint64_t quiet_until;   // a squad just changed: who is here is learned, not news, until then

static void look_squad(int first) {
    // The first looks of a session only learn who is here, followed and a friend: the save's follow list reaches the
    // roster a few seconds after joining, and friends you already had aren't news ("friends now" at every start).
    if (now_s() < joined_at + 15 || now_s() < quiet_until) first = 1;
    const char *names[32];
    int divs[32], ids[32], n = sim_roster_squad(names, divs, ids, 32);
    for (int k = 0; k < nspk; k++) spk[k].was_in = spk[k].in, spk[k].in = 0;
    for (int j = 0; j < n; j++)
        for (int k = 0; k < nspk; k++)
            if (spk[k].pool == ids[j]) spk[k].in = 1;
    for (int k = 0; k < nspk; k++) {
        Speaker *s = &spk[k];
        if (!s->name) continue;
        int fol = sim_roster_is_followed(s->pool), fr = sim_roster_is_friend(s->pool);
        if (s->known && !first) {
            if (fol && !s->followed && s->in) event(T_FOLLOW, k, -1);
            if (fr && !s->friend_) event(T_FRIEND, k, -1);
            // someone arriving: a returner's comeback line, else a greeting; a friend of yours: someone else notes it
            if (s->in && !s->was_in) event(has(k, T_RETURN) ? T_RETURN : T_JOIN, k, -1);
            if (s->in && !s->was_in && fr) event(T_FRIENDJOIN, k, -1);
        }
        s->followed = (uint8_t)fol, s->friend_ = (uint8_t)fr, s->known = 1;
        if (s->in) {   // a stage reached that has a line, said once
            int st = stage_of(s);
            if ((st == ST_FAMILIAR || st == ST_OLD) && s->stage_said < st) {
                s->stage_said = (uint8_t)st, dirty = 1;
                if (has(k, T_STAGE)) event(T_STAGE, k, -1);
            }
            if (s->rival && !s->samediv_said && s->division == sim_roster_own_division() && has(k, T_SAMEDIV))
                s->samediv_said = 1, dirty = 1, event(T_SAMEDIV, k, -1);
        }
    }
}

// Which squad you are in: its kind (sim_roster_mode), its division and its host.
static int squad_key(void) {
    return sim_roster_mode() | (sim_roster_squad_division() + 1) << 4 | (sim_roster_host() + 1) << 8;
}
static int key_was;

// Changing squads while in one (Change Squad, a passcode): the new squad is a join of its own (a visit, home, or a
// greeting), and the people already in it aren't arrivals.
static void on_squad_change(void) {
    int mode = sim_roster_mode();
    if (mode == 0 && was_mode == 0) {   // your division changed: its welcome says it; the new squad's people aren't
        quiet_until = now_s() + 15;      // arrivals, and idle chat waits for the welcome
        look_squad(1);
        key_was = squad_key();
        if (next_chat < now_s() + 60) next_chat = now_s() + (uint64_t)gap();
        return;
    }
    nevents = 0, nchorus = 0, reply.text = NULL;
    quiet_until = now_s() + 15;
    look_squad(1);
    rt_log("sim chat: %llus changed squads (mode %d, was %d)", (unsigned long long)(now_s() - joined_at), mode, was_mode);
    if (mode == 3) event(T_VISIT, -1, -1);
    else if (was_mode == 3 && mode == 0) event(T_HOME, -1, -1);
    else event(T_JOIN, -1, -1);
    was_mode = mode, key_was = squad_key();
    uint64_t now = now_s();   // the greeting first: no idle chat before it
    if (next_chat < now + 60) next_chat = now + (uint64_t)gap();
}

static void on_join(void) {
    uint64_t now = now_s();
    joined_at = now;
    int own = sim_roster_own_division(), mode = sim_roster_mode(), level = player_level();
    look_squad(1);
    if (last_seen_saved && now > last_seen_saved + 3 * 86400) event(T_BACK, -1, -1);
    else if (division_saved >= -1 && own != division_saved && own >= 0) event_in(T_NEWDIV, -1, division_saved, 30, 900);
    else if (mode == 3) event(T_VISIT, -1, -1);
    else if (was_mode == 3 && mode == 0) event(T_HOME, -1, -1);
    else event(T_JOIN, -1, -1);
    was_mode = mode, key_was = squad_key();
    if (division_saved == -2) division_saved = own, dirty = 1;   // a change waits for its welcome (div_welcome)
    if (level_saved < 0) level_saved = level;
    if (!next_chat || next_chat < now + 60) next_chat = now + (uint64_t)gap();
}

// Test knob XCX_SIM_CHAT_VARS="<id>: text;<id>>: text;...": from 45 s after joining, one line every 8 s through say(),
// variables and all (sim_vars.h), so a test sees them filled or the line skipped. "<id>>" makes the line a reply to
// the one before ({their.} is that speaker). For the chat variables' in-game unit (chatvars) until the lines use them.
static void knob_vars_step(void) {
    static int next;
    static uint64_t at;
    if (!knob_vars || !*knob_vars) return;
    uint64_t now = now_s();
    if (!at) {   // XCX_SIM_CHAT_VARS_AT: seconds after joining for the first line (default 45)
        const char *e = cfg_get("XCX_SIM_CHAT_VARS_AT");
        at = now + (uint64_t)(e && *e ? atoi(e) : 45);
    }
    if (now < at) return;
    const char *q = knob_vars;
    for (int k = 0; k < next && q; k++) q = strchr(q, ';'), q = q ? q + 1 : NULL;
    if (!q || !*q) return;
    char id[72] = "", text[300] = "";
    const char *colon = strchr(q, ':'), *end = strchr(q, ';');
    if (!colon || (end && colon > end)) { next++; return; }
    snprintf(id, sizeof id, "%.*s", (int)(colon - q), q);
    int is_reply_line = id[0] && id[strlen(id) - 1] == '>';
    if (is_reply_line) id[strlen(id) - 1] = 0;
    snprintf(text, sizeof text, "%.*s", (int)((end ? end : colon + strlen(colon)) - colon - 1), colon + 1);
    char *t = text;
    while (*t == ' ') t++;
    int who = -1;
    for (int k = 0; k < nspk; k++)
        if (!strcmp(spk[k].id, id)) who = k;
    if (who < 0 || !spk[who].name) rt_log("sim chat: XCX_SIM_CHAT_VARS: no speaker %s", id);
    else say(who, t, is_reply_line ? "reply" : "XCX_SIM_CHAT_VARS exchange");
    next++, at = now + 8;
}

static void knob_say_step(void) {
    if (!knob_say || !*knob_say) return;
    uint64_t now = now_s();
    if (!knob_at) knob_at = now + 45;   // as XCX_SIM_NOTICE: after the suite's first pictures
    if (now < knob_at) return;
    const char *q = knob_say;
    for (int k = 0; k < knob_next && q; k++) q = strchr(q, ','), q = q ? q + 1 : NULL;
    if (!q || !*q) return;
    if (!strncmp(q, "thread@", 7)) {   // thread@<words>: the thread whose opener has those words, replies forced
        char w[64] = "";
        sscanf(q + 7, "%63[^,]", w);
        int i = 0;
        while (i < nth && !strstr(th[i].open, w)) i++;
        if (i < nth) thread_run(i, -1, 1);
        else rt_log("sim chat: XCX_SIM_CHAT_SAY thread@%s: no such thread", w);
        knob_next++, knob_at = now + 40;   // room for its replies
        return;
    }
    char id[72] = "", tn[24] = "", want[64] = "";
    sscanf(q, "%71[^:,]:%23[^,@]@%63[^,]", id, tn, want);   // <id>:<trigger>[@words in the line]
    int who = -1, t = -1, pick = -1;
    for (int k = 0; k < nspk; k++)
        if (!strcmp(spk[k].id, id)) who = k;
    for (int k = 0; k < T_COUNT; k++)
        if (!strcmp(tn, trig_names[k])) t = k;
    for (int i = 0; want[0] && i < nlines && pick < 0; i++)
        if (lines[i].who == who && lines[i].trig == t && strstr(lines[i].text, want)) pick = i;
    if (pick >= 0) {
        say(who, lines[pick].text, "XCX_SIM_CHAT_SAY");
        said(pick);
    } else if (!strcmp(tn, "exchange") && who >= 0) {   // the first exchange this speaker starts
        for (int i = 0; i < nex; i++)
            if (ex[i].a == who) {
                say(who, ex[i].la, "XCX_SIM_CHAT_SAY exchange");
                reply.a = ex[i].b, reply.text = ex[i].lb, reply.at = now + (uint64_t)between(4, 8);
                break;
            }
    } else if (who < 0 || t < 0 || !say_line(who, t, -1, "XCX_SIM_CHAT_SAY"))
        rt_log("sim chat: XCX_SIM_CHAT_SAY %s:%s: nothing to say", id, tn);
    knob_next++, knob_at = now + 8;
}

// Each pack's lines and threads as the chat read them, for the F1 menu's Content packs row.
static struct { char id[65]; int lines, threads; } pack_sum[32];
static int npack_sum, pack_sum_done;
// For {away} (sim_vars_world.c): seconds between BLADE id's last time in a squad with you before this run and now,
// 0 when they are not here or there is none.
uint64_t sim_chat_away_s(int id) {
    for (int k = 0; k < nspk; k++)
        if (spk[k].pool == id && spk[k].in && spk[k].met_before) return now_s() - spk[k].met_before;
    return 0;
}

int sim_chat_pack_lines(const char *id, int *lines_out, int *threads_out) {
    if (!__atomic_load_n(&pack_sum_done, __ATOMIC_ACQUIRE)) return 0;
    for (int i = 0; i < npack_sum; i++)
        if (!strcmp(pack_sum[i].id, id)) return *lines_out = pack_sum[i].lines, *threads_out = pack_sum[i].threads, 1;
    return 0;
}

void sim_chat_poll(void) {
    if (!sim_living() || !sim_online_active()) return;
    sim_vars_world_poll();   // the last enemy you defeated ({yourlast}), in a squad or not
    int joined = sim_online_joined() && rt_world_loaded();
    uint64_t now = now_s();
    if (!joined) {
        if (was_joined) {
            last_seen_saved = now, dirty = 1, state_save();
            nevents = 0, nchorus = 0, reply.text = NULL;
        }
        was_joined = 0;
        return;
    }
    if (now < look_at) return;
    look_at = now + 1;
    if (!loaded) {
        loaded = 1;
        knobs_read();
        rng ^= now * 0x9E3779B97F4A7C15ull;
        parse(builtin_lines);
        parse_where = "scout-tips.txt";
        parse(builtin_scout_tips);
        parse_where = "lines.txt";
        for (int i = 0; i < sim_cast_packs(); i++) {   // the packs' [lines], [exchange] and [thread], as they applied
            int l0 = nlines, e0 = nex, t0 = nth;
            char where[96];
            parse_pack = sim_cast_pack_id(i), parse_replaced = 0;
            for (int f = 0; f < sim_cast_pack_files(i); f++) {
                snprintf(where, sizeof where, "pack %s, file %d", parse_pack, f + 1);
                parse_where = where;
                parse(sim_cast_pack_file(i, f));
            }
            rt_log("sim chat: pack %s: %d lines added, %d replaced, %d exchanges, %d threads", parse_pack,
                   nlines - l0 + parse_replaced, parse_replaced, nex - e0, nth - t0);
            if (npack_sum < 32) {
                snprintf(pack_sum[npack_sum].id, sizeof pack_sum[0].id, "%s", parse_pack);
                pack_sum[npack_sum].lines = nlines - l0 + parse_replaced, pack_sum[npack_sum++].threads = nth - t0;
            }
        }
        parse_pack = NULL, parse_where = "lines.txt";
        __atomic_store_n(&pack_sum_done, 1, __ATOMIC_RELEASE);
        kinds();
        state_load();
        knob_divwas();
        knob_together();
        match_roster();
    }
    if (!was_joined) {
        was_joined = 1;
        on_join();
        minute_at = now + 60, save_at = now + 300;
    } else if (squad_key() != key_was) on_squad_change();
    static uint64_t squad_at;
    if (now >= squad_at) squad_at = now + 5, look_squad(0);
    if (in_cutscene()) scene_at = now;
    int own = sim_roster_own_division();   // a division picked or changed while playing: welcomed after its scene
    if (own >= 0 && own != division_saved && division_saved >= -1) event_in(T_NEWDIV, -1, division_saved, 30, 900);
    if (now >= minute_at) {   // a minute together with everyone here
        minute_at = now + 60;
        for (int k = 0; k < nspk; k++)
            if (spk[k].in) spk[k].minutes++, spk[k].met_at = now, dirty = 1;
        last_seen_saved = now;
        int level = player_level();   // your level milestones
        if (level > level_saved && level_saved >= 0) {
            for (int lv = level_saved + 1; lv <= level; lv++)
                for (int i = 0; i < nlines; i++)
                    if (lines[i].trig == T_YOURLEVEL && lines[i].num == lv) {
                        event(T_YOURLEVEL, -1, lv);
                        break;
                    }
            level_saved = level, dirty = 1;
        }
    }
    if (now >= save_at) save_at = now + 300, state_save();
    knob_say_step();
    knob_vars_step();
    // the typing card: a reply's writer shows as typing under the line up to 8 s before it comes (sim_cards.c). Not
    // later: a short line is up only ~4.5 s, and a typing card needs its line still up (an exchange's reply comes 4-8 s
    // after its line; with "3 s before" an 8 s gap found the line gone and no typing card).
    if (sim_cards_on() && reply.text && now + TYPING_LEAD_S >= reply.at && (spk[reply.a].in || knob_say))
        sim_card_typing(spk[reply.a].pool, exchange_card);
    if (sim_cards_on() && nchorus && chorus[0].text && now + TYPING_LEAD_S >= chorus[0].at && spk[chorus[0].who].in)
        sim_card_typing(spk[chorus[0].who].pool, thread_card);
    if (reply.text && now >= reply.at) {   // an exchange's reply, if they are still here
        if (spk[reply.a].in || knob_say) say(reply.a, reply.text, "reply");
        else sim_card_drop_typing(spk[reply.a].pool);
        reply.text = NULL;
        return;
    }
    if (reply.text) return;
    if (chorus_step(now) || nchorus) return;   // a round of replies goes on before anything new
    // the event most worth a line, once its moment comes and the last chat is long enough ago
    // (a more important one about to come due goes first: news of new tasks must not beat your welcome to it)
    int best = -1, waiting = 0;
    for (int i = 0; i < nevents; i++) {
        if (now > events[i].until) {
            rt_log("sim chat: %s passed (a chat %llu s ago)", trig_names[events[i].t],
                   (unsigned long long)(now - last_chat));
            events[i--] = events[--nevents];
            continue;
        }
        // the division welcome waits for its scene: 30 s of play after the last cutscene second (and lives on meanwhile)
        int due = now >= events[i].at && (events[i].t != T_NEWDIV || now >= scene_at + 30);
        if (events[i].t == T_NEWDIV && now < scene_at + 30 && events[i].until < scene_at + 900) events[i].until = scene_at + 900;
        if (due && (best < 0 || prio(events[i].t) > prio(events[best].t))) best = i;
        else if (!due && prio(events[i].t) > waiting) waiting = prio(events[i].t);
    }
    if (best >= 0 && prio(events[best].t) < waiting) best = -1;
    uint64_t need = best >= 0 && events[best].t == T_NEWDIV ? 20 : (uint64_t)react_after();   // a big moment: soon
    if (best >= 0 && (!last_chat || now - last_chat >= need)) {
        Event e = events[best];
        events[best] = events[--nevents];
        if (say_event(&e)) chatted();
        return;
    }
    if (now >= next_chat) ambient();
}

// The game's own notices as they are queued (sim_online.c): squad task news gets a line.
void sim_chat_notice(unsigned msg) {
    if (!loaded || !was_joined) return;
    if (msg == 48) event(T_TASKS, -1, -1);
    else if (msg >= 49 && msg <= 52) event(T_TARGET, -1, -1);
    else if (msg == 53) event(T_ALL5, -1, -1);
}

// XCX_SIM_CHAT_DIVWAS (test knob): the division you had before this start, 1-8, or "none" (as XCX_SIM_DIVISION
// numbers them), so a start with XCX_SIM_DIVISION set gets the division welcome.
static void knob_divwas(void) {
    const char *e = cfg_get("XCX_SIM_CHAT_DIVWAS");
    if (!e || !*e) return;
    division_saved = !strcmp(e, "none") ? -1 : atoi(e) - 1;
    rt_log("sim chat: test knob: division before %d", division_saved);
}

// XCX_SIM_CHAT_MINUTES (test knob): "<id>:<minutes>,..." minutes in squads together, as if saved (stages);
// XCX_SIM_CHAT_AWAY: days since you were last in a squad, as if saved (the welcome back).
static void knob_together(void) {
    const char *m = cfg_get("XCX_SIM_CHAT_MINUTES");   // "*:<minutes>": everyone
    for (const char *q = m; q && *q;) {
        char id[72] = "";
        int min = 0;
        if (sscanf(q, "%71[^:,]:%d", id, &min) == 2) {
            for (int k = 0; k < nspk; k++)
                if (!strcmp(spk[k].id, id) || !strcmp(id, "*")) spk[k].minutes = min;
            rt_log("sim chat: test knob: %s together %d minutes", id, min);
        }
        q = strchr(q, ',');
        if (q) q++;
    }
    const char *a = cfg_get("XCX_SIM_CHAT_AWAY");
    if (a && *a) {
        last_seen_saved = now_s() - (uint64_t)(atof(a) * 86400.0);
        rt_log("sim chat: test knob: last in a squad %s days ago", a);
    }
}

static void knobs_read(void) {
    const char *g = cfg_get("XCX_SIM_CHAT_GAP");
    if (g && *g) knob_gap = atoi(g);
    knob_say = cfg_get("XCX_SIM_CHAT_SAY");
    knob_vars = cfg_get("XCX_SIM_CHAT_VARS");
    const char *f = cfg_get("XCX_SIM_CHAT_FRESH");
    knob_fresh = f && *f == '1';
    if (knob_gap > 0 || (knob_say && *knob_say) || knob_fresh)
        rt_log("sim chat: test knobs: gap %d s, say '%s', fresh %d", knob_gap, knob_say ? knob_say : "", knob_fresh);
}
