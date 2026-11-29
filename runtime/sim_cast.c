// See sim_cast.h. The Living Mira cast is data in one plain text format (sim-online 1): the built-in
// cast is tools/data/sim-online/cast.txt,
// embedded here, and a content pack is a folder of the same kind of files. Nothing needs a pack: with none, or with
// every pack broken, the built-in cast is what the game shows.
//
// Layout, under the mods folder of romfs_mods.c (XCX_MOD_DIR, else "mods" beside xcx.exe):
//   sim-online-packs.txt       one pack id per line, '#' starts a comment; earlier lines win (as romfs-enabled.txt)
//   <id>/sim-online/*.txt      the pack's files, read in name order
// A pack folder that isn't listed stays off. Test knob XCX_SIM_PACKS=<id>,<id>: these packs instead of the list.
//
// The format: a "format: sim-online 1" line first, then optional pack info (pack, name, author, version, requires),
// then sections of "key: value" lines: [standout <key>], [lines <key>] and [exchange <key>] (the chat engine's,
// runtime/sim_chat.c, read there), [remove]. A pack's [standout] with a key the cast has changes the fields it gives
// ("replace: all" first: from blank); a new key adds a character. [remove] takes "standout: <key>", "kind: <kind>"
// and "all". Packs apply from the bottom of the list up, so the top one's changes win.
//
// Every value is checked before the game sees it: a field out of range keeps its earlier value (a new character: the
// default, which leaves it to the generator, sim_build.c and sim_looks.c, which check against the game's own lists
// again). A file that doesn't parse, or asks for a format this build doesn't read, skips its whole pack; the built-in
// cast stays. Slots are fixed: the built-in cast keeps its file order in the first SIM_CAST_BUILTIN_SLOTS slots of
// each division, and a pack's character goes to a slot above them picked from its key, so turning packs on and off
// never moves anyone else (the game's follow list keeps our ids, which carry the pool slot: sim_online.c blade_of).
#include "sim_cast.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "romfs_mods.h"
#include "platform/platform.h"

#define FORMAT_MAJOR 1
#define FORMAT_MINOR 0
#define KEY_CAP 72
#define NAME_CAP 16          // 15 characters: the roster's longest name (sim_roster.c NAME_MAX)
#define PIECE_CAP 64
#define PACK_CAP 32
#define FILE_CAP 16          // files per pack
#define FILE_BYTES (1u << 20)
#define NOTE_CAP 8           // field problems logged per pack (then a count)

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"   // the runtime builds as C17; clang has #embed in every mode
static const char builtin_cast[] = {
#embed "../tools/data/sim-online/cast.txt"
    , 0
};
#pragma clang diagnostic pop

typedef struct {
    char key[KEY_CAP], name[NAME_CAP * 2], partner[KEY_CAP], piece[5][PIECE_CAP];
    uint8_t alive, div, type, lv, cls, sched, sex, hair, beard, scar, freckle, gear, face, style, preset;
    uint8_t art_lv, skill_lv, skill[5], soul, has_piece[5], numbers_exact, typing_lower;
    int16_t height, place;   // place: its slot in the division for the built-in cast, -1 a pack's (placed at the end)
} Entry;

typedef struct {
    Entry e[SIM_CAST_MAX];
    int n;
} Cast;

static Cast cast;                       // the merged cast
static Standout table[SIM_CAST_MAX];    // what the roster reads, pointing into cast
static int ntable, loaded;
static struct { char id[65]; char *text[FILE_CAP]; int nfiles; } packs[PACK_CAP];
static int npacks;

static const char *const div_words[] = {"pathfinder", "interceptor", "harrier", "reclaimer", "curator", "prospector",
                                        "outfitter", "mediator"};
static const char *const kind_words[ST_COUNT] = {"regular", "roleplayer", "theme", "duo", "rival", "rookie", "hours",
                                                 "returner", "size", "gear", "friendly", "echo"};
static const char *const sched_words[SC_COUNT] = {"regular", "often", "sometimes", "rarely", "evening", "night",
                                                  "morning", "returner", "duo", "echo"};
