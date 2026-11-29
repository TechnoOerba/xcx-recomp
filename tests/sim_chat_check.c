// runtime/sim_chat.c on its own, with the real built-in cast (runtime/sim_cast.c, built alongside) and lines: the
// lines parse and every speaker is in the cast; the rules that pick a line (relationship stage, Mira's time of day,
// memories by depth, no line twice in a session, every line of a trigger before a repeat); a pack's lines (replace,
// a key nobody has, a thread); what a squad change says (a visit, home, a greeting, a division change says nothing);
// a visit nobody you know is on to mention gets the usual greeting. No game: the roster and the game's memory are
// stand-ins here. Built and run by tests/sim_chat_test.py.
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../runtime/sim_chat.c"
#include "../runtime/sim_vars.c"   // the chat variables engine; the world below has no values (lines with variables skip)

static int failures, checks;
#define CHECK(cond, ...)                                                                                              \
    do {                                                                                                              \
        checks++;                                                                                                     \
        if (!(cond)) {                                                                                                \
            failures++;                                                                                               \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                               \
            printf(__VA_ARGS__);                                                                                      \
            printf("\n");                                                                                             \
        }                                                                                                             \
    } while (0)

// ---- what sim_chat.c and sim_cast.c need from the runtime

static char logbuf[1 << 18];
static size_t logn;
void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(logbuf + logn, sizeof logbuf - logn - 1, fmt, ap);
    va_end(ap);
    if (n > 0 && logn + (size_t)n + 1 < sizeof logbuf) logn += (size_t)n, logbuf[logn++] = '\n', logbuf[logn] = 0;
    if (getenv("SIM_CHAT_VERBOSE")) printf("  log: %s", logbuf + logn - (n > 0 ? (size_t)n + 1 : 0));
}
static int logged(const char *text) { return strstr(logbuf, text) != NULL; }
const char *cfg_get(const char *name) { (void)name; return NULL; }
const char *romfs_mods_dir(void) { return "no-mods-folder"; }
uint64_t plat_now_ns(void) { return 0; }
uint8_t *plat_file_read(const char *path, uint64_t *size) { (void)path, (void)size; return NULL; }
int plat_dir_exists(const char *path) { (void)path; return 0; }
int plat_fs_list(const char *dir, int (*cb)(const char *name, int kind, uint64_t size, void *ctx), void *ctx) {
    (void)dir, (void)cb, (void)ctx;
    return PLAT_FS_NOT_FOUND;
}
void plat_file_mkdir_p(const char *path) { (void)path; }
int plat_file_write_atomic(const char *path, const void *data, size_t n) { (void)path, (void)data, (void)n; return 1; }
static const RtConfig config = {.profile = "no-profile"};
const RtConfig *rt_config(void) { return &config; }

// The game's memory: zeroes, and Mira's clock (CLOCK + 0x30, hour * 1800) set by the test.
static uint8_t *game_mem;
static RtLoaded game_module;
const RtLoaded *ldr_module(int i) { return i == 0 ? &game_module : NULL; }
int rt_world_loaded(void) { return 1; }
static void set_mira_hour(double h) { *(float *)(game_mem + CLOCK + 0x30) = (float)(h * 1800.0); }

int sim_living(void) { return 1; }
int sim_online_active(void) { return 1; }
int sim_online_joined(void) { return 1; }
int sim_build_level(int id) { (void)id; return 30; }
void sim_notice_queue_from(unsigned msg, const char *name, int who) { (void)msg, (void)name, (void)who; }
// simulated online's own notices (sim_cards.c): off here, so lines take the feed's path this check has always watched
int sim_cards_on(void) { return 0; }
int sim_scout_registry_hint(const char *role, char *out, int cap);
// only the registry's names, as sim_vars_world.c hands them over; every other value is missing here
int sim_vars_world(const char *name, int who, char *out, size_t cap, double *num) {
    (void)who, (void)num;
    return !strncmp(name, "registry.", 9) && sim_scout_registry_hint(name + 9, out, (int)cap);
}
int sim_vars_world_precise(int who) { (void)who; return 0; }
int sim_vars_world_lowercase(int who) { (void)who; return 0; }
void sim_vars_world_poll(void) {}
static int registry_on;   // the Scout Console's registry (the scout-console branch): off unless a check turns it on
int sim_scout_registry_hint(const char *role, char *out, int cap) {
    if (!registry_on) return 0;
    snprintf(out, (size_t)cap, "Scout-%s", role);
    return 1;
}
uint32_t sim_card_post(int kind, int who, uint32_t parent, const char *name, const char *sub, const char *text) {
    (void)kind, (void)who, (void)parent, (void)name, (void)sub, (void)text;
    return 0;
}
void sim_card_typing(int who, uint32_t parent) { (void)who, (void)parent; }
void sim_card_drop_typing(int who) { (void)who; }

