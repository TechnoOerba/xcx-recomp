// runtime/sim_cast.c on its own: the built-in Living Mira cast from tools/data/sim-online/cast.txt, and the content
// packs of tests/data/sim-online-packs merged over it (add, change, rewrite, remove, a total conversion), the ones
// that must be skipped whole (broken, a newer format), bad values logged and skipped, fixed slots, duo partners and
// a division that runs out of slots. No game: the file system and the log are the real disk and a buffer here.
// Built and run by tests/sim_cast_test.py, which copies the packs into a mods folder and passes its path.
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "../runtime/sim_cast.c"

#ifdef _WIN32
#define make_dir(d) mkdir(d)
#else
#define make_dir(d) mkdir(d, 0777)
#endif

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

// ---- what sim_cast.c needs from the runtime

static char logbuf[1 << 16];
static size_t logn;
static const char *mods_dir, *packs_knob;

void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(logbuf + logn, sizeof logbuf - logn - 1, fmt, ap);
    va_end(ap);
    if (n > 0 && logn + (size_t)n + 1 < sizeof logbuf) logn += (size_t)n, logbuf[logn++] = '\n', logbuf[logn] = 0;
    if (getenv("SIM_CAST_VERBOSE")) printf("  log: %s", logbuf + logn - (n > 0 ? (size_t)n + 1 : 0));
}
const char *cfg_get(const char *name) { return !strcmp(name, "XCX_SIM_PACKS") ? packs_knob : NULL; }
const char *romfs_mods_dir(void) { return mods_dir; }
uint64_t plat_now_ns(void) { return (uint64_t)clock() * (1000000000ull / CLOCKS_PER_SEC); }
uint8_t *plat_file_read(const char *path, uint64_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) free(b), b = NULL;
    fclose(f);
    if (b) b[n] = 0, *size = (uint64_t)n;
    return b;
}
int plat_dir_exists(const char *path) {
    struct stat st;
    return !stat(path, &st) && S_ISDIR(st.st_mode);
}
int plat_fs_list(const char *dir, int (*cb)(const char *name, int kind, uint64_t size, void *ctx), void *ctx) {
    DIR *d = opendir(dir);
    if (!d) return PLAT_FS_NOT_FOUND;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        char p[1400];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (stat(p, &st)) continue;
        if (!cb(e->d_name, S_ISDIR(st.st_mode) ? PLAT_FS_DIR : PLAT_FS_FILE, (uint64_t)st.st_size, ctx)) break;
    }
    closedir(d);
    return PLAT_FS_OK;
}

// ---- helpers

static void reset(const char *knob) {   // a fresh start of the game with these packs
    for (int i = 0; i < npacks; i++)
        for (int f = 0; f < packs[i].nfiles; f++) free(packs[i].text[f]);
    memset(&cast, 0, sizeof cast);
    memset(table, 0, sizeof table);
    memset(packs, 0, sizeof packs);
    ntable = loaded = npacks = 0;
    logn = 0, logbuf[0] = 0;
    packs_knob = knob;
    (void)sim_cast_count();   // load now, so the log is complete before a check reads it
}

static const Standout *by(const char *key) {
    int k = sim_cast_find(key);
    return k >= 0 ? &sim_cast_table()[k] : NULL;
}

static int logged(const char *text) { return strstr(logbuf, text) != NULL; }

static int count_kind(int type) {
    int n = 0;
    for (int k = 0; k < sim_cast_count(); k++) n += sim_cast_table()[k].type == type;
    return n;
}

// ---- the checks

static Standout builtin[SIM_CAST_MAX];
static int nbuiltin;

