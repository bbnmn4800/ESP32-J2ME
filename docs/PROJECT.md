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
- Images and screen buffers hold **native RGB565** on this board (`PIX565_NATIVE`, `espjvm/j2me/pix565.h`); the
  S3 board keeps the panel's big-endian BGR565.
- **PMP split is off** (`CONFIG_ESP_SYSTEM_PMP_IDRAM_SPLIT=n`): the JIT writes and executes code in internal RAM,
  so SRAM is not write-xor-execute protected on this board.
- Console + debugger = native **USB-Serial-JTAG** (full-speed USB-C port) → `/dev/ttyACM*`, auto-reset works.
- **Bootloader is at 0x2000** on the P4 (not 0x0); `build.sh` reads all offsets from `build/flasher_args.json`.
- **`CONFIG_SPIRAM_XIP_FROM_PSRAM=y` is mandatory**: Java thread stacks live in PSRAM; without XIP every
  flash read disables the cache → `assert ... esp_task_stack_is_sane_cache_disabled()` at Java start.
- `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` is mandatory for this engineering-sample chip.
- Wi-Fi/BT is on the **ESP32-C6** co-processor (ESP-Hosted over SDIO) — not wired up; not needed yet.
  `flint.net.WiFi.isSupported()` returns false on the P4.
- **Audio**: ES8311 codec (I²C 0x18, shared bus with the GT911 → `board_i2c_bus()` in `touch.c`) on I2S0
  (MCLK 13, BCLK 12, LRCK 10, DOUT 9), NS4150 speaker amp enabled by GPIO11 — `boards/JC4880P443C/main/audio_hw.c`.
- **microSD**: SDMMC slot 0, 4-bit (CLK 43, CMD 44, D0–D3 39–42), card power from on-chip **LDO ch4 @ 3.3 V**
  (`boards/JC4880P443C/main/sdcard.c`). FAT32, mounted as FatFs drive **`1:`** (and `/sdcard` in the VFS).

---

## Where the code lives

```
FlintJDK/src/java.base/     java.base (Object, String, Class.getResourceAsStream, util, io…) → files/lib/java.base.jar
midp/src/                   MIDP/CLDC shim: javax.microedition.{lcdui,lcdui.game,m3g,midlet,media,rms,io}
                            + board.{Lcd,Touch,Png,Audio} native bridges                       → files/lib/midp.jar
midp/src/j2me/              Launcher (game menu) + GameBoot (starts MIDlet-1 of a game jar)
apps/GameRun/src/Main.java  legacy built-in Diamond Rush entry (menu item "Built-in app") → files/FlintApp.jar
espjvm/flintjvm/vm/src/     VM core: interpreter (flint_execution.cpp), JIT (flint_jit.cpp, P4 only), object heap
                            (flint_heap.cpp), collector (flint.cpp), classes, jar index (flint_jar.cpp)
espjvm/flintjvm/impl/src/   FatFs file API, FreeRTOS threads (Java stacks in PSRAM), lwIP
espjvm/core/src/            app_main, board init per chip (esp_board_esp32_*.cpp), USB-Serial-JTAG debugger
espjvm/system_api/src/      console I/O, key-input ring buffer, classpath (getClassPath)
espjvm/j2me/                J2ME player: boot selection (launcher vs game, NVS + restart), SD mount hook,
                            jar reader/repacker + program-jar resources, board.Sys natives
                            drawing natives (flint_native_pix.cpp, pix_pie_p4.S), PNG decoder, serial console, replay
espjvm/m3g/                 3D renderer behind javax.microedition.m3g (m3g_core.cpp, no VM dependency) and its natives
espjvm/audio/               sound engine (board-independent): MIDI synth + WAV + tones, mixer task
                            (j2me_audio.c) and the board.Audio bridge (flint_native_audio.cpp)
espjvm/native/src/          flint.io natives (GPIO/ADC/I2C/SPI/UART/…; chip-guarded)
boards/<BOARD>/main/        lcd.c, touch.c, audio_hw.c (P4), flint_native_{lcd,touch}.cpp, partitions.csv; P4: flash_fast.c (mapped
                            flash reads), fast_mem.c (memcpy & co.); boards/<BOARD>/sdkconfig.defaults
files/                      becomes the on-flash FAT "storage" partition (lib jars, fonts/, FlintApp.jar, res/)
game/                       your game JARs (git-ignored)
tools/play.py               serial terminal that forwards keystrokes (play from the PC keyboard)
tools/console.py            scripted console: launch games, press keys, screenshots, profiling (`!help` on the board)
tools/conform/              JVM conformance suite: the same tests on the PC's JDK and on the board, outputs compared
tools/m3g/                  PC test of the 3D renderer against a reference rasterizer; m3gdump.py shows what is in .m3g files
tools/dev/                  development helpers (see *Testing and measuring*)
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
| hold `#` for 1.5 s | next frame-rate limit of this game: none, 30, 25, 20, 15, 12 fps (kept on the SD card) |
| hold `*` for 1.5 s | 2 4 6 8 5 become the Nokia joystick (key codes −1…−5), again: digits (some builds ignore digits) |

