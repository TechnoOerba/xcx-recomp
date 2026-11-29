# Simulated online: following, friends, squads and notices

> **Status:** Built and running in our test builds. Whether a conversation in the field should hide the cards is
> still open.

## Following and friends

- **Follow** (Y in the Player List) is the game's own; the game's save keeps the follow list. Followed Players shows
  them, online when they are in your squad.
- **Friends:** a BLADE you follow may follow you back a while later (1 to 15 minutes of play), and then you are
  friends: the Friend List shows them, the game's "is a friend" check says yes, and a Friend Online notice comes when
  one comes online in your squad. In Living Mira 80% of your own division follow back and 25% of the others, so
  changing division is how you make friends in the others; in Classic it is an even 66%. Friends stay friends across
  division changes, while you follow them. Kept in `<profile>\sim-online\friends.txt`.

## Squads you can choose

- **Play with Friends:** a squad built around the friends who are online, filled with your division, members within
  about ten levels of yours.
- **Create Private Squad:** your own squad with a passcode, shown in Private Squad Details. It starts with you alone;
  members of your division within ten levels of yours join it over time, about one every twenty minutes, up to the
  Squad activity's size. The passcode is yours across sessions (`<profile>\sim-online\private.txt`).
- **Play in Private Squad** with a passcode: your own takes you to your private squad, a friend's to their squad, and
  in Living Mira a division's code to that division's squad (a visit). Any other code gets the game's own "not found".

## Passcodes in Living Mira

- When you join your division's squad, a **Squad Passcode** notice gives your division's code.
- Now and then, more often in a bigger squad, a **Squad Recruiting** notice gives another division's code.
- A friend's private code shows as their Player Nickname (X in the Player List).
- In Classic there are no division codes or notices, and X shows a plain nickname.
- In Hybrid, where the private squads belong to a co-op add-on, none of these appear ([coop.md](coop.md)).

## Notices

What happens in the squad shows at the top left, one at a time from a queue: squad task started, each target
completed, all completed, squad mates joined or left, another player's achievement, Friend Online, Squad Passcode and
Squad Recruiting, Global Nemesis news, division news, and the squad chat.

**In simulated online they are drawn as cards of our own** (`runtime/sim_cards.c`, drawn by `ui/menu.cpp`
`sim_cards_draw`):

- The speaker's portrait framed in their division's color, their name, a star for a friend, their division's logo and
  name, a label for the kind of notice in its own color, and up to three wrapped lines. Joining adds their level and
  class.
- Replies sit indented under the line they answer, with a typing card (three dots) before the reply comes.
- Notices about nobody in particular show the BLADE emblem; division news shows your division's logo.
- Each card stays up by how long it takes to read (3.5 s plus 55 ms a character, between 4.5 and 11 s); at most three
  are on screen; a line stays as long as its reply; older ones fade.
- Hidden during cutscenes and movies (new chat is dropped then, other news waits), while the F1 menu is open, and
  while the HUD is hidden. Shown over the game's own menus, as the game's notices are.
- Sized by the game's picture height, never smaller than at 800 lines (a Steam Deck's screen).
- Silent, like the game's own squad notices.
- Labels and fixed lines follow the F1 menu's language.

**Portraits** are built from the game's own face sheets: the game's code says which face cell and which two colors a
member's look uses, and a compute pass (`runtime/vk_portrait.c`, `shaders/portrait.comp`) draws that portrait once
into a sheet of our own with 64 cells, most recently seen members kept. The division logos are copied from the game's
own logo strip the first time a screen loads it; until then a dot in the division's color stands in.

With Online mode Off, in Co-op, and in the real online, the game's own notices stay.

## Cost and limits

- A portrait costs one small compute dispatch the first time a member is shown; after that the overlay samples the
  sheet like any image.
- The division logos need a screen that loads them (the Player List, the main menu) once per run.
- An ordinary conversation with a character in the field isn't treated as a cutscene; whether it should hide the
  cards is still open.
