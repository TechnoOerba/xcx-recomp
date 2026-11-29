// Simulated online's built-in mods: opt-out parts of the Simulated Online group (library group sim-online), shipped
// with the build and installed into the mods folder on the first start, on. Each is a game-file
// mod whose mod.json names a feature the runtime turns on while it is enabled (runtime/mod_state.h, "Runtime values
// and features"), with its numbers in its own section of the mod state file, so turning it off leaves them dormant.
// It can be switched off or moved like any mod (the F1 Mods tab, XCX Setup, romfs-enabled.txt), but not removed.
//
// mods/sim-online-builtin.txt records each one installed and the version of its files. library.ini builtin = 1: the
// Mods tab and XCX Setup gray out Remove (it can't be downloaded again), and one deleted by hand gets its files back
// at the next start, on or off as romfs-enabled.txt says. A recorded part whose built-in files changed is updated in
// place (its files only: whether it is on stays the player's). XCX_SIM_BUILTIN_MODS=0: none of this;
// nor into a mods folder that is a link (a junction or symbolic link) to another game folder's.
//
// Parts: sim-online.division-ranks (tools/data/sim-online/mods/division-ranks): divisions' ranks, gifts and perks
// (runtime/sim_div.c).
#include "cfg.h"
#include "host.h"
#include "platform/platform.h"
#include "romfs_mods.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"   // the runtime builds as C17; clang has #embed in every mode
static const char ranks_json[] = {
#embed "../tools/data/sim-online/mods/division-ranks/mod.json"
    , 0
};
static const char ranks_ini[] = {
#embed "../tools/data/sim-online/mods/division-ranks/library.ini"
    , 0
};
#pragma clang diagnostic pop

static const struct { const char *id, *json, *ini; } parts[] = {
    {"sim-online.division-ranks", ranks_json, ranks_ini},
};

static uint64_t fnv(const char *s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 0x100000001b3ull;
    return h;
}

// The version recorded for id in the record file's text (0: not recorded).
static uint64_t recorded(const char *text, const char *id) {
    size_t n = strlen(id);
    for (const char *p = text; p && *p;) {
        if (!strncmp(p, id, n) && p[n] == ' ') return strtoull(p + n + 1, NULL, 16);
        p = strchr(p, '\n');
        if (p) p++;
    }
    return 0;
}

static int write_part(const char *root, const char *id, const char *json, const char *ini) {
    char dir[1200], path[1300];
    snprintf(dir, sizeof dir, "%s/%s/romfs", root, id);
    plat_file_mkdir_p(dir);   // its romfs folder (empty: the mod changes no game file; the bdat merge may get tables)
    snprintf(path, sizeof path, "%s/%s/mod.json", root, id);
    int ok = plat_file_write_atomic(path, json, strlen(json));
    snprintf(path, sizeof path, "%s/%s/library.ini", root, id);
    ok &= plat_file_write_atomic(path, ini, strlen(ini));
    return ok;
}

void sim_mods_install(void) {
    const char *e = cfg_get("XCX_SIM_BUILTIN_MODS");
    if (e && !strcmp(e, "0")) return;
    const char *root = romfs_mods_dir();
    if (!root) return;
    // A mods folder that is a link to another place belongs to the game folder it points at (test instances share
    // Game\mods through a junction): never installed into from here.
    if (plat_fs_kind(root) == PLAT_FS_LINK) {
        rt_log("sim mods: the mods folder is a link to another place; built-in mods not installed from here");
        return;
    }
    plat_file_mkdir_p(root);
    char rec_path[1200], list_path[1200];
    snprintf(rec_path, sizeof rec_path, "%s/sim-online-builtin.txt", root);
    snprintf(list_path, sizeof list_path, "%s/romfs-enabled.txt", root);
    uint64_t n = 0;
    char *rec = (char *)plat_file_read(rec_path, &n);
    char *r2 = realloc(rec, (size_t)n + 1);
    if (!r2) { free(rec); return; }
    rec = r2;
    rec[n] = 0;
    char out[2048];
    size_t on = (size_t)snprintf(out, sizeof out, "# Simulated online's built-in mods: id and version of its files. A mod "
                                                  "listed here and removed from the folder is not installed again.\n");
    int changed = 0;
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
        uint64_t want = fnv(parts[i].json) ^ fnv(parts[i].ini), had = recorded(rec, parts[i].id);
        char dir[1200];
        snprintf(dir, sizeof dir, "%s/%s", root, parts[i].id);
        int present = plat_fs_kind(dir) == PLAT_FS_DIR;
        if (!had) {   // first start with this part: installed, and on (last in the list: the lowest priority)
            int ok = write_part(root, parts[i].id, parts[i].json, parts[i].ini);
            uint64_t ln = 0;
            char *list = (char *)plat_file_read(list_path, &ln);
            int listed = 0;
            for (char *p = list; p && p < list + ln;) {
                size_t k = strlen(parts[i].id);
                if (!strncmp(p, parts[i].id, k) && (p + k == list + ln || p[k] == '\n' || p[k] == '\r')) listed = 1;
                char *nl = memchr(p, '\n', (size_t)(list + ln - p));
                p = nl ? nl + 1 : list + ln;
            }
            if (!listed) {
                size_t cap = (size_t)ln + strlen(parts[i].id) + 4;
                char *nl = malloc(cap);
                if (nl) {
                    size_t m = 0;
                    if (ln) memcpy(nl, list, (size_t)ln), m = (size_t)ln;
                    if (m && nl[m - 1] != '\n') nl[m++] = '\n';
                    m += (size_t)snprintf(nl + m, cap - m, "%s\n", parts[i].id);
                    ok &= plat_file_write_atomic(list_path, nl, m);   // a new file: never through a hard link
                    free(nl);
                }
            }
            free(list);
            rt_log("sim mods: %s installed and on%s", parts[i].id, ok ? "" : " (a file could NOT be written)");
            changed = 1;
        } else if (present && had != want) {   // a newer build's files; on or off stays as it is
            int ok = write_part(root, parts[i].id, parts[i].json, parts[i].ini);
            rt_log("sim mods: %s updated%s", parts[i].id, ok ? "" : " (a file could NOT be written)");
            changed = 1;
        } else if (!present) {   // deleted by hand: its files back; on or off stays as the enabled list says
            int ok = write_part(root, parts[i].id, parts[i].json, parts[i].ini);
            rt_log("sim mods: %s was missing from the mods folder; its files put back%s", parts[i].id,
                   ok ? "" : " (a file could NOT be written)");
            changed = 1;
        }
        on += (size_t)snprintf(out + on, sizeof out - on, "%s %016llx\n", parts[i].id, (unsigned long long)want);
    }
    if (changed) plat_file_write_atomic(rec_path, out, on);
    free(rec);
}
