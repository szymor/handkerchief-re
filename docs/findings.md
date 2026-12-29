# Handkerchief: findings

The binary is the source of truth. Footage in `reference/` only helps with
orientation and spotting mistakes. Every fact here cites an address or data
file. Anything else belongs under "Not yet traced".

The original game data is not in this repository. Supply your own copy as
`Handkerchief FULL/` (git-ignored) and check it from the repository root with
`sha256sum -c docs/original-files.sha256`. Captures in `reference/` are ignored too.

Binary: `Handkerchief FULL/HDKWIN/HDKWIN.exe`, image base `0x400000`
SHA-256: `da76ca668b49d0754379416a6f4eb324eb1126b4cb079bfb4d93f4e2dbcdc08d`

## Traced in the binary

### Display
| Fact | Evidence |
|---|---|
| Full-screen mode is 640x480 | `SetDisplayMode` arguments at `0x40d66d` |
| Default depth is 8 bpp; also the fallback if another depth fails | `0x40d267`, `0x40d67f` |
| Windowed mode draws to a 640x480 off-screen surface | `0x40d73a` |
| Playfield is x 0..640, y 32..352 (640x320) | rectangle built at `0x452189` |
| HUD panel starts at y 352 and is 640x128 | `0x434813` |

### Timing
| Fact | Evidence |
|---|---|
| Target rate is 25 frames per second | `0x19` passed to the limiter constructor (`0x421dcc`) at `0x421f94` and `0x453b80`, its only two callers |
| Frame period is `1000 / rate` ms (40 ms), measured with `GetTickCount` | `0x421e7f` |
| Limiter busy-waits, then adapts a frame-skip factor when running late | `0x421ec3` |
| Only the network game lowers the target to 18 when it stays behind | `0x452e6a` |

### Random numbers
A 256-byte table at `0x47b148` holds each value 0..255 once. A one-byte index
is incremented before each read, and the result is sign-extended (`0x40f512`).
The index is changed elsewhere too (`0x40daa1`), so matching the original
means matching every consumer.

