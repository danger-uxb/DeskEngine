# DeskEngine

A new Windows program that plays *Indiana Jones and his Desktop Adventures* (LucasArts, 1996) on today's 64-bit Windows, from your own copy of the game. The original is a 16-bit Windows 3.1 program that Windows 10 and 11 can no longer run. DeskEngine is written from scratch in C++ with SDL2; it contains no code, pictures, sounds or text from the original game, and reads everything it needs from your copy each time it starts.

A Smaller Hammer app. **Version 1.0.1.** A user guide comes with it (`DeskEngine_UserGuide_v11.docx`, beside the program).

**You need your own copy of the original game.** DeskEngine uses its `DESKTOP.DAW` and `DESKADV.EXE` (and, for sound, its `.WAV` and `.MID` files). None of them are included here, and none ever will be.

DeskEngine is not affiliated with or endorsed by Lucasfilm, LucasArts or Disney. *Indiana Jones* is a trademark of Lucasfilm Ltd.

## Quick start

1. Download the Windows release zip and unzip it into a folder of its own.
2. Run `deskengine.exe`. It makes `game`, `saves`, `settings` and `screenshots` folders beside itself and asks for the game's files.
3. Click **Copy From...** and pick the folder your original game is in, then **Try Again**.

## What it does

- Reads your own copy of `DESKTOP.DAW`, the game's data file, completely: tiles, all 366 screens (zones), item lists, hotspots, scripts, puzzles and characters.
- Reads the 256-colour palette from your own copy of the original `DESKADV.EXE` each time it starts. The palette is never copied into this program.
- Draws any screen with its three tile layers in the original order: floor, objects, overhead.
- Generates complete worlds with a port of the original generator: the map layout, the goal, the puzzle chain, which screen goes where, and which item or character is placed at each spot. A given seed produces the same world as the original, screen for screen. That has been checked against the original program's own code; see *Testing*.
- Shows the world map as miniatures of the actual screens. Click any screen to open it full size, then walk the map screen by screen with the arrow keys.
- Lets you walk Indy round the world from the town, with a port of the original's movement code. He moves one tile per tick, slides round corners, walks off the edge onto the next screen, goes in and out of doors, and pushes and pulls the blocks that move. The view is the original's 9 by 9 tiles, following him.
- Runs every screen's scripts with a port of the original's script interpreter: things that happen when you arrive, step on a spot, bump into something or use an item, including the animated rides by boat, airship and tunnel.
- Talking to characters, picking items up, holding them in the inventory and using them on characters, locks and scenery. Trades and keys follow the original's rules, so a whole puzzle chain can be played from Dr. Brody's briefing to the final item.
- Teleporter pads: with the map in hand, step on an active pad and choose another pad on the map.
- Monsters, with a port of the original's monster code: each kind moves its own way (charging, wandering, closing in, standing guard, falling, circling), some throw spears or shoot, and they hurt Indy when they reach him.
- Weapons: take one in hand, strike with Space or the right mouse button. The whip reaches two squares, the machete and sword sweep the three squares in front, and the pistol, spear and bow shoot up to three squares. Health, with the original's meter, food and medicine, and losing when it runs out.
- Sound: the original's wave files from your game folder, mixed eight at a time as the original's WaveMix does, and its MIDI music through Windows. Sound and music can each be switched off.
- The win screen with the Indy Quotient score, and the lose screen. After a win you carry on in the same world, and Dr. Brody has something new to say.
- The map (M) with the original's hints for the screens you have visited.
- Save World and Open in the original's `.WLD` format: DeskEngine opens the original's saved worlds, and the original can open DeskEngine's.
- The original's settings file, `DESKADV.INI`, with the same keys: sound, music, difficulty, game speed, world size, games won, and the last goals and screens, which a new random world avoids, as in the original.
- The original's menus (File, Options, Help) and its Combat Difficulty, Game Speed and World Control dialogs, drawn in the window in the style of Windows 3.1, plus a View menu for the window. Replay Story starts the same world again from the beginning.
- Palette cycling: water, fire, lights and leaves shimmer as in the original, with the same colours turning at the same rate.
- Window sizes 1x to 4x of the original's 448 by 288 picture, full screen, and stretch to fit. Smooth Pixels rounds off the steps with Scale2x (Scale3x at 3x), the well-known pixel-art filters, keeping every edge sharp.

## Running it

DeskEngine is portable: everything it reads or writes stays in its own folder, each kind of file in its own subfolder. It writes nothing anywhere else.

```
DeskEngine\
  deskengine.exe, SDL2.dll, README.md, LICENSE    this package
  game\         DESKTOP.DAW, DESKADV.EXE, *.WAV, *.MID   your copy of the original game
  saves\        SAVEGAME.WLD and any other saved worlds
  settings\     DESKADV.INI
  screenshots\  F12 pictures (PNG)
```