// The roster: pool slot = the cast table's index; the squad, who is online, followed and a friend are the test's.
static int squad_ids[32], nsquad, online[SIM_CAST_MAX], followed[SIM_CAST_MAX], friends[SIM_CAST_MAX];
static int own_div = 3, mode, host = -1, visit_div = -1;
const char *sim_roster_standout_key(int id) { return id >= 0 && id < sim_cast_count() ? sim_cast_table()[id].key : NULL; }
int sim_roster_member(int id, const char **name, int *div) {
    if (id < 0 || id >= sim_cast_count()) return 0;
    *name = sim_cast_table()[id].name, *div = sim_cast_table()[id].div;
    return 1;
}
int sim_roster_partner(int id) { return id >= 0 && id < sim_cast_count() ? sim_cast_table()[id].partner : -1; }
int sim_roster_squad(const char **names, int *divs, int *ids, int cap) {
    int n = 0;
    for (int j = 0; j < nsquad && n < cap; j++) sim_roster_member(squad_ids[j], &names[n], &divs[n]), ids[n++] = squad_ids[j];
    return n;
}
int sim_roster_is_online(int id) { return id >= 0 && id < SIM_CAST_MAX && online[id]; }
int sim_roster_is_followed(int id) { return id >= 0 && id < SIM_CAST_MAX && followed[id]; }
int sim_roster_is_friend(int id) { return id >= 0 && id < SIM_CAST_MAX && friends[id]; }
int sim_roster_own_division(void) { return own_div; }
int sim_roster_squad_division(void) { return mode == 3 ? visit_div : own_div; }
int sim_roster_mode(void) { return mode; }
int sim_roster_host(void) { return mode == 1 ? host : -1; }
const char *sim_roster_division_name(int d) { (void)d; return "a division"; }

// ---- helpers

static int who(const char *key) {
    for (int k = 0; k < nspk; k++)
        if (!strcmp(spk[k].id, key)) return k;
    return -1;
}
static void new_session(void) {   // a new start of the game: this session's flags cleared, the saved ones kept
    for (int i = 0; i < nlines; i++) lines[i].session = 0;
}
static void forget(void) {   // nothing said, ever
    for (int i = 0; i < nlines; i++) lines[i].played = lines[i].session = 0;
}
static int count(int k, int t, int stage, int mira) {
    int n = 0;
    for (int i = 0; i < nlines; i++)
        if (lines[i].who == k && lines[i].trig == t && (stage < 0 || lines[i].stage == stage) && (mira < 0 || lines[i].mira == mira))
            n++;
    return n;
}

// ---- the checks

static void check_load(void) {
    parse(builtin_lines);
    kinds();
    match_roster();
    CHECK(nlines >= 900 && nex >= 30 && nth >= 30, "built-in: %d lines, %d exchanges, %d threads", nlines, nex, nth);
    CHECK(!logged("unknown"), "an unknown trigger or modifier in lines.txt");
    CHECK(!logged("isn't a thread row") && !logged("isn't in the cast"), "a bad row in lines.txt");
    int unmatched = 0;
    for (int k = 0; k < nspk; k++)
        if (spk[k].pool < 0) unmatched++, printf("  not in the cast: %s\n", spk[k].id);
    CHECK(!unmatched, "%d speakers of lines.txt are not in the cast", unmatched);
    for (int i = 0; i < nlines; i++) {   // a line fits one card: 140 characters (three card lines), a '|' sends it as two cards
        const char *t = lines[i].text;
        size_t a = strcspn(t, "|"), b = t[a] ? strlen(t + a + 1) : 0;
        CHECK(a <= 140 && b <= 140, "too long for a card: %s", t);
    }
    CHECK(who("oskar-vant") >= 0 && who("lio-marchetti") >= 0, "Oskar Vant and Lio Marchetti have lines");
}

