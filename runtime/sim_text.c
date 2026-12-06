// Simulated online's own wording (sim_online.c): the game's online tutorials and squad screens talk about other
// players, servers and an online membership. While Simulated online is on, the game reads a copy of its text file in
// which a few lines are ours instead, written for a new player who learns how the simulated squad works.
//
// Only our sentences live here, keyed by the game's table and row ids; the file itself is made at start-up from the
// player's own copy (the game's archive, or the copy a text mod serves), so nothing of the game's is shipped. The game
// reads its text files once, at start-up; the switch too is read only at start. English for now: other languages keep the game's text.
//
// The text file is a BDAT file: a header, the table offsets, then each table (its own header, columns, hash index,
// rows and last its string table; string cells hold offsets into it). A replaced line is appended to the end of its
// table's string table and the cell points there; the tables after it move down and the offsets follow.
#include "bdat_merge.h"
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_KEY "bdat/us/common_ms.bdat"
#define TIPS 0xA72ADBD0u      // tips and tutorial pages: one row per page (title rows, page rows)
#define NOTICES 0x886971C0u   // the feed's notice titles and bodies (rows keyed by a label hash)
#define SCREENS 0xD4EE20D2u   // menu and screen text
#define RANKINGS 0x6560C3A1u  // MNU_Ranking_ms: the Rankings boards' names (sim_rank.c)

// Highlight colors as the game's own pages use them.
#define RED "[ST:col p1=red ]"
#define BLUE "[ST:col p1=lightblue ]"

// A line shows in both Online world settings (ALL), or only in Living Mira (LIVING) or Classic (CLASSIC).
// Living Mira's wording is about your division; Classic's is online as in the DE, where a division is only a badge.
enum { ALL, LIVING, CLASSIC, LAYOUT_TRY };   // LAYOUT_TRY: test knob XCX_SIM_LAYOUT_TRY=1 only
typedef struct { uint32_t table, row; const char *text; int world; } Line;

