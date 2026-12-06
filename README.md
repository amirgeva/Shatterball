# Shatterball

![Three balls in play on the Diamond level, with Wide, Triple, Slow and Catch active and two capsules falling](docs/screenshot.png)

A brick-breaking arcade game written in C++17 with SDL2. You steer a paddle
with the mouse and keep a ball bouncing into a wall of glass bricks. Broken
bricks sometimes drop power-up capsules, and catching one changes the paddle
or the ball. Some capsules help and some hurt.

The game draws a 640 x 360 screen and scales it up by whole pixels to fit the
window or the display. It has twelve hand-made levels. All the art (bricks,
paddle, capsules, walls, logo, app icon) and every sound effect is generated
by code, so the game ships with no asset files.

## How to play

| Input | Action |
| --- | --- |
| Mouse left / right | Steer the paddle |
| Left or right click (or Space, Enter, Up) | Launch the ball / release a caught ball |
| Left / Right arrows (or A / D) | Steer with the keyboard |
| Esc or P | Pause (resume or quit to the menu) |
| M | Sound on / off |
| F11 or Alt+Enter | Toggle fullscreen |

During play the mouse is captured: the pointer is hidden and only its
sideways motion moves the paddle. Pausing, losing focus or ending the game
gives the pointer back. **Mouse** in the menu sets the speed from 50% to 250%.
At 100% the paddle moves as far as the pointer would have on the screen.

Where the ball lands on the paddle decides where it goes. The middle sends it
straight up and the ends send it off at up to 60 degrees. Every life starts
with the ball resting on the paddle. It launches when you click, or by itself
after 8 seconds.

### Power-ups

![The menu over the attract-mode demo, with the power-up legend on the right](docs/menu.png)

A broken brick drops a capsule 16% of the time, and always after 15 bricks
without one. At most three capsules fall at once. Catch a capsule with the
paddle to collect it (100 points). Cool colours help and warm colours hurt:

| Capsule | Power | Effect |
| --- | --- | --- |
| **W** green | Wide | The paddle grows one size: 52, 72, then 92 px. |
| **N** red | Narrow | The paddle shrinks one size, down to 34 px. Wide and Narrow cancel step for step. |
| **3** violet | Triple | Every ball splits into three, up to 16 balls. |
| **S** blue | Slow | The ball slows to 62% speed for 15 seconds. Cancels Fast. |
| **F** orange | Fast | The ball speeds up to 140% for 12 seconds. Cancels Slow. |
| **C** cyan | Catch | For 20 seconds the ball sticks to the paddle. Click to release it; it releases itself after 3 seconds. |

The right-hand panel lists all six. While one is active its name lights up
and shows a timer bar, the paddle size or the number of balls. Losing the
paddle cancels every power-up. So does finishing a level.

### Bricks, scoring and lives

![The Core, the last level: glass walled in by silver, with steel in the corners and cracked silver along the bottom](docs/the-core.png)

| Brick | Hits | Points |
| --- | --- | --- |
| Glass (nine colours) | 1 | 40 (white) to 120 (blue) |
| Silver | 2 on levels 1-6, 3 on levels 7-12; cracks show the damage | 50 + 25 x level |
| Steel | Never breaks | - |

* A level ends when every glass and silver brick is gone. Clearing it is
  worth 2000 points.
* You start with three paddles and earn another every 20,000 points (nine at
  most).
* The ball starts each level a little faster (200 px/s on level 1, up to
  263 px/s from level 10). It also speeds up the longer a paddle survives,
  up to 22% faster. The **Ball speed** readout shows the current speed.
* If the ball goes 10 seconds without touching the paddle or hitting a
  brick that can break (stuck circling between steel), each bounce is
  nudged by a few degrees until it gets free.

### Levels and the menu

![The Level Clear banner over the falling shards of the last brick on Chevron](docs/level-clear.png)

The menu runs the autopilot on one of the early levels in the background.
Use the mouse or Up / Down to pick a line, and Left / Right or a click to
change it. On a value line, clicking the left half steps it down and the
right half steps it up.

