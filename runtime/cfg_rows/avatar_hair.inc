// Character creator hair and facial hair (runtime/avatar_hair.c, runtime/avatar_beard.c; docs/character-creator.md).
// Read only by builds lifted with gen.py --avatar-hair-hook. No menu rows yet.
CFG_KEY("BEARD_STYLES")       // avatar_beard.c: the Mustache and Beard styles without the mod's manifest
CFG_KEY("HAIR_BEARDS")        // avatar_hair.c: the Mustache and Beard rows without the beard mod
CFG_KEY("HAIR_EXTRA")         // avatar_hair.c: an explicit list of extra hairstyles in place of the pages
CFG_KEY("HAIR_FIT")           // avatar_hair.c: fit other-face hair to the wearer's head (on unless 0)
CFG_KEY("HAIR_MODIFY")        // avatar_hair.c: the Modify row and window (on unless 0)
CFG_KEY("HAIR_PAGE")          // avatar_hair.c: the hairstyle page shown first
CFG_KEY("HAIR_PAGING")        // avatar_hair.c: page switching in the Style grid (on unless 0)
