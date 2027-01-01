// Old names of what a save keeps for a mod (runtime/mod_saved_names.h).
#include "mod_saved_names.h"
#include "folder_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FLAGS, REWARDS, VALUES, STORE, FEATS, PARTS };
static const struct { const char *key, *prefix, *what; uint8_t where; } parts[PARTS] = {
    {"flags", "", "the mod declares no such flag", MOD_OLD_FLAG},
    {"rewards", "", "the mod declares no such reward", MOD_OLD_FLAG},
    {"values", "logic/", "the rules keep no such value with the save", MOD_OLD_VALUE},
    {"store", "store/", "", MOD_OLD_VALUE},
    {"feats", "", "", MOD_OLD_FEAT}};
static int part_of(const char *key) {
    int i = 0;
    while (i < PARTS && strcmp(parts[i].key, key)) i++;
    return i < PARTS ? i : -1;
}

typedef struct { uint8_t part, declared; char name[96]; } Used;   // a name the mod has now: declared, or a key of "was" alone
typedef struct {
    Used *used;
    int nused, room;
    ModOldName *n;
    int count, cap;
    ModWasNote note;
    void *ctx;
    char where[160];
    int skips, no_memory;
} Reader;

static void skipped(Reader *r, const char *why) {
    if (r->note && r->skips < MOD_WAS_NOTES) r->note(r->ctx, r->where, why);
    if (r->note && r->skips == MOD_WAS_NOTES) r->note(r->ctx, "was", "more entries are skipped, not listed here");
    r->skips += r->skips <= MOD_WAS_NOTES;
}

// A name as its part takes it: mod_state.c (plain), mod_rules.c (name_ok), mod_store.c (named), mod_feats_text.c.
static int name_ok(int part, const char *s) {
    const size_t n = strlen(s), most = part == VALUES ? 47 : part == STORE ? 48 : part == FEATS ? 24 : 95;
    if (!n || n > most) return 0;
    if (part == FLAGS || part == REWARDS) {
        for (size_t i = 0; i < n; i++)
            if ((unsigned char)s[i] < 0x20 || s[i] == '"' || s[i] == '\\') return 0;
        return s[0] != ' ' && s[n - 1] != ' ';
    }
    if (part != STORE && (s[0] < 'a' || s[0] > 'z')) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || strchr("._-", s[i]) || (part == STORE && s[i] == '/'))) return 0;
    return 1;
}
static int of_a_row(const char *s) {
    return !strncmp(s, "collect/", 8) || !strncmp(s, "collect-reward/", 15) || !strncmp(s, "discovered/", 11);
}

static void use(Reader *r, int part, const char *name, int declared) {
    if (!name[0]) return;
    if (r->nused == r->room) {
        Used *more = realloc(r->used, (size_t)(r->room + 64) * sizeof *more);
        if (!more) { r->no_memory = 1; return; }
        r->used = more, r->room += 64;
    }
    Used *u = &r->used[r->nused++];
    u->part = (uint8_t)part, u->declared = (uint8_t)declared;
    snprintf(u->name, sizeof u->name, "%s", name);
}
// Flags and rewards share their names in the save; the rules' values and the store's keys don't.
static int shared(int a, int b) { return a == b || (a <= REWARDS && b <= REWARDS); }
static int in_use(const Reader *r, int part, const char *name, int declared_only) {
    for (int i = 0; i < r->nused; i++)
        if ((declared_only ? r->used[i].part == part && r->used[i].declared : shared(r->used[i].part, part)) && !strcmp(r->used[i].name, name)) return 1;
    return 0;
}

// ---- what the mod has now
static void named_list(Reader *r, FolderJson *j, int part, const char *name_key) {
    char key[64], name[96];
    if (!folder_json_opens(j, '[')) return;
    while (folder_json_item(j)) {
        if (!folder_json_opens(j, '{')) continue;
        name[0] = 0;
        while (folder_json_member(j, key, sizeof key))
            if (!strcmp(key, name_key)) folder_json_string(j, name, sizeof name);
            else folder_json_skip(j);
        use(r, part, name, 1);
    }
}
static void kept_values(Reader *r, FolderJson *j) {
    char name[96], key[64], keep[8];
    if (!folder_json_opens(j, '{')) return;
    while (folder_json_member(j, name, sizeof name)) {
        keep[0] = 0;
        if (!folder_json_opens(j, '{')) continue;
        while (folder_json_member(j, key, sizeof key))
            if (!strcmp(key, "keep")) folder_json_string(j, keep, sizeof keep);
            else folder_json_skip(j);
        use(r, VALUES, name, !strcmp(keep, "save"));
    }
}
static void read_logic(Reader *r, FolderJson *j) {
    char key[64];
    if (!folder_json_opens(j, '{')) return;
    while (folder_json_member(j, key, sizeof key)) {
        if (!strcmp(key, "values")) kept_values(r, j);
        else if (!strcmp(key, "feats") && folder_json_opens(j, '{')) {
            while (folder_json_member(j, key, sizeof key))
                if (!strcmp(key, "records")) named_list(r, j, FEATS, "id");
                else folder_json_skip(j);
        } else if (strcmp(key, "feats")) folder_json_skip(j);
    }
}