// Stage lines: a "join familiar" line only once familiar, and so on; any-stage lines at every stage.
static void check_stages(void) {
    int o = who("oskar-vant");
    struct { uint32_t minutes; uint8_t fr; int stage; } st[] = {{0, 0, ST_NEW}, {120, 0, ST_FAMILIAR}, {30, 1, ST_FRIEND},
                                                                 {700, 1, ST_OLD}};
    for (size_t s = 0; s < sizeof st / sizeof *st; s++) {
        spk[o].minutes = st[s].minutes, spk[o].friend_ = st[s].fr;
        CHECK(stage_of(&spk[o]) == st[s].stage, "stage %zu", s);
        int staged = 0;
        for (int r = 0; r < 400; r++) {
            forget();
            int i = pick_line(o, T_JOIN, -1);
            CHECK(i >= 0, "no join line for Oskar at stage %d", st[s].stage);
            if (i < 0) break;
            CHECK(!lines[i].stage || lines[i].stage == st[s].stage, "a stage %d line at stage %d: %s", lines[i].stage,
                  st[s].stage, lines[i].text);
            staged += lines[i].stage == st[s].stage;
        }
        if (count(o, T_JOIN, st[s].stage, -1)) CHECK(staged > 100, "the stage's own lines come first most of the time (%d of 400)", staged);
    }
    spk[o].minutes = 0, spk[o].friend_ = 0;
}

// Mira's time of day: a sunset line only at sunset; a speaker whose only in-game line is for the day says none then.
static void check_mira(void) {
    int o = who("oskar-vant"), l = who("lio-marchetti");
    CHECK(count(o, T_INGAME, -1, MT_SUNSET) >= 1 && count(o, T_INGAME, -1, -1) == count(o, T_INGAME, -1, MT_SUNSET),
          "Oskar's in-game lines are all for sunset (the test assumes it)");
    CHECK(count(l, T_INGAME, -1, MT_DAY) >= 1 && count(l, T_INGAME, -1, -1) == count(l, T_INGAME, -1, MT_DAY),
          "Lio's in-game lines are all for the day (the test assumes it)");
    struct { double h; int m; } at[] = {{6, MT_DAWN}, {12, MT_DAY}, {18, MT_SUNSET}, {19.4, MT_SUNSET}, {19.6, MT_NIGHT}, {2, MT_NIGHT}};
    for (size_t k = 0; k < sizeof at / sizeof *at; k++) {
        set_mira_hour(at[k].h);
        CHECK(mira_time() == at[k].m, "%.1f h", at[k].h);
    }
    forget();
    set_mira_hour(18);
    int i = pick_line(o, T_INGAME, -1);
    CHECK(i >= 0 && lines[i].mira == MT_SUNSET, "Oskar at 18:00: his sunset line");
    CHECK(pick_line(l, T_INGAME, -1) < 0, "Lio at 18:00: nothing (his line is for the day)");
    set_mira_hour(12);
    CHECK(pick_line(o, T_INGAME, -1) < 0, "Oskar at noon: nothing (his line is for sunset)");
    CHECK(pick_line(l, T_INGAME, -1) >= 0, "Lio at noon: his day line");
}

