# Simulated online: scouting

> **Status:** The console, price, hires, scout ranks, rewards, the registry and EXP Up augments are built and
> running in our test builds. Still being designed: the pace and rewards of being scouted, and squad BLADEs' augment
> kits, which don't yet follow the game's weapon and armor slots and elements.

Online, the BLADE Scout Console in the BLADE Concourse let you hire other players' avatars into your party for real
hours. They earned scout ranks in your battles and paid Material Tickets and items as they ranked up. Offline the
search finds nobody. Simulated online answers it in Classic and in Living Mira alike, so the strategies players built
around scouting work again. Code: `runtime/sim_scout.c` (search, price, hires, ranks, rewards), `runtime/sim_registry.c`
(the registry), `runtime/sim_scout_owner.c` (being scouted).

## The console

- **Where:** the Scout Console stands in the BLADE Concourse, beside the Mission board. The game opens it at the same
  point in the story as online.
- **Begin Search** lists 24 BLADEs in a random order. Each shows their own name, look, level, class and rank,
  weapons, profile line and gear: the same record the Player List shows.
- **Who is on offer:** two groups are searched together, with no weighting.
  - Your squad's BLADEs, from the 512 of the pool ([squad-and-pool.md](squad-and-pool.md)). They keep living: they
    level up and now and then register a new avatar.
  - The **registry**: about 250 frozen avatars of players who aren't playing now. They cover every level and class,
    so a filtered search always finds someone, however far the squad has leveled. A registry avatar never changes:
    its level, gear and rewards stay the same in every save and on every computer, so what one player finds, another
    finds too. Registry avatars don't join squads, speak in the chat, rank on the boards or come to a Global Nemesis.
- **Search Criteria** all apply: level range, class, melee weapon type, ranged weapon type, Friend List (squad BLADEs
  who follow you back) and Followed Players (anyone you follow).
- **Follow from the list:** press Y on a scout to follow it, registry avatars included. Registry avatars never follow
  back, so they show under Followed Players and never under Friend List.

## Price

The Cost per Hour comes from the game's own price formula, with the figures the server used to supply.

- **Classic:** the live server's price, 10 x level² credits an hour (a level 99 scout: 98,010 an hour), so every
  online strategy costs what it did.
- **Living Mira** adds an extra for scouts more than ten levels above you: the price is multiplied by
  1 + ((gap - 10) / 12)², where gap is the scout's level minus yours. A level 99 scout costs about 1.13 million an hour
  at level 50, 670,000 at level 60, 344,000 at level 70 and the Classic price from level 89. A far-above hire is a real
  decision early, and the extra fades as you level.
- The hours dialog (1-12 hours) prices from it and shows a price you can't pay in red. Your funds go down at the hire.

## The hire

- **The game's own hire:** the scout joins your party (with a full party, the game's own "remove a member first"). Its
  hours run in real time from the hire, and the game releases it when they run out.
- **Release** lists each hire with its time left and refunds the unused hours at today's price.
- **Saves:** a hire lives where the game keeps it, in its save, and loads with Online mode Off too, because the
  game's network clock that counts the hours has a patch of its own ([hooks.md](hooks.md), [saves.md](saves.md)).

## Scout ranks and rewards

Scout ranks work as they did online, through the game's own EXP, rank dashes and notices.

- **Scout EXP:** a hired scout gains scout EXP from your battles (it gains no level EXP). The dashes by its portrait
  fill, and a rank-up shows above its head and in the corner.
- **Rewards at each rank-up:** Material Tickets, more for a higher-level scout: 83, 166 and 496 for the three rank-ups
  of a level 99, about 745 in all; 22, 44 and 131 at level 50. Rank 2 also pays a collectible and rank 3 a precious
  resource.
- **Fixed per registration:** each scout's collectible and precious resource are fixed when its avatar is registered.
  A registry avatar's never change. A squad BLADE's change only when it registers anew, after ten more levels or about
  a month.
- **Precious resources** follow the game's own lottery weights. From level 60 every scout carries one; below that,
  about one in ten, and only common ones. Frozen low-level alts carry none.
- **EXP Up augments** on a scout's own gear multiply the scout EXP it gains, as online.
- **Squad BLADEs' augments:** squad BLADEs wear a few augments by level and play style. Most slots stay empty while
  they level, and only the highest and a few regulars carry full kits. The specialist kits are in the registry. A fix is
  being designed: the kits don't yet follow the game's weapon and armor slots and elements.
- **Global Nemesis recruits** ([nemesis.md](nemesis.md)) use the same hire slots and earn no scout EXP or rewards, as
  online.

## Supported strategies

These are the ways players used scouting online, and simulated online supports each one. Every strategy below has an
automated test that plays it through in the game and checks the payout, except where it says it shares the mechanics
of a tested one.

| Strategy | How it is supported |
|---|---|
| **Level 99 scouts for tickets.** Hire three level 99s, take them to max rank, release them, hire three more. | The registry keeps many level 99s of every class on offer at once. Tickets pay at each rank-up, and a release refunds the unused hours, so the loop costs what it did online. |
| **EXP Up farmers.** Scouts in full EXP Up gear max their rank from one burst of big kills, such as a one-hit loop on a pack of strong enemies, paying high tickets and their precious resources. | The registry holds specialists in full EXP Up kits, some also carrying a Bonjelium reward. Their own augments multiply their scout EXP, so a single big hit takes them through all three ranks. |
| **Bonjelium givers** (and other precious resources). Players follow the avatars whose top-rank reward is Bonjelium and hire them again and again. | Some registry avatars' rank 3 reward is Bonjelium, others another precious resource, and it never changes, in any save. |
| **Finding a scout again.** | Follow it from the search list (Y), then search with the Followed Players filter. |
| **Squad and online missions as scout EXP.** | A hire earns scout EXP from any battle. Missions use the same path as the tested battles, without a test of their own. |
| **Low-level scouts for quick, cheap ranks.** A low-level scout ranks up on little EXP and pays small tickets. | The registry keeps frozen low-level alts on offer, at a low price. |
| **A strong hire early.** A far higher scout carries early fights. | Allowed in both worlds, limited by price: the live price in Classic, Living Mira's level-gap curve on top. |
| **Utility hires.** Scouts with Treasure Sensor builds for drops, time-attack helpers, tanks and healers for missions. | The registry holds such builds. They use the same search, hire and rank mechanics as the tested strategies, without a test of their own. |
| **Being scouted yourself.** | Squad mates sometimes hire your registered avatar, and you get a notice and rewards. See "Being scouted" below. |

The squad chat in Living Mira passes on tips about the registry's notable scouts ([chat.md](chat.md)), naming a
different one each day.

## Being scouted

While you are in a squad, a squad mate now and then hires your registered avatar: you get the game's Avatar Scouted
notice with their portrait, and rewards. The pace and the rewards are being finalized; this section will say more
when they are settled.

## Co-op and Hybrid

Scouting has its own option in the owner table ([coop.md](coop.md)): ours in Simulated and Hybrid, the add-on's in
Co-op, the game's in Off.

## Content packs

Packs can add avatars to the registry or change ours, with `[registry]` sections ([packs.md](packs.md)).

## Limits

- The game's Scout Rewards page (Online > Rewards) stays grayed out, so a reward for being scouted is paid at once,
  with its notice, instead of waiting at the console.
- Check Registered Avatar and Delete Avatar Registration stay grayed out. Register Avatar works. Being scouted assumes
  your avatar is registered, as Auto-register Avatar is by default.
- Field scouts (the short free hires the Wii U version offered) are not simulated.