Sound works on the P4 board (Nov 2026) — see *Audio* below. On the S3 board the engine runs silently
(timing + END_OF_MEDIA only; no codec driver there yet).

---

## Running games from the SD card

SD card layout (FAT32): put games in **`/games/*.jar`** (the card's root and one level of subfolders work too). The player creates `/j2me/cache/` (unpacked
copies) and `/saves/` (game saves) itself.

- **Boot** (`espjvm/j2me/j2me_boot.cpp`): with no launch request the VM runs `j2me.Launcher` from
  `midp.jar`. Picking a game stores its path in NVS and **restarts** — every game gets a fresh VM.
  On that boot the request is consumed, the game's cache jar becomes the program and
  `j2me.GameBoot` starts the class named in the manifest's `MIDlet-1`. After a crash (panic reset)
  the launcher comes back with a message.
- **Why a cache jar:** classes are used straight from the jar's bytes (method code is loaded on the first call),
  so entries must be STORED. `j2me_jar_repack()` inflates the game jar once into `/j2me/cache/<name>.jar`
  (+ `.id` stamp of size/date); the original file is never modified.
- **Reading jars** (`flint_jar.cpp`): the directory is hashed in RAM; a jar that is small compared to the free
  memory (< 1/8, at most 6 MB) is kept in RAM completely, others are read entry by entry.