static void check_builtin(void) {
    reset("");
    nbuiltin = sim_cast_count();
    memcpy(builtin, sim_cast_table(), sizeof builtin);
    CHECK(nbuiltin == 70, "the built-in cast has %d standouts, not 70", nbuiltin);
    CHECK(count_kind(ST_ECHO) == 6, "%d echoes, not 6", count_kind(ST_ECHO));
    CHECK(sim_cast_packs() == 0, "packs on with none listed");
    CHECK(!logged("line "), "the built-in cast logs problems:\n%s", logbuf);
    int per[8] = {0};
    for (int k = 0; k < nbuiltin; k++) {
        const Standout *s = &builtin[k];
        CHECK(s->place == per[s->div], "%s: place %d, not its file order %d", s->key, s->place, per[s->div]);
        per[s->div]++;
    }
    for (int d = 0; d < 8; d++) CHECK(per[d] >= 8, "division %d has %d built-in standouts", d, per[d]);
    const Standout *o = by("oskar-vant");
    CHECK(o && !strcmp(o->name, "Oskar Vant") && o->div == 3 && o->type == ST_REGULAR && o->lv == 84 && o->cls == 6,
          "Oskar Vant read wrong");
    CHECK(o && o->hair == 5 && o->beard == 1 && o->scar == 1 && o->height == 104 && o->art_lv == 5 && o->skill_lv == 5,
          "Oskar Vant's look or levels read wrong");
    CHECK(o && o->skill[0] == 1 && o->skill[1] == 36 && o->skill[3] == 70 && o->skill[4] == 0 && o->soul == 2,
          "Oskar Vant's skills or soul voices read wrong");
    const Standout *se = by("seraphine-ode");
    CHECK(se && se->preset == 21 && !se->piece[0] && se->piece[1] && !strcmp(se->piece[1], "#2796") && !strcmp(se->piece[4], "#2799"),
          "Seraphine Ode's preset or outfit read wrong");
    const Standout *pa = by("pavla");
    CHECK(pa && pa->piece[3] && !strcmp(pa->piece[3], "Bunnycuff L") && pa->height == 0 && pa->hair == 255,
          "Pavla's outfit (quoted names) read wrong");
    const Standout *ti = by("tinker"), *to = by("tower");
    CHECK(ti && to && ti->height == H_MIN && to->height == H_MAX, "height min / max read wrong");
    const Standout *iv = by("ivo-brandt"), *mi = by("mila-brandt");
    CHECK(iv && mi && iv->partner == sim_cast_find("mila-brandt") && mi->partner == sim_cast_find("ivo-brandt"),
          "duo partners not paired");
    CHECK(by("mr-fancy") && by("insomnia-kid") && by("hugbot9000"), "keys from names with dots, '_' or digits");
    const Standout *sa = by("sable");
    CHECK(sa && sa->typing_lower && o && !o->typing_lower, "typing: lowercase read wrong (Sable has it, Oskar not)");
}

static int same_as_builtin(const char *except) {   // every built-in standout but `except` unchanged, same slot
    for (int k = 0; k < nbuiltin; k++) {
        const Standout *b = &builtin[k], *s = by(b->key);
        if (except && !strcmp(b->key, except)) continue;
        if (!s) return 0;
        if (strcmp(s->name, b->name) || s->div != b->div || s->place != b->place || s->lv != b->lv) return 0;
    }
    return 1;
}

static void check_add_one(void) {
    reset("add-one");
    CHECK(sim_cast_count() == nbuiltin + 1, "add-one: %d standouts", sim_cast_count());
    const Standout *k = by("add-one/kestrel-ash");
    CHECK(k && !strcmp(k->name, "Kestrel Ash") && k->div == 3 && k->type == ST_ROLEPLAYER && k->lv == 47,
          "add-one: Kestrel Ash missing or wrong");
    CHECK(k && k->face == 3 && k->style == 2 && k->hair == 3 && k->height == 98 && k->piece[1] &&
              !strcmp(k->piece[1], "Hoodie") && !k->piece[0],
          "add-one: Kestrel Ash's look or outfit wrong");
    CHECK(k && k->place >= SIM_CAST_BUILTIN_SLOTS && k->place < SIM_CAST_PER_DIV, "add-one: slot %d", k ? k->place : -1);
    CHECK(same_as_builtin(NULL), "add-one moved or changed a built-in standout");
    CHECK(logged("pack add-one: on, 1 added, 0 changed, 0 removed\n"), "add-one: log:\n%s", logbuf);
    CHECK(sim_cast_packs() == 1 && sim_cast_pack_files(0) == 1 && strstr(sim_cast_pack_file(0, 0), "[lines kestrel-ash]"),
          "add-one: its text isn't handed on for the chat engine");
    char full[80];
    sim_cast_full_key("add-one", "kestrel-ash", full, sizeof full);
    CHECK(!strcmp(full, "add-one/kestrel-ash"), "full key of a pack's own: %s", full);
    sim_cast_full_key("add-one", "oskar-vant", full, sizeof full);
    CHECK(!strcmp(full, "oskar-vant"), "full key of a built-in from a pack: %s", full);
}

