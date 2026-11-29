// Chat variables: a squad chat line can name
// live things, "{you}", "{kills}", "{their.level}", filled when the line is said. A line whose variables can't all be
// filled now is skipped, never shown with a hole.
//
// The engine (sim_vars.c) parses and formats and keeps the rationing; the values come from sim_vars_world.c in the game
// and from a stand-in in the host tests (tests/sim_vars_check.c).
#pragma once
#include <stddef.h>
#include <stdint.h>

// The line being said: its speaker and, for a reply, the speaker it answers (pool ids, -1 none).
typedef struct {
    int who, their;
} SimVarsCtx;

// Fill text's variables into out (cap bytes). 1: filled; 0: a variable is unknown or has no value now (out unchanged).
// With out NULL it only checks.
int sim_vars_fill(const char *text, const SimVarsCtx *c, char *out, size_t cap);
// The rationing: may a line with text's variables be said at now (unix seconds)? Your name at most once in
// 20 minutes; a line with a number at most one in six. sim_vars_said counts a line that was said.
int sim_vars_allowed(const char *text, uint64_t now);
void sim_vars_said(const char *text, uint64_t now);
// The first unknown variable name in text (for the load check), or 0 when every name is known.
int sim_vars_unknown(const char *text, char *bad, size_t cap);
// A tally as people say it, rounded down and bare (the line says "past" or "over"): 4,108 -> "4,000", 38 -> "30".
void sim_vars_round(double v, char *out, size_t cap);
void sim_vars_exact(double v, char *out, size_t cap);   // 4108 -> "4,108"
void sim_vars_reset(void);                              // tests: the rationing starts over
void sim_vars_seed(uint64_t s);                         // tests: where "{lo-hi}" picks start (else from the clock)

// The world, one call per variable (sim_vars_world.c). Returns 0 no value now, 1 text in out, 2 a number in *num
// (the engine formats it), 3 text that counts as a number for the rationing ("30%").
int sim_vars_world(const char *name, int who, char *out, size_t cap, double *num);
// Does BLADE who say numbers exactly (a cast's "numbers: exact"), or round them as most people do?
int sim_vars_world_precise(int who);
// Does BLADE who type in lowercase (a cast's "typing: lowercase")? Their filled values are lowercased too.
int sim_vars_world_lowercase(int who);