- **Resources:** `Class.getResourceAsStream` → native `readResource0` reads the program jar through that index,
  falling back to `/res` (the built-in app's extracted assets).
  Relative names resolve against the class's package.
- **Leaving a game:** `MIDlet.notifyDestroyed()` → launcher; or hold the red soft key (BK) for 3 s.
- **Saves (RMS):** `RecordStore` persists to `<SD>/saves/<vendor_suite>/<store>.rms` (internal
  `/saves/...` without a card), written through on every change (tmp file + rename). Full MIDP 2.0
  API incl. `enumerateRecords`, listeners, `RecordStoreNotFoundException`.
- **Paths:** FatFs drive prefixes (`1:/...`) count as absolute in `Flint::isAbsolutePath`.
- **Text:** `Graphics.drawString` uses bitmap fonts `/fonts/{s,m,l}[b].fnt` generated from DejaVu Sans
  by `tools/make_fonts.py` (Latin-1 + Cyrillic incl. Kazakh). `String` also handles UTF-8, ISO-8859-1
  and Cp1251.
- **Input:** touch keys go to the current Displayable for both `GameCanvas` and plain `Canvas` games
  (`Display.pumpInput`, from repaint/flushGraphics on the game thread, plus a fallback thread when
  the game is idle). Soft keys trigger the screen's `Command`s unless it's a full-screen Canvas.

## Audio

`javax.microedition.media.Manager.createPlayer(InputStream, type)` reads the stream and hands the bytes to
`board.Audio.load()`; the format is sniffed from the data (`MThd` → MIDI type 0/1, `RIFF…WAVE` → PCM 8/16-bit
or IMA-ADPCM). Anything else gets a silent `NullPlayer`. `Manager.playTone()` beeps.

- **Engine** (`espjvm/audio/j2me_audio.c`): 32 kHz, 32 voices, 1 ms sequencer slices, one native task
  (core 1, prio 6) mixing 256-frame blocks into `audio_hw_write()`. Instruments are procedural (2-op FM /
  wavetable + filtered noise, picked by GM program family); channel 10 is a synthesized drum kit. No
  SoundFont — tweak the `P_*` / `D_*` patch tables to change the sound.
- **Boards** provide `audio_hw_init/audio_hw_write` and define `J2ME_AUDIO_HW`; without it the engine
  runs silently but in real time, so durations and `END_OF_MEDIA` stay correct.
- **Events**: `END_OF_MEDIA` is polled, not pushed — `Display.flush()` / `Canvas.repaint()` call
  `board.Audio.pump()` on the game thread (same reason as touch input), and `getState()` polls too.
  Listeners are never called while holding a shim lock (Diamond Rush's listener synchronizes on its
  sound object, whose thread may be inside `start()` at that moment).
- The old "sound-on stalls the loop" symptom came from the silent `NullPlayer` never sending
  `END_OF_MEDIA`, so the game's sound thread thought a sound was always playing.
- Host test: `espjvm/audio/j2me_audio.c` compiles on a PC with stub FreeRTOS headers — handy for
  rendering a game's MIDIs to WAV to tune patches without flashing.

## How the VM works

**Execution.** Methods start in the interpreter (`FExec::exec`, threaded code in internal RAM, quickened field
instructions, inline caches in `ConstMethod`). After 1500 calls + loop iterations a method is compiled by the JIT
(`flint_jit.cpp`, RISC-V only; the S3 only interprets). It is a template compiler with a register allocator per
block; innermost loops keep their hottest locals (and array lengths) in registers, small methods are inlined, and
blocks the interpreter has never executed are left out. Anything rare (unresolved classes, exceptions, class
initialization, contended monitors) leaves the compiled code and continues in the interpreter at the same
bytecode; code that is left often is recompiled. Both use the same Java stack frames, so either can call or return
into the other. Code lives in internal RAM; when that is full, everything not referenced from any stack is thrown
away (`FJit::reclaim`).

**Objects.** A 16-byte header (class, array length, monitor) and 4 bytes per field slot (8 for long/double).
`flint_heap.cpp`: pages of equal cells; mark bits live outside the objects and become the allocation bits after a
collection, so nothing is swept. Each thread allocates by bumping a pointer through a run of free cells, inline in
compiled code. Objects over 2 KB are separate blocks. Class objects and string literals are permanent.

**Threads.** All Java threads run on core 0, like on the single-core phones the games were tested on; core 1 has the
display, sound and touch tasks.

**Collector.** Stop-the-world mark & sweep. Threads stop at backward branches and method entries; a thread blocked in
a `SafeRegion` counts as stopped. Java stacks are scanned conservatively, everything else exactly.

Rules for native methods:
- Objects you create stay alive until your native method returns to Java (`FExec::refs`). Nothing else keeps an
  object alive: don't store object pointers in C variables that outlive the call.
- Put a `SafeRegion` around anything that can block. Inside it, only touch objects from your arguments or that you
  created in this call.
- `newArray` does not clear the array (`newByteArray` & co. do).
- `float` arguments and results are `jfloat` (a class, passed in an integer register), never `float`.

**Drawing.** `javax.microedition.lcdui.Graphics` → `board.Pix` → `flint_native_pix.cpp`. Images with alpha get a list of
opaque / transparent / translucent runs when they are first drawn. On the P4, long runs use the vector unit
(`pix_pie_p4.S`) with interrupts off for a few microseconds (using it the FreeRTOS way would pin the Java thread to one
core). `lcd_present` copies the finished frame; a task on core 1 scales and shows it.

**Frame-rate limit.** Many games move things by a fixed step per frame and counted on a slow phone. `board.Pace` (called
after each presented frame) holds a game at the limit its player chose, saved as `player.cfg` in the game's save directory.
Default: none. It cannot slow what follows the clock: in Asphalt 4 driving and steering do (measured on the board), and
only the car's lean, camera swing, drift angle, wall scrapes and blinking are per frame.

**3D (JSR-184 / M3G 1.1).** `javax.microedition.m3g` is the complete API in Java: scene graph, `.m3g` loader, animation,
skinning, morphing, picking, sprites. `Graphics3D` walks the scene and passes one submesh at a time to
`espjvm/m3g/m3g_core.cpp`, which transforms, lights, clips and *stores* the triangles. `releaseTarget()` draws them, one
16-line band after the other, on both cores (core 0 and a task on core 1 take turns). The depth buffer is one band high,
per core, in internal RAM: the external RAM is far too slow for it. Consequences:
- Texels must not change until the frame is finished: `Image2D.set` calls `M3g.finish(false)`, which draws what is stored
  and keeps the depth in external RAM. The same happens if a frame has too many triangles. `Graphics3D.live` keeps the
  arrays from being collected meanwhile.
- A background drawn first without depth (a sky) is drawn after the solid triangles that follow it, where nothing is yet.
- A depth clear in the middle of a frame is a mark in the triangle list.
- Immutable textures are rearranged when first used (`Image2D.texels`): blocks of one cache line (128 bytes); alpha that
  is only on/off becomes RGB565 with a colour key; other alpha is stored next to a finished 565 colour.
- `spanTex` (opaque), `spanBlend` (translucent) and `spanGen` (vertex colours, fog, clamping) cover what games use;
  `spanAny` does everything else, about 6 times slower (`!m3g` shows how many pixels went there).
- Texture filtering hints are ignored (always nearest, no mipmaps); perspective correction is always on.

## Testing and measuring

Everything below talks to the board through `/dev/ttyACM0` (close other monitors).

```bash
python3 tools/conform/run.py                        # PC (JDK 17+) = expected, board = actual, compare: 349 results
python3 tools/conform/run.py --board --parts --jit=1 --stress=23     # everything compiled, GC every 23 allocations, dead
                                                    # objects overwritten. Run this after any VM, JIT or library change.
FLINT_JIT_SMALL=1 ./build.sh                        # test build whose JIT constantly runs out of code memory
tools/console.py "run /lib/midp.jar j2me/GameTest" "wait 20"       # lcdui.game self test (positions and collisions vs. pixels)
tools/console.py "run /test/conform.jar conf/FileIo" "wait 20"     # SD card file integrity
python3 tools/conform/fuzz.py gen 7 200 ; tools/dev/fb.sh ; python3 tools/conform/fuzz.py run 1 30 1500     # random programs, JIT
                                                    # against the PC's JDK (delete files/test/fuzz.jar afterwards: 1 MB)
python3 tools/dev/replay.py asphalt 3000 "5@150 5@450 5@600 2@720+60 4@850+8" 0 1500     # a game on a virtual clock with
                                                    # scripted keys: every frame must be the same interpreted and compiled
tools/m3g/test.sh                                   # 3D renderer on the PC against a brute-force reference, with sanitizers
tools/console.py "run /lib/midp.jar j2me/M3gTest" "wait 20"        # the 3D API on the board: 495 hand-calculated results
tools/dev/rally.sh ; tools/dev/rally_soak.sh 5      # 3D reference scene (Sega Rally 3D), long run; console: !m3g
tools/console.py "jit skip Cls.method"              # (also: jit hash LO HI) leave methods uncompiled, to find a miscompiled one
tools/console.py "obj pkg/Class field.field"        # inspect a running game's objects
tools/dev/fb.sh                                     # build + flash, errors only
tools/dev/bench2.sh                                 # macro benchmark (checksums must match the JDK's)
tools/dev/games.sh ; tools/dev/race.sh 60           # frame rates of real games
tools/dev/soak.sh                                   # long run of three games
python3 tools/dev/cprof.py 8                        # cycle profile of both cores, C++ and compiled Java
python3 tools/dev/annotate.py DrawRegion            # instruction-level profile of a C++ function
python3 tools/dev/jitdis.py "Cls.method"            # machine code of a compiled method
python3 tools/dev/startup.py tower                  # timeline of a game's start
```
Profiler names to know: `? 4ffXX000` = shared JIT stubs; time with interrupts off shows up where they are switched on
again (`vPortExitCriticalMultiCore`, the end of `pie_end`).

## Gotchas / lessons learned

- **A JIT bug shows up as a wrong picture, not a crash.** Asphalt's torn polygons (Dec 2026): `y = x` made the pinned
  register of x the home of y, too, and y then followed every change of x. 348 hand-written tests did not have that
  pattern (more locals than registers, copied, then changed); `fuzz.py` finds it in 43 of 96 random programs. After any
  JIT change run the fuzzer *and* a replay of a real game.
- **Before trusting a new test, break something on purpose** and see it fail: the first version of the fuzzer did not.
- **`thread_local` on the P4**: with only zero-initialized thread-local variables ESP-IDF's linker script puts them where
  FreeRTOS copies unrelated bytes; every new task then starts with garbage in them. One initialized variable
  (`currentThread` in `flint_execution.cpp`) keeps the layout right. Don't remove its marker field.
- **ROM functions are not free**: the ROM's memcpy works byte by byte (→ `fast_mem.c`), `tinfl_decompress_mem_to_mem` needs
  11 KB of stack (→ `j2me_inflate`). `CONFIG_LIBC_OPTIMIZED_MISALIGNED_ACCESS` does not boot on this chip revision.
- **Big SD reads/writes need aligned DMA memory**, otherwise the driver goes sector by sector (2 instead of 10 MB/s): see the
  bounce buffer in `fatfs_system_io_api.cpp`.
- **Never call `cache_ll_*` directly** (one cache-sync unit, shared with the LCD driver): `esp_cache_msync` only.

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

**Working (P4 board):** boot, launcher, SD card, saves, sound, fonts, touch keypad and serial keyboard; Asphalt 4 (30 fps in
the race, its own limit), Tower Bloxx, Diamond Rush (19.5 fps, its own limit). CLDC 1.1 library complete.

**S3 board:** ran Diamond Rush in June 2026. Everything since (new heap, drawing layer, jar index) compiles for it but has
**not been run on that hardware**.

Also tried: Minigolf Mania 2 (playable, 25 fps), Jewel Fever (needs joystick mode, see *Controls*). **Sega Rally 3D** (JSR-184)
runs at its own limit of 16 fps; its 3D takes about 12 of the 62 ms of a frame. Games for the native 3D of Symbian phones
(`.sis`/`.sisx` files) are not Java and cannot run.

**Known gaps:** MIDP form items (`ChoiceGroup`, `TextField`, `StringItem`, `ImageItem`, `DateField`, `Gauge`-style items, item
listeners), `javax.microedition.io` connections, `ToneControl`; byte formats of `DirectGraphics` pixels; AMR/MP3 sound; S3 sound driver; other screen sizes (scale-to-fit in `lcd_present()`).

**Fixed VM/runtime bugs (history):** `getMethodInfo` index was `uint8_t` (classes with >256 methods); `invokespecial` NPE check;
`String(byte[],int,int,charset)`; Latin-1 sign-extension; `GameCanvas.paint()` no-op; `Thread.setPriority0` no longer throws;
crash-safe GC logging. Since then every language and library rule the conformance suite covers.
