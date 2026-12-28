# Handkerchief: porting plan

Goal: a native Linux version of Handkerchief, written in C++ with SDL3, that
plays like the original and loads the original data files. A handheld port may
follow, so nothing may depend on a desktop environment.

Traced facts live in [findings.md](findings.md). This file says what we do next
and how we know a step is finished. Tick items off as they are done.

## Rules

1. **The binary is the source of truth.** Every constant, rule and behaviour
   comes from `HDKWIN.exe` or its data files, with the address recorded in
   `findings.md` or next to the code. Footage only helps with orientation and
   spotting mistakes. Mark anything untraced as `UNVERIFIED`.
2. **No game data in git.** That covers the originals and anything extracted
   from them: sprites, sounds, decoded levels, screenshots, captures. Players
   supply their own copy. Ignore an output folder before generating into it.
3. **SDL3 is the only required runtime library** beyond the C and C++ standard
   libraries. No GTK, Qt, native dialogs or required X11/Wayland session.
4. **Match the original first.** Improvements come later and are optional.

## Architecture

| Layer | Responsibility | May use SDL |
|---|---|---|
| `platform` | Window, scaling, input devices, audio output, clock, file paths | Yes |
| `game` | Simulation, menus, drawing into the frame buffer, sound events | No |
| `formats` | Readers for BMP, WAV and `.HDK` | No |
| `tools` | Level viewer, data inspection, comparison helpers | Yes |

- `game` takes button states and produces one 640x480 8-bit image, a palette and
  a list of sound events per tick. It can therefore run without a display.
- The simulation runs at a fixed 25 ticks per second, whatever the display rate.
- The random number table and its index belong to the simulation state, so runs
  are repeatable.
- Drawing is done in software with a palette, so no particular GPU is needed.
- Every screen must be usable with a gamepad alone.
- Camera and HUD layout stay separate from game logic, for smaller screens later.

## Milestones

### 0. Baseline
- [x] Original runs under Wine from a separate copy (`reference/run-original.sh`)
- [x] Checksums of the original files (`docs/original-files.sha256`)
- [x] Screen layout, frame rate and `.HDK` record structure traced
- [x] First commit, containing no game data

### 1. Map the executable
- [x] Import `HDKWIN.exe` into its own Ghidra project, stored outside git
- [x] Main loop and the order of work within one tick
- [x] Class names, virtual tables and the object factory used by the level loader
- [x] Sprite drawing routines and transparency
- [x] Palette handling and fades
- [x] Table of sprite names and their source rectangles
- [x] Input: default keys and key configuration
- [x] Gamepad axis and button handling

**Done when** the path from level load to a drawn frame is documented by address.

### 2. Decode the data and build a level viewer
- [x] `ROCK` collision grid decoded for all 98 levels
- [x] Meaning of the `ROCK` cell values
- [x] `VISTA`, `STAGE`, `FRONT`
- [x] `GIMK`, `EXIT`, `ITEM`, `ENEMY`, `OUT`, `FLUG`
- [x] Save files (`User/*.HDK`): structure, switches and level state
- [x] Save files: `objects` records with live actors (done in milestone 5)
- [x] SDL3 viewer that draws and scrolls any level

**Done when** all 98 levels parse with no unexplained bytes, and level `a0`
drawn by the viewer matches the original.

### 3. Engine core
- [x] CMake project with the layers above; `game` builds without SDL
- [x] 640x480 8-bit frame buffer, palette, integer and fit-to-screen scaling
- [x] Fixed 25 Hz loop, keyboard and gamepad input, sound mixing
- [x] Runs from a text console through SDL's KMSDRM driver
- [x] Headless mode that replays recorded input and prints a state checksum

**Done when** the title screen and menu work on the desktop and from a console.

Checked: on X11, on a bare console in a virtual machine (KMSDRM, keyboard and a
virtual gamepad), and headless. Not checked: real gamepads, real console hardware.

Left for later milestones, on purpose:
- Continue and Network act as if cancelled until their screens exist.
- The font is drawn for this project, with the widths of MS Sans Serif, which cannot be shipped.

Run it with `build/hdk GAME_DIR`; `build/hdk --help` lists the options. On a bare
console the user must be allowed to read `/dev/input` (group `input`).

### 4. One playable level (`a0`)
This is the main risk check: can we match the original's movement and enemies?
- [x] Player movement, jumping, climbing, swimming and terrain collision
- [x] Weapons, projectiles, damage and effects
- [x] Ghosts and the squad: followers, bombs that turn enemies, borrowed weapons
- [x] One enemy type with its behaviour (pistol soldier; also the gunner and the bomber)
- [x] Title screen squad in place of the stand-in
- [x] Camera
- [x] HUD, items, level exit
- [x] Signs, speech balloons and the pause key
- [x] Opening scene of a new game
- [x] Compare player and camera positions tick by tick with the original
- [x] The same comparison for enemies and projectiles (those ported so far)

**Done when** `a0` can be completed, and a recorded input sequence gives the same
player positions as the original, or each difference is explained.

So far New Game opens `a0` with the player, the pistol soldiers, the gunner
and the bombers. The dead leave coins, doors and exits work, and levels remember
who died. `Master0` calls the ghosts, and up to five followers join the player.
After the player's death the game goes back to the logos. The title's squad runs and
fights. Everything else in the other levels came with milestone 5.

### 5. Full single-player game
- [x] All eleven soldiers, enemy squads and every way enemies behave
- [x] Vending machines
- [x] Vehicles: robots, jumpers, tanks, cars, aircraft, submarines, gun posts
- [x] Switches, traps, moving ground and water, falling rain
- [x] Airships, forts and the like (`CZeppelin`), billboards, small soldiers (`CChibi`) and
  the volunteers (`CZSuprier`, `CZChicken`, `CKeyMan0`)
- [x] Remaining special enemies (`CStepLR`, `CCntner1`) and the bosses
- [x] Remaining scenes, key holes, lamps, save boxes (their menu is part of the next line)
  and shops (the vending machines)
- [x] Level order, all menus, saving, loading and the ending (with the money box in `J0_A`).
  Choosing one's own keys belongs to milestone 6
- [x] Reading the original's save files (for comparisons only, not offered in the game)

**Done when** the game can be finished from New Game to the ending.

### 6. Finish and release
- [ ] Full playthroughs on keyboard and on gamepad, by a person
- [x] A screen to choose keys and buttons
- [x] Clear message when game data is missing or is a different version
- [x] Packaging without game data, plus build and install instructions
- [ ] Optional improvements, off by default

### Later
- Handheld port: choose the device, then settle memory, screen size and controls
- Network play, if wanted

## Risks

| Risk | Response |
|---|---|
| Movement or enemy behaviour differs subtly | Milestone 4 compares against the original early, on one level |
| Random numbers drift because one use is missed | Record every use of the table and compare its index each tick. Presenting a frame also moves the index |
| Behaviour depends on frame-skip or slow PCs | Traced: skipping only drops drawing, but fewer drawn frames change the random index |
| Sprites are too small on a handheld | Camera and HUD are kept separate from game logic |

## Open decisions

- **Network play:** needed or not? Assumed to be out of scope until decided.
- **Release:** personal or public? Public needs a licence for our code and a
  name that does not cause trademark problems.
- **Handheld:** which device? Deliberately postponed.

## Working routine

1. Pick the next unticked item.
2. Trace it in the binary and record the addresses in `findings.md`.
3. Implement it, citing those addresses.
4. Check it against the data files or the running original.
5. Check `git status` for game data, then commit and tick the item.
