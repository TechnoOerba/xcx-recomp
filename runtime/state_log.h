// Game state in the log (runtime/state_log.c): a full snapshot (summary and flag store) at loads, bug reports and now
// and then, summaries at saves, and the store values play changes, so a bug report's log can rebuild that point.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void state_log_start(void);                              // nothing when state_log = 0 or the game is not 2.0.0
void state_log_note(const char *why);                    // a summary soon (a save commit); any thread
int state_log_sync(const char *why, uint32_t max_ms);    // a full snapshot soon, waiting up to max_ms until it is in
                                                        // the log: 1 when it is, 0 when state_log is off, no game
                                                        // state yet, or not in time
void state_log_crash(void (*write)(const char *line));   // the last state and changes, for the crash report

#ifdef __cplusplus
}
#endif