static const char *const gear_words[] = {"usual", "starter", "endgame"};
static const char *const soul_words[] = {"", "clutch", "support", "debuffs", "buffs", "auras", "melee", "ranged",
                                         "balanced"};
static const char *const slot_words[] = {"head", "body", "arm-r", "arm-l", "legs"};

#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

static int word(const char *v, const char *const *list, int n) {
    for (int i = 0; i < n; i++)
        if (list[i][0] && !strcmp(v, list[i])) return i;
    return -1;
}

// ---- one pass over a file

typedef struct {
    Cast *c;
    const char *pack, *file;   // pack: NULL for the built-in data
    int line, fatal, notes, added, changed, removed;
    char why[160];
    Entry *cur;      // the [standout] being read
    int cur_new, cur_fields;
} Pass;

static void note(Pass *p, const char *fmt, const char *a, const char *b) {
    if (p->notes++ >= NOTE_CAP) return;
    char msg[200];
    snprintf(msg, sizeof msg, fmt, a, b);
    rt_log("sim cast: %s: %s line %d: %s", p->pack ? p->pack : "built-in", p->file, p->line, msg);
}

static void fail(Pass *p, const char *why) {
    if (p->fatal) return;
    p->fatal = 1;
    snprintf(p->why, sizeof p->why, "%s line %d: %s", p->file, p->line, why);
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

// A key: lowercase letters, digits and '-', 1-32 characters, optionally one "<pack>/" in front.
static int valid_key(const char *k) {
    size_t n = strlen(k), part = 0;
    int slashes = 0;
    if (!n || n >= KEY_CAP) return 0;
    for (const char *q = k; *q; q++) {
        if (*q == '/') {
            if (++slashes > 1 || !part) return 0;
            part = 0;
            continue;
        }
        if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '-' || *q == '.' || *q == '_')) return 0;
        if (++part > 32 && !slashes) return 0;
    }
    return part > 0;
}

// Text the game's font can show (format 1: printable ASCII and Latin-1 as UTF-8); its length in characters, or -1.
static int text_chars(const char *s) {
    int n = 0;
    for (const unsigned char *q = (const unsigned char *)s; *q; n++) {
        if (*q >= 0x20 && *q < 0x7f) q++;
        else if ((*q == 0xc2 && q[1] >= 0xa0 && q[1] <= 0xbf) || (*q == 0xc3 && q[1] >= 0x80 && q[1] <= 0xbf)) q += 2;
        else return -1;
    }
    return n;
}

static int find(const Cast *c, const char *key) {
    for (int i = 0; i < c->n; i++)
        if (c->e[i].alive && !strcmp(c->e[i].key, key)) return i;
    return -1;
}

static void full_key(const Cast *c, const char *pack, const char *key, char *out, size_t cap) {
    if (!pack || strchr(key, '/') || find(c, key) >= 0) snprintf(out, cap, "%s", key);
    else snprintf(out, cap, "%s/%s", pack, key);
}

static void blank(Entry *e, const char *key, int16_t place) {
    memset(e, 0, sizeof *e);
    snprintf(e->key, sizeof e->key, "%s", key);
    e->alive = 1, e->hair = 255, e->sched = SC_SOMETIMES, e->sex = 1, e->lv = 30, e->place = place;
}

// A number field: "#<n>" or "<n>" in lo..hi; -1 when it isn't one.
static long number(const char *v, long lo, long hi) {
    if (*v == '#') v++;
    char *end;
    long n = strtol(v, &end, 10);
    return end == v || *trim(end) || n < lo || n > hi ? -1 : n;
}

