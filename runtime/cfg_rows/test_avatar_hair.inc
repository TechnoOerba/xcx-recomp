// Character creator test and debug keys (runtime/avatar_hair.c, runtime/avatar_beard.c, runtime/ui/menu.cpp,
// runtime/vk_texture.c): scripted runs, pictures, traces and tuning. Environment only (test_key), never xcx.ini.
CFG_KEY("BEARD_DUMP")              // avatar_beard.c: dump the facial hair components
CFG_KEY("BEARD_FITTEST")           // avatar_beard.c: test fit values for the facial hair styles
CFG_KEY("BEARD_NOFIX")             // avatar_beard.c: leave the components' visible flags alone
CFG_KEY("BEARD_PERF")              // avatar_beard.c: log the facial hair code's timings
CFG_KEY("BEARD_SHOT")              // avatar_beard.c: pictures of the facial hair styles
CFG_KEY("BEARD_TRACE")             // avatar_beard.c: trace the facial hair hooks
CFG_KEY("HAIR_ANGLES")             // avatar_hair.c: camera angles for review pictures
CFG_KEY("HAIR_BOUNCE")             // avatar_hair.c: bounce between pages in a scripted run
CFG_KEY("HAIR_CAP")                // avatar_hair.c: hair cap fix tuning
CFG_KEY("HAIR_FORCE")              // avatar_hair.c: force a hairstyle
CFG_KEY("HAIR_FORWARD")            // avatar_hair.c: fit tuning, forward offset
CFG_KEY("HAIR_HINT_SHOT")          // ui/menu.cpp: a picture of the page hint
CFG_KEY("HAIR_HUD")                // avatar_hair.c: the debug HUD
CFG_KEY("HAIR_LIFT")               // avatar_hair.c: fit tuning, lift
CFG_KEY("HAIR_MODICON")            // avatar_hair.c: 0 keeps the Modify row's color swatch
CFG_KEY("HAIR_MODNAV")             // avatar_hair.c: scripted Modify window navigation
CFG_KEY("HAIR_MODNAV_GAP")         // its gap between presses
CFG_KEY("HAIR_MODNAV_MASH")        // its rapid presses
CFG_KEY("HAIR_MODOPEN")            // avatar_hair.c: open the Modify window at start
CFG_KEY("HAIR_MODSETS")            // avatar_hair.c: Modify value sets for a scripted run
CFG_KEY("HAIR_MODTEST")            // avatar_hair.c: test Modify values
CFG_KEY("HAIR_MODVIS")             // avatar_hair.c: scripted Modify pictures
CFG_KEY("HAIR_MODVIS_SPECIAL")     // their Special row variant
CFG_KEY("HAIR_PAGETEST")           // avatar_hair.c: scripted page switching
CFG_KEY("HAIR_PAGETEST_N")         // its number of switches
CFG_KEY("HAIR_PAGETEST_PICK")      // its picks
CFG_KEY("HAIR_PAGEVIS")            // avatar_hair.c: pictures of each page
CFG_KEY("HAIR_REVIEW")             // avatar_hair.c: the scripted review of every hairstyle
CFG_KEY("HAIR_REVIEW_DEFAULT")     // review: the default hairstyle
CFG_KEY("HAIR_REVIEW_FROM")        // review: the first style
CFG_KEY("HAIR_REVIEW_MAX")         // review: the most styles
CFG_KEY("HAIR_REVIEW_PAGES")       // review: the pages
CFG_KEY("HAIR_REVIEW_SKIPFIRST")   // review: skip the first style
CFG_KEY("HAIR_REVIEW_STAY")        // review: frames per style
CFG_KEY("HAIR_REVIEW_WIDE")        // review: wide pictures
CFG_KEY("HAIR_ROWS")               // avatar_hair.c: log the category rows
CFG_KEY("HAIR_SCALE")              // avatar_hair.c: fit tuning, scale
CFG_KEY("HAIR_SIDE")               // avatar_hair.c: fit tuning, side offset
CFG_KEY("HAIR_STATE")              // avatar_hair.c: log the creator UI state
CFG_KEY("HAIR_TRACE")              // avatar_hair.c: trace the hair hooks
CFG_KEY("HAIR_TUNE")               // avatar_hair.c: fit tuning
CFG_KEY("HAIR_TURN")               // avatar_hair.c: turn the character for pictures
CFG_KEY("HAIR_UNTURN")             // avatar_hair.c: turn it back
CFG_KEY("HAIR_VIEWS")              // avatar_hair.c: camera views for pictures
CFG_KEY("HAIR_WATCH")              // avatar_hair.c: watch the creator UI's fields
CFG_KEY("ICON_DUMP_ALL")           // vk_texture.c: with XCX_ICON_DUMP, dump every icon sheet upload