static void check_no_echoes(void) {
    reset("no-echoes");
    CHECK(sim_cast_count() == nbuiltin - 6 && count_kind(ST_ECHO) == 0, "no-echoes: %d standouts, %d echoes",
          sim_cast_count(), count_kind(ST_ECHO));
    for (int k = 0; k < sim_cast_count(); k++) {   // nobody else moved (the slot after an echo keeps its own)
        const Standout *s = &sim_cast_table()[k];
        int j = 0;
        while (j < nbuiltin && strcmp(builtin[j].key, s->key)) j++;
        CHECK(j < nbuiltin && builtin[j].place == s->place, "no-echoes: %s moved", s->key);
    }
    CHECK(logged("pack no-echoes: on, 0 added, 0 changed, 6 removed"), "no-echoes: log:\n%s", logbuf);
}

static void check_broken(void) {
    reset("broken,add-one");
    CHECK(logged("pack broken: skipped (cast.txt line 10: no ':' after the key); the cast stays as it was"),
          "broken: log:\n%s", logbuf);
    CHECK(!logged("half-done"), "broken: notes about its half-read section after the error:\n%s", logbuf);
    CHECK(count_kind(ST_ECHO) == 6 && sim_cast_count() == nbuiltin + 1, "broken: its removal applied (%d)",
          sim_cast_count());
    CHECK(same_as_builtin(NULL) && by("add-one/kestrel-ash"), "broken: the other pack or the built-in cast changed");
    CHECK(sim_cast_packs() == 1, "broken: counted as on");
}

static void check_rough(void) {
    reset("rough");
    const Standout *o = by("oskar-vant");
    CHECK(o && o->lv == 84 && o->div == 3 && o->face == 0 && o->height == 104 && o->art_lv == 4,
          "rough: Oskar's good values not applied or bad ones applied");
    CHECK(o && o->skill[0] == 1 && o->skill[1] == 36, "rough: six skills applied");
    CHECK(o && !o->piece[0] && !o->piece[1], "rough: a bad outfit piece applied");
    CHECK(!by("rough/ghost") && !by("rough/wide-name"), "rough: a standout without a usable name was added");
    CHECK(logged("level '140' is not 1-99") && logged("no division 'moonbase'") && logged("face '12' out of range") &&
              logged("no field 'eyes'") && logged("no field 'mood' in format 1") && logged("no slot 'hat'") &&
              logged("no pack field 'homepage'"),
          "rough: problems not logged:\n%s", logbuf);
    CHECK(logged("pack rough: on, 0 added, 1 changed, 0 removed (with problems") && logged("more problems not shown"),
          "rough: summary:\n%s", logbuf);
    CHECK(same_as_builtin("oskar-vant"), "rough: changed someone else");
}

static void check_rewrite(void) {
    reset("rewrite");
    const Standout *o = by("oskar-vant"), *b = NULL;
    for (int k = 0; k < nbuiltin; k++)
        if (!strcmp(builtin[k].key, "oskar-vant")) b = &builtin[k];
    CHECK(o && b && !strcmp(o->name, "Marta Quell") && o->sex == 2 && o->lv == 70 && o->cls == 11 && o->hair == 2,
          "rewrite: not rewritten");
    CHECK(o && b && o->place == b->place && o->beard == 0 && o->scar == 0 && o->art_lv == 0 && o->skill[0] == 0,
          "rewrite: kept old fields or moved");
    CHECK(same_as_builtin("oskar-vant") && sim_cast_count() == nbuiltin, "rewrite: changed others");
}

