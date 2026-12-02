# WolfArcade local multiplayer roadmap

Goal: up to four players on one cabinet with a split screen, in four modes chosen from
**New Game**: **Campaign** (solo or co-op, respawning), **Campaign Survival** (co-op with shared
lives), **Deathmatch** and **Team Deathmatch**. The design
follows DoomLegacyArcade: a join screen with Color / Crosshair / Controls (Tank or WASD), a
lock-in countdown, and per-player control config.

Each phase is one branch and one PR. Each one should build and be playable before the next one starts.

---

## What ECWolf already gives us

| Area | Existing code | Notes |
| --- | --- | --- |
| Player array | `players[]`, `MAXPLAYERS 11` (`wl_def.h`), `control[MAXPLAYERS]` (`wl_play.h`) | The playsim already loops over `Net::InitVars.numPlayers`. |
| Spawning | `CheckSpawnPlayer` / `SpawnPlayer` (`wl_agent.cpp`), `GameMap::GetPlayerSpawn` (`gamemap.cpp`) | Co-op starts for players 1–11. If a slot has no start, players share the available starts. |
| Deathmatch starts | `deathmatchStarts`, with **monster positions + P1 start as a fallback** when a map has none (`gamemap.cpp` ~L590–680) | This is already the "enemy positions as spawns" idea. It also picks the spot **farthest from all players**. |
| Game rules | `Net::GM_Cooperative` / `GM_Battle`, `FriendlyFire()`, `RespawnItems()`, `NoMonsters()` (`wl_net.h`) | These are hard-wired to the mode and marked TODO upstream. They get replaced with a real rules struct. |
| Networking | `wl_net.cpp` (SDL_net, host/client) | Not needed for a single cabinet. We keep it working, but it's not in scope. |

## What's missing (the hard parts)

- **One "console player" everywhere.** `players[ConsolePlayer]` appears **154 times**, mostly in
  `wl_draw.cpp`, the status bars (`wolf_sbar.cpp`, `blake_sbar.cpp`), `wl_play.cpp` and `am_map.cpp`.
- **The renderer has one global viewport.** `viewwidth`, `viewheight`, `viewscreenx/y`, `centerx`,
  `scale` and the projection tables are globals that `NewViewSize` (`wl_main.cpp`) sets.
- **Damage and bonus flashes are full-palette shifts** (`palshifted`, `wl_play.cpp` ~L850–950).
  With a split screen, a hit on one player would tint every view.
- **One input device.** `id_in.cpp` opens a single `SDL_Joystick`/`SDL_GameController`. There is one
  global `controlScheme[]` table (`wl_play.cpp`), and it saves as one set of config keys.
- **No crosshair, and no player colour translations** for BJ's sprite.

---

## Phase 1: Local multiplayer core (no split screen yet)

Let 2–4 local players exist in one game, while the screen still shows only player 1.

**Status: done in PR #3.**

- `GameRules` (`src/g_rules.h`): Campaign / Deathmatch / Team Deathmatch, teams, and `CanHurt()`.
  It replaces `Net::FriendlyFire/NoMonsters/RespawnItems` and the `GM_Battle` checks. Survival is
  added with its rules in Phase 6. Time and frag limits are added in Phase 7.
- `Net::IsNetGame()` (sockets) vs `Net::IsMultiplayer()` (more than one player).
  `MODE_SinglePlayer` with `numPlayers > 1` runs every player locally with no sockets.
- `player_t::team`. Player colour comes with the translations in Phase 5.
- Damage rules: no friendly fire in Campaign, none within a team in TDM, and everyone is a target
  in Deathmatch.
- `--players N` and `--gametype campaign|deathmatch|teamdm` flags, with players 2–4 idle.
- **Moved to Phase 3:** separating the `ConsolePlayer` uses into per-view and global, since the
  split-screen renderer is where that can be tested.

## Phase 2: Per-player controls and config

**Status: done in PR #4.**