static void look_field(Pass *p, Entry *e, char *v) {
    for (char *t = strtok(v, " "); t; t = strtok(NULL, " ")) {
        char *eq = strchr(t, '=');
        if (!eq) { note(p, "look: '%s' is not name=value (skipped)", t, ""); continue; }
        *eq = 0;
        const char *k = t, *val = eq + 1;
        long n;
        if (!strcmp(k, "height")) {
            if (!strcmp(val, "min")) e->height = H_MIN;
            else if (!strcmp(val, "max")) e->height = H_MAX;
            else if ((n = number(val, 0, 150)) >= 0) e->height = (int16_t)n;   // sim_looks.c clamps to the face's limits
            else note(p, "look: height '%s' is not min, max or 0-150 (kept)", val, "");
            continue;
        }
        static const struct { const char *k; long hi; } r[] = {{"face", 7}, {"style", 40}, {"preset", 28},
                                                              {"hair", 9}, {"beard", 1}, {"scar", 1}, {"freckles", 1}};
        int i = 0;
        while (i < COUNT(r) && strcmp(k, r[i].k)) i++;
        if (i == COUNT(r)) { note(p, "look: no field '%s' (skipped)", k, ""); continue; }
        if (!strcmp(k, "hair") && !strcmp(val, "any")) { e->hair = 255; continue; }
        if ((n = number(val, 0, r[i].hi)) < 0) { note(p, "look: %s '%s' out of range (kept)", k, val); continue; }
        uint8_t *dst[] = {&e->face, &e->style, &e->preset, &e->hair, &e->beard, &e->scar, &e->freckle};
        *dst[i] = (uint8_t)n;
    }
}

// outfit: head="Name" body=#123 arm-r=- ... ('-' back to their usual gear there)
static void outfit_field(Pass *p, Entry *e, char *v) {
    for (char *q = v; *q;) {
        while (*q == ' ') q++;
        if (!*q) break;
        char *eq = strchr(q, '=');
        if (!eq) { note(p, "outfit: '%s' is not slot=piece (rest skipped)", q, ""); return; }
        *eq = 0;
        int slot = word(trim(q), slot_words, 5);
        char *val = eq + 1, *end, *after;
        if (*val == '"') {
            end = strchr(++val, '"');
            if (!end) { note(p, "outfit: no closing quote (rest skipped)", "", ""); return; }
            after = end + 1;
        } else {
            end = val + strcspn(val, " ");
            after = *end ? end + 1 : end;
        }
        *end = 0;
        if (slot < 0) note(p, "outfit: no slot '%s' (skipped)", q, "");
        else if (!strcmp(val, "-")) e->has_piece[slot] = 0;
        else if ((*val == '#' && number(val, 1, 65535) < 0) || text_chars(val) < 1 || strlen(val) >= PIECE_CAP)
            note(p, "outfit: %s piece '%s' is not #<row> or a name (kept)", slot_words[slot], val);
        else snprintf(e->piece[slot], PIECE_CAP, "%s", val), e->has_piece[slot] = 1;
        q = after;
    }
}

