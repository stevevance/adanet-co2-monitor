# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Battery-powered CO₂ monitor firmware for an Adafruit Feather ESP32-S3 with a 2.13" tri-color e-ink FeatherWing, Sensirion SCD4x CO₂ sensor, and DPS310 pressure sensor. The hardware is enclosed in 3D-printed case parts (`adanet-case-*.stl`) and assembled from the BOM in `README.md`. Design goals: several-week battery life via aggressive deep-sleep; a readable e-ink display that refreshes every 180 s (the screen's minimum refresh interval).

## Sketches

Two independent Arduino sketches, each in its own folder/file at the repo root:

- `adanet-co2-monitor.ino` — the main firmware that runs on deployed devices.
- `aio_sync.cpp` / `aio_sync.h` — Adafruit IO upload module compiled into the main sketch (see "Adafruit IO sync" below).
- `adanet-init/adanet-init.ino` — one-time helper run over serial to pick °C/°F display units and perform SCD4x factory reset + forced recalibration against `CO2_AMBIENT` (defaults to 430 ppm; edit before calibrating if local ambient differs). Run this before flashing the main firmware for the first time.

`tools/` holds helper scripts (button-free flashing, Adafruit IO → CSV export); see `tools/README.md`. There is no build system beyond the Arduino toolchain — these are `.ino` sketches, not a PlatformIO or CMake project.

## Build / flash

Requires Arduino IDE (1.8.19 / 2.x) with these libraries installed via Library Manager: Adafruit DPS310, Adafruit EPD, Adafruit MAX1704X (or Adafruit LC709203F — see compile-time flags below), Adafruit ThinkInk, Sensirion I2C SCD4x. The ESP32 Arduino core (v3.3.5-tested) must be installed per Espressif's arduino-esp32 instructions.

Board settings (Tools menu):
- Board: **Adafruit Feather ESP32-S3 2MB PSRAM**
- USB Mode: **Hardware CDC and JTAG**
- Upload Mode: **UART0/Hardware CDC**