### Program flow
| Step | Address |
|---|---|
| Start-up: window, bitmaps, sprite tables | `0x451629` |
| Outer loop: title, menu, game | `0x451399` |
| Single-player loop | `0x455081` |
| One frame | `0x454908` |
| Network game: loop and frame, see [Network game](#network-game) | `0x45353a`, `0x452e6a` |

Each pass of the loop does this:

1. Handle window messages (`0x40e9f9`).
2. Wait for the 25 fps limiter (`0x421ec3`).
3. Read input (`0x414c2a`), then update the world (`0x424c01`) and HUD. When
   running late this repeats, once per skipped frame, with input read each time.
   **Frame-skip drops drawing, never simulation.**
4. Move the camera (`0x411c60`), clamped to the level bounds.
5. Draw the world (`0x424af8`), then the HUD.
6. Present (`0x40da89`). This also adds an increasing counter to the random
   index, so presenting a frame changes later random numbers. Skipped frames do
   not do this, so exact replay depends on how many frames were drawn.

Drawing is painter's order, back to front: sky, `VISTA`, `STAGE`, objects,
`FRONT` (`0x42309e`). Details are under [Drawing a level](#drawing-a-level).

### Classes and objects
- 151 classes have a `{name, object size}` record; see [class-map.md](class-map.md).
- Files store class names. The factory at `0x40a2da` looks the name up, creates
  the object and calls its loader.
- Game objects form a tree. In the `CGame` table (`0x46e100`) the slots are:
  +0x08 class record, +0x0c load/save, +0x10 load/save state, +0x14 draw,
  +0x18 update, +0x1c hit test, +0x28 message, +0x2c bounds.

### Sprites
- Tile rectangles are `{x, y, w, h}` as 16-bit values, one table per sheet,
  set up from `0x451968`. Entry 0 can be a 640x480 placeholder. All other
  entries fit inside their bitmaps.
- A tile number holds the index in bits 0-14, transparency in bit 15 and the
  sheet in bits 26-29 (`0x408c75`).
- Sheets 0-10: SYS00, MPE00, MAPa0, MAPb0, EFF00, CHRa0, CHRb0, CHRc0, CHRd0,
  CHRd0 again but mirrored when loaded (flag 0x10 at `0x4518b8`), CON00.
- A frame is a zero-terminated list of `{tile, dx, dy}` (`0x40953c`).
- An animation is a list of `{frame, duration}`. 184 named ones are listed at
  `0x47c81c`. All 717 tile references in them are valid.

### Input
Defaults are at `0x47b548`, restored by `0x414d49`. Labels come from the
original's Key Configuration dialog (resource 1492).

| Action | Key | Input bit |
|---|---|---|
| Move Up / Down / Left / Right | Arrow keys | 0-3 |
| Switch & Rotation | Z | 4 |
| Shoot & Bomb | X | 5 |
| Turncoat Bomb | C | 6 |
| Jump | A | 7 |
| Crouch | S | 8 |

"Move Up to Jump" and "Move Down to Crouch" are both on by default. Bits 14-27
latch a new press of bits 0-13. A latch stays set until the key is released
(`0x414c2a`) or the game clears all latches (`0x414ce6`).

- The dialog (`0x415242`) has a column for the keyboard (names at `0x47b5b8`) and one for the
  joystick (`0x47b798`), and both options (configuration +0x94 and +0x98, used in `0x41f2e5`).
  It allows the same key twice. Reset restores all of it (`0x414d49`).
- With "Move Down to Crouch" off, only the crouch key changes the posture. With "Move Up to Jump"
  off, up still climbs and enters.
- Menus never use the chosen keys (`0x4114f9`): Enter, Space, Shift, Ctrl, Z, X and C all
  confirm (`0x411690`).
- The original keeps the choice in each saved game (`0x414d79`). The port has one file for it,
  `controls.cfg` beside its saved games, and ignores the choice in the original's.
- The port's window (`src/game/controls.cpp`) stands in the title menu where the original has
  Network, and opens with F3 during play. A key that is taken changes places, so that no action
  is ever without one. The left stick always acts as the direction pad.

### Palette
Slot settings are written in `0x451629`; palettes load in `0x40f779`, pixels in
`0x40e294`. The 256 entries are divided like this:

| Entries | Source | Pixel change on load |
|---|---|---|
| all | `HdkSYS00` palette, loaded first | none |
| 0x0b-0xd7 | Gameplay sheets. Their own palettes are ignored | none |
| 0xd7-0xe5 | HUD (`HdkCON00`, ignored palette) or title logo (`HdkTITLE`, own palette) | HUD none; title index 1-15 becomes 0xd7-0xe5 |
| 0xe6-0xf5 | Current sky or start-up logo | 16-colour sky index 0-15 becomes 0xe6-0xf5 |

Start-up logos and the special sky 4 (world J) use the title's rule instead: index 0 stays
0 (transparent) and index 1-15 becomes 0xe6-0xf4.

Check: rebuilding the title palette from `HdkSYS00`, `HdkTITLE` and `HdkSKY00`
accounts for every pixel of the captured title screen.

**Fades and flashes** never touch pixels, only palette entries. Each present
(`0x40faf2`) does this per slot:

1. Add a signed red, green and blue offset to the base colours and clamp to 0-255.
2. Optionally invert, fold bright values (`v > 127` becomes `255 - v`), rotate
   colours, make grey (average), or swap red and blue, in that order.

While the window is in a menu or paused state, entries 10-245 are shown at one
third brightness instead.

- In-game effects are timers in `0x43d4ff`, stepped once per simulation tick.
  They act on entries 0x0b-0xd7 and the sky range. HUD pixels that use those
  entries change too; only entries outside the ranges stay fixed.
- Fade to black runs 0 to -255: 8 per tick down to -128, then 16 per tick.
- Rain (switch `rain`, 0-2) darkens the scene in two steps. Step 1 is (-15,-15,-5) on
  sprites and (-10,-10,-2) on sky; step 2 is (-20,-20,-10) and (-15,-15,-5).
- Start-up logos fade by 16 per frame (`0x453f49`, `0x453d70`).

### Animated tiles
Bits 16-21 of a tile number select a value from a 64-entry table that is added
to the tile index (`0x4095e1`). The table is advanced in `0x40da89`, once per
**drawn** frame.

- Bits 16-17: 1, 2, 3 = loop of 2, 3, 4 tiles; 0 = back-and-forth 0,1,2,1
- Bits 18-19: step every 1, 2, 4 or 8 frames
- Bits 20-21: channel. Channel 0 always runs. Channels 1-3 can be stopped,
  normal or double speed; the level sets this near `0x440c08`
- All six bits zero = not animated

### Gamepad
Read through the Windows `joyGetPos` call, first device only (`0x4115a3`).
It is polled continuously, so it can be connected during play.

- An axis counts as pressed past halfway from the centre to the end of travel.
- Up, down, left, right are masks 1, 2, 4, 8. Button *n* is `0x10 << (n-1)`.
- Defaults: button 1 = Switch & Rotation, 2 = Shoot & Bomb, 3 = Turncoat Bomb,
  4 = Jump, 5 = Crouch. Pad and keyboard work at the same time.
- `joyGetPos` is documented for four buttons only, so button 5 may never have
  worked. Down also crouches by default.
- In menus, buttons 1-3 act like Z/X/C and button 10 acts like Enter
  (`0x4114f9`). There is no pad button for Esc.

### Level files (`System/*.HDK`)
All 98 files parse as a sequence of ten records:

    u32 length (includes these 4 bytes), name\0, class\0, u8 flags, payload

The records are `FLUG`, `ROCK`, `VISTA`, `STAGE`, `FRONT`, `GIMK`, `EXIT`,
`ITEM`, `ENEMY` and `OUT`. Loading starts at `0x423f34` and `0x4240f8`.

**`ROCK`** is the collision grid, with one byte per 4x4-pixel cell (`0x40b925`):

    u32 width, u32 height, u8 0, compressed cells

The run-length coding is decoded by `0x40a775`. All 98 grids decode to exactly
width x height cells with no bytes left over. Cell values found: 0, 1, 2, 4, 8, 16.

Values stored in the files, and how movement (`0x419c4f`, `0x41c892`) uses them:

| Cell | Meaning |
|---|---|
| 1 | Solid |
| 2 | Thin floor: stops a character only from above |
| 4 | Thin floor that a swimmer in water passes through |
| 8 | Thin floor that some characters can drop through |
| 16 | Ladder, one cell wide, normally topped by an 8 |

The game adds more bits while running: 0x20 water (`0x42d506`), 0x40 temporary
solid such as a vehicle or trap, 0x80 the outline of such a body (`0x41ca5c`).
Ground that can appear or vanish (`CEarthRock`, `CEarthFluct`) carries its own
small grid and stamps it into the main one (`0x40c38b`).

**Object records** are trees. An object starts with its class name; every class
in its inheritance chain then reads one flag byte followed by its own fields.
The exact order for all 26 classes, with loader addresses, is in
`src/formats/level.cpp`. The shared `CGame` part (`0x4125e2`) is:

    u8 flags, u32 id
    flags & 2: i32 x, y
    flags & 4: i32 left, top, right, bottom (relative to x, y)
    flags & 8: u32 base, u16 count, count x {u32 tile, i32 dx, i32 dy}
    flags & 1: u16 count, count x {i16 -1, class name, object}

Most objects name a definition (`vmGluc0`, `fortA0`) that is looked up in a
table inside `HDKWIN.exe`. All 98 files parse with no bytes left over, and every
name is found. A few numeric fields of enemy markers and traps have a known size
but no known purpose yet.

| Record | Contents |
|---|---|
| `VISTA` | Background, scrolls at two thirds of the camera's speed |
| `STAGE`, `FRONT` | Scenery behind and in front of the characters |
| `GIMK` | Machines, items, signs, traps, airships |
| `EXIT` | Exits and doors: target level and arrival point |
| `ITEM` | Empty in all 98 files |
| `ENEMY` | Invisible markers: leader, follower, vehicle, controller |
| `OUT` | Invisible, named arrival points |
| `FLUG` | Up to four named heights with a position, and the start weather |

**Switches** are named values that the scenery reacts to. Plain ones are 0, 1 or
2: `key`, `clear`, `time`, `weather`, `rain`, `wind`, `windLR`, `skey`, `nurse`,
`mkey0-2`, `tmp0-2`. Others are moving heights for water and ground (`tmp80l`,
`w40a`): value plus the y of the same name in `FLUG`. The upper two bits of an
object's base select which of its tiles show; most classes derive them from a
switch. The general condition test is `0x42970e`.

**Start conditions:** the digit in the level name is the time of day, or 0 when
that world is cleared (`0x440da9`). `FLUG` flag bit 0 sets the weather from bit 1,
and bit 4 sets the wind from bit 5 (`0x440e9e`).

### Drawing a level
Within the order given above, `GIMK`, `EXIT`, `ITEM`, then characters and effects stand
between `STAGE` and `FRONT` (`0x424af8`, `0x42309e`).

- Sky number is entry `time * 2 + weather` of {0,1,2,2,3,3,4,4}. World J always
  uses time 3, which gives sky 4 with its separate moon (`0x42610a`).
- The sky moves down at an eighth of the camera's speed, but never past the picture's lower
  edge. Loading it stores its size in rectangle 0 (`0x412188`), and only sky 0 is 480 lines
  high. The other four are 320, so they stay in place. Sideways it goes with the
  wind. A step (`0x4479b7`) is up to half a pixel at wind 1 and one pixel at
  wind 2. It runs **twice** per frame: in the world update (`0x424c01`) and again
  while drawing (`0x447929`), so wind 1 gives one pixel per frame.
- Tile animation channel 1 runs with any wind, 2 and 3 only with `windLR` 1 or 2.
- **Covers** (`CCover`, 115 in 45 levels) hide the inside of tunnels and houses. Before anybody
  moves, each looks whether its picture touches the leader or, on foot, a follower (`0x42b755`,
  `0x424edd`; soldiers sent out do not count). Then state 2 shows, which has no tiles, and
  stays for 25 ticks after the last one has left. A screenshot of the original in `a0_a` agrees.
- Water is drawn in 40x40 cells, with its height in steps of 4 (`0x42cb76`).

**Check on `a0`:** 32 lossless frames of the original, one per second, compared
with the viewer inside the 640x320 playfield. Where only the player is on screen
99.8% of pixels are identical (frames 25-32). In the two frames inspected by eye, every difference is the
player, a vehicle, an effect or the HUD portrait. Camera, wind and animation
phase were fitted per frame. The footage covers x 498 to 1710 of 6400.

### Save files (`User/UserNN.HDK`)
Same outer format as levels. Each visited level has four records, for example
`a0_FLUG_STAGE_0`, `a0_MARK_ENEMY_0`, `a0_GIMK_STAGE_0`, `a0_objects_0`.

- `FLUG_STAGE`: eight plain switches and the heights (`0x4418ca`)
- `MARK_ENEMY`, `GIMK_STAGE`: a count, then the id and state of each object
  (`0x429df6`, `0x42a4fb`)
- `_CGG`: current level name (`0x42478f`). `_MAIN`: progress bytes and the key
  configuration (`0x4548ae`, `0x414d79`)
- `_FLUG`: progress per world and all global switches (`0x44cdfb`)
- `info`: the date text shown in the menu
- `X_objects_0`: what level X keeps while the player is elsewhere: empty vehicles, the dead of
  both sides, wrecks and props (`0x4240f8`)
- `_objects_0`: the running level: effects, items, shots of both sides, those waiting to join,
  and both sides with their followers, vehicles and controllers (`0x423f34`)

Numbers that name something (definitions, picture sequences, weapons, items) are stored as
texts and looked up in the tables at `0x484010`, `0x47c6e8`, `0x482ed0` and `0x47fcd8`. Every
record of the sample save and of nine saves made for the comparison is read completely
(`src/formats/save.cpp`).

What the original does after loading, and `src/game/import.cpp` too:
- Characters' pictures start anew, unless they show what a fresh character does (standing,
  looking left). Effects and shots go on where they were (`0x415b50`).
- An effect that follows somebody no longer knows whom, and vanishes.
- The level is announced again, and its own weather starts anew (`0x440e9e`).
- A shot knows its shooter by the id of the mark that placed the shooter's leader.
- A save made in the tick of a level change has no record of the new level, which starts fresh.

**Check:** ten saves were loaded in the original and in the port, one of them the sample made by
a player in 2007. Over the next 249 ticks players, followers, enemies, items, props and both
random numbers were the same in every tick, with two exceptions that are not about loading:
the recorded camera leaves out the shaking, and going through a door while it rains draws 20
random numbers more for the picture only. About 3000 damaged files were either refused or
played on without a crash. Two saves made inside a vehicle, one with the followers still outside,
load with everybody in the right place. Not compared: a save with small soldiers on their way.

### Tools
    cmake -S . -B build -G Ninja && cmake --build build
    build/hdkcheck GAME_DIR              parse all levels
    build/hdkcheck GAME_DIR SAVE_FILE    check a save
    build/hdkview GAME_DIR a0            level viewer; run without arguments for keys
    build/hdktrace GAME_DIR a0 LOG       compare movement with a recording of the original
    tests/run.py                         every comparison and test, see tests/README.md

### Start-up logos and title screen
The outer loop (`0x451399`) runs logos, title and game, and round again, with a black second
between them.

- Logos (`0x4540c2`): XSIV, OPUS, ASK with sounds 0x61, 0x5e, 0x60. Any confirm
  button skips all of them. Fades are 16 per frame and the hold is 110 frames;
  OPUS also turns yellow and flashes white at the end (`0x453d70`).
- The title (`0x455548`) is a real level, `t0`, drawn over the full 640x480. A
  computer-controlled squad (`CZBoss` with `CCtrlDEMO`) starts at the `OUT` point
  `0` or `1` and runs right. Two random numbers pick the start point and the followers:
  the second one, modulo 8, gives two grenadiers (0, 1), three gunners (2), two gunners
  (3, 4), flamethrowers (5), rockets (6) or lasers (7). All but the last follower are of
  the stronger kind (`0x480bd8` on).
- `CCtrlDEMO` (`0x45651c`) refills the health and holds right. Past x 1000 the frame
  counter works the other keys: bit 5 shoots, 6 is up, 0 and 4 the switch key. Bombs and
  jumps come at random, 1 in 32 and 1 in 64.
- When the squad passes x 8700 the title fades out and the logos start again
  after 2 seconds (`0x455d87`).
- The camera keeps the squad inside x 300-400, y 246-338 (`0x4565aa`).
- The title fades in by 16 and out by 32 per frame. Music is sound 0x63, looped,
  and fades by 4 dB per 40 ms.
- Menu: tile frame at 220,342, 200x104 (`0x4142aa`); New Game, Continue, Network
  and Exit, 20 pixels apart (`0x413824`); sounds 0x3f for moving, 0x4e for confirming.
- The copyright text is string resource 4, drawn by Windows in MS Sans Serif,
  palette colour 0xd3 with a one-pixel 0x8f edge (`0x410b49`).
- All such text (`0x410900`) asks for a cell height of 12 or 14, for which Windows has the bitmap
  font of 13 lines. The port has its own letters (`tools/font.txt`) with the same widths, taken
  from Wine's font of that name; only the test text "INVINCIBLE" is larger.

**Check:** 47 frames into the title (tick 53 of the test input), sky, logo,
scenery, ground and menu are pixel-identical to the original's captured title
screen. Only the text differs. A 200 Hz recording of the original
under Wine shows the camera moving 8 pixels and the sky 1 pixel in 80 of 81
frames; the other frame moved twice as far, which is the frame-skip.

Six title recordings (`HDK_TITLE`, `HDK_RANDOM` in `tools/oracle`), one for each kind of
squad and both starting points, were compared with the port using the recorded random
position. Player, followers, ammunition, shots, camera and random position are the same
for all 299 ticks of the four short ones. The two long ones agree as
well since the port has vehicles.

### Characters and movement
Movement is one function, `0x419c4f`, called from the character update `0x418e47`.
The port is `Actor::move`; field offsets are in `src/game/actor.h`.

- Input (`0x414c2a`): 14 held bits, and 14 "pressed just now" bits above them.
  `CCtrlKey` (`0x41f2e5`) turns up into jump and makes down toggle crouching.
- The player has two definitions with the same movement: `0x480608` at the start and `0x480510`
  after the first `Master0` item (`0x43a8b7`); field +0x134 is 1 **without** that item. It starts
  with half its health (`0x43a647`) and 1000 money (`0x42e5f7`). The definition gives: 8 pixels per
  tick, may step 8 pixels up or down, box -12,-31 to 12,1. A jump first lifts the body 8 pixels,
  then starts at -8.03 and gains 1.5 pixels per tick, until it reaches the jump speed.
- Water halves the speed. "Under water" means the upper half of the body is wet.
- A character stuck in the ground looks up to 32 pixels sideways for a free
  place. If it would still have to rise more than its own height, it dies.
- Animation: a set at `0x4ad240` and up gives a sequence for pose, variant, slope
  and direction (`0x45b70a`, `0x45b95a`); one step is taken per tick (`0x4158b6`).
- Camera (`0x411c60`): the player's box stays inside x 270-370, y 168-256 on the
  screen. The picture is 640x320, 32 pixels from the top.
- `0x411d9d` leads the camera towards a place, such as the money box. Shaking is under Scenes.
- When the player dies, the game ends 250 ticks later, or after 25 with a button
  (`0x454908`). The picture is grey meanwhile.

**Comparing with the original.** `tools/oracle` runs the original under Wine with
scripted input, one tick per frame, and logs the player object after every tick.
`hdktrace GAME_DIR a0 LOG` starts each tick from the original's state and compares
18 values, among them position, speed, flags and animation; `--run` lets the port
run on alone. The rig can also move the player to a chosen place (`HDK_PLACE`) and start
in another level (`HDK_LEVEL`).

Items, doors and exits were compared the same way: two doors, the exit from `a0` to
`a0_a`, the `PowerUp0` and the `Master0` item (960 ticks of position, animation, money,
camera). They agree except for 19 ticks after an enemy, which that replay did not
line up, hit the player. In four drops (249 item ticks) one value differs once: the
stored floor height of a coin from a soldier killed while falling. The HUD of a still
picture is identical in every pixel.

| Recording | Ticks | Differences |
|---|---|---|
| Three random runs | 7642 | 0 |
| Water, diving and ladders | 2697 | 0 |
| Ladder at the left end of the level | 499 | 0 |

The seven recordings also match when the port runs alone from the first tick.
The camera matches in 3192 frames. Two notes:

- These runs start after the opening scene, which is checked under Scenes.
- In one test the rig put the player inside solid ground. Both versions kill the
  player at the same place, but the recorded state and last floor height differ.
  The original's "cannot die" switch, used for the test, may play a part.

**Pools of every kind** were entered and left in nine recordings (`D1`, `I1`, `F0`, `C2`, `D0_I`,
`b0_e` and others), with cold, heat and poison. The player agrees in all of them until it dies.

### Weapons, damage and enemies
**Weapon definitions** (`0x481498` player's pistol, `0x481590` soldier, `0x481780`
gunner, `0x48241c` grenade): see `Weapon` in `src/game/shot.h`. +4 points to flight
data (drag, gravity, what stops it), +8 to start speeds for each slope.
- A shot leaves the muzzle given by definition +0x4c, using the position, facing
  and slope from before this tick's movement, plus a quarter of the horizontal speed.
- Damage shrinks each tick in flight (+0x68, faster in water). A shot also stops
  at the kind of floor its shooter stood on, but only below that floor's height.
- A crouching target is a quarter as tall.

**Damage** (`0x41cc9b`): halved for the player (trait 0x10000). New characters are
untouchable for two ticks. For one tick after losing health a white sprite shows.
- An enemy hurts an opponent it touches by 1/32 of its own full health, every tick
  (in `0x418e47`). The player does not do this.
- Poison takes 0x4000 per tick and cold or heat 0x400; both wear off by 2 per tick.
- A pond hurts only the player's side, by its definition's +0x30, or +0x34 when
  afloat (list at `0x47c658`). Its flags 1, 2 and 4 add cold, heat or poison.
- On death a halo rises for 75 ticks (`CFlSKY`, sequence `0x493328`).

**A bounce off a wall** marks a shot or item (+0x68 bit 3), and a marked one stops at the next
wall. But the mark goes in the first tick in which it touches nothing (end of `0x42729f`), so
it can bounce between walls as long as it flies free in between.

**Grenades** (`0x41e329`, `0x4276bc`) start at definition +0xac with half the thrower's
speed. They bounce off ceilings and walls, and explode on floors and
characters. In water they do not explode. The explosion (`0x416f82`, data at weapon
+0x4c) hurts one opponent touching it per tick, for 9 ticks. On a direct hit it is
centred between grenade and target.
- An enemy bomber never uses its pistol (`0x42f98c`); it keeps a distance of 180
  pixels instead of 80 (`0x42f8d2`). The pistol is only lent to the player, by a
  bomber that crouches or has no grenades left.
- A weapon's +0x20 is an effect left behind at every step, such as the red trail of
  a bomb that turns enemies (`0x428235`).
- **Thin floors:** they stop a falling shot only below the height it started from, or, if somebody
  fired it, below the one that person stands on (+0x70). A shot's own height is not added, because
  `0x426e91` runs before it is known. All recorded positions of debris agree: 81 in `b0`'s
  opening, 97 where a vehicle blows up in the rain.
- **Debris** thrown under water is dry for its first step (`0x426e91` clears +0x68), then wet.
- **After a hit** a shot also goes through the end of its pictures (`0x428e51`), unless the target answers
  0x40. Debris therefore smokes twice (`0x428526`, `0x4288e7`).
- **Ends of a shot:** at a wall smoke, an effect and a sound (`0x428af4`); when its time
  is up the wall effect, for some (`0x428c5f`); when its pictures are over smoke, for some
  only one time in four (`0x428e51`). Under open sky in rain the smoke is another one
  (+0x48, `0x428cf6`). A bounce also leaves an effect (+0x28, `0x42845d`). Pieces of
  destroyed houses follow the same rules and fly up to both sides alike.

**The dead stay** (`0x4254d2`): the last 32 enemies and 16 of the player's side keep
falling and are drawn behind everyone. Whoever drops out of the list falls silent, and followers
pushed out never leave their items. Ghosts leave only a rising soul (`0x4932e0`).

**Wind and rain change with time** (`0x4407a4`). Wind strength runs 0 1 2 1 0 1 2 1,
to the left in the first half and to the right in the second. Each step lasts up to
775 ticks, from the level's random numbers; the first lasts 800, or 750 if the level
does not set the wind. Rain runs 0 1 2 1 in bad weather. Wind pushes grenades.

**Behaviour** is a controller that returns the same action bits as the keys. It is
named in the level next to the enemy; `c` and `d` are how far it may go left and
right, and the rectangle (width, height, offset) is what it sees.

| Controller | Function | Behaviour |
|---|---|---|
| `CCtrlArea` | `0x420c40` | Approaches a seen target, else returns to its post. Stands still for 25 ticks after its bullet hits (`0x420ab7`) |
| `CCtrlEarth` | `0x41f917` | Walks up and down on a timer, shoots without looking |
| `CCtrlChase` | `0x420519` | Like Earth, but turns to a seen target half of the time |
| `CCtrlDefn` | `0x41fcf8` | Guards its post: turns to a target, steps back from a near one |
| `CCtrlEscape` | `0x421032` | Runs from the target |
| `CCtrlAreaEsc` | | Area and Escape in turn, 256 ticks each |
| `CCtrlVA_HE` | | Area in a vehicle, Escape on foot |

A controller that notices or loses its target shouts (message 0xb; sounds 0x43, or 0x44
and 0x45). This takes two of the random numbers that are also used for pictures.

**Soldiers** are one class with eleven definitions, 0xf8 bytes each from `0x47ea50`: the
pistol soldier, then bomber, gunner, laser, flamethrower and bazooka, first the ordinary
(`CA`) and then the stronger (`CB`) ones. They carry 64, 96 and 192 rounds, but as enemies
never run out. Bombers keep 180 pixels away, lasers and bazookas 100, the others 80.

**Enemy squads** (`0x43dd53`): a marker can give its leader `count` followers of the class
`follower`. They walk and fire like the player's followers (`0x4196af`).
- All harm goes to the last follower (`0x41cbcf`). If the leader still dies first, the
  followers lie down with it, and each dies as usual, with sound and items, in the next
  tick (`0x419926`).
- A shot tests the leader, then its followers, and hits only the first it touches.
- A follower that changes sides leaves the squad (`0x42e0ab`). If the leader does, the
  first follower takes over the rest and the orders. A strong leader stays and gives up
  its last follower instead.
- A leader without bombs throws those of its first follower, which it asks every time (`0x41e67f`).
  One that changed sides is alone, so it has none, also when it is an enemy again.
- Marker flags: bit 1 the leader and bit 3 the followers wait for the player from the
  start; bit 2 the vehicle does.

**Sounds and smoke of characters** (end of `0x418e47`, `0x42dbc1`): footsteps loop while
walking (0x25, in heavy rain 0x24 with splashes), poison and cold loop 0x20 and give off
smoke (`0x41e820`), and touching an enemy loops 0x18.

Enemies move and shoot in the whole level, not only near the player. Only `Chase`
uses the level's random numbers (`0x424881`); other random picks only affect sounds.

**Check:** `hdktrace GAME_DIR a0 LOG FIRST_TICK --fight` starts each tick from the
original's state. It compares soldiers, gunners, bombers, their orders, health,
projectiles and explosions.

| Seven recordings | Compared | Differences |
|---|---|---|
| Enemy ticks | 27,567 | 0 |
| Bullet and grenade ticks | 11,368 | 0 |
| Explosion ticks | 480 | 0 |
| Player's health, three recordings | 979 ticks | 0 |

- The other four recordings were made with an immune player, so their health was
  not compared.
- Checked by eye only: flashes, smoke, the halo, and how sounds are placed.
- For the game running freely instead of tick by tick, see The squad.

**Harm from rain** (`0x419324`): under the open sky it costs 512 health units per tick in
light rain and 1024 in heavy rain, times 2 or 4 with the wind (table `0x46e2a8`; 65536
units are one point). It hits a group once, not enemies or vehicles, and washes off cold,
heat, poison and acid, which heavy rain also keeps away (`0x41cc9b`). Rain only falls
while the level's `weather` switch is on. Two recordings with that switch forced on
(1,291 ticks) agree with the port; the player's health was compared in one of them.

### Signs, speech and the pause key
- **Signs** are `CMapKey` objects (table `0x4864c8`), like save boxes and key holes. While
  the player stands at one, its word ("CLICK!") shows for 99 ticks (`0x446e4d`). The
  switch key opens its message, once until the player walks away (`0x44714c`). Standing
  at one also keeps the switch key from swapping followers.
- **Key holes** (`mkey0`, type 0) need a key man in the row. The first one leaves it and walks
  straight there (`CCtrlMapKey`, `0x4431db`), sets the switch when he is less than 8 pixels away
  and disappears; after 750 ticks he gives up. If the player leaves the level meanwhile, the
  original takes him along with a pointer to a key hole that is gone. The port turns the key at once.
- **Save boxes** (`mSave`, type 1) cost 1050. 25 ticks later message 2 opens the menu (`0x446f48`).
- **Lamps** (`mLamp`, type 3) cost 1050 too, once, and set their switch. Whoever cannot pay gets an
  explosion (`0x486500`), and the switch is set all the same.
- **Check:** a key man's walk and use, a save box without and with money, and a lamp without and
  with money agree with the original in every tick (up to the menu, which stops the recording).
- **Messages** are string resources, found by name in the table at `0x486530`; colours are
  in `0x486608`. `%s` stands for the name of a key.
- **Balloons** (`CSpBalSMOKE`, `0x447c2b`, drawn by `0x44824c`) are built from ten 16-pixel
  tiles around the text. They rise a third of a pixel per tick and drift with the wind
  under the open sky: 150 ticks for signs, 400 for characters.
- **Ghosts** carry a blinking mark until they join, then say their line as soon as they
  stand on the ground (`0x431eb8`).
- **Pause** is F1 (`0x454908`). The world stops, clouds go on, and "PAUSE" shows for 12 of
  every 16 frames.

Balloons of one sign and one ghost were compared for 344 ticks: place, time, colour and
height agree. The ghost's was one tile wider in the port until it got letters of the right widths.

### The squad
Up to five soldiers and ghosts follow the player; volunteers may join until there are 15
(`0x425261`). They sit in the player's own list of children, so each function runs for the player
and then for each follower (`0x4196af`).

- **Following** (`0x418e47`): everyone keeps a ring of 10 footsteps {x, y, jumped, pose, facing} at
  +0xdc. Each follower walks to the oldest step of the one before it, not of the player. +0xe0 is
  how many steps it stays behind (definition +0x14: on land, in water, on a ladder), +0xe4 and +0xe8
  the write and read position. When the one ahead stops, the row closes up to definition +0x20 steps
  (+0xec, +0xf0). A new character starts as if it had stood still for a while (`0x417f6c`). On a
  floor that can be dropped through, a follower only drops if the step is at least twice as far
  below as it is away. Otherwise it just follows the ground, also when the step is higher. Other
  floor under the same feet makes no difference (`0x41a3b2`), unlike for the leader. **Check:**
  `E0`, where a slope meets such a floor: 16,608 follower ticks, no difference.
- **Joining:** touching a waiting soldier (`0x4251a2`) or a ghost. The first `Master0`
  item sets the switch `nurse` to 2: ghosts appear, and a rock (`CEarthRock`, `0x42c015`)
  vanishes. A ghost stays for 749 ticks (`0x4394bd`).
- **Bombs that turn enemies** (`0x482590`, fully charged `0x48260c`): holding the key
  charges 0x20000 per tick up to 0x140000. A soldier that is hit joins at once if there
  is room, else it waits 125 ticks and then becomes an enemy again.
- **Weapons:** the first follower lends its weapon and ammunition (`0x41e631`, `0x41e67f`). The
  stronger soldiers (definition +0xb8 bit 17) also fire themselves when the one ahead of them did, a
  few steps later (`0x42fe43`); fully or partly charged bombs are not copied. A laser goes on
  through people (kind bit 16, `0x428526`). The swap key sends it to the end of the row
  (`0x41d7d2`), where it walks on from the place where it stood.
- **Harm** goes to the last follower (`0x41cfaa`). A pond hurts the group once per tick:
  the first one hurt sets +0x10c bit 0x20000, which the others copy from their leader.
- **Items:** only the player can touch them. Health and ammunition then go down the row;
  each takes what it can use (`0x42e3f1`, `0x42fa7d`, `0x43007e`).
- **Exits:** everyone arrives at the same point (`0x41d239`); then only the player is
  moved away from the edge.
- Drawn from the last to the first, with the player on top (`0x412cac`).

**Check:** `hdktrace GAME_DIR a0 LOG FIRST_TICK --squad` compares every follower tick by
tick. The whole game was also started from the original's state at tick 612 and then left
to run with only the recorded keys and random position:

| Recordings | Compared | Differences |
|---|---|---|
| Follower ticks, four recordings | 10,408 | 0 |
| Free run, player immune, two recordings | 1,987 ticks each | 0 |
| Free run until the player dies | 1,122 ticks | 0 |

- The free run compares position, health and picture of the player, followers and
  enemies, and the followers' ammunition. Of items, waiting soldiers and shots it
  compares only the number.
- A ghost taken through two exits matched as well.
- The squads had ghosts, gunners and a bomber.
- Nine more recordings of nurses, hens and other followers under water, on ladders and thin floors,
  crouching and jumping (`E1_A`, `D1_A`, `a1`; 10,498 comparisons) agree too.

### Items
- An item is {frame, frame at rest, kind, amount, bounce sound, pick-up sound}; the
  names are in the list at `0x47fcd8`. Kinds: 0 health, 1-5 ammunition, 6 medals for followers,
  7 the badge of the network game, 8 money, 9 more maximum health, 10 shield, 11 `Master0`,
  12 and 13 health with heat or cold, 14 a skull (`Dokuro0`). When the player touches
  it, it blows up without the pick-up sound (`0x439af8`, explosion `0x486668`) and hurts in that tick.
- The dead leave items (`0x41eb66`): definition +0xe0 is the number of coins (negative:
  bags), +0xdc another item. They fly like projectiles, with the ball definition
  `0x47fd90` and speeds at `0x47fe08`. The slope and the additions to both speeds are
  three consecutive random numbers (`0x426e91`).
- They bounce on floors with half the speed (`0x4276bc`), lie for 200 ticks in all and
  then vanish. Caught before touching the ground they are worth half as much again
  (`0x439af8`).
- Placed items (`CGimkItem`) are 16x16 boxes centred on their position and are taken
  like doors are used, before the player moves.

Medals (`Medal0`, `Medal1`, kind 6) are for the followers (`0x43aee7`). An ordinary one takes up
to five. Each is worth 10 more in the Trade In and 16 more shots, and the fifth makes a
stronger soldier of it (`0x43b2fd`, `0x43b793`), who keeps health and ammunition.

**Order of a tick** (`0x4232e4`): scenery, items, empty vehicles, waiting soldiers, props, effects
and explosions that belong to nobody, then the dead, shots and characters of both sides. So
whatever an item or a trap sets off has its first tick at once.
**Check:** in `C0_A` the player bought ammunition again and again and touched a skull; the
player agrees in every tick, also when the skull kills.

### Vending machines (`CVending`)
- A definition (list `0x487160`) is {type, price, item, picture, lit picture, label}. Its
  box is the picture less 8 pixels at every edge. The price is multiplied by a factor for
  the world, 1 or 2 (`0x489950`).
- Standing there shows the label for 99 ticks. The switch key buys (`0x44a3f1`): the price
  rises from the machine, the light turns red, and 12 ticks later (`0x44a119`) everything
  bought meanwhile drops out. Without enough money only sound 0x3c plays.
- Type 0 sells its item, from world `c` on with a skull (`0x47fcc0`) one time in eight; type 1 one of
  eight prizes (`0x4871b8`); type 3 health, from world `c` on with more health one time in
  eight; type 2 works the traps that belong to it (`0x449356`).
- Machines, traps and airships act in the order in which they stand in the level, which decides
  who draws which random number. **Check:** `a1`, a machine after an airship.

**Check:** three purchases in `a0` were recorded and replayed with only the keys: 209
ticks after the player was put there, items, camera, sounds' random numbers and player are
the same. The price, light, smoke and items also look the same in captured pictures. The
other types come from the code alone.

### Scenes (`CFarce`)
An object in `GIMK` that also directs people. Names lead to definitions through the
list at `0x4862a0`; the first number is the kind of script (0: none). Update `0x4444fb`,
hit `0x4449c1`. Only four levels have one: `a0` (kind 1, `0x44d3a4`, director `0x44d4ce`),
`b0` (kind 2, `0x44d722`, `0x44d891`), `C0` (kind 3, `0x44dbfa`, `0x44dd56`, and a second object
without a script) and `D0` (kind 4, `0x44e121`, `0x44e1ec`).

- While a scene runs, it replaces what every controller decided (`0x444bca`). Nobody can
  be harmed and touching an enemy does nothing. The HUD screen shows a test card.
- The opening: 125 ticks, then the sleeper's balloon; at 175 the ground shakes; at 225
  the boss drives up, gets out 200 pixels before the house, walks to 80 pixels before it,
  shoots it, returns, and drives on. The player walks to the left, then right again,
  shooting, shouts, and 50 ticks later the music and a blinking "GO!" start (`0x444c44`).
  They start again at every return to the level.
- The other people of a scene have a role in bits 24-27 of their mark's flags. In `b0` and `C0`
  1 is the boss and 2 its companion; in `D0` 1 is the boss, 2 the hen, 3 the bomber and 4 the boss
  in its vehicle. A scene calls them by setting the switches `mkey0` to `mkey2`.
- They shout balloons of 75 or 150 ticks (`0x42b16e`), 40 pixels above themselves.
- The cage in `D0` has a picture for each step (`0x4941e8` + 0x30 per step).
- A destroyed object explodes every 4 ticks for 64 ticks, each time with four pieces that
  are shots from `0x482c60` or `0x482cdc` in the list of effects; then it smokes.
- Shots can hit such objects only while a scene runs, except with ball flag 0x40.
- Shaking (`0x4245fe`, `0x424539`, `0x4245a9`): offsets from `0x46e3b0` by the world's
  tick, added to the camera, which follows on from the moved position.
- The camera can be sent to a place for a tick (message 4, `0x411d1b`).

**Check:** `b0`, `C0` and `D0` were recorded from their first tick for 1,500 ticks without a key,
and for 1,700 with random keys after the scene and the bosses beaten. Player, enemies,
followers, shots and level random position agree. The camera differs only while it shakes, since
the recorder reads it before the shaking is added. Left is the other random position.

**Check:** seven recordings of a new game, one with random keys pressed, were compared
from the first tick for 607 to 899 ticks: player, enemies, vehicle, boss, camera,
random position, balloons and the number of shots all agree. The second random source
(`0x40f512`, sounds and the guards' turning) agrees as well.

### Vehicles
- One class, eight definitions (robot, jumper, tank, car, plane, submarine, two gun posts)
  and the boss's. Update `0x432db6`, hit `0x43343a`, end `0x43360f`, HUD `0x433bd6`.
- The rider is kept at +0x114 and not drawn. A jumper hops by a table of 16 steps (`0x433190`).
- **Boarding** (`0x432c96`, action 0x2000000) needs the two to overlap and happens inside the
  movement step (`0x419c4f`), before doors.
  It ends the move with result 0x1400049; poison, cold and the shooting counters are
  cleared, and whoever gets in is turned to the left (message 0xf). The next press gets the
  player out one tick later (`0x43343a`), 4 pixels higher, and the vehicle into its own list.
- Boarding ends the shield for good (message 0xf, `0x42ee30`). On foot it counts down in `0x42eb46`
  with sound 0x53 as a loop.
- **Followers board one by one:** the vehicle becomes the head of the row. The one right behind
  it gets in when it touches it (`0x419c4f` calls `0x432c96`) and becomes a child of
  the rider; then it is the next one's turn, in the same tick. Those still outside walk behind,
  are drawn, can be hit and have rows in the panel. They stay behind if the player gets out first.
  Only those inside lend a weapon, count as crew and stand at the vehicle's place afterwards.
  Nobody is healed meanwhile (`0x43168a`), and only a key man outside can go to a key hole.
  Enemies' squads run the same code (read, never seen in a recording).
  An enemy hit by a turncoat bomb in the tick it gets in ends up in two lists at once in the original
  (`0x42e0ab`). In the port it changes sides and stays outside.
- **Crew:** a soldier marker with a vehicle puts its followers inside at once, since they start
  at the same place. Those inside are silent (message 0xb) and never learn that they hit something.
- **Fire** (`0x41db15`): one shot whose look depends on the crew, or a fan of up to eight
  (weapon flag 0x20000000). Up to twelve bombs at once (`0x41e329`).
- Shots pass empty vehicles. A destroyed one drops nothing and stays as a wreck; the
  level keeps nine of them (list +0x68).
- Definitions with trait 0x8000000 move by whole pixels on the ground (`0x41d072`).
- A marker's follower count 0 means "as usual in this world" (table `0x489928`).

**Check:** six recordings of the title's squad (299 to 899 ticks) and two of a player's ride (car
and robot, 299 ticks each) agree. A jumper's ride agrees as well. Not recorded: plane, submarine and
gun posts used by the player, and vehicles in rain. Six recordings (230 to 340 ticks) of a nurse, or
a hen and a key man, who get into the player's vehicle, are left outside or follow it while it moves
agree in every tick; the camera differs only because the recorder moves the player. The original
itself crashes when started directly in `b0_h`, `C0_F` or `D0_B` (`0x45717d`).

### Switches, moving ground and water
- **Global switches** are made at `0x43fd18`, those of a level at `0x44c721` and `0x4415d0`.
  Every switch has a value from 0 to 2. Some also have a height that slides towards the
  place that belongs to the value (`0x444eb2`). `rain`, `wind` and their relatives follow
  the weather.
- A button (`0x429318`) sets a value (0 to 2), steps up (3) or down (4), or changes
  between 0 and 2 (5).
- `CEarthRock` puts its cells into the grid while its condition holds, `CEarthFluct`
  (`0x42c4dd`, `0x42c531`) follows a height, and `CPond` (`0x42cb76`, `0x42d506`) is filled
  up to one. A pond named `def` is always full, because that switch has no height.
- An enemy marker with flag 0x20 stands at its switch's height, less the last two bits
  (`0x445fea`).
- A new game starts with weather 0. The first level of a game skips `0x440da9` but not
  `0x440e9e`, which takes one level random number if stage flag 1 is set.

### Traps (`CTrap`)
- Definitions are in the list at `0x486f98`. Flags at the start say whether it shoots,
  explodes, sees the player by itself, blocks the way and so on (`src/game/trap.h`).
  Update `0x448f91`, drawing `0x449389`, sight `0x449596`, started by others `0x449356`.
- Shots from the player's side damage them. A destroyed one falls to pieces for 25 ticks.
  An armoured one cannot be hurt while a trap that belongs to it still stands.

### Rain
- Two layers of drops (`0x421aab`; tables `0x47bbc8` in front, `0x47bbe8` behind the
  level). Each has 512 tiles of 32x32 pixels, and they are scattered anew whenever rain,
  wind or its direction changes (`0x421d01`, two app random numbers a drop). A row starts
  16 tiles after the one above although it is 32 wide. Drops are not drawn under a roof
  or in water (`0x421cba`).
- In heavy rain, every second tick, four columns out of every 256 get a splash on whatever
  is highest there (`0x42346c`). This uses level random numbers, so it matters.
- Drawing somebody in the rain takes an app random number (`0x42da6d`), and so does each
  piece of open water in heavy rain (`0x42d00a`).

### Small rules
- A shot that goes through something makes its sound only at the first touch (+0x68,
  bits 8 and 9).
- Whoever has no bombs, on foot or driving, gets those of the first follower if that is a
  bomber (message 0x4c, `0x41e67f`, `0x42f9dd`).
- Whoever mans a gun post always stands guard; the higher kind also looks up every 64 ticks.
- New soldiers' footsteps say "left" whichever way they look (`0x41d14e`), so their
  followers turn left at first.
- Whoever turns counts his first tick of waiting at once, so 124 ticks remain (`0x42dbc1`).
- Soldiers placed looking right show their first picture for its full time, those looking
  left only for one tick (`0x41d1e8`).
- Who is shot dead leaves a flash that rises (definition +0x44).
- Weapon flag 0x40000000 fires three shots at once, 0x80000000 five, for one round (`0x41dc6e`).
- Hitting somebody with definition flag 0x40000000 shows a second flash (`0x4290c1`).
- A shot that passes a ruin counts as having touched something, so its next hit is silent.
- A shot that has no effect on its target does not explode either.
- Who climbs out of a vehicle fills the footsteps before turning (`0x41d14e`), so his followers
  first look the old way.
- A follower in the water stays at its leader's height when it cannot go down, if it is deep or
  right under a ceiling (`0x41b041`).
- The player rejoices over coins and the mask too, if he stands still.

**Check:** the player was put next to switches, traps, lifts and ponds in 27 levels, and 299 to 899
ticks were compared. In 17 recordings everything ported agrees: player, enemies, shots, camera and
both random positions, also in heavy rain (two of 899 ticks). In one of them (`H1`) only the level
random position differs, since airships use it. The camera stands up to 8 pixels off for a while
after the player is put somewhere (up to 279 ticks), because the test moves the player at another
point of the tick. The others were settled once airships and the scene in `b0` were ported. The
rain's look comes from the code; it was not compared with a captured picture.

### Airships and forts (`CZeppelin`), billboards
- One class for everything large that shoots and drops off soldiers: airships, forts,
  submarines, buses, houses. Definitions `0x487eb0`, update `0x44b566`. `src/game/carrier.h`
  names the fields.
- Four guns take turns, four ticks apart, while somebody of the player's side is in sight.
  The door opens four ticks after the last gun, every 64 ticks, and lets a small soldier out
  (some only from the fifth world on).
- Once destroyed it falls to pieces for 64 ticks, leaves bags and an item, and sets its switch.
- Billboards (`0x4422b3`, definitions `0x485fc8`): when the last one that counts is gone, all
  switches named `skey...` become 2 (`0x441d67`). Another kind sets `nurse`.

### Small soldiers (`CChibi`)
- A colour for each world (`0x47ea30`, `0x489978`), no weapon. They explode when they touch the
  other side (`0x436fde`).
- They are wind-up animals: goldfish, armadillo, chameleon and hummingbird. On the player's side
  they are all caterpillars (`0x47e460`), and stay so if they turn into enemies again.
- One hit by a turncoat bomb joins at once if there is room (`0x425261`). Otherwise it waits like
  other turned ones, but nobody can pick it up: as it follows nobody it has status bit 1, and then
  `0x436fde` looks for contact with both sides (the list of those who wait has side -1). It explodes,
  its pieces hit everybody, and it counts as a kill. In the next tick it leaves the list, and
  the one after it misses that tick.
  **Check:** three recordings with a goldfish turned by the recorder: left alone, touched, walked into.
  Player, enemies, shots, items and random numbers agree in every tick.
- When the first follower is one, shooting sends it off instead (message 9): it runs ahead for
  up to 150 ticks (`0x443a14`), cannot be hurt, and explodes on contact.
- Pieces of whoever explodes are shots of its side and hurt the other one (`0x425456`). Those of
  carriers, houses and props belong to nobody and hit everybody: the squad first, then the
  enemies, then props and things (`0x424f82`). Nothing they destroy counts for the player. Those
  of traps are the enemies' (`0x425493`).

### Volunteers
- Nurse (`CZSuprier`), hen (`CZChicken`) and key man (`CKeyMan0`) have no weapon and join when
  they touch the player (`0x42e548`). Touching his followers is not enough (`0x424e7e`).
- The first in the row being a nurse, he heals one of the others at a time by 0x10000 a tick
  (`0x43168a`) and spends a quarter of that: the player first, then those behind him, never
  himself (the search goes on with the second in the row, `0x431713`). Glucose fills his stock
  first. His row on the panel shows the stock as a second bar.
- When nobody needs him any more, message flag 0x400 ends his healing pose and clears status
  0x1000 (`0x41ba5a`), so the pose and its sound start anew the next time.
  **Check:** a recording of 339 ticks in which first the nurse and later the player lose half of
  their health agrees in every tick.
- A key man speaks when he joins, and again whenever he becomes the first in the row. As long
  as he waits he never turns into an enemy again (trait 0x100000).

**Check:** 23 recordings (299 to 1199 ticks) agree in player, enemies, shots and items: eleven of
the older ones, a jumper's ride, and new ones that meet each volunteer, shoot down a fort and shoot
a billboard (one of them, `G1_A`, only up to its exit at tick 195). What is left are extra app
random numbers in four of them, after many sounds at once or an explosion. In the first case the
reason is probably that no copy of the footstep sound is free, so the original draws a new pitch
every tick. Two older recordings (`C0_D`, `C0_C`) were useless, because the player had been put
where he dies, and were made again elsewhere. Not recorded: sending off a small soldier (tried in
the port only), and the last billboard of a level.

### Exits and entering a level
- Right after the player's keys are read, the first usable thing at its position is
  used (`0x4250dc`, `0x42a226`): the `GIMK` tree first, then `EXIT`. Flag 0x10000 needs
  the switch key (a door), 0x100000 is not for enemies, 0x200000 only for enemies,
  0x20000 and 0x40000 need a direction.
- Whoever drives a vehicle can only use what has flag 0x800000: 289 of the 387 exits, but no
  item, switch, machine or sign (the last two have no flags at all). So the key that gets the
  player out next to a machine buys nothing. **Check:** five recordings: a machine (twice), a
  switch and a marked exit in `a1`, an unmarked exit in `b1_a`.
- `CExitFlg` is an exit that is there only while its condition holds (`0x42ad1e`): most lead on
  after a boss (`clear`) or the last billboard (`skey`). One with a picture makes sound 0x32
  when it opens or closes (`0x42ace6`).
- All 77 single-player levels can be reached from `a0`. The other 21 are the network levels
  `N0_...` and the title's `t0`.
- An exit (`0x42a917`) names a level relative to the current one (`0x426457`): `?`
  keeps a letter, `+` and `-` take the next or previous one, `_` skips to the next
  underscore, nothing means the same level. `kind` bit 0 keeps the sideways and bit 1
  the vertical distance to the exit.
- In a new level everyone is put into the standing pose at the same step of the animation
  (`0x41d14e`), so a walk starts anew. A door within the level only moves the player and
  sets 0xc0 at +0x108. The place is marked in the player's trail (`0x417e75`), and each
  follower appears there when it reaches that mark (`0x41a0b0`). Checked with four
  followers going through a door: 808 ticks, no difference.
- Levels left behind keep the dead, empty vehicles, scenery and taken items. Weather goes on.
- The living are not kept (`0x423e25`). Each mark only remembers whether its leader and its vehicle
  are gone and how many followers are left (`0x446340`, +0x84 and +0x88), and places the rest anew
  at the start when the player returns. Followers whose leader is gone do not come back; one that
  took over from it does not either. Marks with bits 1 or 3 of the flags place theirs only once, bit
  2 is the same for the vehicle. All 27 marks of an empty vehicle have bit 2 (recorded in `a0_c` and
  `b1_a`: still one vehicle after coming back). **Check:** three levels (`D0_J`, `E0`, `D0_I`) were
  left and entered again after leaders and followers had died, changed sides or got out of vehicles:
  400 ticks each, no difference.
- The first visit to each part of a world's day (`0x45525d`; the digit in the level's
  name) is announced: 75 ticks of black, 50 of them with the text, a jingle (0x5f or
  0x5d), then music (0x68, 0x65 in part 1, none in some levels) and a fade from black (`0x43d4ff`).
  Boss music is 0x62.

### Bosses, their vehicles, containers and steps
- `CABoss` to `CFBoss` are at `0x47de90` + 0xf8 per boss, their vehicles `CBossA` to `CBossEE` at
  `0x483a40` + 0xf8 per vehicle. Most appear only after the level's billboards are gone, because
  their `name` is a switch `skey...` that must be 2.
- A boss on foot uses the weapon at definition +0xd4, inside a vehicle the one at +0xd8 (`0x42f3eb`).
  It never throws grenades. Its voices and messages are in `0x42f4d2`.
- When a boss dies in a stage with digit 2 (`0x42f418`), the screen flashes, the switch `clear`
  becomes 2 and all other enemies lose their health. The message uses the same loop counter as
  the enemy update, so that loop ends there and the others fall one tick later. Entering a level
  with `clear` set makes it day (`0x440da9`).
- `CFBoss` only flashes the screen (`0x436d93`).
- A boss's vehicle cannot be hurt for 125 ticks. In a stage with digit 2 it sends out small
  soldiers, and nobody can be driven out of it (`0x43407f`). `CBossE` and `CBossEE` stand still.
- `CCntner0`, `CCntner1` and `CStepLR` (`0x47f6e8`, `0x47f7e0`, `0x47f8d8`) have a list of their own.
  Weapons whose ball flags contain 0x20 hit them, by the same rules as people (`0x4288ce` calls
  `0x428526`), so armour has its own sound and effect. They become wrecks and leave
  items (`0x4344c0`).
- Containers are solid ground and can be pushed, also one against the other (`0x41c892`,
  `0x41ca5c`, `0x41d072`).
- The panel's screen shows noise when a boss is hit (`0x42f3af`).

**Check:** 27 boss recordings (14 of 400 ticks, 13 of 520 in which bosses, vehicles and squads are
beaten at ticks 300 and 420) agree in the player, enemies, shots, items and level random numbers.
The 13 also agree in the enemies' followers, which older recordings do not contain. In most of
the 14 no boss appears, because the billboards still stand. Left are:
- extra or missing app random numbers (they only choose pictures and pitches) in six of the 13,
- the camera in the first ticks, and a constant offset in `I2` that comes from placing the player.

Not compared with the original: the look of the screen flash, the panel's screen and the second
flash.

### The course of the game
- For each world the game keeps how far the player came (+0x7b: 4 once the boss is beaten, 5 when
  everything is done) and whether the Trade In was shown (+0x70).
- Entering a new world shows the Trade In first (`0x4570b6`): the results of the whole game so far
  under the emblem of the world that is **left**, and the followers, who are sold one by one. That
  money does not count as earned. Closing it stops its music at once (`0x4571f1`); then the save
  menu opens, and the announcement has only its jingle.
- Statistics are thirteen counters, among them ticks, saves, shots and hits.
- In worlds A to D and in J the player loses Master again on arrival, unless switch `nurse` is set.

### Saving
- The original's menus are Windows dialogs (`0x452200`, dialog 1500): ten places with rename and
  delete. A new name is `Data 1 [12/24/2026 Thu 10:05:33]`.
- F2 saves anywhere, but only with followers (string 0x88), and all of them are lost (0x9c), each
  counted as a loss. A save box, or the end of a Trade In, saves with them.
- F4 asks whether to stop the game (0x76).
- The port has the same rules with its own windows, which need only a direction pad and two
  buttons. The world stands still meanwhile. On purpose, saved games cannot be renamed: the list
  shows when each was saved. Saving over one asks first.
- The port's files (`save1.sav` to `save10.sav` in `~/.local/share/handkerchief`) are not the
  original's format. They hold a version, a checksum and the whole running game
  (`src/game/snapshot.cpp`), but nothing from the original's files.
- The game does not offer files saved by the original. The code that continues them
  (`src/game/import.cpp`) is kept for comparing both programs.

**Check:** 392 games, four in each of the 98 levels, were saved in the middle of random play and
loaded into a second game. Both went on for 60 ticks with the same keys and stayed the same in
state and picture. A cut-off or damaged file is refused with a message.

### World J and the ending
- In world J the player has no weapon. With Master he throws money instead (`0x43adf1`, weapon
  `0x482688`), 1000 for each throw while there is any (`0x43a9bb`).
- The money box (`CMapKey` type 4, `0x447613`) in `J0_A` has a slot of 40 by 4 pixels. A shot of
  money that hits it counts 1000 and lights the lamps. While the player stands no more than
  32 pixels below it, the camera goes to the box by at most 8 pixels per tick (`0x411d9d`).
- When the last money is thrown and the box has some (`0x446f48`), the player cannot move, turns
  into a butterfly after 75 ticks, and after 125 more the game is won. With 10000 or more in the box the lamps
  stay lit and butterflies rise from it.
- Then (`0x454908`) 250 ticks of "Handkerchief.", the names at one pixel per tick (tables
  `0x472320` and `0x4723e0`), and "THE END" until a button is pressed.

**Check:** two recordings (999 and 1299 ticks, rich and poor) agree in the player, camera, shots
and both random numbers in every tick. Screenshots of the original's ending and of a
Trade In differ from the port only by the mouse pointer.

Not compared with the original: the numbers in the Trade In when followers are sold.

### Network game
Read from the code and the maps; no network game was run. The port has none.

- One mode: up to four players, one per computer, all against all. The title's third entry opens a
  DirectPlay window (dialog 1488, `0x45afab`) with a connection, a name and Host or Join, and creates
  the session object at `0x4ad228`. If the host leaves, DirectPlay makes another player host.
- **Lobby** (dialog 1496, `0x4503bf`): chat, a character for each player and the host's settings.
  On Game Start (`0x4509d4`) nobody can join any more, a character that is taken twice or left open
  is drawn at random, and the host picks a random byte that places the players.

| Setting | Choices (`0x489378` on) |
|---|---|
| Character | Butterfly, Goldfish, Armadillo, Chameleon, Hummingbird, Lily |
| Map | A to E |
| Time | 1, 3, 5, 7, 10, 15, 20 or 30 minutes, or no limit |
| Medals | 1, 3, 5, 7, 10, 15 or 30, or none |
| Billboards | 4 to 8, or none |

- **Maps:** each is four levels, `N0_x0` to `N0_x3`, joined by exits, with two billboards each. Everybody
  starts in another level, at arrival point `1` or `2` (`0x452514`), with 2000 money (`0x439ec5`).
- **Medals:** who dies leaves the item `Badge0` (kind 7), and who picks it up has one more (`0x43a486`).
- **Billboards** (`CBillNet`, `0x442a75`): the last hit makes it the shooter's. While its owner lives
  nobody can damage it; when the owner dies it is free again (`0x44284a`).
- **Vending machines** (`CVendNet`, `0x44acb6`) belong to a billboard and work only while it has an
  owner, who pays 110. The others pay 210, of which the owner gets 100. The picture and the goods
  (`0x487288`) are chosen when the owner changes.
- **Death** (`0x43a29f`) takes the followers. 250 ticks later (`0x43a0f1`) the player is back at one of the
  two arrival points of a random level (`0x453910`).
- **Enemies come back** 3000 ticks after their leader has gone. Marker flag 0x80 holds back their first
  appearance by 1500 ticks, 0x40 by 3000, both by 4500 (`0x44611f`, `0x446464`, `0x445df3`).
- **The end** (`0x453a23`): the time is up, or somebody has the medals or the billboards. Who reached a
  target wins, else the best score: two points a medal, one a billboard (`0x453268`).
- Saving and F4 do not work. Enter or Space opens the chat (dialog 1487), which also leaves the game.

**Keeping in step:** every computer runs the whole game and only the keys are sent.
- The players send their keys to the host. In every tick it stores one entry of four sets of keys
  (`0x44f2b2`); a late player's last keys are used twice more, then none (`0x44efe9`).
- The host sends each player all entries that one has not confirmed, up to 250 (`0x44f358`), so a lost
  packet needs no repeat. Who falls further behind is dropped. The others run as many ticks as
  they have entries for (`0x44f242`), and give up after 10 seconds without a packet.
- Packets start with a type and a length: 1 chat, 2 ready to start, 3 the lobby's settings, 4 a player's keys,
  5 the host's entries, 7 a measurement of the delay (`0x44fa84`).

### HUD
- Built at `0x454261`. The bar above is sheet 10 tile 5; the panel is tiles 1, 2 and 4
  at y 352. Rows for the player and five followers start at 48,358, 20 pixels apart.
- The health bar (`0x4140ec`) is one pixel per 1/65536 health unit, plus a border. A
  newly gained maximum blinks for 125 ticks, but not when the row shows somebody else than before
  (`0x434b01`): the player and a vehicle, or a soldier who has just become a stronger one.
  Poison, cold and heat change its colour (`0x41e6bb`). A ride leaves the rider's own health and
  maximum alone, and a vehicle takes no items (`0x41e7bf`).
- A follower's row has its name plate (definition +0xe4), a small picture (+0xe8, or
  another one when hit: `0x42e388`, ghosts `0x4395c1`), health and ammunition. An arrow
  marks the one that lends its weapon (`0x43540d`), another tile every strong one with
  ammunition. The player's vehicle shows the name and stock of the first one inside; the name
  only when nobody walks behind it (`0x43533b`). The player's own row has no name.
