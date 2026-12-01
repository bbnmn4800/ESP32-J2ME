# J2ME games on ESP32 (Flint JVM)

Run classic **J2ME / MIDP-2.0 phone games** — first target: Gameloft's ***Diamond Rush*** — on
**ESP32** microcontrollers by executing the game's actual Java bytecode on the
[Flint JVM](https://github.com/FlintVN/FlintESPJVM), with a from-scratch **MIDP/CLDC compatibility
layer**, native **PNG decoding**, and an **on-screen touch keypad** — no recompilation of the game,
no emulator on a PC.

> Game `.jar` files are **not** included (they are their publishers' intellectual property — see
> [`game/README.md`](game/README.md)). Everything needed to *build the runtime* is here; supply your
> own legally-obtained copy of a game to build a flashable image.

**Goal:** a universal J2ME player — put any Nokia-style `.jar` on an SD card, pick it from a menu,
play it, and keep its saves on the card. See [`docs/PROJECT.md`](docs/PROJECT.md) for the roadmap.

---

## Supported boards

| `BOARD=` | Board | Chip | Display | Touch |
|---|---|---|---|---|
| `JC4880P443C` (**default**) | Guition **JC4880P443C_I_W** | ESP32-P4 (+ ESP32-C6 for Wi-Fi/BT), 32 MB PSRAM, 16 MB flash | ST7701S 480×800 **MIPI-DSI** | GT911 (I²C) |
| `ESP32-S3N16RX` | Guition **JC3248W535EN** | ESP32-S3-WROOM-1 **N16R8** (8 MB PSRAM, 16 MB flash) | AXS15231B 320×480 **QSPI** | AXS15231B (I²C) |

On the P4 board the 240×320 game is shown at **2×** (480×640) above a 480×160 touch keypad.
Use the **full-speed USB-C** port (native USB-Serial-JTAG) for flashing and the console.

## What this is

J2ME games are Java bytecode against the `javax.microedition.*` (MIDP/CLDC) API. The Flint
JVM can run Java bytecode on the ESP32, but ships no MIDP. This project adds everything in
between so the **unmodified** game jar runs on the chip:

```
   game .jar (unmodified bytecode)
            │
   ┌────────▼─────────────────────────────────────────────┐
   │ MIDP / CLDC shim  (midp/, pure Java)                  │
   │  lcdui {Canvas,Graphics,Image,Font,Display} +         │
   │  lcdui.game {GameCanvas,Sprite,TiledLayer,Layer,…} +  │
   │  midlet / media / rms / io                            │
   └────────┬───────────────────────────────┬─────────────┘
            │ flint.drawing (RGB565 raster)  │ board.* natives
   ┌────────▼──────────┐            ┌────────▼──────────────────────────┐
   │ Flint JVM (espjvm)│            │ board.Lcd   (panel present/scale)  │
   │  + java.base      │            │ board.Touch (I²C + on-screen keypad)│
   │  (FlintJDK)       │            │ board.Png   (native PNG decode)    │
   └───────────────────┘            └────────────────────────────────────┘
                     ESP-IDF v5.5.x · ESP32-P4 / ESP32-S3
```

| Area | Where |
|------|-------|
| MIDP / CLDC + Game API shim | [`midp/src/`](midp/src) → `files/lib/midp.jar` |
| `java.base` additions (Random, Date/Calendar, IO, …) | [`FlintJDK/src/java.base/`](FlintJDK/src/java.base) → `files/lib/java.base.jar` |
| Display driver + present | `boards/<BOARD>/main/lcd.c`, `flint_native_lcd.cpp` |
| On-screen touch keypad | `boards/<BOARD>/main/touch.c`, `flint_native_touch.cpp`, [`midp/src/board/Touch.java`](midp/src/board/Touch.java) |
| Native PNG decoder (ROM miniz) | `boards/<BOARD>/main/flint_native_png.cpp`, [`midp/src/board/Png.java`](midp/src/board/Png.java) |
| Launcher (instantiates the MIDlet) | [`apps/GameRun/src/Main.java`](apps/GameRun/src/Main.java) → `files/FlintApp.jar` |
| RGB565/ARGB565 blits, VM fixes | `espjvm/flintjvm/native/draw/...`, `espjvm/flintjvm/vm/...` |
| Per-chip board init | `espjvm/core/src/esp_board_esp32_*.cpp` |

The game and its assets live on a FAT **`storage`** flash partition (built from
[`files/`](files)); the firmware mounts it and runs `FlintApp.jar`, which loads the game's
classes and `getResourceAsStream`s its assets from `/res`.

---

## Prerequisites

- **ESP-IDF v5.5.x** (default location `~/esp/v5.5.2/esp-idf`, or set `ESP_IDF=...`).
- **JDK 17+** (tested with 21) — `build.sh` picks `$JAVA_HOME`, then `PATH`, whichever is ≥ 17.
- `make`, `unzip`, `bash`, `python3`.
- Your own copy of **`DiamondRush_s40v5.jar`** in [`game/`](game/README.md).

## Build

```bash
./build.sh                          # Guition JC4880P443C (ESP32-P4)
BOARD=ESP32-S3N16RX ./build.sh      # Guition JC3248W535EN (ESP32-S3)
```

`build.sh` compiles `java.base` (FlintJDK) → `midp.jar` → `FlintApp.jar`, runs `idf.py build`,
packs the `storage` partition, and merges everything into one image:

```
boards/build/<BOARD>_FlintJVM_Release.bin
```

## Flash & play

Close any serial monitor first (only one program may own the port). `build.sh` prints the exact
command; esptool comes from ESP-IDF's Python environment:

```bash
~/.espressif/python_env/idf5.5_py3.12_env/bin/python -m esptool --chip esp32p4 -p /dev/ttyACM0 \
  write_flash -z 0x0 boards/build/JC4880P443C_FlintJVM_Release.bin      # S3 board: --chip esp32s3

python3 tools/play.py /dev/ttyACM0      # console + keyboard input; quit with Ctrl-]
```

You should see the boot banner → `Main.main` → asset loads → the game rendering, with the
touch keypad in the bottom strip. Sound on works on the P4 board (built-in speaker).

---

## Status

- ✅ Boots the genuine Gameloft `GloftDIRU` MIDlet on **ESP32-P4** and **ESP32-S3**; loads all assets.
- ✅ MIDP + Game API render path; **native PNG decode** (real art).
- ✅ On-screen **touch keypad** drives input on the game thread; PC keyboard via `tools/play.py`.
- ✅ **Sound** (P4): MIDI played by a built-in FM/wavetable synth + drum kit, WAV (PCM/IMA-ADPCM),
  tones — ES8311 codec + speaker amp over I2S.
- ✅ **Game menu + SD card**: any `.jar` in `/games` on a FAT32 microSD; saves (RMS) stored in `/saves`
  on the card; hold the red soft key 3 s to return to the menu.
- ✅ **Fast JVM**: JIT compiler for RISC-V (P4), bump-allocating object heap with a stop-the-world collector, vector-unit
  sprite blitting. Asphalt 4 races at its own 30 fps limit.
- ✅ **CLDC 1.1** library complete; a conformance suite (`tools/conform/`) compares the board with a desktop JDK.
- ✅ **3D games**: the Mobile 3D Graphics API (JSR-184 / M3G 1.1) with a software renderer that uses both cores of the P4.
- ⚠️ The **ESP32-S3** firmware compiles with all of this, but it has not been run on that board since June 2026.
- 🚧 Next: other screen sizes, Nokia UI API, more MIDP UI (Form/List/TextBox). Details in [`docs/PROJECT.md`](docs/PROJECT.md).

## Repository layout

```
espjvm/        Flint JVM core (vm, native, system_api, impl)   [from FlintESPJVM]
FlintJDK/      java.base sources (compiled to java.base.jar)   [from FlintJDK]
midp/          MIDP/CLDC + Game API shim + board.{Lcd,Touch,Png} Java
boards/        one ESP-IDF project per board (JC4880P443C, ESP32-S3N16RX, + upstream Flint boards)
apps/GameRun/  launcher MIDlet host (Main.java)
files/         staged into the FAT "storage" partition (lib jars, app, assets)
game/          <-- put your game .jar here (git-ignored)
tools/         play.py (serial keyboard/console)
third_party/   guition-jc4880p4-bsp (MIT) — P4 board bring-up reference
docs/          PROJECT.md — requirements, gotchas, roadmap
build.sh       one-shot build
```

## Credits & licensing

- **Flint JVM** — [FlintVN/FlintESPJVM](https://github.com/FlintVN/FlintESPJVM) and
  **FlintJDK** — [FlintVN/FlintJDK](https://github.com/FlintVN/FlintJDK). See
  [`LICENSE.txt`](LICENSE.txt) and [`README.FlintESPJVM.md`](README.FlintESPJVM.md). This repo
  contains modified copies of those projects' sources.
- **guition-jc4880p4-bsp** © ultramcu, MIT — the ST7701S init table and P4 bring-up recipe used by
  `boards/JC4880P443C` ([`third_party/guition-jc4880p4-bsp`](third_party/guition-jc4880p4-bsp)).
- **Diamond Rush** is © **Gameloft**. Game jars/assets are **not** distributed here; you must
  supply your own. This project is a non-commercial compatibility/education effort.
- The MIDP shim, board drivers, PNG decoder, touch keypad and integration glue in this repo are
  the project's own work; reuse under the same terms as the upstream Flint license unless noted.
