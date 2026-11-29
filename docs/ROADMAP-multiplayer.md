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

- Add a `GameRules` struct: mode (Campaign / Survival / Deathmatch / TeamDeathmatch), friendly fire, team
  damage, item respawn, monsters, frag and time limits. Point `Net::FriendlyFire()` and the others
  at it. Keep the network modes mapped onto it.
- Add local player slots: `numLocalPlayers`, plus `player_t::team` and `player_t::color`.
  `MODE_SinglePlayer` with `numPlayers > 1` runs every player locally with no sockets.
- Sort the `ConsolePlayer` uses into two groups. **Per-view** uses (rendering, HUD, automap, palette
  flash) become `players[viewPlayer]`. **Truly global** uses (menus, saves, demos) stay as they are.
  The `viewPlayer` global is set by the render loop in Phase 3.
- Damage rules: no friendly fire in Campaign, none within a team in TDM, and everyone is a target
  in Deathmatch (`wl_state.cpp` ~L770, `wl_agent.cpp` ~L898/1213).
- Debug hook: add a `-players N` command-line flag that starts a local game with N players, with
  players 2–4 idle.

**Done when:** `-players 4` starts E1M1 with four pawns, P1 plays normally, other players can be
shot or not according to the rules, and single-player behaves exactly as before.

## Phase 2: Per-player controls and config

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

- **New Game → Campaign | Campaign Survival | Deathmatch | Team Deathmatch.**
- **Campaign / Campaign Survival →** episode/mission select (the existing episode list), then the
  normal skill select screen (decided), then the join screen.
- **Deathmatch / Team Deathmatch →** map select, then the join screen.
- Hide Deathmatch and TDM when only one control panel is configured.

## Phase 5: Join screen (lobby)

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

- No friendly fire. Keys, doors and level exits are shared. Any player who reaches the exit ends the level.
- **Campaign:** a dead player respawns at their co-op start with a pistol and the default ammo.
  Lives are ignored.
- **Campaign Survival:** one shared pool of lives (the usual starting lives, plus extra-life
  pickups). Each death spends a life to respawn. When the pool is empty, dead players wait and
  watch a living teammate. Game over when everyone is dead.
- Intermission tally lists every player, with an **EXIT** marker on the player who finished.
- Score and high-score tables are recorded for solo runs only.

## Phase 7: Deathmatch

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

- Team = colour from the join screen (Red, Blue, Green, Yellow). No damage within a team. Frags
  count toward the team total.
- Team scoreboard, plus a **"BLUE TEAM WINNING"**-style banner in the leading team's colour.
- Spawning: same as Deathmatch, but prefer spots nearer teammates than enemies (optional).

---

## Decisions (2026-11-29)

1. **Campaign skill:** the normal skill screen follows mission select.
2. **Co-op deaths:** two modes. **Campaign** respawns forever. **Campaign Survival** has shared lives.
3. **Hardware:** a mix of keyboard-encoder panels and USB gamepads.
4. **3-player layout:** 2×2 grid. The fourth pane shows per-player kills, items and secrets.
5. **Deathmatch defaults:** 5-minute time limit, weapons stay after pickup.