static const Line lines[] = {
    // Tutorial: Intro to Squads (shown by Connect to Server and Change Squad)
    {TIPS, 693422046u, "Intro to Squads", ALL},
    {TIPS, 1062925838u, "Joining a " RED "squad" BLUE " links you with " RED "BLADEs from your division" BLUE " across Mira.\n"
                        "Your squad shares tasks and rewards, and you'll hear from\n"
                        "its members as they work.", LIVING},
    {TIPS, 1062925838u, "Joining a " RED "squad" BLUE " links you with " RED "BLADEs" BLUE " across Mira.\n"
                        "Your squad shares tasks and rewards, and you'll hear from\n"
                        "its members as they work.", CLASSIC},
    {TIPS, 1947596136u, "Your squad is simulated on this system.\nNo internet connection is needed.", ALL},
    // Tutorial: Squad Tasks, pages 1 and 3 (page 2, where to check them, stays)
    {TIPS, 321346841u, "Squad tasks are small objectives your squad takes on together.\n"
                       "A new set arrives every hour. Your squadmates chip in as they work,\n"
                       "and each task you help complete earns you material tickets.", ALL},
    {TIPS, 2264848841u, "A squad task icon marks your current tasks' targets.\n"
                        "Your division is quickest at its own kind of task,\n"
                        "so clearing all five is a team effort!", LIVING},
    {TIPS, 2264848841u, "A squad task icon marks your current tasks' targets.\n"
                        "Everyone in the squad counts towards them,\n"
                        "so clearing all five is a team effort!", CLASSIC},
    // Tutorial: Online Mode and Offline Mode, the membership line
    {TIPS, 2198958457u, "Your squad is simulated on this system,\nso no internet connection is needed.", ALL},
    // Tip: Social Notifications
    {TIPS, 4232087957u, "While you're in a squad, notices about your squadmates\nmay be shown in the top-left of the screen.", ALL},
    {TIPS, 2338926371u, "They keep you up to date on what your division is doing:\n"
                        "squad tasks cleared, Global Nemesis sightings,\nrank-ups and more.", LIVING},
    {TIPS, 2338926371u, "They keep you up to date on what your squad is doing:\n"
                        "squad tasks cleared, Global Nemesis sightings,\nachievements and more.", CLASSIC},
    // Tip: Divisions (Living Mira: divisions count again; Classic keeps the game's own page)
    {TIPS, 3911389418u, "Divisions are the eight branches of BLADE. While you're in a squad,\n"
                        "playing your division's way earns it points, and its ranks\n"
                        "unlock small perks. Points and ranks stay with each division.", LIVING},
    // The Network Console's division change confirmation
    {SCREENS, 950728555u, "You will be assigned to the selected division.\nYour points and rank in each division are kept.\n"
                          "Are you sure?", LIVING},
    // Squad screen: the four choices (Classic keeps the game's own name for the first)
    {SCREENS, 3143776362u, "Join Your Division", LIVING},
    // Online > Rankings: the Fearless Hunter board (online missions cleared unequipped) is your division's points board
    {RANKINGS, 122567592u, "Division Points: Points earned for your division", LIVING},
    {SCREENS, 3024467750u, "Join a squad made up of BLADEs from your\n"
                           "division. Recommended for players who want\nto enjoy the game at their own pace.", LIVING},
    {SCREENS, 3024467750u, "Join a squad of BLADEs from across Mira.\n"
                           "Recommended for players who want\nto enjoy the game at their own pace.", CLASSIC},
    {SCREENS, 2881741599u, "Squad up with the BLADEs you've befriended,\nbacked by members of your division.", LIVING},
    {SCREENS, 2881741599u, "Squad up with the BLADEs you've befriended.", CLASSIC},
    {SCREENS, 387935603u, "Start a squad of your own. Members of your\n"
                          "division will join it over time. Keep its\npasscode to return after visiting another squad.", LIVING},
    {SCREENS, 387935603u, "Start a squad of your own. BLADEs will\n"
                          "join it over time. Keep its passcode\nto return to it later.", CLASSIC},
    {SCREENS, 3002445551u, "Enter a squad's passcode to join it.\nFriends share theirs (X in the Player List),\nand other divisions recruit in the feed.", LIVING},
    {SCREENS, 3002445551u, "Enter your own squad's passcode\nto return to it.", CLASSIC},
    // The feed: another division's squad recruiting (its two lines: the division and its passcode). It takes the title
    // of the scouting notice "BLADE Releasing in Five Minutes" (its row's label hash), which shows a portrait and two
    // lines; scouting can do without that warning.
    {NOTICES, 0x03E1A881u, "Squad Recruiting", LIVING},
    // ... and your division squad's passcode when you join it (or one you visit), on "BLADE Released"'s title
    {NOTICES, 0x67C0943Au, "Squad Passcode", LIVING},
    // ... and the talkers' lines (sim_chat.c), on "BLADE Scouted"'s title: the speaker, then the line
    {NOTICES, 0xE99A5F83u, "Squad Chat", LIVING},
    // ... and division news (sim_div.c: rank-ups, the weekly ranking, the daily supply), on "Scout Level Up Reward 3"'s
    // title: a short heading in the name field, then one line
    {NOTICES, 0x24B18AC3u, "Division", LIVING},
    // Messages
    {SCREENS, 1549847829u, "Online mode is required to join a squad.\n(You can join a squad at any time from\n"
                           "Main Menu > Online > Connect to Server.)", ALL},
    {SCREENS, 545504484u, "In online mode, your squad and its members\nare simulated on this system. Nothing is\nuploaded or shared.", ALL},
    // Test knob XCX_SIM_LAYOUT_TRY=1 (scouting two-line chat layouts): the Squad Chat title becomes a speaker's name (the
    // name and caption strings then both carry chat text), and the tall notice's two labels (Required Level, Remaining
    // Attempts; every row with that text) become two chat lines. Last, so they win over the lines above.
    {NOTICES, 0xE99A5F83u, "Oskar Vant", LAYOUT_TRY},
    {0x978F14DFu, 0x0C52E7B1u, "1 First line of the chat text.", LAYOUT_TRY},
    {SCREENS, 0x0A7A6A9Bu, "1 First line of the chat text.", LAYOUT_TRY},
    {SCREENS, 0xB1EC198Au, "1 First line of the chat text.", LAYOUT_TRY},
    {SCREENS, 0x2F7FB742u, "1 First line of the chat text.", LAYOUT_TRY},
    {SCREENS, 0x2E0A48D8u, "2 Second line that runs a little longer.", LAYOUT_TRY},
};
enum { NLINES = sizeof lines / sizeof *lines };

