# Changelog

The release notes of each version, newest first. Built by `tools/gather_changelog.py`.

## 0.1.23 (2026-12-03)

**Crashes**
- Crash a few seconds after start, before the title screen, more likely when the PC is busy (by TechnoOerba)
- Hang at start-up before the world, more likely when the PC is busy (by TechnoOerba)
- A crash on CPUs without AVX (such as Intel Nehalem and Westmere) in the version of the game Setup builds for CPUs without AVX2 (by TechnoOerba)

**Graphics**
- A Grass distance change shows at once, also while the camera stands still (by TechnoOerba)
- A Steam Deck guide (docs/steam-deck.md) with a measured recommended setup and graphics row picks (by TechnoOerba)

**Frame rate and pacing**
- With a shader list from Setup, the game prepares the shaders in the background while you play, and the Advanced tab gets Prepare shaders now and Clear shader cache (by TechnoOerba)
- Talks that ended right before their choice, or skipped one of their choices, when a cutscene or a field talk ran at a frame time other than 1/30, 1/60 or 1/120 s (#233, by TechnoOerba)
- Linux: the performance overlay shows the GPU's power, temperature and clock on AMD GPUs and the Steam Deck (by TechnoOerba)
- The lights on the title screen's Skell ran too fast above 30 fps (#342, by TechnoOerba)

**Game and menus**
- Silver Chests Always and Gold Chests Always no longer lose a mission's key item: a chest that holds one keeps its color, and the warning on the two cheats is gone (#266, by TechnoOerba)
- A cheat is no longer left off when `mods/cheats-enabled.txt` was saved with a UTF-8 BOM by an editor (by TechnoOerba)
- The Advanced tab's Snapshot GPU data at submit row is greyed out, with the reason, where it does nothing: on integrated GPUs and in GPU memory mode Import (by TechnoOerba)

**Mods**
- Game-file mods' flags and survey reward marks are kept beside the save instead of in it, so a save stays clean without the mod (by TechnoOerba)

**Internal**
- Each pull request adds a changelog/<number>.md file, and tools/gather_changelog.py builds the release notes from them (by TechnoOerba)
- The settings table is collected from one row file per area (runtime/cfg_rows/), so pull requests that add settings stop colliding in runtime/cfg.c (by TechnoOerba)
- The Linux dev layout builds again (by TechnoOerba)
- The mod packaging test's fake install covers the lift step again (by TechnoOerba)
- tools/worktree.py's links stay out of git status on Linux (by TechnoOerba)
- The glyph art test compares the tiles instead of zstd's bytes, so it passes with any zstd version (by TechnoOerba)
- tools/check_platform.py lists the runtime files that keep a Win32 side, with the reason for each (by TechnoOerba)
- gen.py --emit-cache re-emits only the chunks whose inputs changed, so a lift with nothing changed takes about a second (by TechnoOerba)
- tools/dev_build.py lifts and builds a branch in one command, into a dev checkout or an installed game folder (--install keeps the release exe as xcx.exe.release, xcx.release on Linux), and rebuilds in seconds after a change (by TechnoOerba)
- Bounds checks on the guest-memory reads of depth of field, DLSS and the motion-vector survey, and the review notes on #256-#261 written next to the code (by TechnoOerba)
- Test hooks for unattended in-game tests (a virtual gamepad, test plans, a settings file of the test's own, hidden HUD), off and free until a test turns them on (by TechnoOerba)
- tools/run_game.py runs a test plan in one command, on Windows and Linux: a run folder of its own, the virtual gamepad, log checks and an exit code (by TechnoOerba)
- The menu's Reset all no longer has a fixed limit of 128 settings (by TechnoOerba)
- recomp/gen.py can be started directly in a Python that leaves the script's folder off sys.path, such as python.org's embeddable one (by TechnoOerba)
- Linux: small background threads get at least 1 MB of stack, and the one that cleans up after opening a folder starts (by TechnoOerba)
- Test pictures taken with the interface hidden were black at render scale 100 or without DLSS (#336, by TechnoOerba)
- The README and the Setup guide say that Setup also builds for CPUs without AVX2 (#325, by TechnoOerba)