The game files are not included and never will be. Copy them into `game\`:

| File | Where it comes from |
|---|---|
| `DESKTOP.DAW` | Your copy of the original game |
| `DESKADV.EXE` | Your copy of the original game (read for the palette and its text only, never run) |
| `*.WAV`, `*.MID` | Your copy of the original game's sound files (optional: without them the game is silent) |

The four folders are made the first time DeskEngine starts. If `DESKTOP.DAW` or `DESKADV.EXE` is missing, it says so and lists what goes where; **Copy From...** copies the files from your original game's folder for you. Then run `deskengine.exe` from anywhere. If `game\` has no `DESKTOP.DAW`, DeskEngine still looks next to itself and in the current folder, as before; or pass a folder on the command line: `deskengine.exe "D:\Games\IndyDesk"`.

DeskEngine opens straight into a new game, as the original does. To open on a particular world, add `--seed` and its number: `deskengine.exe --seed 1`.

The world map, the open-screen viewer and the zone browser below are development tools. They are behind a switch: start with `--dev` to open on the world map, with a Debug menu to reach them.

### Menus

Alt or F10 opens the menus (or click the menu bar); arrows move, Enter chooses, Esc closes. Menus and dialogs pause the game.

| Menu | Item | Key | What it does |
|---|---|---|---|
| File | New World | Ctrl+N | A new random world (asks first if a game is in progress) |
| | Replay Story | Ctrl+R | The same world again from the start (the original's question first) |
| | Load World... | Ctrl+L or Ctrl+O | Pick a `.WLD` from `saves\` |
| | Save World... | Ctrl+S | Name a `.WLD` in `saves\` (only when the original would allow it) |
| | Quick Save / Quick Load | F5 / F9 | `saves\QUICKSAVE.WLD` |
| | Open Saves Folder / Open Screenshots Folder | | In Explorer |
| | Exit | Ctrl+X | Asks "Leave Desktop Adventures?" |
| Options | Combat Difficulty... | Ctrl+C | Easy to Hard, 0 to 100 as the original stores it |
| | Game Speed... | Ctrl+G | Slow to Fast: a tick of 185 down to 96 ms (default 140) |
| | World Control... | Ctrl+W | Small, Medium or Large, for the next new world |
| | Sound On / Music On | Ctrl+E / Ctrl+M | Switch sound or music |
| | Sound Volume... | | The sound effects, off to full |
| | Continue Last Game | | Offer the last world at start-up (on by default) |
| | Correct Typos | | Mend the four typos the Macintosh version fixed, as speech is shown (on by default) |
| | Pause | P | Stop the game until P again |
| View | Window 1x to 4x | | The window as a whole multiple of 448 by 300 |
| | Full Screen | Alt+Enter | Fill the screen, keeping whole multiples (black borders) |
| | Smooth Pixels | | Scale2x / Scale3x on (default) or off |
| | Stretch to Fit | | Fill the window or screen exactly, keeping the shape (softer) |
| | Mini Map | | The small map of visited screens in the panel (on by default; the original had none) |
| | Panel Details | | The world number, screen role, map and zone numbers, Indy's position and event notes at the top of the panel (on by default; the original had none) |
| | Hotspots | H | Show the hotspot markers |
| Help | How to Play | F1 | Four short pages |
| | Developer Tools | | Adds the Debug menu (Win Now F7, Lose Now F8, Give the Map F11, World Map, Zone Browser) |
| | About DeskEngine... | Ctrl+A | Version and licence |

F12 saves a screenshot (PNG) of exactly what the window shows in `screenshots\`.

### World map (with `--dev`)

| Key | Action |
|---|---|
| Mouse over a screen | Show its details in the panel on the right |
| Click a screen | Open it full size |
| Enter | Back to the game in progress, or start one in the town |
| N | New world with a random seed (ends the game in progress) |
| S | Cycle the world size (small, medium, large) and regenerate the same seed (ends the game in progress) |
| Tab | Open the zone browser |
| F12 | Save a screenshot (BMP) in `screenshots\` |
| Esc | Back to the game in progress; with no game (a `--dev` start), asks before quitting |

Each square on the map is a miniature of the real screen, with the items the generator placed drawn in. The border colour shows the screen's role:

| Border | Role |
|---|---|
| Yellow | Town, where the hero starts (the outer yellow frame marks the start) |
| Green, numbered | Trade: give an item to a character, get another |
| Orange, numbered | Obstacle: use an item to get past, get another |
| White, numbered | Goal: the last step of the puzzle chain |
| Cyan | Find an item lying in the screen or in one of its rooms |
| Red | Blockade: needs an item to pass |
| Blue / light blue | Travel start / travel end (paired screens) |
| No border | Plain screen |

The numbers are the order the puzzles are solved in. With the mouse away from the map, the panel lists the whole puzzle chain: what each step needs and what it gives. With the mouse over a screen, it shows that screen's role, step, the item it needs, the item it gives and the character who trades there.

The world's number is the seed. The same seed and size always give the same world, the one the original would make on a fresh install. The original also avoids repeating recent goals, which it remembers in its settings file; DeskEngine doesn't keep that history yet.

### An open screen (with `--dev`)

| Key | Action |
|---|---|
| Arrow keys | Move to the neighbouring screen, if there is one |
| H | Show or hide hotspot markers (the number is the hotspot type) |
| 1 / 2 / 3 | Show or hide the floor / object / overhead layer |
| Esc, Backspace or right-click | Back to the world map |

The panel shows the same details as on the map, plus a small map with the open screen outlined in white.

### Play

The game starts at once (with `--dev`, press Enter on the world map). Indy starts in the town, on the tile where the original puts him.

| Key | Action |
|---|---|
| Arrow keys (or numpad 4 / 6 / 8 / 2) | Walk. Hold the key to keep walking |
| Hold the left mouse button in the play area | Walk towards the pointer, as in the original (the pointer shows the direction as an arrow, or a cross over Indy, and Indy turns to face it): pointing near Indy picks the nearest of the eight directions, pointing within 16 pixels of the view's edge walks that way, and pointing at Indy stops. Moving the mouse takes over from the keys |
| Home / Page Up / End / Page Down (or numpad 7 / 9 / 1 / 3) | Walk diagonally |
| Shift + a direction | Push a movable block ahead of you, or pull one along behind you |
| Space or Insert | Close a speech balloon; take the item that is blinking; otherwise strike with the weapon in hand |
| Enter | Close a speech balloon; take the item that is blinking |
| Click an item in the inventory | Pick it up (it follows the mouse). Click it again to put it back |
| Then click the hero or a tile next to him | Use the item there |
| Right-click | Put the held item back; with nothing held, strike with the weapon in hand |
| Mouse wheel, or the scroll bar beside the inventory | Scroll the inventory when it holds more than seven items: the arrows move one row (hold to repeat), a click on the bar above or below the thumb moves seven, and the thumb can be dragged |
| M | Open the map, when the Map is the first thing carried. Click a screen you have visited for a hint; M or Esc closes it |
| Ctrl+S / Ctrl+L | Save World / Load World (see *Menus*). Or drop any `.WLD` file on the window |
| F5 / F9 | Quick Save / Quick Load (`saves\QUICKSAVE.WLD`) |
| Ctrl+E / Ctrl+M | Sound on or off / music on or off (kept in the settings file) |
| P | Pause |
| H | Show or hide hotspot markers |
| 1 / 2 / 3 | Show or hide the floor / object / overhead layer |
| Esc | Put the held item back (with `--dev`, and nothing held: back to the world map) |

How it behaves, as in the original:

- **Speed.** One step per game tick, 140 ms at the original's default speed (Options, Game Speed). A quick tap still makes one step.
- **Standing still.** When you let go of the keys, Indy stays facing the way he was going. He strikes that way.
- **Obstacles.** Walking into something, Indy tries to step round it diagonally, choosing which side to try first at random, as the original does.
- **Screen edges.** Walking off the edge takes you to the neighbouring screen, unless the spot you would land on is blocked or there is no screen there. Rooms have no edges.
- **Screen changes.** Walking off an edge scrolls the old screen out and the new one in, 18 steps of 16 pixels 50 ms apart. Doors, rides and opening a saved world black the view out ring by ring from the outside and open the new screen from the centre, one step a game tick. A new world closes the old picture the same way first. The game waits while they play, as the original's does.
- **Doors.** Step onto a door to go in. You arrive on the room's way out; step off it and back on to leave. You come out where you went in. Items placed in a room are drawn in the first time you enter it.
- **Items.** Walking into an item shows it blinking where it lies; press Space (or click) to take it. Items hidden under a movable block show once the block is moved off.
- **Talking.** Walk into a friendly character to talk. Dr. Brody, at his desk in the town, gives the briefing and the first item. A trader says what he wants and what he offers, then thanks you once you give it.
- **Using items.** Hold an item and click the tile next to Indy where it should go: a character for a trade, a lock or a gate, a rock to move, a boatman to pay. Some items do something used on Indy himself. Anything the original rejects gets "nothing happens".
- **Scripts.** Each screen's own scripts run as in the original: when you arrive, step on a spot, bump into something or use an item. They say things, move tiles about, play out short animations, hand over items, open the way on, and end the game when the last item is found.
- **Boats, airships and tunnels.** These are scripted now: use the right item, or do what the screen asks, and the ride plays out and takes you to the paired screen.
- **Teleporter pads.** A pad usually has to be switched on first, by the screen's own puzzle. Step on an active pad while holding the map, and the map opens: the screens you have visited that have an active pad are marked PAD. Click one to go there. Any other click, Esc or Space closes the map. Without the map the pad does nothing, as in the original.
- **Monsters.** They appear when you enter their screen and move every other tick, each kind in its own way. Snakes, scorpions and spiders bite when they reach Indy; bandits, Nazis and warriors also shoot or throw from up to three squares away when he is in line with them. Walking into a monster hurts Indy, armed or not. Some screens' puzzles need a monster dead first (Xibo won't trade until the warrior sitting in his place is beaten).
- **Weapons.** Pick one up like any item, then use it on Indy (click it in the inventory, then click Indy) to take it in hand. It shows under WEAPON in the panel. Press Space, Insert or the right mouse button to strike the way Indy faces; a diagonal facing strikes up or down. He won't swing at the screen's edge. The whip reaches two squares, the machete and the Aztec sword sweep the three squares in front, and the pistol, spear and bow shoot up to three squares, stopped by anything in the way. A strike also counts as using the weapon on the square it reaches, so screens that react to a weapon do.
- **Health.** The disc under HEALTH is green while Indy is fresh. Damage eats into it as a yellow slice; when that goes all the way round the disc turns yellow and the next slice is red; then red with black. The First Aid Kit, Yerba Buena and Bananas heal Indy when used on him (most, middling, least); at full health they are kept. Tequila hurts him. Damage is halved at the original's default difficulty.
- **Losing.** When the last disc is gone the game is lost: the TRY AGAIN picture appears and the defeat music plays. Nothing else happens until you choose New World or Replay Story from the File menu, as in the original.
- **Winning.** When the last puzzle is solved, the YOU WIN picture appears (the original draws its wipe all at once here), the victory music plays and your score, the Indy Quotient, appears in the IQ box. It is up to 300 for time (best when the playing time suits the size of the world) plus up to 400 for difficulty, at most 1000. The games-won count goes up by one (to at most 11). After about seven seconds a click on the picture puts you back where you were, to carry on. Dr. Brody then says "Well done, Indy!".
- **The map.** With the Map first in your inventory, press M. Clicking a screen you have visited shows the original's hint for it ("requires a tool...", "find a weapon...", "...solved!"); clicking a screen with nothing to say, or one you haven't visited, closes the map. On a teleporter pad the same map opens to choose a pad.
- **Sounds.** Every sound the original makes, when it makes it: a script's sound with the script's animation, the others as they happen (hurt, a door, pushing a block, a weapon, a monster killed, "no"). Music: a flourish as a game starts or opens, victory, defeat. Each wave plays on one of eight channels, as in the original; the original's fifth tune (EERIE) is never named in the game's data, so it is silent here too.
- **Saving and opening.** Ctrl+S saves when the original would (not on the map, during a scene or after the game has ended). Opening a world plays the flourish and walks Indy back into the screen he was on, which runs that screen's arrival scripts as the original does. The original's habit of turning the playing time around on every open (its file stores start time minus now) is kept, as it affects the score in the same way.

The two icons at the top right of the panel, a speaker and a note, show sound and music: grey when on, crossed out in red when off (Ctrl+E and Ctrl+M). They show on the world map too.

The panel shows the screen's role, where you are on the map and the screen, the last thing that happened, and the inventory. At the bottom, the small map shows the screens you have visited, with Indy's health and the weapon in hand beside it.

### Settings and history

DeskEngine keeps the original's settings file, `DESKADV.INI`, in `settings\`, written exactly as the original writes it. (v0.6 kept it in `%APPDATA%\SmallerHammer\DeskEngine`; the first run of fix1 copies it from there, once. That old folder can then be deleted.)

- `[OPTIONS]`: `PlaySound`, `PlayMusic`, `Count` (games won, up to 11; at 10 the extra goal can turn up), `Difficulty` (0 to 100, default 50), `GameSpeed` (tick in ms, 96 to 185, default 140) and `WorldSize` (1 to 3, default 2), set by the Options dialogs as the original sets them.
- `[DeskEngine]`: DeskEngine's own settings, `Scale` (1 to 4), `Fullscreen`, `Smooth`, `Stretch`, `WindowX` / `WindowY`, `SoundVolume` (0 to 100), `Continue` (1 or 0), `SoundWarning` (0 after Don't Ask), `MiniMap`, `PanelDetails`, `CorrectTypos` and `DevTools` (1 or 0). The original ignores this section.
- `[GameData]`: `Wyoming0` holds the last ten goal puzzles and `Hawaii0`, `Hawaii1`, ... the screens of the last world, in the original's scrambled form. A new random world (N, or the one shown at start) avoids them, so it builds the world the original would build with the same history, then writes the lists back. A world asked for by number (`--seed`, or S on the `--dev` world map) ignores the history, so a number always gives the same world.

### Test keys

**Help > Developer Tools**, or starting with `--test-keys`, adds three keys for trying the end of a game quickly: F7 wins now and F8 loses now (as the game's own win and lose instructions do), F11 puts the Map first in the inventory.

### Zone browser (with `--dev`)

Every zone in the data file, as stored, before any world is generated.

| Key | Action |
|---|---|
| Left / Right | Previous / next zone |
| Up / Down | Jump 10 zones |
| H, 1 / 2 / 3 | Hotspots and layers, as above |
| Tab or Esc | Back to the world map |

The panel shows the zone's item lists as tiles: what it can demand (amber), what it can hand out (green) and the characters who can appear in it (blue).

## Building from source

The program is C++17 using CMake and SDL2.

**Windows (MSYS2 UCRT64 shell):**

```
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-SDL2
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