static void standout_field(Pass *p, const char *k, char *v) {
    Entry *e = p->cur;
    int w;
    long n;
    p->cur_fields++;
    if (!strcmp(k, "replace")) {
        if (strcmp(v, "all")) note(p, "replace: '%s' (only 'all' for a standout)", v, "");
        else if (p->cur_fields > 1) note(p, "replace: all must be the section's first line (skipped)", "", "");
        else {   // from blank, but in the same slot: the division stays unless the pack names another
            char key[KEY_CAP];
            int16_t place = e->place;
            uint8_t div = e->div;
            snprintf(key, sizeof key, "%s", e->key);
            blank(e, key, place);
            e->div = div;
        }
    } else if (!strcmp(k, "name")) {
        int chars = text_chars(v);
        if (chars < 1 || chars >= NAME_CAP || strlen(v) >= sizeof e->name)
            note(p, "name '%s' must be 1-15 characters the game can show (kept)", v, "");
        else snprintf(e->name, sizeof e->name, "%s", v);
    } else if (!strcmp(k, "division")) {
        if ((w = word(v, div_words, COUNT(div_words))) < 0) note(p, "no division '%s' (kept)", v, "");
        else {
            if (w != e->div && e->place >= 0 && !p->cur_new) e->place = -1;   // moved: a pack's slot in the new one
            e->div = (uint8_t)w;
        }
    } else if (!strcmp(k, "kind")) {
        if ((w = word(v, kind_words, ST_COUNT)) < 0) note(p, "no kind '%s' (kept)", v, "");
        else e->type = (uint8_t)w;
    } else if (!strcmp(k, "numbers")) {   // how they say numbers in chat: exact, or round (the default)
        if (strcmp(v, "exact") && strcmp(v, "round")) note(p, "numbers '%s' is not exact or round (kept)", v, "");
        else e->numbers_exact = !strcmp(v, "exact");
    } else if (!strcmp(k, "typing")) {   // how they type in chat: lowercase (the values they say too), or usual
        if (strcmp(v, "lowercase") && strcmp(v, "usual")) note(p, "typing '%s' is not lowercase or usual (kept)", v, "");
        else e->typing_lower = !strcmp(v, "lowercase");
    } else if (!strcmp(k, "level")) {
        if ((n = number(v, 1, 99)) < 0) note(p, "level '%s' is not 1-99 (kept)", v, "");
        else e->lv = (uint8_t)n;
    } else if (!strcmp(k, "class")) {
        if ((n = number(v, 1, 255)) < 0) note(p, "class '%s' is not #<row> (kept)", v, "");
        else e->cls = (uint8_t)n;   // sim_build.c uses it only when the game has that class
    } else if (!strcmp(k, "schedule")) {
        if ((w = word(v, sched_words, SC_COUNT)) < 0) note(p, "no schedule '%s' (kept)", v, "");
        else e->sched = (uint8_t)w;
    } else if (!strcmp(k, "partner")) {
        if (!strcmp(v, "-")) e->partner[0] = 0;
        else if (!valid_key(v)) note(p, "partner '%s' is not a key (kept)", v, "");
        else full_key(p->c, p->pack, v, e->partner, sizeof e->partner);
    } else if (!strcmp(k, "body")) {
        if (!strcmp(v, "male")) e->sex = 1;
        else if (!strcmp(v, "female")) e->sex = 2;
        else note(p, "body '%s' is not male or female (kept)", v, "");
    } else if (!strcmp(k, "look")) look_field(p, e, v);
    else if (!strcmp(k, "gear")) {
        if ((w = word(v, gear_words, COUNT(gear_words))) < 0) note(p, "no gear '%s' (kept)", v, "");
        else e->gear = (uint8_t)w;
    } else if (!strcmp(k, "outfit")) outfit_field(p, e, v);
    else if (!strcmp(k, "arts-level") || !strcmp(k, "skill-level")) {
        if ((n = number(v, 0, 5)) < 0) note(p, "%s '%s' is not 0-5 (kept)", k, v);
        else *(k[0] == 'a' ? &e->art_lv : &e->skill_lv) = (uint8_t)n;
    } else if (!strcmp(k, "skills")) {
        uint8_t s[5] = {0};
        int i = 0, bad = 0;
        for (char *t = strtok(v, " "); t; t = strtok(NULL, " "))
            if (i == 5 || (n = number(t, 1, 255)) < 0) bad = 1;
            else s[i++] = (uint8_t)n;
        if (bad) note(p, "skills: up to five #<row> (kept)", "", "");
        else memcpy(e->skill, s, sizeof s);   // sim_build.c keeps only those the class can have
    } else if (!strcmp(k, "soul-voices")) {
        if ((w = word(v, soul_words, COUNT(soul_words))) < 0) note(p, "no soul voice style '%s' (kept)", v, "");
        else e->soul = (uint8_t)w;
    } else note(p, "no field '%s' in format 1 (skipped)", k, "");
}

static void end_standout(Pass *p) {
    Entry *e = p->cur;
    if (!e) return;
    p->cur = NULL;
    if (p->cur_new && !e->name[0]) {   // a new character needs at least a name
        note(p, "new standout '%s' has no name (dropped)", e->key, "");
        e->alive = 0;
        p->c->n--;
        return;
    }
    if (p->cur_new) p->added++;
    else p->changed++;
}