- Support **a mix of devices** (decided): one shared keyboard (an arcade encoder such as an I-PAC
  shows up as a keyboard) plus up to four game controllers. Each player is bound to the keyboard,
  a specific controller (saved by GUID, falling back to index), or both.
- Turn `controlScheme[]` into `controlScheme[4][]`. `PollControls` fills `control[p]` for every local
  player from that player's bindings and device.
- Config keys gain a prefix, such as `P1_Keyboard_Forward`, `P2_Joystick_Attack`. Old unprefixed
  keys load as player 1.
- **Tank / WASD** setting per player: they swap which inputs turn and which strafe, on the same
  wiring. Tank is the default.
- Menu: **Options → Customize Controls → [Player 1 | Player 2 | Player 3 | Player 4] →** the
  existing binding screen, parameterised by player. The scheme screen also gets a
  **Controls: Tank/WASD** item.

**Done when:** four players can be bound separately, the bindings survive a restart, and in
`-players 4` each player moves their own pawn.

## Phase 3: Split-screen renderer

**Status: done in PR #5.**

- Sort the `ConsolePlayer` uses into two groups (moved here from Phase 1). **Per-view** uses
  (rendering, HUD, automap, palette flash, weapon sounds) become `players[viewPlayer]`. **Truly
  global** uses (menus, saves, demos) stay as they are.
- Add `R_SetupView(player, rect)`, which sets the view globals (`viewwidth/height`,
  `viewscreenx/y`, `centerx`, `scale`, `heightnumerator`, pixel-angle tables) for one rectangle.
  `ThreeDRefresh` loops over the active views, sets `viewPlayer`, and draws each one.
- Layouts: 1 view = full screen. 2 views = Top/Bottom or Side by Side. 3–4 views = Grid (2×2) or
  Columns. These are operator settings. With three players the grid's fourth pane shows **live per-player stats**:
  kills, items and secrets for each player (decided).
- Per-view HUD: a compact fullscreen-style HUD for each view (health, ammo, keys, face). The
  classic 320-wide status bar only fits a single view.
- Replace palette-shift flashes with a **per-view translucent tint**, used only in split screen.
  Single player keeps the authentic palette shift.
- Per-view crosshair (styles chosen in Phase 5), weapon sprite, messages and automap.
- Sound: whichever player is nearest each sound is its listener, a common approach for split screen.
- Check performance at 1080p with four views. Each view casts fewer rays, so the cost should be close to one full view.

**Done when:** `-players 2/3/4` shows correct views in each layout, each with its own HUD, flash and weapon.

## Phase 4: New Game menu restructure

**Status: done in PR #6.** A Control Panels setting (Options → Control) decides whether New Game shows the modes.

- **New Game → Campaign | Campaign Survival | Deathmatch | Team Deathmatch.**
- **Campaign / Campaign Survival →** episode/mission select (the existing episode list), then the
  normal skill select screen (decided), then the join screen.
- **Deathmatch / Team Deathmatch →** map select, then the join screen.
- Hide Deathmatch and TDM when only one control panel is configured.

## Phase 5: Join screen (lobby)

**Status: done in PR #7.**

- Laid out like the split the game will use, with one panel per player headed **PLAYER N**.
- **Press fire to join.** Each panel offers **COLOR**, **CROSSHAIR**, **CONTROLS (Tank/WASD)**, then
  **LOCK IN**. Up/down moves between rows, left/right changes a value, fire steps down, use steps back.
- **Countdown:** default 30 s, set by the operator (`LobbyTimeout`, 0–120). The game starts when
  every player who joined has locked in, or when the countdown ends. Players who never joined
  aren't waited for. One joined player = solo; two or more = co-op.
- **Player colours:** add translation tables that recolour BJ's sprite, and the HUD face/border if
  practical. In TDM the COLOR row is renamed **TEAM** and offers only Red, Blue, Green, Yellow.
  Anyone not on a team colour goes to the smallest team.
- **Crosshair:** a handful of styles plus Off, drawn at each view's centre.
- These choices preload from the player's saved config and are written back to it.