**Linux:** install `libsdl2-dev`, then run the same two `cmake` commands.

**Cross-compiling from Linux to Windows:** use `cmake/mingw-w64.cmake` as the toolchain file and point `SDL2_MINGW_ROOT` at the `x86_64-w64-mingw32` folder of the SDL2 MinGW development package.

## Testing

`layout_dump` prints generated maps as text: `layout_dump <seed> <size 1-3> <count>`.

The tests run the original program's own generator, unmodified, inside the Unicorn CPU emulator. They are for development only and are not needed to build or play. Nothing from the original is in this repository: the tests read memory dumps you export from your own copy with Ghidra. `tests/win16emu.py` hosts 16-bit Windows code; `tests/orig_engine.py` loads `DESKTOP.DAW` with the original's loaders and calls its generator. The tests need memory dumps of the original program, exported with `tests/ghidra/ExportMem.java`.

| Script | Compares |
|---|---|
| `tests/compare_layout.py` | The map layout and random-number state after part 1 and 2 of generation (uses `tests/wg_capi.cpp`) |
| `tests/compare_world.py` | Every world cell: zone, role, puzzle step, items and character (uses `tests/wf_capi.cpp`) |
| `tests/compare_hotspots.py` | Which item or character the generator placed at every hotspot |
| `tests/compare_tiles.py` | Every tile of every screen in the world, with the placed items drawn in |
| `tests/compare_original.py` | The layout stages one at a time (milestone 1) |
| `tests/compare_move.py` | The movement routines on every cell of every zone: edges, hotspot lookup, sliding round obstacles, walking frames, camera (uses `tests/mv_capi.cpp`) |
| `tests/walk_test.py` | Random walks through many worlds with the port, answering speech, taking items, trying items and (with a weapon in hand in half the worlds) striking at random, checking that the hero always stands on a valid screen with a frame to draw, health stays in range and every monster stays on its screen |
| `tests/compare_monsters.py` | Monsters, health and the hero's strike: for every screen with monsters, both sides get the same tiles, monsters, hero, health and random state; then the set-up, a run of monster ticks with the hero moving about, and strikes with random weapons. Every tile, every field of every monster, health, the lost flag, the random state and every sound asked for must match after each call. Also the health routine on its own over every level, damage, difficulty and amount (uses `tests/mo_capi.cpp`) |
| `tests/compare_script.py` | The script interpreter: every action of every screen of a world, run in the original and the port from the same state with events built to meet its conditions; compares the tiles, hotspots, counters, monsters, hero, inventory calls and game state afterwards (uses `tests/sc_capi.cpp`) |
| `tests/compare_m6.py` | Milestone 6 against the original: the generator reading and writing the INI history (worlds, par and every INI line), the score, the map's hints (every string the original loads for every visited screen), and the end of a game (won flag, games won and the INI write, the score drawn, state, the zone shown, the music) (uses `tests/m6_capi.cpp`) |
| `tests/compare_save.py` | Saved worlds: the port plays a world and saves it; the original opens it and saves it again, and so does the port; then both do the same again with the original's file. The files must match byte for byte (uses `tests/orig_save.py`, which runs the original's Save World and Open in the emulator) |
| `tests/scenario.cpp` | Plays a world's puzzle chain through the port's game code: Brody, then each step's talk, use and pick-up, printing what is said and checking each reward arrives; it fights a monster that blocks a door. A smoke test, with a simple solver that can't do every screen's own puzzle |

