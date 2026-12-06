// Test hooks: the world probe (runtime/world_probe.c, docs/testing.md): the camera, the party leader, warps, fast
// travel and test spots. Any of these keys set turns the test hooks on. Rows: runtime/cfg_rows/README.md.
CFG_KEY("CAM_LOG")       // N: log the camera every N presents (and capture it)
CFG_KEY("CAM_PROBE")     // 1: capture the camera without the log (a plan with a camera or party line turns it on)
CFG_KEY("SPOT_DIR")      // the test spots' folder (default <profile>/test-spots)
CFG_KEY("START_JUMP")    // a jump id: the game's fast travel there 8 s after the first save loads
