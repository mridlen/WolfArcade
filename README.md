WolfArcade
======

WolfArcade is a Wolfenstein 3D source port for Windows/Linux based arcade cabinets. It is a fork of
[ECWolf](https://maniacsvault.net/ecwolf/) by Braden "Blzut3" Obrzut and the ECWolf team, and it
would not exist without their work.

WolfArcade is a separate project, not an official ECWolf release. Please report problems with it
[here](https://github.com/mridlen/WolfArcade/issues), not to the ECWolf project.

ECWolf is a port of the Wolfenstein 3D engine based on Wolf4SDL. It combines the original
Wolfenstein 3D engine with the user experience of ZDoom to create a very user and mod author
friendly Wolf3D source port. WolfArcade keeps all of that, and stays compatible with ECWolf mods.

* Single binary runs all supported games.  (Wolfenstein 3D, Spear of Destiny, ...)
* Full support for high resolution modes with aspect ratio correction including wide screen support.
* Modern control schemes (WASD + mouse).
* Mac Wolf/S3DNA/ROTT style automap.
* Unlimited save slots.
* This is actually based on the Wolf3D engine instead of a recreation or forcing into a more modern engine.
    * Software rendered using the same 8-bit ray casting.

Mod authoring
-------------

Inherited from ECWolf, and compatible with mods made for it:


* Create mods without working with the source code!
    * Mods work with all supported platforms including Windows, Mac OS X, and Linux.
* Arbitrary high resolution texture, flat, and sprite support.
* Unlimited simultaneous moving pushwalls.
* Unlimited things.
* Unrestricted map size. (Although technical limits restrict GAMEMAPS format to 181x181.)
* Uses scripting formats and data formats similar to those of ZDoom.
    * Doom editing utilities work with WolfArcade. (Except for levels)

Cabinet lockdown and devmode
----------------------------

A cabinet runs locked down:

* The main menu offers only **New Game**, **Change Game** and **View Scores** (in a game: New
  Game, End Game and Back to Game). Change Game shows only when more than one game is installed. Options, Load Game, Save Game, Read This!, Back to Demo and Quit are
  for the operator.
* Backing out of the main menu goes back to attract mode. Nothing on the panels quits the
  program; use devmode, or the operating system.
* The menus are driven from the control panels, through each panel's own bindings: the stick
  moves, **fire selects** and **use backs out**. Arrows, Enter and Esc still work on a keyboard.
* Menu letter shortcuts are off, since the letters may be somebody's controls.
* There are no "press Y" prompts. Choosing End Game ends the game.
* In a game, only Esc (or the Main Menu control) does anything outside play: the function
  keys, the cheat and debug keys, screen resizing and Alt+Enter are off.
* The registered-version notice and the PC-13 screen move on by themselves after three
  seconds.

**Devmode** unlocks all of it. Start with `--devmode` (`-devmode` works too), or press **keypad
minus** at the attract screen or the menus before a game. It works the same way to leave
devmode, and never during a game. "DEVMODE" shows in the corner of the menus and attract mode
while it's on. To change the key, set `DevModeKey` in the config file to an SDL scancode (86 is
keypad minus; 0 disables the key, leaving `--devmode` the only way in). Keep it on a keyboard,
not a control panel button.

Idle timeout
------------

When nobody touches the controls for **60 seconds**, the cabinet goes back to attract mode from
wherever it is: the menus, the join screen, View Scores, an intermission, initials entry or the
middle of a game. A game left like that is abandoned, with no high score. For the last **15
seconds** of a game a box mid screen counts down, "RETURNING TO DEMO IN" over the seconds left;
pressing anything keeps playing. Activity means a control changing, so a stuck button doesn't
keep the cabinet awake. Both times are set under Options > Game Options (Idle Timeout: off, 30
seconds to 5 minutes; Idle Warning: off, 5 to 30 seconds), or as `IdleTimeout` and `IdleWarning`
in the config file. The timeout is off in devmode and in network games.

A timeout also resets the cabinet for the next player, the same as starting it up: initials
entry starts at AAA again, and every panel's join screen choices (colour, skin, crosshair and
Tank/WASD) go back to their defaults (player N in colour N, the guard, no crosshair, and the
control style set for that player under Customize Controls). Bindings, gamepads and the turn and
strafe settings are the operator's and are kept. Within a session, initials entry starts at
whatever was entered last.