Results at v0.2:

- 4,500 layouts, seeds 0 to 1,499 in all three sizes: all identical.
- 6,000 complete worlds, seeds 0 to 1,999 in all three sizes: 5,989 identical, and 11 seeds that the original rejects are rejected here too.
- Hotspot placements for 899 worlds and every tile of 600 worlds: all identical.

Results at v0.3:

- Movement routines, every cell of all 366 zones (plus the cells just outside them) in all 8 directions: 121,011 edge tests, 96,471 hotspot lookups, 3,087,072 slide decisions, 972 walking frames (every character) and 405 camera positions, all identical to the original.
- Random walks: 300 worlds, 6,000,000 ticks, no tick left the hero off a valid screen.
- The generator tests above, rerun after the loader change below: all identical, with the same totals.

Results at v0.4:

- Script interpreter, five worlds (seeds 1, 2, 3, 77 and 6303), every action of every screen, 11,300 cases each, about 6,800 of them running instructions: all identical to the original.
- The puzzle chain the original builds (its list in memory) matches the port's for the four worlds checked.
- Every travel screen in 600 worlds (553 rides): using the item and doing what the screen asks plays the ride and arrives on the paired screen.
- Random walks: 300 worlds, 6,000,000 ticks, no invariant failures. Movement comparison and the generator tests rerun: all identical.
- Puzzle chains played through: world 1 from Brody's briefing to the Snake Pendant and the win. Over 180 worlds the simple solver used by the test gets stuck mostly on screens with their own puzzles (which it doesn't try to solve) and on screens that need a monster defeated (milestone 5); none of the failures checked was a fault in the engine.

