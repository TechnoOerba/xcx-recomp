// Test keys of the render job's command lists (runtime/render_lists.c, docs/architecture.md "Threads and cores"):
// environment only, and setting either turns the test hooks on for that run (runtime/cfg_rows/test_hooks.inc).
CFG_KEY("RENDER_LIST_DELAY_MS")   // render_lists.c: the first five closes off the render thread wait this long (max 1500)
CFG_KEY("RENDER_LIST_WATCH")      // render_lists.c: the flip does not wait for the render job; logs what it meets