The twelve levels are First Light, Pyramid, Checkers, Diamond, Columns, Bands,
Fortress, Chevron, Windows, Heart, Gridlock and The Core. **Level** in the
menu starts at any level you have reached. The high score, the furthest
level, the mouse speed, sound and fullscreen settings are saved in
`settings.ini` in the per-user folder SDL picks. On Windows that is
`%APPDATA%\Shatterball\Shatterball\`.

## Building

You need CMake 3.16+, a C++17 compiler and SDL2 (2.0.18 or newer). If CMake
cannot find SDL2, it downloads and builds it automatically. Turn that off with
`-DSHATTER_FETCH_SDL=OFF`.

**Windows (Visual Studio + vcpkg):**

```sh
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
build\Release\shatterball.exe
```

`vcpkg.json` makes vcpkg install SDL2 automatically. `SDL2.dll` is copied next
to the executable, and the procedurally drawn icon is embedded in the `.exe`.

**Linux:**

```sh
sudo apt install build-essential cmake libsdl2-dev   # or your distro's equivalent
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/shatterball
```

**macOS:**

```sh
brew install cmake sdl2
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/shatterball
```

The game has been built and tested on Windows only. The Linux and macOS steps
use only SDL2 and the standard library, but have not been tried yet.

## Tests

`shatter_tests` checks the game rules without opening a window:

* Every level layout is 13 bricks wide, uses only known brick codes and
  leaves room above the paddle.
* A served ball bounces off a paddle that follows it for 20 seconds without
  being lost. Its speed stays constant.
* Fast balls fired at 48 angles into a full wall never end up inside a brick.
  A ball in a tight steel corridor never gets into the steel either.
* Each power-up does what the table above says. That includes the size
  limits, the 16-ball cap, Slow and Fast cancelling each other, and Catch
  holding, carrying and releasing the ball. Capsules are collected or missed.
* Losing the ball costs a paddle and cancels power-ups. A cleared level loads
  the next one, the last level ends in victory, the third lost paddle ends the
  game, and 20,000 points earn a paddle.
* The autopilot clears all twelve levels, so no brick is unreachable and
  nothing gets stuck.
* The same seed plays out the same game.

```sh
ctest --test-dir build -C Release
build\Release\shatter_tests.exe
```

## Command-line options

```
--scale N              window size as a multiple of 640x360 (default: as large as fits)
--screenshot FILE.bmp  play offscreen with the autopilot, save one frame and exit
--scene NAME           menu | play | powers | pause | clear | over | victory (default play)
--level N              level to play for --screenshot (default 1)
--time S               seconds of autopilot play before the capture
--seed N               random seed (screenshots default to 1)
--shot-scale N         pixel scale of the saved screenshot (default 2)
```

The screenshots in `docs/` were made with:

```
shatterball --screenshot screenshot.bmp  --scene powers --level 4 --time 10
shatterball --screenshot menu.bmp        --scene menu
shatterball --screenshot the-core.bmp    --scene play   --level 12 --time 25
shatterball --screenshot level-clear.bmp --scene clear  --level 8  --time 20
```

and converted to PNG.

## How it works

* The rules live in `src/core/world.cpp` and run in fixed 1/240 s ticks with
  their own seeded random generator, with no SDL. The ball moves in steps of
  at most 1.5 px and collides as a circle against the brick grid. When it
  touches two bricks at once, their normals are summed. A corner that has a
  brick beside it counts as part of that brick's flat face. Together these
  stop odd bounces off the seams between bricks.
* The autopilot (`src/core/autopilot.cpp`) plays the menu demo, the
  screenshots and the tests. It predicts where the ball will reach the paddle
  and lands it off-centre to aim at a brick. When steel is in the way it
  traces other rebound angles, walls included, to find a shot that hits a
  breakable brick first.
* Everything is drawn into a 640 x 360 render target. The game scales it up
  by whole pixels when that leaves little of the window unused, and by the
  exact fit otherwise.

## Layout

```
src/core/   levels, game rules and ball physics, autopilot (no SDL dependency)
src/gfx/    software rasterizer, procedural art, 5x7 pixel font (no SDL dependency)
src/app/    SDL2 game: menu, input, rendering and effects, synthesized audio, settings
tools/      icongen: writes the app icon as a Windows .ico at build time
tests/      headless rule and physics tests
docs/       README screenshots
```
