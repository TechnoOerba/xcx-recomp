// Whether a mod can be turned on and off while the game runs (mod_in_play.h).
#include "mod_in_play.h"
#include "mod_features.h"
#include "mod_json.h"
#include "platform/platform.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// What of a mod.json is read again when the enabled mods change, or is only shown ("applies" too: the files decide). Any other key waits for the next start, to be safe.
static const char *const live[] = {"id", "name", "version", "author", "description", "scope", "coop", "requires", "game_versions", "all_or_nothing",
    "flags", "settings", "was", "logic", "draw", "decide", "menu", "script", "api", "card", "applies", "depends", "conflicts", "tutorial",
    "credits", "saves_need", "positions", "features", "options", NULL};
// What a start reads.
static const char *const at_start[] = {"romfs", "cheats", "variants", "minimap", "mapscreen", "collectopedia", "mod.ini", "provider.ini", "native", NULL};

static int is_live(const char *key, size_t n, int made) {
    if (made && n == 5 && !memcmp(key, "build", 5)) return 1;
    for (int i = 0; live[i]; i++)
        if (strlen(live[i]) == n && !memcmp(live[i], key, n)) return 1;
    return 0;
}

// Whether each feature of a "features" value switches while the game runs. A name this game doesn't know waits for the start, to be safe
// (mod_state.c, read_manifest, logs it), and so does a value that is no list of plain names.
static int features_live(const char *p, const char *end) {
    if (p >= end || *p != '[') return 0;
    for (p++; p < end && *p != ']'; p++) {
        if (*p != '"') {
            if (!strchr(", \t\r\n", *p)) return 0;
            continue;
        }
        const char *name = ++p;
        while (p < end && *p != '"') p++;
        if (mod_feature_live(name, (size_t)(p - name)) != 1) return 0;
    }
    return p < end;
}

// Each name at the top level is a live one, and there is one. made: "build" is one too.
static int all_live(const char *s, const char *end, int made) {
    int depth = 0, names = 0;
    for (const char *p = s; p < end; p++) {
        if (*p == '"') {
            const char *key = ++p;
            while (p < end && *p != '"') p += *p == '\\' ? 2 : 1;
            if (p >= end) return 0;
            const char *q = p + 1;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
            if (depth != 1 || q >= end || *q != ':') continue;
            const size_t n = (size_t)(p - key);
            names++;
            if (!is_live(key, n, made)) return 0;
            if (n == 8 && !memcmp(key, "features", 8)) {
                for (q++; q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n');) q++;
                if (!features_live(q, end)) return 0;
            }
        } else if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') depth--;
    }
    return names && !depth;
}

static int in_play(const char *dir, int made) {
    char path[4400];
    for (int i = 0; at_start[i]; i++)
        if (snprintf(path, sizeof path, "%s/%s", dir, at_start[i]) >= (int)sizeof path || plat_fs_kind(path) != PLAT_FS_MISSING) return 0;
    if (snprintf(path, sizeof path, "%s/mod.json", dir) >= (int)sizeof path) return 0;
    uint64_t size = 0;
    const int64_t on_disk = plat_file_size(path);
    char *text = on_disk > 0 && on_disk <= 65536 ? (char *)plat_file_read(path, &size) : NULL;
    if (!text) return 0;
    int str = 0;
    size_t n = 0;
    const char *end = text + size, *api = json_value(text, end, "api", &str, &n);
    const int ok = all_live(text, end, made) && !(api && !str && n == 1 && *api == '1');   // api 1 has no game events to catch up with
    free(text);
    return ok;
}

int mod_in_play(const char *dir) { return in_play(dir, 0); }
int mod_in_play_but_made(const char *dir) { return in_play(dir, 1); }
