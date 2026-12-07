# Tilt Maze

A tilt-controlled marble maze for the PIC64GX1000 Curiosity Kit, written on
Zephyr RTOS. You tilt a GY-521 (MPU-6050) board to roll the ball to the exit;
a pit sends you back to the start. Every finish time goes into a leaderboard,
and players enter their names over the Zephyr shell.

The game renders with LVGL to HDMI (1280x720), simulates the ball with
Chipmunk2D, and runs each subsystem on its own U54 core.

## Features

- Physics-based maze with pits, exit gate and a run timer
- Leaderboard with the 12 fastest runs (rank, name, best time), always visible
  on the right side of the screen
- Player names set from the serial terminal with `maze name <NAME>`
- Start screen overlaying the maze field until the game starts
- Timer shown above the field while a run is active
- Microchip and Zephyr logos centred along the bottom edge
- Optional WS2812 LED ring that follows the game state

## Hardware

| Item | Notes |
| ---- | ----- |
| PIC64GX1000 Curiosity Kit | with the FPGA design used by the other examples in this repository |
| microSD card | holds the HSS payload |
| HDMI monitor | 1280x720 |
| GY-521 (MPU-6050) | tilt sensor on the I2C header |
| Push button | on the mikroBUS INT pin, with a 10 kΩ pull-up |
| WS2812 ring, 24 LEDs | optional |
| USB cable | power and serial console |

### Wiring

GY-521:

| GY-521 pin | Curiosity Kit signal |
| ---------- | -------------------- |
| VCC        | 5V (or 3.3V)         |
| GND        | GND                  |
| SCL        | SCL                  |
| SDA        | SDA                  |
| AD0        | GND (or NC), address `0x68` |

Both `i2c0` and `i2c1` are probed at `0x68` and `0x69`, because the FPGA
design decides which controller reaches the header.

Button: one leg to the mikroBUS INT pin (`gpio1` pin 0, see `app.overlay`),
the diagonal leg to GND, and a 10 kΩ pull-up from INT to 3P3V.

LED ring: DIN to the mikroBUS MOSI pin, plus 5V and GND with a common ground.
No pull-up is needed. The game runs normally without a ring.

## Quick start: flash the prebuilt image

`payload.bin` in this directory is a ready-to-boot HSS payload. You do not need
a toolchain to try the game.

**Windows** (PowerShell as Administrator, repository root):

```powershell
Set-ExecutionPolicy -Scope Process Bypass -Force
.\setup\windows\flash.ps1 -List
.\setup\windows\flash.ps1 -DiskNumber <N> -PayloadPath .\examples\tilt_maze\payload.bin
```

**Linux** (repository root):

```bash
./setup/linux/flash.sh --list
sudo ./setup/linux/flash.sh --device /dev/sdX --payload examples/tilt_maze/payload.bin
```

Both scripts refuse system disks and check the payload magic before writing;
the Windows script also reads the data back to verify it. You still have to
confirm the target disk yourself, so check the disk number or device name
twice.

Insert the card, connect HDMI, the sensor and the button, and power the board.

## Build from source

### 1. Set up the toolchain

Run the setup script for your OS once. It installs the host tools, a Python
environment with `west`, Zephyr at the pinned revision, the Zephyr SDK and the
HSS payload generator. See [`setup/README.md`](../../setup/README.md) for
details and options.

```powershell
# Windows, normal (non-elevated) PowerShell
.\setup\windows\setup.ps1
```

```bash
# Linux
./setup/linux/setup.sh
```

### 2. Build the firmware

`setup/*/build.*` builds the Flappy reference example, so build Tilt Maze with
`west` directly.

**Windows:**

```powershell
. $HOME\pic64gx-zephyr\pic64gx-env.ps1
west build -p always -b pic64gx_curiosity_kit/pic64gx1000/u54/smp `
  -d $HOME\pic64gx-zephyr\build\tilt_maze examples\tilt_maze
```

Keep the repository and the build directory on the same drive letter. Zephyr's
build scripts compute relative paths and fail with
`ValueError: path is on mount 'C:', start on mount 'D:'` otherwise. A
directory junction counts as the drive it points to.

**Linux:**

```bash
. ~/pic64gx-zephyr/pic64gx-env.sh
west build -p always -b pic64gx_curiosity_kit/pic64gx1000/u54/smp \
  -d ~/pic64gx-zephyr/build/tilt_maze examples/tilt_maze
```

The result is `build/tilt_maze/zephyr/zephyr.elf` in the workspace.

### 3. Create the HSS payload

The bootloader (HSS) needs a payload image, not the raw `zephyr.bin`.

**Windows:**

```powershell
.\setup\windows\payload.ps1 -BuildDirectory $HOME\pic64gx-zephyr\build\tilt_maze `
  -OutputPath .\examples\tilt_maze\payload.bin
```

**Linux:**

```bash
./setup/linux/payload.sh --build-dir ~/pic64gx-zephyr/build/tilt_maze \
  --output examples/tilt_maze/payload.bin
```

Add `-Compare` (Windows) or `--compare` (Linux) to generate the image with both
the official and the portable Python generator and check that they agree.

The payload scripts take the hart configuration from the Flappy reference
example. It is identical to `hss-payload.yaml` here except for the set name, so
HSS reports `PIC64GX-HSS::ZephyrSMP` while booting. That is expected.

### 4. Flash

Use the commands from the quick start with your new `payload.bin`.

## Playing

| Screen | Button |
| ------ | ------ |
| Start screen | press to start a run |
| Playing | short presses are ignored; hold for 1 s or longer to return to the start screen |
| Game over / victory | press to return to the start screen |