static void remove_field(Pass *p, const char *k, char *v) {
    Cast *c = p->c;
    int n = 0;
    if (!strcmp(k, "all")) {
        for (int i = 0; i < c->n; i++) n += c->e[i].alive, c->e[i].alive = 0;
    } else if (!strcmp(k, "standout")) {
        char key[KEY_CAP];
        full_key(c, p->pack, v, key, sizeof key);
        int i = find(c, key);
        if (i < 0) note(p, "remove: no standout '%s'", key, "");
        else c->e[i].alive = 0, n = 1;
    } else if (!strcmp(k, "kind")) {
        int w = word(v, kind_words, ST_COUNT);
        if (w < 0) note(p, "remove: no kind '%s'", v, "");
        for (int i = 0; w >= 0 && i < c->n; i++)
            if (c->e[i].alive && c->e[i].type == w) c->e[i].alive = 0, n++;
    } else note(p, "remove: '%s' (standout, kind or all)", k, "");
    p->removed += n;
}

// One file into p->c. Sets p->fatal (with p->why) when the file must not be used.
static void parse(Pass *p, const char *src) {
    size_t len = strlen(src);
    char *text = malloc(len + 1);
    if (!text) { fail(p, "out of memory"); return; }
    memcpy(text, src, len + 1);
    enum { TOP, STANDOUT, OTHER, REMOVE } block = TOP;
    int have_format = 0;
    p->line = 0;
    for (char *s = text, *next; s && *s && !p->fatal; s = next) {
        next = strchr(s, '\n');
        if (next) *next++ = 0;
        p->line++;
        char *l = trim(s);
        if (!*l || *l == '#') continue;
        if (!have_format && strncmp(l, "format:", 7)) { fail(p, "the first line must be 'format: sim-online 1'"); break; }
        if (*l == '[') {
            char *close = strchr(l, ']');
            if (!close || *trim(close + 1)) { fail(p, "a section needs '[kind key]'"); break; }
            *close = 0;
            end_standout(p);
            char *kind = trim(l + 1), *key = strchr(kind, ' ');
            if (key) *key++ = 0, key = trim(key);
            if (!strcmp(kind, "remove")) block = REMOVE;
            else if (!strcmp(kind, "lines") || !strcmp(kind, "exchange") || !strcmp(kind, "thread") || !strcmp(kind, "registry"))
                block = OTHER;   // the chat engine's, and the scout registry's (sim_registry.c)
            else if (!strcmp(kind, "standout")) {
                block = STANDOUT;
                char full[KEY_CAP];
                if (!key || !valid_key(key)) { fail(p, "a standout needs a key (a-z, 0-9, '-')"); break; }
                full_key(p->c, p->pack, key, full, sizeof full);
                int i = find(p->c, full);
                p->cur_new = i < 0, p->cur_fields = 0;
                if (i < 0) {
                    if (p->c->n == SIM_CAST_MAX) { fail(p, "more standouts than the pool has"); break; }
                    i = p->c->n++;
                    int16_t place = -1;
                    if (!p->pack) place = 0;   // built-in: its order in the division, set at the end
                    blank(&p->c->e[i], full, place);
                }
                p->cur = &p->c->e[i];
            } else {
                note(p, "no section kind '%s' in format 1 (skipped)", kind, "");
                block = OTHER;
            }
            continue;
        }
        char *colon = strchr(l, ':');
        if (block == REMOVE && !colon && !strcmp(l, "all")) { remove_field(p, "all", l); continue; }
        if (!colon) { fail(p, "no ':' after the key"); break; }
        *colon = 0;
        char *k = trim(l), *v = trim(colon + 1);
        if (block == TOP) {
            if (!strcmp(k, "format")) {
                int major = -1;
                if (sscanf(v, "sim-online %d", &major) != 1 || major != FORMAT_MAJOR) {
                    fail(p, "a format this build doesn't read (it reads sim-online 1)");
                    break;
                }
                have_format = 1;
            } else if (!strcmp(k, "requires")) {
                int ma = -1, mi = -1;
                if (sscanf(v, "%d.%d", &ma, &mi) < 1 || ma != FORMAT_MAJOR || mi > FORMAT_MINOR) {
                    fail(p, "it requires a newer format than this build reads");
                    break;
                }
            } else if (strcmp(k, "pack") && strcmp(k, "name") && strcmp(k, "author") && strcmp(k, "version"))
                note(p, "no pack field '%s' (skipped)", k, "");
        } else if (block == STANDOUT) standout_field(p, k, v);
        else if (block == REMOVE) remove_field(p, k, v);
    }
    if (!p->fatal) end_standout(p);   // a skipped pack's half-read section says nothing more
    if (!have_format && !p->fatal) fail(p, "no 'format: sim-online 1' line");
    free(text);
}