Results at v0.5:

- Monsters, health and strikes against the original's own routines (`compare_monsters.py`), every screen with monsters, in four worlds: seeds 1 and 2 with 3 cases per screen of 30 ticks (about 38,000 calls compared each), seeds 3 and 77 with 5 cases of 50 ticks (about 103,000 calls each). About 283,000 calls in all, every one identical: every tile, every monster field, health, the random state and every sound. Over the four worlds the monsters moved 15,563 times, hurt the hero on 8,800 ticks and ran him out of health 118 times; strikes with every weapon killed 1,269 monsters.
- Health on its own: 21,420 combinations of level, damage, difficulty and amount: all identical.
- Script interpreter rerun after the changes (seed 1): 5,650 cases, all identical.
- Random walks: 300 worlds, 6,000,000 ticks, half of them armed and striking at random: no invariant failures (hero on a valid screen, health in range, monsters on their screens).
- Puzzle chains played through, 180 worlds: the same 15 wins as at v0.4, none lost. 122 of the worlds had a monster blocking a door the solver needed, which it now fights past. World 1 wins after killing the bandit that guards the door into the last screens.
- Xibo's screen (Puzzle13, world 14): killing the warrior sitting in Xibo's place runs the screen's script, Xibo appears and offers his trade.
- Every travel screen in 600 worlds (553 rides) and the teleporter rerun: as at v0.4. Movement comparison rerun: all identical, the same totals as at v0.3.