Reaching the exit adds your time to the leaderboard under the current player
name. The default name is `PLAYER`.

### Player names and leaderboard (serial shell)

Connect a terminal at **115200 8N1** to the Zephyr console. The kit's USB
connector exposes several serial ports: HSS boot messages appear on MMUART0,
and Zephyr's console and shell run on **MMUART1**. If you see the HSS banner,
switch to the next port.

| Command | Effect |
| ------- | ------ |
| `maze name` | show the current player name |
| `maze name AXEL` | set the player name for the next runs |
| `maze name "Team Blue"` | names with spaces need quotes |
| `maze leaderboard` | print the leaderboard |
| `maze button` | simulate a short button press |
| `maze long_button` | simulate a long button press |

Names have 1 to 16 printable ASCII characters. Set the name before the run;
the name is captured when the ball reaches the exit.

The leaderboard keeps the 12 fastest runs in RAM. A reset or power cycle
clears it.

## Screen layout

```
+---------------------------------------------------------------+
|                                  [ TIME / BEST ]              |
|  +-------------------------------------------+   +---------+  |
|  |                                           |   | LEADER- |  |
|  |      maze field (750 x 536)               |   | BOARD   |  |
|  |      start screen covers this area        |   | #  NAME |  |
|  |                                           |   | 12 rows |  |
|  +-------------------------------------------+   +---------+  |
|               [ Microchip ]  [ Zephyr ]                       |
+---------------------------------------------------------------+
```

The geometry lives at the top of `src/maze_ui.c` (`UI_FIELD_*`, `UI_BOARD_*`,
`UI_HUD_*`). The maze itself is defined on a 700x500 design grid in
`src/maze_map.c`; `MAZE_SCALE` in `src/maze_map.h` enlarges walls, pits, goal,
ball and physics boundaries together.

## Threads and cores

Each module runs in its own thread, pinned to a U54 hart (`src/maze_cores.h`):

| Core | Thread   | Job |
| ---- | -------- | --- |
| 0    | ui       | LVGL scene graph and rendering; the only thread that touches LVGL |
| 1    | physics  | Chipmunk2D at about 60 Hz; the only thread that touches Chipmunk |
| 2    | game     | pit and goal rules, state machine, leaderboard |
| 3    | gy521    | 100 Hz I2C accelerometer polling |
| 2    | led_ring | WS2812 ring over SPI1 (shares core 2) |
| 3    | button   | mikroBUS button polling (shares core 3) |

Threads share only small snapshots: a spinlock-protected ball position, the
atomic tilt value, game state flags, and the spinlock-protected leaderboard
and player name.

## LED ring

| Situation | Ring |
| --------- | ---- |
| Start screen | steady white at half brightness |
| Playing | moving rainbow |
| Game over | red blinking until restart |
| Victory | rainbow blinking until restart |

The LED count is `chain-length` in `app.overlay`; brightness is `BRIGHTNESS` in
`src/led_ring.c`.

## Customising

### Sensor orientation

If the ball rolls the wrong way, change `TILT_INVERT_X`, `TILT_INVERT_Y` or
`TILT_SWAP_XY` at the top of `src/gy521.c`. Set `GY521_DEBUG_PRINT` to `1` to
print the filtered tilt on the console.

### Logos

The logos are pre-scaled, uncompressed LVGL images, so the firmware needs no
PNG decoder. The source files are in `assets/`. To regenerate the C files
(requires Python 3.10 or newer and Pillow 9.1 or newer), run from this
directory:

```bash
python tools/png_to_lvgl_argb.py assets/logo_microchip.png img_logo_microchip src --width 220
python tools/png_to_lvgl_argb.py assets/logo_zephyr.png img_logo_zephyr src --width 220 --white-dark-text
```

`--white-dark-text` turns the dark Zephyr wordmark white so it stays readable on
the dark background; the coloured symbol is not touched.

## Directory layout

```
CMakeLists.txt, prj.conf, app.overlay   Zephyr application
hss-payload.yaml                        HSS payload configuration (four U54 harts, M-mode)
payload.bin                             prebuilt payload for the quick start
assets/                                 logo source images
tools/png_to_lvgl_argb.py               PNG to LVGL image converter
src/main.c                              start-up, thread launch
src/maze_game.[ch]                      rules, state machine, leaderboard, shell commands
src/maze_ui.[ch]                        LVGL screen, layout, leaderboard view
src/maze_physics.[ch]                   Chipmunk2D simulation
src/maze_map.[ch]                       maze geometry
src/gy521.[ch], button.[ch], led_ring.[ch]   peripherals
src/img_*.[ch]                          generated image assets
```

The VDMA/HDMI display drivers, devicetree bindings and Chipmunk2D are reused
from `examples/flappy-microchip` and `examples/flappy-chipmunk2d`.

## Troubleshooting

**HSS prints `magic is ... vs expected b007c0de` and stops.** The card holds a
raw `zephyr.bin` or another non-payload file. Create `payload.bin` as described
above and flash that.

**The ball does not move.** The console prints `[gy521] no MPU-6050 found`.
Check the sensor wiring and the address jumper (AD0).

**CMake complains about a path that no longer exists.** The build directory
was created from a different workspace. Delete the build directory and build
again.

**No shell prompt.** You are probably on the HSS port (MMUART0). Open the next
serial port of the kit.

## Trademarks

Microchip and the Microchip logo are trademarks of Microchip Technology Inc.
Zephyr and the Zephyr logo are trademarks of the Linux Foundation. They are
used here only to identify the hardware and the RTOS this demo runs on.