// ---- packs

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

typedef struct { char *names[FILE_CAP]; int n; } Names;
static int list_txt(const char *name, int kind, uint64_t size, void *ctx) {
    Names *nm = ctx;
    size_t l = strlen(name);
    if (kind == PLAT_FS_FILE && l > 4 && !strcasecmp(name + l - 4, ".txt") && size < FILE_BYTES && nm->n < FILE_CAP)
        nm->names[nm->n++] = strdup(name);
    return 1;
}

// The ids to load, highest priority first: XCX_SIM_PACKS (test knob) or sim-online-packs.txt.
static int pack_ids(char (*ids)[65], int cap) {
    const char *knob = cfg_get("XCX_SIM_PACKS");
    char *own = NULL;
    const char *src = knob;
    if (!knob || !*knob) {
        char path[1200];
        snprintf(path, sizeof path, "%s/sim-online-packs.txt", romfs_mods_dir());
        uint64_t n = 0;
        own = (char *)plat_file_read(path, &n);
        src = own;
    }
    int count = 0;
    for (const char *q = src; q && *q && count < cap;) {
        size_t l = strcspn(q, ",\n");
        char id[128];
        snprintf(id, sizeof id, "%.*s", (int)(l < sizeof id ? l : sizeof id - 1), q);
        char *h = strchr(id, '#');
        if (h) *h = 0;
        char *t = trim(id);
        if (*t && strlen(t) < 65 && valid_key(t) && !strchr(t, '/')) snprintf(ids[count++], 65, "%s", t);
        else if (*t) rt_log("sim cast: pack list: '%s' is not a pack id (skipped)", t);
        q += l;
        if (*q) q++;
    }
    free(own);
    return count;
}

// What became of each listed pack, in the list's order, for the F1 menu's Content packs row (sim_cast_pack_result).
static SimPackResult results[PACK_CAP];
static int nresults, results_done;
static SimPackResult *result_for(const char *id) {
    SimPackResult *r = &results[nresults < PACK_CAP ? nresults++ : PACK_CAP - 1];
    memset(r, 0, sizeof *r);
    snprintf(r->id, sizeof r->id, "%s", id);
    return r;
}

