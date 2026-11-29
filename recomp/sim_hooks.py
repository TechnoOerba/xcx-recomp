"""Simulated online's watch points in the verified XCX DE 2.0.0 main: calls the generator adds at a function's entry
that only note what the game is doing (the function then runs as it always does), for runtime/sim_*.c.

  main+0x72e460  the Change Division screen's per-frame update (x0 = the screen object): the screen is open this frame,
                 and its highlighted division is *(u32)(x0 + 0x114) + *(u32)(x0 + 0x118) (the panel's own fill,
                 main+0x72eb6c, reads the same two). runtime/sim_div_card.c draws the division card over its panel.
  main+0x5d93d8  the game's message window's per-frame update (mc_WindowIn/mc_Window/mc_TelopWindow: the confirmation
                 over that screen, among others): while one is up the card stands aside.
"""

BUILD = 'ec4ed46bbc4a9ebbe7ce0af7a4a8ebbc09e5724a'
SHA256 = '0a9dbf1f3816dd0fab0a08883d538c74d9b9fd7d939cb29aaf0947d71a201026'
DIVISION_SCREEN = 0x72e460
MESSAGE_WINDOW = 0x5d93d8
ENTRIES = {DIVISION_SCREEN: 'sim_div_card_screen(c->x[0]);',
           MESSAGE_WINDOW: 'sim_div_card_dialog();'}
WORDS = {DIVISION_SCREEN: 0xa9ba7bfd,   # stp x29, x30, [sp, #-0x60]!
         MESSAGE_WINDOW: 0xf9400008}    # ldr x8, [x0]


def verified(mod):
    if mod.name != 'main' or mod.nso.build_id != BUILD:
        return False
    if mod.nso.source_sha256 != SHA256 or mod.base != 0x7000000000:
        raise ValueError('sim hooks: build identity mismatch')
    for offset, word in WORDS.items():
        if mod.word(mod.base + offset) != word:
            raise ValueError(f'sim hooks: instruction mismatch at main+{offset:#x}')
    return True


def entry(mod, address):
    """C to run at the entry of the function at address, or None."""
    return ENTRIES.get(address - mod.base)


def after(mod, address):
    return None