Changing game
-------------

With more than one game installed (Wolfenstein 3D, Spear of Destiny, the Spear mission packs,
...), there's no picker at startup. The cabinet starts in the game played last, or Wolfenstein 3D
the first time, and **Change Game** on the main menu switches. Picking a game restarts the
program into it, which takes a moment; the window closes and opens again. The choice is kept in
the config file as `DefaultGame`. `--data <extension>` on the command line still picks a game
outright, though Change Game drops it when restarting.

Each game has its own high score table. Wolfenstein 3D keeps the `HighScore0_Name`-style keys it
always had; other games get their own, such as `HighScore_WolfSpearCommercial0_Name`. Best times
were already kept per game.

Record demos and attract mode
-----------------------------

Every local level run is recorded. When a run makes the top three for its map, the player
enters their initials. A new best is also saved as a demo, which then plays during attract
mode between the title pages, with the skill's face from the "How tough are you?" menu in the
corner. Each map keeps its three best times in each category on every skill:

* **Speed**: the fastest finish.
* **Max**: the fastest finish with every kill and every secret.
* **Archaeologist**: the fastest finish with every treasure.

Initials are entered arcade style: up/down changes the letter, left backs up a letter, right
moves on, fire moves on and accepts off the last letter, and use accepts at any time. The
keyboard's arrows, Enter and Esc work too. The page times out after 60 seconds (or the idle
timeout, if that's sooner). The classic high score table takes initials the same way.

**View Scores** shows the high score table; left and right flip through a **Best Times** page
for each map that has any, with every skill and category on it. Attract mode shows one map's
page after the high score table, a different map each time round.

The times are kept in `demos/records.txt` in the save directory, one per line. Demos are saved
as `demos/<game>_<map>_<category>_<skill>.wdm`, where the skill is CIPD, DHM, BEO or IADE (other
games use the initials of their skill names). To clear a record, delete its lines from
`records.txt` and its demo. If `records.txt` is missing it is rebuilt from the demos, so
records set before it existed carry over. Runs that used cheats or debug keys, loaded a save partway
through, or were deathmatch games are not recorded. Recording and attract playback can each be
turned off under Options > Game Options. `--playdemo <file>` plays a demo at startup.

AutoWolf in attract mode
------------------------

Attract mode also shows a bot playing the game, with "AutoWolf - MAP01" (and so on) across the
top of the screen. It takes turns with the record demos, or plays every time when there are
none, and works through the game's maps in order on "Bring 'em on", starting from a different
map each time the game is started. A run ends when the bot finishes the level, dies, gets stuck
or reaches its time limit, or when somebody presses something. Nothing it does is recorded. It
can be turned off under Options > Game Options > Attract AutoWolf, and the time limit (1 to 15
minutes, or off; three by default) is set beside it with AutoWolf Time.
`--autowolf <map>` watches it play a given map at startup.

The bot is a port of [AutoWolf](https://sourceforge.net/projects/autowolf/) by Ioan Chera,
which is GPL-2+ licensed, so it is part of the GPL edition (the default build) only.

Single Level
------------

New Game > Single Level plays one map on its own, single player. Pick the map and the skill
(left/right) on its page, which also shows that map's records for the skill and can play
their demos. After the tally, or a death, the game returns to the Single Level page. With one
control panel, New Game offers Campaign and Single Level; with more, the multiplayer modes as
well.

Plunder and Team Plunder are deathmatch with a different goal: score treasure instead of frags.
Crosses, chalices, chests and crowns are worth their usual points, and each one comes back 30
seconds after it's picked up, so holding the treasure rooms pays off. Highest score (team: team
total) when the clock runs out wins, or first to the Plunder Limit in Options > Game Options.
From the command line, use `--gametype plunder` or `--gametype teamplunder`.