// No line twice in a session; every line of a trigger before any of them repeats (across sessions).
static void check_repeats(void) {
    int o = who("oskar-vant");
    spk[o].minutes = 0, spk[o].friend_ = 0;
    forget();
    int fitting = 0;
    for (int i = 0; i < nlines; i++) fitting += lines[i].who == o && lines[i].trig == T_JOIN && fits(&lines[i], ST_NEW, MT_ANY, -1, 1);
    int said_n = 0;
    for (int r = 0; r < 50; r++) {
        int i = pick_line(o, T_JOIN, -1);
        if (i < 0) break;
        CHECK(!lines[i].session, "said twice in a session: %s", lines[i].text);
        said(i), said_n++;
    }
    CHECK(said_n == fitting, "a session says each fitting join line once: %d of %d", said_n, fitting);
    // the next session: what was said already waits until the rest has played
    forget();
    int first = pick_line(o, T_IDLE, -1);
    said(first);
    new_session();
    int n_idle = count(o, T_IDLE, -1, -1), seen_first = 0;
    for (int r = 0; r < n_idle - 1; r++) {
        int i = pick_line(o, T_IDLE, -1);
        if (i < 0) break;
        seen_first |= i == first;
        said(i), new_session();
    }
    CHECK(!seen_first, "an idle line came back before Oskar's other idle lines had played");
}

// Memories by depth: personal ones only to friends, deep ones only to old friends.
static void check_depth(void) {
    int e = -1;
    for (int i = 0; i < nlines && e < 0; i++)
        if (lines[i].trig == T_MEMORY && lines[i].depth == D_DEEP) e = lines[i].who;
    CHECK(e >= 0, "an echo with a deep memory");
    if (e < 0) return;
    for (int s = 0; s < 3; s++) {
        spk[e].friend_ = s > 0, spk[e].minutes = s == 2 ? 700 : 0;
        for (int r = 0; r < 200; r++) {
            forget();
            int i = pick_line(e, T_MEMORY, -1);
            if (i < 0) continue;
            CHECK(lines[i].depth != D_PERSONAL || s >= 1, "a personal memory told to a stranger");
            CHECK(lines[i].depth != D_DEEP || s == 2, "a deep memory told before old friends");
        }
    }
    spk[e].friend_ = 0, spk[e].minutes = 0;
}

// A pack's lines: replace drops a trigger's earlier lines, a key nobody has is skipped (its rows too), a thread is read.
static void check_pack(void) {
    int o = who("oskar-vant"), l0 = nlines, t0 = nth, joins = count(o, T_JOIN, -1, -1);
    static char pack[] = "format: sim-online 1\npack: test-lines\n\n[lines oskar-vant]\nreplace: join\n"
                         "join: Pack test: Oskar from a pack.\nidle: Pack test: an idle thought.\n\n"
                         "[lines nobody-at-all]\nidle: Nobody should ever say this.\n\n"
                         "[exchange pack-ex]\nwith: oskar-vant nobody-at-all\noskar-vant: Hello?\nnobody-at-all: No.\n\n"
                         "[thread pack-thread]\nopen oskar-vant: Pack test thread opener.\nreply any: A reply.\n";
    parse_pack = "test-lines", parse_where = "pack test-lines, file 1", parse_replaced = 0;
    int e0 = nex;
    parse(pack);
    parse_pack = NULL, parse_where = "lines.txt";
    CHECK(count(o, T_JOIN, -1, -1) == 1, "replace: join leaves only the pack's join line (%d)", count(o, T_JOIN, -1, -1));
    CHECK(parse_replaced == joins, "replaced %d of Oskar's %d join lines", parse_replaced, joins);
    CHECK(nlines - l0 + parse_replaced == 2, "two lines added (%d)", nlines - l0 + parse_replaced);
    CHECK(logged("'nobody-at-all' isn't in the cast"), "the missing key is logged");
    CHECK(nex == e0, "an exchange with a missing speaker is dropped");
    CHECK(nth == t0 + 1, "the thread is read");
    for (int i = 0; i < nlines; i++) CHECK(!strstr(lines[i].text, "Nobody should"), "a missing key's line was kept");
}