static void load_pack(const char *id) {
    SimPackResult *res = result_for(id);
    char dir[1300];
    snprintf(dir, sizeof dir, "%s/%s/sim-online", romfs_mods_dir(), id);
    if (!plat_dir_exists(dir)) {
        rt_log("sim cast: pack %s: skipped (no folder %s/sim-online in the mods folder)", id, id);
        snprintf(res->why, sizeof res->why, "no folder %s/sim-online in the mods folder", id);
        return;
    }
    Names nm = {0};
    plat_fs_list(dir, list_txt, &nm);
    qsort(nm.names, (size_t)nm.n, sizeof *nm.names, by_name);
    Cast *stage = malloc(sizeof *stage);
    if (!stage || npacks == PACK_CAP) {
        free(stage);
        rt_log("sim cast: pack %s: skipped (too many packs)", id);
        snprintf(res->why, sizeof res->why, "too many packs");
        return;
    }
    memcpy(stage, &cast, sizeof cast);
    Pass p = {.c = stage, .pack = id};
    char *texts[FILE_CAP];
    int nt = 0;
    for (int f = 0; f < nm.n && !p.fatal; f++) {
        char path[1600];
        snprintf(path, sizeof path, "%s/%s", dir, nm.names[f]);
        uint64_t n = 0;
        char *t = (char *)plat_file_read(path, &n);
        p.file = nm.names[f];
        if (!t) { p.line = 0, fail(&p, "can't be read"); break; }
        parse(&p, t);
        texts[nt++] = t;
    }
    if (!nm.n) p.file = "-", fail(&p, "no .txt files");
    if (p.fatal) {
        rt_log("sim cast: pack %s: skipped (%s); the cast stays as it was", id, p.why);
        snprintf(res->why, sizeof res->why, "%s", p.why);
        for (int i = 0; i < nt; i++) free(texts[i]);
    } else {
        memcpy(&cast, stage, sizeof cast);
        snprintf(packs[npacks].id, sizeof packs[npacks].id, "%s", id);
        for (int i = 0; i < nt; i++) packs[npacks].text[i] = texts[i];
        packs[npacks++].nfiles = nt;
        res->on = 1, res->added = p.added, res->changed = p.changed, res->removed = p.removed, res->problems = p.notes;
        rt_log("sim cast: pack %s: on, %d added, %d changed, %d removed%s", id, p.added, p.changed, p.removed,
               p.notes ? " (with problems: see the lines above)" : "");
        if (p.notes > NOTE_CAP) rt_log("sim cast: pack %s: %d more problems not shown", id, p.notes - NOTE_CAP);
    }
    for (int i = 0; i < nm.n; i++) free(nm.names[i]);
    free(stage);
}

// ---- the table