## Phase 6: Co-op Campaign rules

**Status: done in PR #8.**

- No friendly fire. Keys, doors and level exits are shared. Any player who reaches the exit ends the level.
- **Campaign:** a dead player respawns at their co-op start with a pistol and the default ammo.
  Lives are ignored.
- **Campaign Survival:** one shared pool of lives (the usual starting lives, plus extra-life
  pickups). Each death spends a life to respawn. When the pool is empty, dead players wait and
  watch a living teammate. Game over when everyone is dead.
- Intermission tally lists every player, with an **EXIT** marker on the player who finished.
- Score and high-score tables are recorded for solo runs only.

## Phase 7: Deathmatch

**Status: done in PR #9.** Limits are under Options → Game Options.

- Rules: no monsters and item respawn (both already exist), **5-minute time limit**, frag limit
  off by default, **weapons stay after pickup** (decided).
- **Spawn safety**, building on the existing fallback:
  - Only accept fallback (monster-position) spots that are reachable from the P1 start through the
    map's zone/area connectivity. This drops spots in sealed rooms, behind locked doors and behind
    secret pushwalls.
  - Skip spots inside solid tiles, doors or pushwalls.
  - Keep "farthest from all players". Add a short spawn-protection window (about 2 s), or a
    telefrag rule, for when every spot is occupied.
  - Optional later: a `WOLFARCADE_DMSTARTS` lump or UWMF things so maps can define proper deathmatch starts.
- Frag messages, a scoreboard (Frags / Deaths) on the intermission, and a "Player N wins" banner.

## Phase 8: Team Deathmatch

**Status: done in PR #10.**

- Team = colour from the join screen (Red, Blue, Green, Yellow). No damage within a team. Frags
  count toward the team total.
- Team scoreboard, plus a **"BLUE TEAM WINNING"**-style banner in the leading team's colour.
- Spawning: same as Deathmatch, but prefer spots nearer teammates than enemies (optional).

## Phase 9: Plunder and Team Plunder

- Deathmatch rules (no monsters, items respawn, players can hurt each other, deathmatch starts),
  but treasure scores instead of frags. Points are the usual single-player values (`player_t::score`
  via `GivePoints`), and treasure respawns 30 seconds after pickup, so camping treasure rooms pays.
- `GameRules::IsPlunder()`; `Deathmatch::PointsOf()` (score in Plunder, frags otherwise) feeds the
  limit, winner, team totals, HUD, stats pane and scoreboard (SCORE / DEATHS).
- **Plunder Limit** (`PlunderScoreLimit`, Off by default) next to the DM limits; the time limit
  applies too.
- Team Plunder: team colours as in TDM; a team's score is the sum of its players' scores.

---

## Follow-ups

Things the phases left for later:

- **A proper player sprite.** Players use the guard's body, recoloured.  Wolf3D's palette shares a few entries between the guard's face and uniform, so colours leave light-brown highlights on the back and some tint on the face.  A dedicated `PLAY` sprite in the pk3 would fix it.
- **Automap in split screen.** The automap is off when there's more than one view.
- **Respawned bodies keep their colour.** A dead player's old body loses its colour once they respawn.
- **Colour and crosshair outside the join screen.** A per-player Options page would let players change them without starting a game.
- **Network deathmatch HUD.** The clock and frag messages are drawn in split-screen views only.
- **Gamepad hot-plugging.** Gamepads are found at startup.
- **Frame rate.** Not measured with four views.

## Decisions (2026-11-29)

1. **Campaign skill:** the normal skill screen follows mission select.
2. **Co-op deaths:** two modes. **Campaign** respawns forever. **Campaign Survival** has shared lives.
3. **Hardware:** a mix of keyboard-encoder panels and USB gamepads.
4. **3-player layout:** 2×2 grid. The fourth pane shows per-player kills, items and secrets.
5. **Deathmatch defaults:** 5-minute time limit, weapons stay after pickup.
