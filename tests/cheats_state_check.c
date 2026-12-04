// runtime/cheats.c on its own, for tests/cheats_state_test.py: reads cheats-enabled.txt from the mods folder given as
// argv[1] (state_read) and prints one "line <text>" per switched-on cheat, with the tab shown as "|". Everything the
// file needs from the rest of the port is stubbed here; the cheat thread and the patch sets are never started.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include CHEATS_SOURCE   // runtime/cheats.c, see the test: it is built from a copy without its #embed

static const char *mods_dir;

const char *romfs_mods_dir(void) { return mods_dir; }
void rt_log(const char *fmt, ...) { (void)fmt; }
int cfg_bool(const char *name) { (void)name; return 0; }
const RtGuestLayout *mem_layout(void) { return NULL; }
int mem_frozen(uint64_t a) { (void)a; return 0; }
const RtLoaded *ldr_module(int i) { (void)i; return NULL; }
const RtConfig *rt_config(void) { return NULL; }
void rt_mods_shutdown(void) {}
int rt_patch_set(const char *name) { (void)name; return -1; }
void rt_patch_switch(int set, int on) { (void)set; (void)on; }
void rt_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    exit(2);
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    mods_dir = argv[1];
    state_read();
    for (int i = 0; i < nstate; i++) {
        printf("line ");
        for (const char *p = state[i]; *p; p++) putchar(*p == '\t' ? '|' : *p);
        printf("\n");
    }
    return 0;
}