// Joining and changing squads: what the chat lines up.
static void check_squads(void) {
    int t = who("tomasz-rieu"), tp = spk[t].pool;
    own_div = spk[t].division;
    nsquad = 0;
    for (int k = 0; k < sim_cast_count() && nsquad < 8; k++)   // a squad of another division's talkers
        if (sim_cast_table()[k].div != own_div) squad_ids[nsquad++] = k;
    mode = 3, visit_div = sim_cast_table()[squad_ids[0]].div;
    nevents = 0, was_mode = 0;
    on_join();
    CHECK(nevents == 1 && events[0].t == T_VISIT, "joining another division's squad: a visit (%d events)", nevents);
    // nobody you know is on: the squad you visit greets you as usual
    forget();
    online[tp] = 0, spk[t].minutes = 0;
    look_squad(1);
    Event v = {T_VISIT, -1, -1, 0, 0};
    logn = 0, logbuf[0] = 0;
    CHECK(say_event(&v), "a visit nobody you know mentions still gets a line");
    CHECK(strstr(logbuf, "(you joined)") != NULL, "...the usual greeting: %s", logbuf);
    // someone you know at home is on: their visit line
    online[tp] = 1, spk[t].minutes = 120, last_speaker = -1;
    logn = 0, logbuf[0] = 0;
    CHECK(say_event(&v) && strstr(logbuf, "tomasz-rieu (visit)"), "Tomasz (known, online) says the visit line: %s", logbuf);
    // home again while in the squad: a squad change with its home line
    mode = 0;
    on_squad_change();
    CHECK(nevents == 1 && events[0].t == T_HOME, "back to your division's squad: home (%d events)", nevents);
    // a division change while in your division's squad: the division welcome says it, not a greeting
    quiet_until = 0, next_chat = 0;   // the trip home's quiet time is over
    own_div = (own_div + 1) % 8;
    nevents = 0;
    nsquad = 0;   // the new division's squad: its people are not arrivals
    for (int k = 0; k < sim_cast_count() && nsquad < 8; k++)
        if (sim_cast_table()[k].div == own_div) squad_ids[nsquad++] = k;
    if (squad_key() != key_was) on_squad_change();
    joined_at = now_s() - 100;
    look_squad(0);
    for (int i = 0; i < nevents; i++)   // a rival of your new division may say so (samediv); nobody "arrives"
        CHECK(events[i].t == T_SAMEDIV || events[i].t == T_STAGE, "a division change lined up a %s event", trig_names[events[i].t]);
    CHECK(next_chat > now_s() + 30, "idle chat waits for the division welcome");
    own_div = spk[t].division;
    online[tp] = 0, spk[t].minutes = 0, mode = 0, visit_div = -1;
}

// Arrivals: a friend of yours arriving is noted by someone else (friendjoin), a returner arriving says a comeback line
// (return), and a friendly talker's follow-back is their "I followed you" line (firstfollow).
static void arrive(int k) {
    for (int j = 0; j < nsquad; j++)
        if (squad_ids[j] == spk[k].pool) return;
    squad_ids[nsquad++] = spk[k].pool;
}
static int has_event(int t, int k) {
    for (int i = 0; i < nevents; i++)
        if (events[i].t == t && (k < 0 || events[i].who == k)) return 1;
    return 0;
}
static void check_arrivals(void) {
    int o = who("oskar-vant"), t = who("tomasz-rieu"), r = who("ren-taal"), s = who("sunny-abara");
    CHECK(o >= 0 && t >= 0 && r >= 0 && s >= 0, "the talkers these checks use");
    if (o < 0 || t < 0 || r < 0 || s < 0) return;
    mode = 0, nsquad = 0, nevents = 0;
    arrive(o);
    joined_at = now_s() - 100, quiet_until = 0;
    look_squad(1);
    friends[spk[t].pool] = 1, followed[spk[t].pool] = 1;
    look_squad(0);   // Tomasz is a friend now: not news on its own (he isn't here)
    nevents = 0;
    arrive(t);
    look_squad(0);
    CHECK(has_event(T_FRIENDJOIN, t) && has_event(T_JOIN, t), "a friend arriving: a greeting and friendjoin (%d events)", nevents);
    Event fj = {T_FRIENDJOIN, t, -1, 0, 0};
    logn = 0, logbuf[0] = 0, last_speaker = -1;
    CHECK(say_event(&fj) && strstr(logbuf, "oskar-vant (friendjoin)"), "Oskar notes the friend: %s", logbuf);
    nevents = 0;
    arrive(r);
    look_squad(0);
    CHECK(has_event(T_RETURN, r) && !has_event(T_JOIN, r), "a returner arriving: return, not a greeting (%d events)", nevents);
    Event re = {T_RETURN, r, -1, 0, 0};
    forget();
    logn = 0, logbuf[0] = 0;
    CHECK(say_event(&re) && strstr(logbuf, "ren-taal (return)"), "Ren Taal's comeback: %s", logbuf);
    Event fr = {T_FRIEND, s, -1, 0, 0};
    logn = 0, logbuf[0] = 0;
    CHECK(say_event(&fr) && strstr(logbuf, "sunny-abara (firstfollow)"), "Sunny's follow-back is her firstfollow line: %s", logbuf);
    logn = 0, logbuf[0] = 0;
    CHECK(say_event(&fr) && strstr(logbuf, "sunny-abara (friend)"), "...once said, her friend line: %s", logbuf);
    friends[spk[t].pool] = followed[spk[t].pool] = 0, nsquad = 0, nevents = 0;
}