// The line is for this run's Online world setting.
static int layout_try(void) {
    const char *e = cfg_get("XCX_SIM_LAYOUT_TRY");
    return e && *e == '1';
}
// The squad screen's cards say what we do with them, so a card another owner takes (a co-op add-on, in Co-op or Hybrid;
// docs/sim-online/coop.md) keeps the game's own words: the options a row speaks for (1u << OPT_*), all of which must be
// ours for the row to be written; 0 for lines that aren't about the squad screen's cards.
static unsigned card_options(uint32_t table, uint32_t row) {
    if (table != SCREENS) return 0;
    switch (row) {
    case 3143776362u: case 3024467750u: return 1u << OPT_QUICK;   // Join Your Division: its name and description
    case 2881741599u: return 1u << OPT_FRIENDS;
    case 387935603u: return 1u << OPT_CREATE;
    case 3002445551u: return 1u << OPT_PASSCODE;
    case 1549847829u: return 1u << OPT_CONNECT;   // "join a squad from Connect to Server"
    case 545504484u:   // "your squad and its members are simulated": true only while every way into a squad is ours
        return 1u << OPT_QUICK | 1u << OPT_FRIENDS | 1u << OPT_CREATE | 1u << OPT_PASSCODE;
    default: return 0;
    }
}

// The line is for this run's Online world setting (or the layout knob's run).
static int in_world(int k) {
    if (lines[k].world == LAYOUT_TRY) return layout_try();
    return lines[k].world == ALL || (lines[k].world == LIVING) == !!sim_living();
}
// ... and every card it speaks for is simulated online's this run.
static int routed_here(int k) {
    unsigned opts = card_options(lines[k].table, lines[k].row);
    for (int o = 0; o < OPT_COUNT; o++)
        if (opts & 1u << o && !sim_owns(o)) return 0;
    return 1;
}
static int for_world(int k) { return in_world(k) && routed_here(k); }

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

// Bytes of a cell of each column type (the BDAT types 1..13).
static int type_size(uint8_t t) {
    static const uint8_t size[14] = {0, 1, 2, 4, 1, 2, 4, 4, 4, 4, 1, 4, 1, 2};
    return t < 14 ? size[t] : -1;
}

// in: one BDAT file; returns a new one with our lines in (malloc'd, size in *outn), *done the lines placed; NULL when
// the file isn't one this reads.
static uint8_t *apply(const uint8_t *in, size_t n, size_t *outn, int *done) {
    *done = 0;
    if (n < 16 || memcmp(in, "BDAT", 4)) return NULL;
    uint32_t count = rd32(in + 8);
    if (16 + 4ull * count > n) return NULL;
    size_t extra = 0;
    for (int i = 0; i < NLINES; i++) extra += for_world(i) ? strlen(lines[i].text) + 1 + 4 : 0;
    uint8_t *out = malloc(n + extra + 4ull * count + 16);
    if (!out) return NULL;
    memcpy(out, in, 16 + 4ull * count);
    size_t o = 16 + 4ull * count;
    unsigned char placed[NLINES] = {0};   // each line goes in once, so a file that repeats a table can't outgrow extra
    for (uint32_t i = 0; i < count; i++) {
        uint32_t start = rd32(in + 16 + 4 * i), end = i + 1 < count ? rd32(in + 20 + 4 * i) : (uint32_t)n;
        if (start < 16 + 4ull * count || start > end || end > n) goto bad;   // tables after the header, in order
        const uint8_t *t = in + start;
        size_t len = end - start;
        wr32(out + 16 + 4 * i, (uint32_t)o);
        int mine = 0;
        uint32_t so = 0, sl = 0;
        if (len >= 48 && !memcmp(t, "BDAT", 4) && rd32(t + 4) == 0x3004) {
            so = rd32(t + 40), sl = rd32(t + 44);
            if ((size_t)so + sl <= len && so + 5 <= len) {
                uint32_t name = rd32(t + so + 1);
                for (int k = 0; k < NLINES; k++) mine |= for_world(k) && lines[k].table == name;
            }
        }
        if (!mine) {
            memcpy(out + o, t, len);
            o += len;
            continue;
        }
        // the table up to the end of its string table, then our lines after it
        uint8_t *nt = out + o;
        memcpy(nt, t, (size_t)so + sl);
        uint32_t cc = rd32(t + 8), rc = rd32(t + 12), co = rd32(t + 24), ro = rd32(t + 32), rl = rd32(t + 36);
        uint32_t name = rd32(t + so + 1), coff = 0, off = 0;
        int scol = -1;
        for (uint32_t c = 0; c < cc && (size_t)co + 3ull * c + 3 <= len; c++) {
            uint8_t ty = t[co + 3 * c];
            if (scol < 0 && (ty == 7 || ty == 11)) scol = (int)c, coff = off;
            int sz = type_size(ty);
            if (sz < 0) goto bad;
            off += (uint32_t)sz;
        }
        int keyed = cc && (size_t)co + 3 <= len && t[co] == 9;   // the first column is the row's id
        uint32_t nsl = sl;
        for (int k = 0; scol >= 0 && keyed && coff + 4 <= rl && k < NLINES; k++) {   // the string cell inside a row
            if (placed[k] || !for_world(k) || lines[k].table != name) continue;
            for (uint32_t r = 0; r < rc && (size_t)ro + (r + 1ull) * rl <= so; r++) {   // rows lie before the strings
                if (rd32(t + ro + (size_t)r * rl) != lines[k].row) continue;
                size_t tl = strlen(lines[k].text) + 1;
                memcpy(nt + so + nsl, lines[k].text, tl);
                wr32(nt + ro + (size_t)r * rl + coff, nsl);
                nsl += (uint32_t)tl;
                placed[k] = 1;
                ++*done;
                break;
            }
        }
        wr32(nt + 44, nsl);
        size_t tlen = (size_t)so + nsl;
        while (tlen % 4) nt[tlen++] = 0;
        o += tlen;
    }
    wr32(out + 12, (uint32_t)o);
    *outn = o;
    return out;
bad:
    free(out);
    return NULL;
}