Building
--------

### The easy way

On Linux, macOS or FreeBSD:

```sh
./tools/build.sh
```

On Windows, double-click `build.bat` (or run it from a command prompt).

The script detects the system and CPU, checks for the compiler and libraries, configures CMake, builds,
and then looks for game data. If anything is missing, it names it and prints the install command for
your system:

```
== Checking what is installed
  ok   : cmake 4.3.0
  ok   : C compiler (cc)
  MISS : C++ compiler (c++)
  ...
Install with:
    sudo dnf install -y gcc gcc-c++ make cmake ninja-build ...
```

| Option (Linux) | Option (Windows) | Effect |
| --- | --- | --- |
| `--deps` | `-Deps` | Only check dependencies |
| `--install-deps` | `-InstallDeps` | Install missing packages for you |
| `--clean` | `-Clean` | Clean before building |
| `--reconfigure` | `-Reconfigure` | Discard the CMake cache and configure again |
| `--debug` | `-DebugBuild` | Debug build |
| `--jobs N` | `-Jobs N` | Limit parallel compiles |
| `--arch '...'` | `-Arch '...'` | Set the CPU target (implies a reconfigure) |
| `--run [args]` | `-Run -GameArgs '...'` | Start the game after building |

It recognises the Debian, Fedora, Arch and SUSE families and their derivatives, plus macOS (Homebrew)
and FreeBSD. It never overwrites a CMake cache you have tuned unless you pass `--reconfigure`.

The result goes to `build/<os>-release/` (`build/<os>-debug/` for `--debug`), with `wolfarcade.pk3`
beside the binary. The game must be run with the `.pk3` next to it. Each platform builds into its
own directory, so a source tree shared between machines through a synced folder never mixes Linux
and Windows objects.

**Building for another machine?** The default `-march=native` targets the builder's own CPU, and the
binary can then fail on another machine with `Illegal instruction`. For a binary anyone else will
run, pass `--arch '-march=x86-64 -mtune=generic'`.

**Windows** builds use MinGW-w64 under [MSYS2](https://www.msys2.org/). If MSYS2 is missing, the
script says how to get it (`winget install --id MSYS2.MSYS2`). `build.bat -InstallDeps` installs
everything else. The script copies the DLLs the game needs into the build directory, so to install the
game elsewhere, copy that folder's `.exe`, `.pk3` and `.dll` files together.

### Game data

WolfArcade needs the data files from the original game, such as `VSWAP.WL6` and `GAMEMAPS.WL6`. The
build script reports whether it found any.

The tidy way is to give each game its own folder inside the data directory. Any folder name works,
and the folder can hold a whole copied install, extra files and all:

```
~/.local/share/wolfarcade/          (Linux)     %APPDATA%\WolfArcade\     (Windows)
    wolf3d_files/    VSWAP.WL6, GAMEMAPS.WL6, ...
    spear/           VSWAP.SOD, GAMEMAPS.SOD, ...
```

WolfArcade looks one folder deep there. Files placed loose in the data directory, or beside the
binary, are found too. Steam and GOG installs are found automatically. The free shareware episode
(`.WL1`) works as well. With several games installed, use Change Game on the main menu to switch,
or start with `--data wl6` (or `sod`, `sd2`, `sd3`, `wl1`, ...). The Spear mission packs
(`.SD2`, `.SD3`) need the Spear of Destiny data too, and can sit in a folder of their own.

### The manual way

```sh
cmake -S . -B build/linux-release -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/linux-release
```

You need CMake 3.6+, a C and C++ compiler, and the development packages for SDL2, SDL2_mixer and
SDL2_net. zlib, bzip2 and libjpeg are used from the system when present, and otherwise built from
the copies in `deps/`. The SDL submodules in `deps/` point at upstream ECWolf's servers and are empty
in this repository, so the system SDL libraries are required.
