// Test hooks: the time of day and the weather pinned for picture tests (runtime/time_of_day.c, runtime/weather.c,
// docs/testing.md). Any of these keys set turns the test hooks on. Rows: runtime/cfg_rows/README.md.
CFG_KEY("TIME_OF_DAY")        // HH:MM: the clock is set to it once the game's clock can be trusted
CFG_KEY("TIME_OF_DAY_AT")     // ... at this many seconds of the run's clock (default 2)
CFG_KEY("TIME_OF_DAY_LOG")    // S: log the clock every S seconds
CFG_KEY("TIME_OF_DAY_THEN")   // HH:MM@S,...: further jumps, each at S seconds of the run's clock (at most 8)
CFG_KEY("WEATHER")            // 1..64, clear or game: every weather change applies that row (game: the game's own)