- The weapon's picture comes from the first follower (message 0x12): a nurse with something
  left shows HEALING (6), though the player keeps the pistol. A strong one adds the red tile
  0x178 behind it (`0x435c94`).
- The screen on the right (`0x4357f9`) shows the world's emblem from `0x489bd0` while billboards
  stand, and in the last part of a world until it is won. Then it shows the butterfly 0x8104, its default
  (set at `0x4544c1`; seen in the running original). A level that never had billboards shows 0x8103, a
  "PARKING" sign. Every change starts with 12 ticks of noise, which also comes when the player is hit or
  changed. Below is the money, seven digits.

### Sound
- 105 sounds are listed at `0x4a5ba8` as {number, copies, name, flags}. `copies`
  is how many can play at once; when all are busy a new one is dropped (`0x45cc88`). A loop that
  finds none free, mostly footsteps, tries again every tick with a new random pitch.
- Files come from `Wav`, or `Wav/8bit` if missing there (`0x45c406`). All are PCM.
- The title's demo is silent: every sound with a place goes through `0x42683a`, which refuses
  if the world's flags contain 0x10020, and the title's are 0x34 (`0x4555d1`).
- Opening a window (`0x40f001`) does nothing to the sounds, so loops go on. The port pauses them, music
  included, while a window is open during a game: a deliberate difference.
