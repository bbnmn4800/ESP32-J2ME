# Project notes — J2ME games on ESP32 (Flint JVM)

Running **unedited** J2ME / MIDP-2.0 games (first target: Gameloft *Diamond Rush*, `GloftDIRU`) on
ESP32 chips via the **Flint JVM**. Everything lives in this one repo; all paths below are relative
to the repo root.

---

## Core requirements (do not violate)

1. **Game JARs stay UNEDITED.** All compatibility work goes into the runtime — `java.base`
   (`FlintJDK/`), the MIDP shim (`midp/`), the VM (`espjvm/`) or native drivers (`boards/`).
   Never patch/recompile game classes to make them run.
2. **Universal J2ME player.** Goal: drop *any* MIDP/CLDC (Nokia-style) JAR on an **SD card**, pick it
   from an on-device menu, run it, and keep its **save data (RMS) on the SD card** — like a phone.
   Keep game-specific assumptions out of the VM/shim.
3. **Portable across ESP32 boards.** Board-specific code lives only under `boards/<BOARD>/`
   (display, touch, pins, sdkconfig); shared code uses `SOC_*` / `CONFIG_*` guards.
4. **Don't keep anything important in `/tmp`.**

---

## Boards

| `BOARD=` | Hardware | Display / touch | Status |
|---|---|---|---|
| `JC4880P443C` (**default**) | Guition JC4880P443C_I_W — **ESP32-P4** (eng. sample rev v1.3) + ESP32-C6, 32 MB PSRAM, 16 MB flash | ST7701S 480×800 MIPI-DSI + GT911 I²C | **runs Diamond Rush** (Nov 2026) |
| `ESP32-S3N16RX` | Guition JC3248W535EN — ESP32-S3 N16R8 | AXS15231B QSPI 320×480 + AXS15231B touch | ran Diamond Rush (June 2026) |

**JC4880P443C notes** (bring-up recipe from the MIT `third_party/guition-jc4880p4-bsp`):
- Game renders at native **240×320**; `lcd_present()` scales it **2×** → top 480×640. Bottom 480×160 is
  the touch keypad (numpad + OK/BK soft-key column). Two DPI framebuffers, vsync-gated swap.
- flint.drawing is big-endian **BGR565**; the P4 driver converts to native RGB565 in software
  (`LCD_SWAP_RB` in `boards/JC4880P443C/main/lcd.c`).
- Console + debugger = native **USB-Serial-JTAG** (full-speed USB-C port) → `/dev/ttyACM*`, auto-reset works.
- **Bootloader is at 0x2000** on the P4 (not 0x0); `build.sh` reads all offsets from `build/flasher_args.json`.
- **`CONFIG_SPIRAM_XIP_FROM_PSRAM=y` is mandatory**: Java thread stacks live in PSRAM; without XIP every
  flash read disables the cache → `assert ... esp_task_stack_is_sane_cache_disabled()` at Java start.
- `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` is mandatory for this engineering-sample chip.
- Wi-Fi/BT is on the **ESP32-C6** co-processor (ESP-Hosted over SDIO) — not wired up; not needed yet.
  `flint.net.WiFi.isSupported()` returns false on the P4.