// Scouting tips: every thread waits for its level and the registry; a need this build can't check keeps it off.
static void set_level(int lv) {
    *(uint64_t *)(game_mem + GAME_DATA) = (uint64_t)(uintptr_t)(game_mem + 0x1000000);
    game_mem[0x1000000 + 0xf8 + 0x7a] = (uint8_t)lv;
}
static void check_scout_tips(void) {
    int t0 = nth;
    logn = 0, logbuf[0] = 0;
    parse_where = "scout-tips.txt";
    parse(builtin_scout_tips);
    CHECK(nth - t0 == 11, "eleven scouting tip threads (%d)", nth - t0);
    CHECK(!logged("can't be checked") && !logged("isn't a thread row"), "the tips' rows all read: %s", logbuf);
    int exp = -1;
    for (int i = t0; i < nth; i++) {
        CHECK(th[i].need_scout && th[i].need_level >= 10, "a tip without its needs: %s", th[i].open);
        if (strstr(th[i].open, "EXP Up")) exp = i;
    }
    CHECK(exp >= 0 && th[exp].need_level == 50, "the EXP Up tip waits for level 50");
    if (exp < 0) return;
    set_level(49), registry_on = 1;
    CHECK(!thread_needs_met(&th[exp]), "level 49: the EXP Up tip waits");
    set_level(50), registry_on = 0;
    CHECK(!thread_needs_met(&th[exp]), "level 50 without the registry: still off");
    registry_on = 1;
    CHECK(thread_needs_met(&th[exp]), "level 50 with the registry: on");
    char out[256];
    SimVarsCtx c = {.who = 0, .their = -1};
    CHECK(sim_vars_fill("{registry.exp_farmer} runs full EXP Up.", &c, out, sizeof out) &&
              !strcmp(out, "Scout-exp_farmer runs full EXP Up."), "{registry.exp_farmer} is filled: %s", out);
    registry_on = 0;
    CHECK(!sim_vars_fill("{registry.exp_farmer} runs full EXP Up.", &c, out, sizeof out), "no registry: the line is skipped");
    int t1 = nth;
    logn = 0, logbuf[0] = 0;
    char later[] = "[thread later]\nneeds: chapter>=4\nopen any: Later.\nreply any: Sure.\n";
    parse(later);
    CHECK(nth == t1 + 1 && th[t1].need_unknown && logged("can't be checked"), "an unknown need keeps its thread off");
    nth = t0;   // the other checks see the built-in threads only
    set_level(0);
}

int main(void) {
    game_mem = calloc(1, 0x2000000);
    if (!game_mem) return 2;
    game_module.base = (uint64_t)(uintptr_t)game_mem;
    check_load();
    check_stages();
    check_mira();
    check_repeats();
    check_depth();
    check_squads();
    check_arrivals();
    check_pack();
    check_scout_tips();
    printf("%s %d checks, %d failed; %s", failures ? "FAILED" : "ok", checks, failures, strstr(logbuf, "sim chat:") ? "" : "");
    printf("sim chat: %d lines, %d speakers, %d threads\n", nlines, nspk, nth);
    return failures ? 1 : 0;
}
