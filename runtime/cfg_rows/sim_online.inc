// Game tab, group Online: simulated online (sim_online.c, online_route.c, sim_text.c). Rows: runtime/cfg_rows/README.md.
CFG_ROW("ONLINE_MODE", "game", "simulated", "off|simulated|coop|hybrid", RESTART)   // sim_online.c online_mode: the Online row
CFG_ROW("SIM_ONLINE", NULL, "1", "0|1", RESTART)   // sim_online.c: the patch set; an older ini's Simulated online switch (with its text: sim_text.c)
CFG_ROW("SIM_ACTIVITY", "game", "steady", "quiet|steady|lively", LIVE)   // sim_roster.c: how many squad mates are online
CFG_ROW("SIM_WORLD", "game", "living", "classic|living", RESTART)   // sim_online.c sim_living: Online world
CFG_KEY("SIM_BUILTIN_MODS")   // sim_mods.c: 0 = don't install the built-in Simulated Online mods
CFG_KEY("SIM_PACKS")          // sim_cast.c: content packs folder
// squad tasks (squad_local.c): the patch set (tests: on without connecting)
CFG_KEY("SQUAD_TASKS")
// Test knobs, read with cfg_get (each file's header says what a knob does).
// online_route.c
CFG_KEY("ONLINE_OWNERS")
// sim_build.c
CFG_KEY("SIM_ITEM_NAMES")
// sim_cards.c
CFG_KEY("SIM_CARDS")
// sim_chat.c
CFG_KEY("SIM_CHAT_AWAY")
CFG_KEY("SIM_CHAT_DIVWAS")
CFG_KEY("SIM_CHAT_FRESH")
CFG_KEY("SIM_CHAT_GAP")
CFG_KEY("SIM_CHAT_MINUTES")
CFG_KEY("SIM_CHAT_SAY")
CFG_KEY("SIM_CHAT_VARS")
CFG_KEY("SIM_CHAT_VARS_AT")
CFG_KEY("SIM_HOUR")
// sim_div.c
CFG_KEY("SIM_DIV_FEVERICON")
CFG_KEY("SIM_DIV_NUDGE_SECS")
// sim_div_card.c
CFG_KEY("SIM_DIV_CARD_TRACE")
CFG_KEY("SIM_MOMENTS")
// sim_div_support.c
CFG_KEY("SIM_DIV_NEAR")
CFG_KEY("SIM_DIV_SUPPORT_FORCE")
CFG_KEY("SIM_DIV_TRACE")
// sim_div_test.c
CFG_KEY("SIM_DIVADD")
CFG_KEY("SIM_DIVPOINTS")
CFG_KEY("SIM_DIV_DAYS")
CFG_KEY("SIM_DIV_WEEK")
CFG_KEY("SIM_DIV_WINNER")
// sim_looks.c
CFG_KEY("SIM_FACES")
// sim_nemesis.c
CFG_KEY("SIM_NEMESIS_ATTEMPT")
CFG_KEY("SIM_NEMESIS_BAR")
CFG_KEY("SIM_NEMESIS_CLOCK")
// sim_online.c
CFG_KEY("SIM_FRIENDS")
CFG_KEY("SIM_HEADGEAR")
CFG_KEY("SIM_JOINED")
CFG_KEY("SIM_LEAVE_AFTER")
CFG_KEY("SIM_LOOK")
CFG_KEY("SIM_NOTICE")
CFG_KEY("SIM_PORTRAIT_SQUAD")
CFG_KEY("SIM_ROSTER_DUMP")
// sim_recruit.c
CFG_KEY("SIM_RECRUIT_LEAVE")
// sim_roster.c
CFG_KEY("SIM_DAYS")
CFG_KEY("SIM_DIVISION")
CFG_KEY("SIM_ECHO")
CFG_KEY("SIM_FOLLOWBACK")
CFG_KEY("SIM_RATE")
CFG_KEY("SIM_RECRUIT")
CFG_KEY("SIM_SEED")
CFG_KEY("SIM_SQUAD")
// sim_scout.c
CFG_KEY("SIM_SCOUT_FIRST")
CFG_KEY("SIM_SCOUT_ORDER")
// sim_scout_owner.c
CFG_KEY("SIM_SCOUT_OWNER_EVERY")
// sim_text.c
CFG_KEY("SIM_LAYOUT_TRY")
// squad_local.c
CFG_KEY("SQUAD_FAKE_KILLS")
CFG_KEY("SQUAD_MINUTES")
CFG_KEY("SQUAD_TASK")
// vk_portrait.c
CFG_KEY("SIM_PORTRAIT_K")