## Version history

Version 1.0.1 fixes Esc on the world map, which quit DeskEngine at once without asking. The world map (Debug > World Map, or Esc in the game with `--dev`) now leaves the game waiting: Esc or Enter goes back to it, and only with no game in progress does Esc offer to quit, with the usual question. Opening the world map no longer throws the game away; N and S there, which build another world, still do.

Version 1.0 is v0.7 fix11 renamed for release, with three changes for publishing: the hidden joke's line is now read from your own `DESKADV.EXE` like the game's other text (it was written into the source), the fallback messages used when that text can't be read are DeskEngine's own words, and the About box says DeskEngine is not affiliated with the game's owners.

Changes in v0.7 fix11:

- **Options > Correct Typos** (a tick, on by default): the four typos in the Windows `DESKTOP.DAW` that the Macintosh version fixed are mended as the speech balloon is drawn: "undergroud chamber", "particluarly", "bothhave" and "gurantee" (list from The Cutting Room Floor). Three are in puzzle texts (puzzles 50, 111 and 133), one in a screen's script. The data file and the game's logic are untouched; untick it to see them as the original showed them.

Changes in v0.7 fix10:

- **The original's hidden joke** (documented on The Cutting Room Floor): use the Bananas on Indy while he stands just left of the fire in the wooden hut, zone 113, and he says "Ugh. Too much fruit!" with the rude noise the original keeps inside DESKADV.EXE as WAVE resource 102. Ported from 1018:3fc7: Bananas (tile 0x46D), Indy at 3,4, the zone the original's check names (index 0x71 = 113; TCRF calls it room 0x80). As in the original it only happens when he can eat them (not at full health), and the bananas are then eaten as usual. The sound is read from your own DESKADV.EXE like the cursors; DeskEngine plays it only with Sound on.

Changes in v0.7 fix9:

- **The inventory rebuilt like the original's list**: seven rows (five before) and a Windows 3.1 scroll bar beside it, with arrow buttons that repeat while held, a page step on the bar, and a thumb to drag. The scroll bar is always there, as in the original; the thumb shows when there is more than fits. The mouse wheel still scrolls. An item just taken scrolls into view. The "+n ABOVE / BELOW" counts are gone, which fixes them overlapping the HEALTH and WEAPON headings.
- The panel's top lines now keep fixed places so the inventory never moves: the map, zone and Indy's position share one line, and an item named in a note is drawn at its left.

Changes in v0.7 fix8:

- **View > Panel Details** (a tick, on by default): off hides the world number, the screen's role, the map and zone numbers, Indy's position and the running notes of what just happened (none of them in the original). DeskEngine's own notes (WORLD SAVED, QUICK LOADED and so on) and the end-of-game instructions still show, until the next thing happens. With Mini Map also off, the panel holds what the original's did: the inventory, health and the weapon.

Changes in v0.7 fix7:

- **Help > Developer Tools** (a tick, kept in the settings file) adds a Debug menu with Win Now (F7), Lose Now (F8), Give the Map (F11), World Map and Zone Browser, and turns on those keys, without starting with `--dev` or `--test-keys`. DeskEngine still opens on the title and the game; only `--dev` opens on the world map, and only then does Esc in the game go back to it.
- **View > Mini Map** (a tick, on by default): the panel's small map of the screens visited, which the original never had, can be turned off.

Changes in v0.7 fix6 (conveniences, none of them in the original):

