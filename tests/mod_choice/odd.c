// Modules that decide, each odd in its own way (tests/mod_choice/check.c). ODD says which.
#include "mod_api.h"
static uint32_t count, out[100];
// Nothing of it lies in the module's memory, or some compilers' code would run out of that before it is too deep.
__attribute__((unused, noinline)) static uint32_t deep(uint32_t n) { return n ? deep(n + 1) * 3 + ask_key() : 0; }

void MOD_EXPORT(choose_squad)(void) {
    count++;
    out[0] = count, out[1] = ask_key();
#if ODD == 0   // keeps nothing: count is 1 in every question, and its memory can't grow
    out[2] = (uint32_t)__builtin_wasm_memory_grow(0, 1);
    out[3] = ask_block(0, out + 10, 8), out[4] = ask_block(7, out + 10, 8);
    answer_block(out, 24);
#elif ODD == 1   // never ends
    for (;;) out[count++ % 100]++;
#elif ODD == 2   // outside its memory
    ask_block(0, (void *)0xfffffff0, 64);
#elif ODD == 3   // the log is the script's
    mod_log("a");
#elif ODD == 4   // a setting is the script's and draw's
    out[2] = setting("a");
#elif ODD == 5   // longer than the game takes, then nothing
    out[2] = answer_block(out, 400);
#elif ODD == 6   // answers, then thinks better of it
    for (int i = 0; i < 50; i++) out[i] = ~0u;
    answer_block(out, 200), pass();
#elif ODD == 7   // every step it may take, three times a frame
    for (volatile uint32_t i = 0; i < 9000; i++) {}
    answer_block(out, 4);
#elif ODD == 10   // quick, with all the memory it may have: putting that back is not free
#elif ODD == 11   // an answer of no bytes is none
    out[1] = answer_block(out, 0);
    if (out[1]) answer_block(out, 4);
#elif ODD == 8
    answer_block(out, deep(1));
#endif
}
#if ODD == 9   // more memory than a module that decides may have
static uint8_t large[300 << 10];
void MOD_EXPORT(init)(void) { large[count] = 1; }
#endif
