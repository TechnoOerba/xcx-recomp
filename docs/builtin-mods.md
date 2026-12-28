# Built-in mods

Some mods come with XCX Recomp itself: optional changes that need code in the port as well as data, so they ship with
the build that has that code. They are game-file mods like any other: each has a row in the F1 menu's Mods tab and in
XCX Setup's Mods tab, with its own switch and description. They come in two ways:

- **As a folder XCX Setup installs** ([mod-folders.md](mod-folders.md)): Bigger Item Stacks, Party AI Positioning and Target
  Lines. Setup puts back a missing or changed file each time it runs, and the game never writes there. When the folder is
  gone, the mod is off until Setup has run again.
- **Inside `xcx.exe`**, which writes the mod's files at every start: the Classic Enemy Index. The rest of this page is
  about these where it says what the port does at a start.

Two things set all of them apart:

- **They can be turned off, not removed.** Remove is grayed, since a built-in mod can't be downloaded again. Turned
  off, it changes nothing in the game. A copy of its folder under another id is an ordinary mod. One inside
  `xcx.exe` is built in because the build ships it, whatever its files say. One that XCX Setup installs is built in when its id
  is on the build's list and its `library.ini` says `builtin = 1`: somebody else's mod under that id is an ordinary mod.
- **Their files are the build's.** At every start the port puts the files of each one inside `xcx.exe` in the mods
  folder as the build has them: a file under its `romfs/` the build doesn't have is deleted, and a missing or changed file is
  written back. The code a built-in mod switches on expects exactly those rows and patches. To change one, copy its
  folder under another id, drop `builtin`, `default`, `group`, `group_name` and `part` from the copy's `library.ini`,
  and change the copy. A file added to a built-in mod's own folder is gone at the next start.

Whether a built-in mod is on after its first install comes from its `library.ini` (`default = on` or `off`). After
that, on or off is the player's choice; a later build never changes it. The port lists the parts it has installed in
`mods/builtin-mods.txt`, so it can tell a first install from a part the player turned off; a part whose folder is
already there is never a first install, even when that list is lost.

A built-in mod that a later build no longer ships is turned off and its folder deleted, as long as its `library.ini`
still says `builtin = 1`. Switching back and forth between two builds where only one ships a part therefore installs
it afresh each time, with its `default`. The XCX Setup of a release from before built-in mods shows Remove for one;
the mod is back at the next start.

Setting: `builtin_mods = 0` under `[files]` in `xcx.ini` (or `XCX_BUILTIN_MODS=0` in the environment) leaves the mods
folder alone: no built-in mod is installed, put back or deleted. Ones installed before stay, with Remove still grayed,
since the build still ships them. Links are never followed: a mods folder, a part's folder or its `romfs/` that is a
link to another place (a test instance sharing another game folder's mods) is left as it is, and a link inside
`romfs/` is removed, never entered.

The port installs built-in mods before it reads any game-file mod (Lua mods are read earlier; a built-in mod is never
one). XCX Setup doesn't write these; it reads `mods/builtin-mods.txt` to know that they can't be removed, and never
writes that file.

## Making one

A built-in mod lives in `tools/data/builtin-mods/<id>/`. With a `README.md` there, XCX Setup installs it: the whole
layout is in [mod-folders.md](mod-folders.md), `tools/check_mod_folders.py` checks it, and its id goes on the list in
`runtime/builtin_mods.c` (`OUR_MODS`). The parts both kinds have:

| File | Installed as | Holds |
|---|---|---|
| `mod.json` | `mods/<id>/mod.json` | as for any game-file mod ([mod-state.md](mod-state.md)): its `features`, flags, rows, and `"all_or_nothing": true` ([mod-all-or-nothing.md](mod-all-or-nothing.md)) |
| `library.ini` | `mods/<id>/library.ini` | name, descriptions, `builtin = 1`, `default = on` or `off`, a group (below) |
| `files/...` | `mods/<id>/romfs/...` | tables of only some rows ([bdat-merge.md](bdat-merge.md)), file patches ([file-patches.md](file-patches.md)) |

Only our own data goes in: rows we write and file patches. Never a copy of a game file. The id follows the mod id
rule (a lowercase letter, then letters, digits and `. _ -`, at most 64, no dot at the end, and no name Windows keeps for a device, such as `aux` or `con.x`); file names use letters,
digits, `. _ - /` and spaces.

Every built-in mod is all or nothing: a part that half applies after a game update is worse than one that says it
didn't apply ([mod-all-or-nothing.md](mod-all-or-nothing.md)). `tests/builtin_mods_test.py` checks the key is there.
Before a release, `xcx.exe --check-mods` on each supported game version shows every built-in still fits.

After adding or changing a file of a mod inside `xcx.exe`, run `python tools/gen_builtin_mods.py`. It writes `runtime/builtin_mods_files.inc`,
which embeds those files; `tests/builtin_mods_test.py` fails while it is out of date.

`library.ini`, as the Classic Enemy Index has it:

```ini
name = Classic: Enemy Index
description = One or two sentences: what it changes, and that off is the game as it ships.
description.zh-Hans = The same in Simplified Chinese.
author = TechnoOerba
version = 1
kind = romfs
builtin = 1
default = off
group = classic
group_name = Classic
part = enemy-index
```

- **Descriptions** in English and Simplified Chinese are required for a built-in mod (the test checks), and must
  fit the Mods tab's fields: under 400 bytes in English, under 800 in Simplified Chinese (UTF-8); a longer one is not
  shown at all. The Mods tab shows the Chinese one when the menu is in Simplified Chinese and the English one
  otherwise; XCX Setup shows the English one. Any mod may carry them. A mod that is also in the library shows the
  library's text in English; in Simplified Chinese its own text comes first, since the library has none.
- **Group**: built-in mods that belong together share a group and show as one entry in the Mods tab ("1 of 3 parts
  on") that opens on its parts, as a library entry with parts does ([installer.md](installer.md)). A part's `name`
  starts with the group's name and ": ", which the list leaves out under the entry.