static uint32_t fnv(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

static int by_key(const void *a, const void *b) {
    return strcmp(cast.e[*(const int *)a].key, cast.e[*(const int *)b].key);
}

// Slots: the built-in cast's places stay; a pack's character takes the first free slot at or after a spot picked
// from its key, above the built-in slots (in key order, so the result doesn't depend on the order of the packs).
static void place_all(void) {
    uint8_t taken[8][SIM_CAST_PER_DIV] = {{0}};
    for (int i = 0; i < cast.n; i++) {
        Entry *e = &cast.e[i];
        if (e->alive && e->place >= 0) taken[e->div][e->place] = 1;
    }
    int order[SIM_CAST_MAX], n = 0;
    for (int i = 0; i < cast.n; i++)
        if (cast.e[i].alive && cast.e[i].place < 0) order[n++] = i;
    qsort(order, (size_t)n, sizeof *order, by_key);
    const int span = SIM_CAST_PER_DIV - SIM_CAST_BUILTIN_SLOTS;
    for (int j = 0; j < n; j++) {
        Entry *e = &cast.e[order[j]];
        int start = (int)(fnv(e->key) % (uint32_t)span), s = -1;
        for (int k = 0; k < span && s < 0; k++) {
            int c = SIM_CAST_BUILTIN_SLOTS + (start + k) % span;
            if (!taken[e->div][c]) s = c;
        }
        if (s < 0) {
            rt_log("sim cast: %s: no free slot in %s (dropped)", e->key, div_words[e->div]);
            e->alive = 0;
            continue;
        }
        taken[e->div][s] = 1, e->place = (int16_t)s;
    }
}

static void build_table(void) {
    place_all();
    ntable = 0;
    int idx[SIM_CAST_MAX];
    for (int i = 0; i < cast.n; i++) {
        Entry *e = &cast.e[i];
        idx[i] = -1;
        if (!e->alive) continue;
        Standout *s = &table[ntable];
        memset(s, 0, sizeof *s);
        s->name = e->name, s->key = e->key, s->div = e->div, s->type = e->type, s->lv = e->lv, s->cls = e->cls;
        s->numbers_exact = e->numbers_exact, s->typing_lower = e->typing_lower;
        s->sched = e->sched, s->partner = -1, s->sex = e->sex, s->hair = e->hair, s->beard = e->beard;
        s->scar = e->scar, s->freckle = e->freckle, s->height = e->height, s->gear = e->gear, s->face = e->face;
        s->style = e->style, s->preset = e->preset, s->art_lv = e->art_lv, s->skill_lv = e->skill_lv;
        s->soul = e->soul, s->place = e->place;
        for (int j = 0; j < 5; j++) s->piece[j] = e->has_piece[j] ? e->piece[j] : NULL, s->skill[j] = e->skill[j];
        idx[i] = ntable++;
    }
    // duo partners by key; both must name each other
    for (int i = 0; i < cast.n; i++) {
        Entry *e = &cast.e[i];
        if (idx[i] < 0 || !e->partner[0]) continue;
        int j = find(&cast, e->partner);
        if (j >= 0 && idx[j] >= 0 && !strcmp(cast.e[j].partner, e->key)) table[idx[i]].partner = (int16_t)idx[j];
    }
    for (int k = 0; k < ntable; k++)
        if (table[k].sched == SC_DUO && table[k].partner < 0) {
            rt_log("sim cast: %s: a duo without a partner who names them back (online often, alone)", table[k].key);
            table[k].sched = SC_OFTEN;
        }
}

static void load(void) {
    if (loaded) return;
    loaded = 1;
    uint64_t t0 = plat_now_ns();
    Pass p = {.c = &cast, .file = "cast.txt"};
    parse(&p, builtin_cast);
    if (p.fatal) {   // never in a release: tests parse the built-in file
        rt_log("sim cast: the built-in cast doesn't parse (%s): no standouts", p.why);
        cast.n = 0;
    }
    int per[8] = {0};
    for (int i = 0; i < cast.n; i++) {   // the built-in places: file order within each division
        Entry *e = &cast.e[i];
        if (!e->alive) continue;
        if (per[e->div] >= SIM_CAST_BUILTIN_SLOTS) {
            rt_log("sim cast: built-in %s: more than %d in %s (dropped)", e->key, SIM_CAST_BUILTIN_SLOTS, div_words[e->div]);
            e->alive = 0;
            continue;
        }
        e->place = (int16_t)per[e->div]++;
    }
    int builtin = 0;
    for (int i = 0; i < cast.n; i++) builtin += cast.e[i].alive;
    char ids[PACK_CAP][65];
    int n = pack_ids(ids, PACK_CAP);
    for (int i = n - 1; i >= 0; i--) load_pack(ids[i]);   // the list's first line last: its changes win
    for (int i = 0; i < nresults / 2; i++) {   // the results in the list's order
        SimPackResult t = results[i];
        results[i] = results[nresults - 1 - i], results[nresults - 1 - i] = t;
    }
    build_table();
    rt_log("sim cast: %d standouts (%d built in, %d pack%s on) in %.2f ms", ntable, builtin, npacks,
           npacks == 1 ? "" : "s", (double)(plat_now_ns() - t0) / 1e6);
    __atomic_store_n(&results_done, 1, __ATOMIC_RELEASE);
}

const Standout *sim_cast_table(void) { load(); return table; }
int sim_cast_pack_results(void) { return __atomic_load_n(&results_done, __ATOMIC_ACQUIRE) ? nresults : -1; }
const SimPackResult *sim_cast_pack_result(int i) { return i >= 0 && i < sim_cast_pack_results() ? &results[i] : NULL; }
int sim_cast_count(void) { load(); return ntable; }
int sim_cast_find(const char *key) {
    load();
    for (int k = 0; key && k < ntable; k++)
        if (!strcmp(table[k].key, key)) return k;
    return -1;
}
int sim_cast_packs(void) { load(); return npacks; }
const char *sim_cast_pack_id(int i) { return i >= 0 && i < npacks ? packs[i].id : NULL; }
int sim_cast_pack_files(int i) { return i >= 0 && i < npacks ? packs[i].nfiles : 0; }
const char *sim_cast_pack_file(int i, int f) {
    return i >= 0 && i < npacks && f >= 0 && f < packs[i].nfiles ? packs[i].text[f] : NULL;
}
void sim_cast_full_key(const char *pack, const char *key, char *out, size_t cap) {
    load();
    full_key(&cast, pack, key, out, cap);
}