// ---- "was". First its own keys (add 0), which are names in use too, then the old names (add 1).
static void add_old(Reader *r, int part, const char *now, int old_part, const char *old) {
    char name[96];
    snprintf(name, sizeof name, "%s%s", parts[old_part].prefix, old);
    for (int i = 0; i < r->count; i++)
        if (r->n[i].where == parts[old_part].where && !strcmp(r->n[i].old, name)) { skipped(r, "an old name is there twice"); return; }
    if (r->count == MOD_OLD_NAMES) { skipped(r, "512 old names at most; the rest is left out"); return; }
    if (r->count == r->cap) {
        ModOldName *more = realloc(r->n, (size_t)(r->cap + 16) * sizeof *more);
        if (!more) { r->no_memory = 1; return; }
        r->n = more, r->cap += 16;
    }
    ModOldName *o = &r->n[r->count++];
    o->where = parts[part].where;
    snprintf(o->now, sizeof o->now, "%s%s", parts[part].prefix, now);
    snprintf(o->old, sizeof o->old, "%s", name);
}
static void read_old(Reader *r, FolderJson *j, int part, const char *now, int age) {
    char old[96] = "", key[16];
    int from = part, objects = 0;
    if (folder_json_peek(j) == '{') {   // {"values": "kills"}: of the rules, or of the store
        for (folder_json_open(j, '{'); folder_json_member(j, key, sizeof key); objects++) {
            from = part_of(key);
            folder_json_string(j, old, sizeof old);
        }
        if (!j->bad && (objects != 1 || (part != VALUES && part != STORE) || (from != VALUES && from != STORE))) {
            skipped(r, "an old name is a text, or in \"values\" and \"store\" one of {\"values\": ...} and {\"store\": ...}");
            return;
        }
    } else folder_json_string(j, old, sizeof old);
    if (j->bad) return;
    if (age > MOD_WAS_NAMES) {
        if (age == MOD_WAS_NAMES + 1) skipped(r, "8 old names at most; the rest is left out");
        return;
    }
    if (!name_ok(from, old)) { skipped(r, "an old name is not a name"); return; }
    if (of_a_row(old) && from <= REWARDS) { skipped(r, "an old name is one a row or a region has"); return; }
    if (in_use(r, from, old, 0) && !(from == part && !strcmp(old, now))) { skipped(r, "an old name is still in use"); return; }
    add_old(r, part, now, from, old);
}
static void read_part(Reader *r, FolderJson *j, int part, int add) {
    char now[96];
    if (!folder_json_opens(j, '{')) {
        if (add) skipped(r, "not an object");
        return;
    }
    while (folder_json_member(j, now, sizeof now)) {
        if (!add) {
            use(r, part, now, 0);
            folder_json_skip(j);
            continue;
        }
        snprintf(r->where, sizeof r->where, "was.%s.%s", parts[part].key, now);
        int twice = 0;
        for (int i = 0; i < r->count && !twice; i++)
            twice = r->n[i].where == parts[part].where && !strncmp(r->n[i].now, parts[part].prefix, strlen(parts[part].prefix)) &&
                    !strcmp(r->n[i].now + strlen(parts[part].prefix), now);
        const char *why = !name_ok(part, now) ? "not a name" : of_a_row(now) && part <= REWARDS ? "the name is one a row or a region has"
                        : part <= VALUES && !in_use(r, part, now, 1) ? parts[part].what : twice ? "there twice; the first counts" : NULL;
        if (why) skipped(r, why), folder_json_skip(j);
        else if (!folder_json_opens(j, '[')) skipped(r, "not a list of old names");
        else
            for (int age = 1; folder_json_item(j); age++) read_old(r, j, part, now, age);
    }
}
static void read_was(Reader *r, FolderJson *j, int add) {
    char key[16];
    snprintf(r->where, sizeof r->where, "was");
    if (!folder_json_opens(j, '{')) {
        if (add) skipped(r, "not an object");
        return;
    }
    while (folder_json_member(j, key, sizeof key)) {
        const int part = part_of(key);
        snprintf(r->where, sizeof r->where, "was.%s", key);
        if (part < 0) {
            if (add && strcmp(key, "settings")) skipped(r, "unknown key");   // "settings" is mod_was.c's
            folder_json_skip(j);
        }
        else read_part(r, j, part, add);
    }
}

int mod_saved_names(const char *json, size_t n, ModOldName **out, ModWasNote note, void *ctx) {
    Reader r = {.note = note, .ctx = ctx, .where = "was"};
    char key[16];
    *out = NULL;
    for (int add = 0; add < 2; add++) {
        FolderJson j = folder_json(json, n);
        int seen = 0;
        for (folder_json_open(&j, '{'); folder_json_member(&j, key, sizeof key);) {
            if (!strcmp(key, "was") && !seen++) read_was(&r, &j, add);
            else if (!add && !strcmp(key, "flags")) named_list(&r, &j, FLAGS, "name");
            else if (!add && !strcmp(key, "rewards")) named_list(&r, &j, REWARDS, "name");
            else if (!add && !strcmp(key, "logic")) read_logic(&r, &j);
            else folder_json_skip(&j);
        }
        if (!folder_json_end(&j) || r.no_memory) r.count = -1;
        if (r.count < 0 || !seen) break;
    }
    free(r.used);
    if (r.count > 0) return *out = r.n, r.count;
    free(r.n);
    return r.count;
}
