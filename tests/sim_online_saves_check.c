// Host check of what simulated online writes to disk (docs/sim-online/saves.md): runtime/sim_text.c, the one part that
// writes a file, is driven with a stand-in text file and a profile folder, and every file call it makes is recorded.
// With Online mode on it writes one file, <profile>/sim-online/common_ms.bdat, and nothing under the profile's save
// data; with Online mode Off it isn't asked for the text at all. Run by tests/sim_online_saves_test.py. No game files.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/sim_text.c"

// ---- stubs for what sim_text.c reaches
static int active, owners[OPT_COUNT];
int sim_online_active(void) { return active; }
int online_owner(int opt) { return opt >= 0 && opt < OPT_COUNT ? owners[opt] : OWN_GAME; }
int sim_owns(int opt) { return online_owner(opt) == OWN_SIM; }

static RtConfig config = {.profile = "PROFILE"};
const RtConfig *rt_config(void) { return &config; }

void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

// Every path a file call names, in order: "read <path>", "mkdir <path>", "write <path>".
static char calls[16][1400];
static int ncalls;
static void note(const char *what, const char *path) {
    if (ncalls < 16) snprintf(calls[ncalls++], sizeof calls[0], "%s %s", what, path);
}
uint8_t *plat_file_read(const char *path, uint64_t *size) {
    note("read", path);
    *size = 0;
    return NULL;
}
uint64_t plat_now_ns(void) { return 0; }
void plat_file_mkdir_p(const char *path) { note("mkdir", path); }
static size_t written;
int plat_file_write_atomic(const char *path, const void *data, size_t n) {
    (void)data;
    note("write", path);
    written = n;
    return 1;
}