// key NULL: whether our text file is wanted at all this run.
int sim_text_wanted(const char *key) {
    return (!key || !strcmp(key, TEXT_KEY)) && sim_online_active();   // the switch as the run started
}

// The file with our lines, made from base (a host path: a text mod's copy or merge) or, without one, the game's own
// copy from its archive, written to <profile>/sim-online/ and its path copied to out. 0 when it can't be made: the
// caller serves what it would have served anyway.
static char seen_mount[64];
const char *sim_text_mount(void) { return seen_mount[0] ? seen_mount : NULL; }

int sim_text_serve(const char *key, const char *mount, const char *base, char *out, size_t cap) {
    if (mount) snprintf(seen_mount, sizeof seen_mount, "%s", mount);   // for sim_build.c's reads of the game's files
    const RtConfig *cfg = rt_config();
    if (!cfg || !cfg->profile) return 0;
    uint64_t t0 = plat_now_ms();
    char why[200] = "";
    size_t n = 0;
    uint8_t *data;
    if (base) {
        uint64_t got = 0;
        data = plat_file_read(base, &got);
        n = (size_t)got;
        if (!data) snprintf(why, sizeof why, "the mods' copy can't be read");
    } else {
        data = bdat_game_copy(mount, key, &n, why, sizeof why);
    }
    if (!data) {
        rt_log("sim online: text: %s; the game's text stays", why);
        return 0;
    }
    size_t outn = 0;
    int done = 0;
    uint8_t *patched = apply(data, n, &outn, &done);
    free(data);
    if (!patched) {
        rt_log("sim online: text: %s isn't a text file this reads; the game's text stays", key);
        return 0;
    }
    char dir[1200], file[1300];
    int dw = snprintf(dir, sizeof dir, "%s/sim-online", cfg->profile);
    if (dw < 0 || (size_t)dw >= sizeof dir) {   // a profile path this long: serve what would have been served
        rt_log("sim online: text: the profile path is too long; the game's text stays");
        free(patched);
        return 0;
    }
    plat_file_mkdir_p(dir);
    int w = snprintf(file, sizeof file, "%s/common_ms.bdat", dir);
    int ok = w > 0 && (size_t)w < sizeof file && (size_t)w < cap && plat_file_write_atomic(file, patched, outn);
    free(patched);
    if (!ok) {
        rt_log("sim online: text: %s can't be written; the game's text stays", file);
        return 0;
    }
    strcpy(out, file);
    int want = 0, away = 0;
    for (int k = 0; k < NLINES; k++) want += for_world(k), away += in_world(k) && !routed_here(k);
    rt_log("sim online: text: %d of %d lines ours in %s (from %s, %llu ms); %d left as the game has them (cards another "
           "owner serves)", done, want, key, base ? "the mods' copy" : "the game's copy",
           (unsigned long long)(plat_now_ms() - t0), away);
    return 1;
}