- **Continue Last Game** (Options menu, on by default): leaving DeskEngine saves the world being played to `saves\AUTOSAVE.WLD`, and the next start offers it after the title. A finished game (won or lost) isn't kept for this; leaving during a scene or with the map open keeps the previous one.
- **Quick Save (F5) and Quick Load (F9)** to `saves\QUICKSAVE.WLD`, also in the File menu. Quick Save works when Save World would.
- **Open Saves Folder** and **Open Screenshots Folder** in the File menu.
- **Sound Volume...** in the Options menu: the sound effects from off to full (the music plays through Windows' MIDI player at its own volume).
- **The window opens where it was last**, if that place is still on a screen.
- **F12 screenshots are PNG files.** (Written with Sean Barrett's public-domain `stb_image_write.h`.)
- **A warning at start-up when there are no sound files** in the game folder, with **Don't Ask** to stop it.
- The `--test-keys` win key moved from F9 to F7, as F9 is now Quick Load.

Changes in v0.7 fix5:

- The setup box's **Open Game Folder** button is now **Open Folder**: Windows gives each button the same width and the longer label didn't fit. Its text is wrapped over shorter lines.

Changes in v0.7 fix4:

- **Folders made at start-up.** `game\`, `saves\`, `settings\` and `screenshots\` are made beside the program every time it starts, if missing.
- **A setup box when the game's files are missing.** It lists the files needed and the exact folder they go in, says which are missing, and offers **Copy From...** (pick the folder your original game is in; DeskEngine finds DESKTOP.DAW, DESKADV.EXE and the .WAV and .MID files there or up to three folders below, and copies them into `game\` without replacing any already there), **Open Folder** (opens `game\` in Explorer), **Try Again** and **Quit**.

Changes in v0.7 fix3:

- **The original's mouse cursors**, read from your own `DESKADV.EXE` each time it starts (as the palette is): an arrow for the way Indy would walk, a cross over Indy, a hand while an item is on show, and no cursor while walking by keys, holding an item or during a screen change (1018:6668). They grow with the picture, up to 3x.
- **Indy turns to face the pointer** as the mouse moves over the play area, as in the original (1018:699c writes the facing; 1018:68f0 redraws him). His strike goes that way too.
- **The opening theme stops when Indy goes indoors.** This is DeskEngine's own choice, not the original's: outdoors the theme still plays to the end.

Changes in v0.7 fix2:

- **The title picture at start-up** (the data file's start-up image, shown as the original's doc state 7 sub-state 1), with THEME.MID played to the end and the "Loading Game Data..." box, then the new world's closing wipe over it. The flourish the original asks for at that moment doesn't interrupt its theme, so DeskEngine doesn't play it there either.
- User guide v2: mouse walking and the opening.

Changes in v0.7 fix1 (from the side-by-side playtest):

- **Mouse walking**, a port of the original's mouse handler (1018:699c).
- **The edge scroll** (1018:47b8) and **the door wipe** (1018:0000), which v0.7 jumped over.

Results at v0.7 fix1:

- Mouse direction against the original's 1018:699c in the emulator (`compare_m6.py mouse`): 50,000 random mouse moves over random hero and camera places and play-area positions, with and without the button: direction and button flag identical every time (25,843 straight, 17,379 diagonal, 1,124 standing still, 5,654 outside the view passed on).
- Each step of the scroll and the wipe checked on screen (`DESKENGINE_FX=<step>` with `--shot`): the incoming screen is drawn with Indy hidden during the scroll, as the original does.
- Rerun after the change: generator, script interpreter, monsters and health, random walks, world 1 to the win, the end of a game (80 cases), hints (720 clicks), palette, and saved worlds (10 games, both ways): all identical, no failures.

Results at v0.7:

- Palette cycling against the original's routine (1018:8e40), `compare_m6.py palette`: the colours after 43 different numbers of calls, all identical (indices 160 to 167, 224 to 228 and 229 to 237 every call; 238 to 243 and 244/245 every second call). In the running game the water, fire and leaf tiles that use those colours change every tick outside the map, as in the original.
- The Scale2x, Scale3x and 4x filters against a reference implementation of the published rules: every pixel identical.
- Every menu and dialog drawn and checked on screen at 2x (`--shot` with `DESKENGINE_MENU` and `DESKENGINE_DIALOG`), and the 3x smoothed picture.
- The game code is unchanged since v0.6. Rerun: generator (seeds 0 to 9, all sizes) identical; script interpreter (seed 1) 2,825 cases identical; health 21,420 identical; monsters (seed 1) 4,401 calls identical; random walks 30 worlds, 150,000 ticks, no invariant failures; world 1 played through to the win.

Not compared: the original's dialogs themselves are Windows controls, so DeskEngine's are drawn to match their content (labels, ranges and stored values from the original's dialog code: 1018:924e difficulty, 1018:9388 speed), not their exact pixels. The About box is DeskEngine's own; the original's credits are not copied.

Results at v0.6:

- INI history and world generation (`compare_m6.py history`): 300 worlds in all three sizes, built by the original and the port from random goal and screen histories in the INI. 297 identical, cell for cell, with the same par and random state; 3 that the original rejects are rejected here too. The 896 INI lines both wrote afterwards are identical.
- Score: 30,000 cases of par, playing time (including negative times) and difficulty logs: all identical.
- Map hints: 3,795 clicks on visited screens of 100 worlds with random used and solved flags: the original and the port load and append the same strings every time. The original showed a balloon with no text in none of them.
- End of a game (`compare_m6.py end`): 399 cases (191 won, 208 lost) run through the original's game timer: won flag, games won, the `Count` written to the INI, the score and where it is drawn, state, saved screen and position, the screen shown (YouWin or TryAgain), the 11 steps of the scroll, the music: all identical.
- Saved worlds (`compare_save.py`): 60 games played at random for 6,000 ticks each, saved by the port, then opened and saved again by both the original and the port, twice over: every file identical, 5.9 MB compared.
- Rerun after the changes: generator (seeds 0 to 9, all sizes) identical; monsters, health and strikes (seed 1, 3 cases of 30 ticks: 38,022 calls) identical; script interpreter (seeds 1 and 77): 11,300 cases identical; random walks: 300 worlds, 6,000,000 ticks, no invariant failures; movement routines: the same totals as at v0.3, all identical; puzzle chains: 180 worlds, the same 15 wins, none lost.
- World 1 played through to the end from a saved world: the pendant, the victory music, the YOU WIN picture with the score, then back in the game by a click after 51 ticks (not before); Dr. Brody then says "Well done, Indy!".

Changes in v0.6 fix1:

- **Portable.** Game files in `game\`, saved worlds in `saves\`, the settings file in `settings\` and screenshots in `screenshots\`, all beside `deskengine.exe`. Nothing is written to `%APPDATA%` any more.
- **Sound and music icons** in the panel's top right, crossed out in red when switched off.

Corrections in v0.6:

- **Sounds the port didn't ask for**: pushing or pulling a block (PUSH), the "no" sound for walking out of a room or off the map where there is nothing, using an item where nothing happens or out of reach, and SCHWING when the teleporter's map opens. They are in the original's movement and use-item code; v0.5 missed them.

Corrections in v0.5:

- **Facing.** Since v0.3 Indy turned to face the player whenever he stopped. The original never resets the direction he faces: only walking (or the mouse) changes it, and the standing frame and the strike both use it. DeskEngine now keeps it.
- **Letting go of a key** now ends the walking state at once, as the original's key-up handler does, so Space strikes straight after a step.
- **Food at full health** is kept now, with the "no" sound. v0.4 used it up.
- **Monsters block the way.** Until v0.5 monsters weren't on the screen at all, so a few doors that a monster guards could be walked through.

A correction found in v0.3: the original's hotspot reader doesn't load hotspots exactly as stored. The four kinds of slot the generator fills (puzzle item, trading character, weapon, map) start switched off. Three other kinds (door out, optional pick-up, teleporter) get no argument, whatever is stored; the shipped file stores none for them anyway. DeskEngine now loads hotspots the same way. Without this, empty item spots would have blocked the hero like invisible walls.

A correction to v0.1: its layout had a bug. Before growing the map, the original turns all four centre squares into road, and the town then takes one of them. v0.1 placed only the town. Its stage-by-stage test didn't catch this, because the test's setup repeated the same mistake. The v0.2 tests run the original generator from the start, so they cover the setup too.

## Files

| Path | Purpose |
|---|---|
| `src/daw.*` | Data file loader |
| `src/palette.*` | Palette reader for the original executable, and palette cycling (a port of the original) |
| `src/worldgen*` | World layout generator, a port of the original (parts 1 and 2) |
| `src/worldfill.*` | Fills the layout with screens, puzzles and items, a port of the original (part 3) |
| `src/play.h`, `src/play.cpp` | Playing: movement, edges, doors, travel, pushing blocks, camera, talking, items, inventory, teleporters, a port of the original |
| `src/play_script.cpp` | The script interpreter: conditions and instructions, a port of the original |
| `src/play_combat.cpp` | Monsters, weapons, the hero's strike and health, a port of the original |
| `src/savegame.*` | Saved worlds in the original's `.WLD` format, a port of its Save World and Open |
| `src/ini.*` | The settings file and the original's encoding of its history lists |
| `src/audio.*` | Sound: the waves through a small mixer, the music through Windows' MCI |
| `src/font5x7.h` | Small bitmap font for the viewer's panel |
| `src/pixelscale.*` | Scale2x / Scale3x pixel-art filters for the window |
| `src/third_party/stb_image_write.h` | PNG writer for screenshots, by Sean Barrett (public domain or MIT, as the file says) |
| `src/main.cpp` | The window: play view, menus, dialogs, scaling, and the `--dev` viewers |
| `tools/layout_dump.cpp` | Text dump of generated maps |
| `tests/` | Comparison harness against the original code |
| `cmake/mingw-w64.cmake` | Toolchain file for cross-compiling to Windows |

## Licence

MIT. See [LICENSE](LICENSE). This program contains no code or data from the original game. `src/third_party/stb_image_write.h` is Sean Barrett's, public domain or MIT at your choice. The Windows release includes `SDL2.dll` from SDL 2.30, under the zlib licence (`README-SDL.txt`).

*Indiana Jones and his Desktop Adventures* and its data remain the property of their owners. DeskEngine is not affiliated with or endorsed by Lucasfilm, LucasArts or Disney.

© 2026 Smaller Hammer · MIT Licence