Command-line build (matches the board's existing tinyuf2 partition table, app at 0x10000):
`arduino-cli compile -b "esp32:esp32:adafruit_feather_esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,UploadMode=default,PartitionScheme=tinyuf2" --output-dir build .`
`tools/flash_and_log.sh` loads a build without the buttons by catching the USB port during a wake.

To upload from the IDE: hold **BOOT/DFU**, tap **Reset** to enter ROM bootloader, then Upload from the IDE. After upload, tap Reset again to start the firmware. The case must be open during flashing — the buttons are not externally accessible once the self-tapping screws are in.

## Compile-time configuration

Both sketches are gated by `#define` flags near the top of the `.ino` files; these must match the actual hardware revision:

- `USE_MAX17048` — selects Adafruit MAX17048 fuel gauge. Remove to fall back to LC709203F (older hardware).
- `USE_TRICOLOR_MFGNR` — selects the `ThinkInk_213_Tricolor_MFGNR` panel driver. Remove for the older `ThinkInk_213_Tricolor_RW` panel.
- In this fork both flags above are **commented out**, because the development unit is an early build (LC709203F + RW panel). Uncomment for later hardware.
- `LOG_REFRESH` (main sketch only, usually passed as `-DLOG_REFRESH` via `compiler.cpp.extra_flags`) — prints one status line per wake (refresh decision, readings, upload status) over USB serial **without** changing sleep behavior.
- `DEBUG` (main sketch only) — enables 115200-baud serial logging and **skips deep sleep**, so the device stays awake after a single cycle. Leave off for normal operation.

Keep these flags in sync between `adanet-co2-monitor.ino` and `adanet-init/adanet-init.ino` when working on a board — the init sketch must talk to the same fuel gauge and panel.

## Runtime architecture

The main firmware runs entirely in Arduino's `setup()`; `loop()` is unreachable in normal operation because `setup()` ends in `esp_deep_sleep_start()`. Every wake executes one full measurement+display cycle:

1. Power up I²C rail (`I2C_POWER` high), disable NeoPixel.
2. Read temperature-units preference (`'C'`/`'F'`) from NVS via `Preferences` namespace `adanet-co2`.
3. Read battery % from the fuel gauge, then hibernate it.
4. `begin_I2C()` the DPS310 and start SCD4x periodic measurement.
5. Loop `NUM_MEASUREMENTS` (=2) times: light-sleep 4 s, poll `getDataReadyStatus` every 250 ms (timeout 4 s → error `0x000100FF`), read pressure, push it into the SCD4x via `setAmbientPressureRaw` (hPa, uint16_t), read CO₂/temp/humidity. The first reading is intentionally discarded per Sensirion's low-power-operation app note. **Use the `Raw` variant**: in the `SensirionI2cScd4x` library (≥ v1.0.0) the non-Raw `setAmbientPressure` takes Pa as `uint32_t`, while the pre-1.0.0 `SensirionI2CScd4x` library's `setAmbientPressure` took hPa as `uint16_t` — passing hPa to the new non-Raw call silently under-compensates by 100×, distorting CO₂ readings and any FRC performed against them.
6. Stop SCD4x measurement, cut I²C power.
7. Decide whether to redraw with `shouldRefresh()`: always on non-timer wakes (reset/flash) or after quiet hours (`screenStale`); on an error only if it differs from `errorPrev` or isn't on screen yet (`errorScreenShown`) — a battery-life optimization, don't remove it; otherwise only when a displayed value moves past its `*_DELTA`, CO₂ changes color (hysteresis `CO2_LIMIT`/`CO2_CLEAR`), the max layout changes, or `FORCE_REFRESH_WAKES` wakes have passed. During quiet hours (`QUIET_START_HOUR`–`QUIET_END_HOUR`, needs a synced clock) timer-driven refreshes are held and `screenStale` is set.
8. `aioRecord()` the reading if there's no error, then `aioSync()` (skipped on `ERROR_LOW_BATT`).
9. `esp_deep_sleep_start()` for `DISPLAY_WAIT` minus the seconds actually awake (min `MIN_DEEP_SLEEP_S`), keeping a 180 s cycle.

### State that survives deep sleep

Two distinct persistence mechanisms — don't confuse them:

- **RTC memory**: survives deep sleep but is lost on power cycle / reset / flashing. The CO₂ history ring buffer (`co2HistoryFifo`, 6.7 KB, sized `UPDATES_PER_WEEK = 7 × 86400 / DISPLAY_WAIT`) and its head are `RTC_FAST_ATTR`, because RTC slow memory (`RTC_DATA_ATTR`, 8 KB) is nearly full with Wi-Fi state and the Adafruit IO buffer; the S3 always keeps RTC fast memory powered in deep sleep. Everything else (`errorPrev`, the `last*` values used by `shouldRefresh`, `co2ChangeTime`, `co2High`, the AIO buffer) is `RTC_DATA_ATTR`. `co2HistoryAdd` always runs so the buffer's time axis stays aligned with wall-clock; on error it stores 0, which the maxima and the sparkline treat as a gap.
- **NVS flash** (`Preferences`): survives power cycles. Only holds the temperature-units preference, written by `adanet-init`.

The day/week CO₂ maxima shown on the display are computed on every wake by walking the ring buffer in `computeCo2Max`; there is no incremental aggregate.

### Adafruit IO sync (`aio_sync.cpp`)

Enabled only when the git-ignored `secrets.h` exists (`__has_include`); template in `secrets.example.h` (`WIFI_NETWORKS`, optional `WIFI_LABELS`, `AIO_USERNAME`, `AIO_KEY`). **Never commit `secrets.h` or print its values.** Readings go into a 240-entry RTC ring buffer (12-byte records with a per-feed `sentMask`); every `AIO_UPLOAD_EVERY_WAKES` (5) wakes — or every wake while a backlog drains after a success — it connects to Wi-Fi (last-good network first, else scan and try `WIFI_NETWORKS` in order), syncs NTP (`configTzTime` with `LOCAL_TIMEZONE`, waits for an actual SNTP reply), and POSTs up to 5 records per feed to `/api/v2/{user}/feeds/adanet.{feed}/data/batch` via `esp_http_client` with the built-in CA bundle. Records stamped before the first NTP sync hold seconds-since-boot and are shifted once (`bootClockShift`; `aioFixTime()` applies the same shift to other stored times). Free tier: 30 points/min, 10 feeds, 30-day retention.

### Error encoding

`error` packs an `Error` enum (`ERROR_CO2_SENSOR`, `ERROR_PRESSURE_SENSOR`, `ERROR_BATT_SENSOR`, `ERROR_LOW_BATT`) into the high 16 bits and, for SCD4x failures, the raw Sensirion error code into the low 16 bits. The screen shows the packed value as `%08X` plus a decoded message. Preserve this layout when adding new error paths.

### Display layout

Rotation 2 (USB on the left, landscape). Rows: header (size 3: temp left, RH right); CO₂ (size 6, centered) with max value(s) at the sides (one "max" when day max == week max); two size-1 status lines ("CO2 changed …" centered; `WIFI_LABELS` place left, "as of …" right — times only once the clock is synced); footer (size 2: battery, `drawSparkline` 24 h CO₂ graph, pressure). `printfAligned` is the only drawing helper for text and handles `ALIGN_LEFT` / `ALIGN_CENTER` / `ALIGN_RIGHT` based on string length × text size × `CHAR_WIDTH` (6). The current CO₂ renders in `EPD_RED` from `CO2_LIMIT` (800 ppm) until it falls below `CO2_CLEAR` (750); max values ≥ `CO2_LIMIT` are red; battery < `BATT_WARN_LIMIT` (15 %) likewise. `BATT_ERROR_LIMIT` (5 %) triggers an error-screen takeover rather than a color change. `formatCo2` switches to a `%.0fK` abbreviation when either the current or max value would otherwise overflow the allotted width.