static void check_total(void) {
    reset("total");
    const Standout *f = by("total/first-light");
    CHECK(sim_cast_count() == 1 && f && f->div == 0 && f->place >= SIM_CAST_BUILTIN_SLOTS,
          "total: %d standouts", sim_cast_count());
    CHECK(logged("pack total: on, 1 added, 0 changed, 70 removed"), "total: log:\n%s", logbuf);
}

static void check_future(void) {
    reset("future");
    CHECK(sim_cast_count() == nbuiltin && logged("pack future: skipped (cast.txt line 3: it requires a newer format"),
          "future: log:\n%s", logbuf);
}

static void check_lonely_duo(void) {
    reset("lonely-duo");
    const Standout *e = by("lonely-duo/echo-chamber");
    CHECK(e && e->partner < 0 && e->sched == SC_OFTEN && logged("a duo without a partner who names them back"),
          "lonely-duo: log:\n%s", logbuf);
    CHECK(by("oskar-vant")->partner < 0, "lonely-duo: Oskar got a partner");
}

static void check_order_and_slots(void) {
    reset("add-one");
    int alone = by("add-one/kestrel-ash")->place;
    reset("no-echoes,add-one,rough");
    CHECK(by("add-one/kestrel-ash") && by("add-one/kestrel-ash")->place == alone,
          "a pack's slot changed when other packs are on");
    CHECK(count_kind(ST_ECHO) == 0 && by("oskar-vant")->lv == 84, "three packs together");
    reset("rewrite,rough");   // rough applies first, rewrite (top) last: from blank
    CHECK(!strcmp(by("oskar-vant")->name, "Marta Quell") && by("oskar-vant")->art_lv == 0, "the top pack doesn't win");
    reset("rough,rewrite");   // rewrite first, rough on top changes its arts level
    CHECK(!strcmp(by("oskar-vant")->name, "Marta Quell") && by("oskar-vant")->art_lv == 4, "order not kept");
    reset("not-there, Bad Id ,add-one");
    CHECK(logged("pack not-there: skipped (no folder") && logged("'Bad Id' is not a pack id") && sim_cast_packs() == 1,
          "missing / bad ids: log:\n%s", logbuf);
}

// 49 new Curators: the 48 slots above the built-in ones fill, the last is dropped.
static void check_crowd(void) {
    char dir[1300], path[1400];
    snprintf(dir, sizeof dir, "%s/crowd", mods_dir);
    make_dir(dir);
    snprintf(dir, sizeof dir, "%s/crowd/sim-online", mods_dir);
    make_dir(dir);
    snprintf(path, sizeof path, "%s/cast.txt", dir);
    FILE *f = fopen(path, "w");
    fprintf(f, "format: sim-online 1\n");
    for (int i = 0; i < 49; i++)
        fprintf(f, "[standout c%02d]\nname: Curator %02d\ndivision: curator\nlevel: %d\n", i, i, 10 + i);
    fclose(f);
    reset("crowd");
    int n = 0, used[SIM_CAST_PER_DIV] = {0}, clash = 0;
    for (int k = 0; k < sim_cast_count(); k++) {
        const Standout *s = &sim_cast_table()[k];
        if (s->div != 4) continue;
        n++;
        clash |= used[s->place]++;
    }
    int builtin_curators = 0;
    for (int k = 0; k < nbuiltin; k++) builtin_curators += builtin[k].div == 4;
    CHECK(n == builtin_curators + 48 && !clash, "crowd: %d curators, slot clash %d", n, clash);
    CHECK(logged("no free slot in curator (dropped)"), "crowd: log:\n%s", logbuf);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: sim_cast_check <mods folder holding the test packs>\n");
        return 2;
    }
    mods_dir = argv[1];
    check_builtin();
    check_add_one();
    check_no_echoes();
    check_broken();
    check_rough();
    check_rewrite();
    check_total();
    check_future();
    check_lonely_duo();
    check_order_and_slots();
    check_crowd();
    reset("");
    (void)sim_cast_count();
    printf("%s %d checks, %d failed; %s", failures ? "FAIL" : "ok", checks, failures, logbuf);
    return failures ? 1 : 0;
}
