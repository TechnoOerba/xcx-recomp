// Test knobs for divisions (sim_div.c), kept apart so a PR can leave them out:
//   XCX_SIM_DIVPOINTS=<d>:<points>[,...]   set division d's (1..8) points at start (ranks follow, gifts counted as paid)
//   XCX_SIM_DIVADD=<d>:<points>[@<s>][,...] add points as play to division d, s seconds in (default 20): a rank-up
//   XCX_SIM_DIV_DAYS=<n>                    the clock n days on (the daily supply, the week)
//   XCX_SIM_DIV_WEEK=1[:<d>:<points>]       last week not announced yet: the ranking notices on joining; division d
//                                           earned points in it (the weekly prize)
//   XCX_SIM_DIV_WINNER=<d>                  last week's winner was division d (1..8), already announced
//   XCX_SIM_DIV_TRACE=1                     every play statistic that changes, to the log
//   XCX_SIM_DIV_NEAR=<n> | <d>:<n>[,...]   Division Support: n mates of every division near, or of division d
//                                           (1..8) only (sim_div_support.c)
#include "cfg.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int div_trace;   // sim_div.c
void sim_div_set_day_offset(int days);
void sim_div_test_points(int d, double p);
void sim_div_test_week(int d, double pts);
void sim_div_test_winner(int d);

static struct { int d, at; double p; int done; } adds[8];
static int nadds;
static time_t started;

void sim_div_test_init(void) {
    const char *e = cfg_get("XCX_SIM_DIV_TRACE");
    div_trace = e && *e == '1';
    e = cfg_get("XCX_SIM_DIV_DAYS");
    if (e && *e) sim_div_set_day_offset(atoi(e));
    for (e = cfg_get("XCX_SIM_DIVPOINTS"); e && *e;) {
        int d, used = 0;
        double p;
        if (sscanf(e, "%d:%lf%n", &d, &p, &used) != 2) break;
        sim_div_test_points(d - 1, p);
        e += used;
        if (*e == ',') e++;
    }
    for (e = cfg_get("XCX_SIM_DIVADD"); e && *e && nadds < 8;) {
        int d, used = 0, at = 20;
        double p;
        if (sscanf(e, "%d:%lf%n", &d, &p, &used) != 2) break;
        e += used;
        if (*e == '@') at = (int)strtol(e + 1, (char **)&e, 10);
        adds[nadds].d = d - 1, adds[nadds].p = p, adds[nadds++].at = at;
        if (*e == ',') e++;
    }
    e = cfg_get("XCX_SIM_DIV_WEEK");
    if (e && *e == '1') {   // "1" or "1:<d>:<points>": division d (1..8) earned that much last week
        int d = 0;
        double p = 0;
        sscanf(e, "1:%d:%lf", &d, &p);
        sim_div_test_week(d - 1, p);
    }
    e = cfg_get("XCX_SIM_DIV_WINNER");
    if (e && *e) sim_div_test_winner(atoi(e) - 1);
}

void sim_div_test_poll(Cpu *c) {
    if (!started) started = time(NULL);
    for (int k = 0; k < nadds; k++)
        if (!adds[k].done && time(NULL) - started >= adds[k].at && sim_online_joined()) {
            adds[k].done = 1;
            (void)c;
            sim_div_points(SIM_DIV_PLAY, adds[k].d, adds[k].p, 0);   // as play: counts only where play counts
        }
}