- Volume and pan are in 1/100 dB. A 40 ms timer runs the fades (`0x45c70b`), from 0 to -100 dB
  whatever the volume: 17 steps at 6 dB, 25 at 4 dB. The sound keeps its copy until then.
- Sounds with flag 2 (music, jingles) start two timer steps later in the original.
  The port starts them at once.
- Volume and pan by distance from the player are at `0x426a11`.
- Weather (end of `0x4407a4`): light and heavy rain are the loops 0x55 and 0x56, light and strong
  wind 0x58 and 0x59, at full volume where the player is under open sky and 12 dB lower elsewhere.
  Whenever the strength is chosen anew, the old loop fades by 4 dB per step and the new one starts;
  there is one copy of each, so the same sound waits until it has faded. While the player is under
  water both fade out and 0x57 plays. Choosing the weather anew on entering a level (`0x440da9`,
  `0x440e9e`) and announcing a world stop them at once (`0x440ffe`).
- Whoever gets into a vehicle by himself makes sound 0x50 at full volume, followers who climb in
  after the leader at -200 (`0x419c4f`).
- The pitch of an enemy's weapon comes from its slot in the list of enemies, modulo 4. One without
  followers that turns or joins leaves an empty slot behind (`0x42e0ab`, `0x412a48`), which is never
  closed. One that dies does not.