- microSD: SDMMC 4-bit (CLK 43, CMD 44, D0–D3 39–42), card power from on-chip **LDO ch4 @ 3.3 V**
  (see BSP README gotcha #3). Not wired up yet — next milestone.

---

## Where the code lives

```
FlintJDK/src/java.base/     java.base (Object, String, Class.getResourceAsStream, util, io…) → files/lib/java.base.jar
midp/src/                   MIDP/CLDC shim: javax.microedition.{lcdui,lcdui.game,midlet,media,rms,io}
                            + board.{Lcd,Touch,Png} native bridges                       → files/lib/midp.jar
apps/GameRun/src/Main.java  launcher: instantiates the MIDlet, startApp                  → files/FlintApp.jar
espjvm/flintjvm/vm/src/     VM core (flint.cpp, flint_execution.cpp, flint_class_loader.cpp, zip reader)
espjvm/flintjvm/impl/src/   FatFs file API, FreeRTOS threads (Java stacks in PSRAM), lwIP
espjvm/core/src/            app_main, board init per chip (esp_board_esp32_*.cpp), USB-Serial-JTAG debugger
espjvm/system_api/src/      console I/O, key-input ring buffer, classpath (getClassPath)
espjvm/native/src/          flint.io natives (GPIO/ADC/I2C/SPI/UART/…; chip-guarded)
boards/<BOARD>/main/        lcd.c, touch.c, flint_native_{lcd,touch,png}.cpp, sdkconfig.defaults, partitions.csv
files/                      becomes the on-flash FAT "storage" partition (lib jars, FlintApp.jar, res/)
game/                       your game JARs (git-ignored)
tools/play.py               serial terminal that forwards keystrokes (play from the PC keyboard)
third_party/                guition-jc4880p4-bsp (MIT) — P4 board reference
```

---

## Commands

```bash
./build.sh                         # default BOARD=JC4880P443C; BOARD=ESP32-S3N16RX for the S3 board
ls /dev/ttyACM*                    # port drifts between reconnects; close any monitor first
$IDF_PYTHON_ENV_PATH/bin/python -m esptool --chip esp32p4 -p /dev/ttyACM0 \
    write_flash -z 0x0 boards/build/JC4880P443C_FlintJVM_Release.bin
python3 tools/play.py /dev/ttyACM0 # play/monitor; quit with Ctrl-]
```
- `build.sh` prints the exact flash command at the end. esptool lives in ESP-IDF's python env
  (`~/.espressif/python_env/idf5.5_py3.12_env/bin/python`), not the system python.
- If the JAR is missing, `build.sh` reuses the already-staged `files/res` + `files/FlintApp.jar`
  instead of wiping them.
- Read-only logs: `idf.py -C boards/<BOARD> -p /dev/ttyACM0 monitor` — never use it to play
  (its Ctrl-T menu eats keys).
- If flashing can't connect: hold **BOOT**, tap **RESET**, release **BOOT**.
- Disassemble game classes: `javap -c -p -v` (any JDK 17+).

### Controls (`tools/play.py`)
| Keys | Action |
|------|--------|
| `w`/`a`/`s`/`d` or `2`/`4`/`8`/`6` | up / left / down / right |
| `5` / `Space` / `e` | fire / select |
| `o` | left soft key (OK / Options) |
| `b` | right soft key (Back) |
| `0`–`9`, `*`, `#` | pass through |

Play with **sound OFF** for now (audio/MIDI is not implemented; sound-on stalls the loop).

---

## Gotchas / lessons learned

- **Only `FlintAPI::System::consoleWrite` is visible** on the console; `ESP_LOGx`/`esp_rom_printf` are
  silent. No `snprintf` on Java/task stacks (newlib vfprintf can fault) — format ints by hand.
- **Deliver input on the game's own thread** (`GameCanvas.flushGraphics()` → `pumpTouch()`); a separate
  input thread gets starved by the game's flat-out render loop, and boosting its priority stalls the game.
- **Touch is polled in a native FreeRTOS task** (core 1, prio 5); Java only reads a shared key.
- **I2C driver conflict:** flint.io uses the legacy `driver/i2c.h`, touch uses `driver/i2c_master.h` →
  `CONFIG_I2C_SKIP_LEGACY_CONFLICT_CHECK=y`.
- **Changing `sdkconfig.defaults` needs `rm boards/<BOARD>/sdkconfig`** — existing values are not overridden.
- **Close the monitor before flashing**; a busy port can silently keep the old firmware.
- **Change ONE thing at a time** and re-test.

---

## Status

**Working (both boards):** boot, MIDlet creation, display, PNG decode, menus, serial-keyboard and
on-screen touch input, gameplay.

**Next (in order):**
1. **SD card** on the P4 (SDMMC + LDO ch4), mounted next to the flash FAT.
2. **Resources from inside the JAR** (`Class.getResourceAsStream` reads the zip, incl. deflate) — no
   more `files/res` extraction, so any JAR can run as-is.
3. **Launcher menu**: list `/sdcard/games/*.jar`, read `MIDlet-1` from each manifest, run the chosen one.
4. **Persistent RMS** on the SD card (`/sdcard/saves/<MIDlet-Name>/<store>.rms`).
5. Other screen sizes (128×128, 176×208, 240×320, 320×240…) — scale-to-fit in `lcd_present()`.
6. Audio (ES8311 + I2S, MIDI/tones), Nokia UI API (`com.nokia.mid.ui.*`), more MIDP coverage.

**Fixed VM/runtime bugs (history):** `getMethodInfo` index was `uint8_t` (classes with >256 methods);
`invokespecial` NPE check; `String(byte[],int,int,charset)`; Latin-1 sign-extension; `GameCanvas.paint()`
no-op; `Thread.setPriority0` no longer throws; crash-safe GC logging.