// The game's text file as the archive gives it: a BDAT file with no tables (enough for sim_text.c to copy it).
uint8_t *bdat_game_copy(const char *mount, const char *key, size_t *n, char *why, size_t cap) {
    (void)mount, (void)key, (void)why, (void)cap;
    uint8_t *d = calloc(1, 16);
    if (d) memcpy(d, "BDAT", 4), *n = 16;
    return d;
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// ---- made-up BDAT files for apply() (no game data): a table of rc rows, each an id (type 9) and a string (type 7)
enum { THDR = 48, TCOLS = 8, TSL = 8 };
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static uint32_t at(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static size_t table(uint8_t *t, uint32_t name, const uint32_t *ids, uint32_t rc, uint32_t co) {
    uint32_t ro = THDR + TCOLS, so = ro + 8 * rc;
    memset(t, 0, so + TSL);
    memcpy(t, "BDAT", 4);
    put32(t + 4, 0x3004), put32(t + 8, 2), put32(t + 12, rc), put32(t + 24, co), put32(t + 32, ro), put32(t + 36, 8);
    put32(t + 40, so), put32(t + 44, TSL);
    t[THDR] = 9, t[THDR + 3] = 7;
    for (uint32_t r = 0; r < rc; r++) put32(t + ro + 8 * r, ids[r]);   // string cells 0: the empty string at the start
    put32(t + so + 1, name);
    return so + TSL;
}
static size_t file(uint8_t *f, const uint8_t *const *tabs, const size_t *lens, uint32_t count) {
    size_t o = 16 + 4 * count;
    memcpy(f, "BDAT", 4);
    put32(f + 8, count);
    for (uint32_t i = 0; i < count; i++) {
        put32(f + 16 + 4 * i, (uint32_t)o);
        memcpy(f + o, tabs[i], lens[i]);
        o += lens[i];
    }
    put32(f + 12, (uint32_t)o);
    return o;
}

static const uint8_t *const *one_of(const uint8_t *t, size_t len) {
    static const uint8_t *one[1];
    (void)len;
    one[0] = t;
    return one;
}

static void check_apply(void) {
    static uint8_t a[512], b[512], f[4096];
    const uint32_t tips[] = {lines[0].row, 0x12345678u, lines[1].row, lines[2].row};   // one row that isn't ours
    const uint32_t other[] = {lines[0].row};
    size_t la = table(a, TIPS, tips, 4, THDR), lb = table(b, 0x11111111u, other, 1, THDR);
    size_t outn, n;
    int done;

    // Our three tips go in, each cell points at its string, the row that isn't ours keeps its cell, and the table after
    // (another name, with one of our row ids in it) moves along unchanged.
    const uint8_t *two[] = {a, b};
    const size_t two_len[] = {la, lb};
    n = file(f, two, two_len, 2);
    uint8_t *o = apply(f, n, &outn, &done);
    CHECK(o && done == 3);
    if (o) {
        const uint8_t *t = o + at(o + 16);
        uint32_t so = at(t + 40), ro = at(t + 32);
        CHECK(!strcmp((const char *)t + so + at(t + ro + 4), lines[0].text));
        CHECK(at(t + ro + 12) == 0);
        CHECK(!strcmp((const char *)t + so + at(t + ro + 20), lines[1].text));
        size_t tlen = (so + at(t + 44) + 3) & ~(size_t)3;
        CHECK(at(o + 20) == at(o + 16) + tlen);
        CHECK(!memcmp(o + at(o + 20), b, lb));
        CHECK(at(o + 12) == outn);
        free(o);
    }

    // A file that repeats our table: each line still goes in once, inside the buffer apply() sized.
    const uint8_t *four[] = {a, a, a, a};
    const size_t four_len[] = {la, la, la, la};
    n = file(f, four, four_len, 4);
    o = apply(f, n, &outn, &done);
    CHECK(o && done == 3);
    free(o);

    // A table that starts inside the file's header: refused, nothing written past the buffer.
    n = file(f, one_of(a, la), &la, 1);
    put32(f + 16, 0);
    o = apply(f, n, &outn, &done);
    CHECK(!o);
    free(o);

    // Column offsets past the table (wrapping in 32 bits, or just past its end): nothing read there, nothing placed.
    const uint32_t cos[] = {0xFFFFFFFDu, 0xFFFFFFFFu, 4000u};
    for (int i = 0; i < 3; i++) {
        size_t lh = table(a, TIPS, tips, 4, cos[i]);
        const uint8_t *one[] = {a};
        n = file(f, one, &lh, 1);
        o = apply(f, n, &outn, &done);
        CHECK(done == 0);
        free(o);
    }
}

int main(void) {
    char out[1400];

    // Online mode Off: the text isn't wanted, so the game's own file is served and nothing is written.
    active = 0;
    CHECK(!sim_text_wanted(TEXT_KEY));

    // Online mode on (Simulated): one file, in <profile>/sim-online/, made from the game's copy.
    active = 1;
    for (int o = 0; o < OPT_COUNT; o++) owners[o] = OWN_SIM;
    CHECK(sim_text_wanted(TEXT_KEY));
    CHECK(!sim_text_wanted("bdat/us/other.bdat"));
    ncalls = 0;
    CHECK(sim_text_serve(TEXT_KEY, "romfs", NULL, out, sizeof out) == 1);
    CHECK(!strcmp(out, "PROFILE/sim-online/common_ms.bdat"));
    int writes = 0;
    for (int i = 0; i < ncalls; i++) {
        printf("  %s\n", calls[i]);
        const char *path = strchr(calls[i], ' ') + 1;
        CHECK(!strncmp(path, "PROFILE/sim-online", 18));   // only simulated online's own folder
        CHECK(!strstr(path, "save"));                       // nothing under the game's save data
        writes += !strncmp(calls[i], "write ", 6);
    }
    CHECK(writes == 1 && written >= 16);

    check_apply();

    // A text mod's copy as the base: read from where the mod manager put it, written to the same one place.
    ncalls = 0;
    CHECK(sim_text_serve(TEXT_KEY, "romfs", "MODS/common_ms.bdat", out, sizeof out) == 0);   // unreadable: not served
    CHECK(ncalls == 1 && !strcmp(calls[0], "read MODS/common_ms.bdat"));

    if (fails) return 1;
    printf("ok: simulated online writes only <profile>/sim-online/common_ms.bdat, and nothing with Online mode Off\n");
    return 0;
}