- After the player's death the end of the music also silences every sound of the level, by flag
  0x10000 of the world (`0x4267ea`, called near `0x454e05`); only the jingle 0x5c is heard. Three
  recorded deaths confirm it. Where no music plays, the sounds go on.
- A leader who changes sides or gives somebody up still makes a step in that tick, because `0x42dbc1`
  goes on after `0x418e47`.
- The loop of a gun ends in the movement function (`0x41b85c`), which everybody goes through: also
  an empty vehicle whose driver left while firing, and the dead. A change of level destroys all
  characters (`0x423e25`), and each one falls silent then (`0x418548`).

**Check:** 21 recordings (400 to 1000 ticks) in which the original's calls of the sound functions were
logged with volume, pan and pitch. Weather, boarding, hits and weapons agree. The rain in `b0` starts
again a few ticks apart, because the original's fades run on a timer of their own. Left are small
differences in volume and pan (a position one step apart), and vehicles and ponds too far away to be
heard.

**Random numbers for sounds and pictures** (`0x40f512`) were compared draw by draw, with their callers. They
agree in all recordings but five. In `ma`, `kb` and `kc` it depends on when a fade ends, which follows real
time: two recordings of the original differ there as well. `x2` contains an announcement of 75 frames that
the comparison leaves out. In `ld_h` the original draws no rain marks in the first picture after a door
into another level; the reason is not found.

## Not yet traced
- Most class fields
- Purpose of a few numeric fields in `CCastMK` and `CTrap`
- Which run-time objects sit in each layer between `ITEM` and `FRONT`
- Meaning of most command-line switches (parser at `0x4516ae`)

## Local analysis
The Ghidra project and decompiler output are in the git-ignored `work/` folder.
Function names there that were assigned from virtual table position are provisional.

## Notes on running the original
- Started directly in a level with digit 0, it can crash in the announcement of the world.
  `HDK_NO_TITLE` in `tools/oracle/oracle.c` skips that.
- It crashes at `0x4108a2` if the display cannot switch to 640x480, because it
  uses a surface that was never created. Wine's virtual desktop avoids this.
- `reference/run-original.sh` runs a copy, so your original files stay unmodified.
