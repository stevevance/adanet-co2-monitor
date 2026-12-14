# Adanet CO₂ Monitor

> **About this fork:** this is a fork of [danwahl/adanet-co2-monitor](https://github.com/danwahl/adanet-co2-monitor). It adds uploads to [Adafruit IO](https://io.adafruit.com/) over Wi-Fi, fewer e-ink refreshes, a 24-hour CO₂ graph, quiet hours, and tools for updating the firmware without opening the case. See [What's different in this fork](#whats-different-in-this-fork).

The ambient CO₂ level is important for at least three reasons:

1. Excessive CO₂ can lead to a [decline in cognitive ability and sleep quality](https://slatestarcodex.com/2018/08/23/carbon-dioxide-an-open-door-policy/)
2. CO₂ levels can be used to as a [proxy for good ventilation and COVID risk](https://www.cdc.gov/coronavirus/2019-ncov/community/ventilation.html#faq-53432-answer0)
3. You can [monitor climate change](https://www.climate.gov/news-features/understanding-climate/climate-change-atmospheric-carbon-dioxide) in real time!

The [Wirecutter-recommended](https://www.nytimes.com/wirecutter/reviews/best-home-air-quality-monitor/) CO₂ monitor for personal use is the [Aranet4](https://aranet.com/products/aranet4/), and if you're just looking for something reliable and can afford it ($250 as of writing), stop reading and go buy one of those (or for a _slightly_ cheaper option, one of [these](https://www.co2.click/)).

---

Still here? Congratulations on not taking the coward's way out. Now let's build a thing!

The Adanet CO₂ Monitor has the following features:

- CO₂ (ppm), temperature (°C), relative humidity (%), battery life (%), and pressure (hPa) sensing
- "Tri-color" E Ink screen (black, red, and white I guess?)
- Long-ish battery life (~several weeks on a single charge)
- USB-C charging (and programming!) interface
- Built-in Wi-Fi and Bluetooth for feature expansion (this fork uses Wi-Fi to upload readings to Adafruit IO; Bluetooth is unused)

![adanet-co2-monitor](images/adanet-co2-monitor.jpg)


## BOM

Most of the COTS parts are from [Adafruit](https://www.adafruit.com/) (hence the "Ada" prefix), but can be sourced through any of their distributors (and/or substituted for equivalents, but YMMV). Here's a snapshot of the [current BOM and pricing from Octopart](https://octopart.com/bom-tool/mcNhRVmk):

| Qty |  MPN |                                        Part Description                                        | Unit Price | Batch Total |
|:---:|:----:|:----------------------------------------------------------------------------------------------:|:----------:|:-----------:|
|   1 | 5477 | Adafruit Esp32-S3 Feather With 4Mb Flash 2Mb Psram - Stemma Qt / Qwiic                         |       17.5 |        17.5 |
|   1 | 4814 | Adafruit 2.13 Hd Tri-Color Eink / Epaper Display Featherwing - 250X122 Rw   Panel With Ssd1680 |      24.95 |       24.95 |
|   1 | 5187 | Adafruit SCD-40 - True CO2 Temperature and Humidity Sensor                                     |       49.5 |        49.5 |
|   1 | 4494 | Adafruit DPS310 Precision Barometric Pressure/Altitude Sensor - STEMMA   QT/Qwiic              |       6.95 |        6.95 |
|   1 | 2011 | Lithium Ion Battery - 3.7V 2000mAh                                                             |       12.5 |        12.5 |
|   2 | 4399 | STEMMA QT / Qwiic JST SH 4-Pin Cable - 50mm Long                                               |       0.95 |         1.9 |
|     |      |                                                                                                |            |      113.30 |

(Note that the [SCD-41](https://www.adafruit.com/product/5190) can be used as a drop-in replacement.)

In addition, you'll need several fasteners. Most come in the [Adafruit 3299](https://www.adafruit.com/product/3299) kit, but this is overkill (only 20 out of the 380 pieces are used), so you may have better luck at a hardware store [or](https://smile.amazon.com/gp/product/B018TH1NEM) [on](https://smile.amazon.com/gp/product/B012TAF8AK) [Amazon](https://smile.amazon.com/gp/product/B08F1XFQ7R). Either way, you'll need:

| Qty |        Part Description       | Material |
|:---:|:-----------------------------:|----------|
|   8 | M2.5 Hex Nut                  | Nylon    |
|   8 | M2.5 x 6mm Screw              | Nylon    |
|   4 | M2.5 x 6mm M-F Hex Standoff   | Nylon    |
|   4 | M2.6 x 5mm Self-Tapping Screw | Steel    |

I also bought the self-tapping screws in [a kit](https://smile.amazon.com/dp/B081DVZMHH), but there are [other](https://smile.amazon.com/gp/product/B00GDYDCC0) [options](https://smile.amazon.com/gp/product/B01L7PDGXO) too.

Finally, you'll need to 3D print the "top" and "bottom" pieces. If you don't have a 3D printer, either ask someone who does (these are relatively easy parts), visit to a local maker space (maybe even [your library?](https://www.chipublib.org/maker-lab/)), or use a service like [(3D)Hubs](https://www.hubs.com/). (Note: I recommend printing the "top" upside down, both to get a smooth finish on the outside and to avoid unnecessary overhangs.)

If you want to modify the design or are just curious, the parametric model is available at [OnShape](https://cad.onshape.com/documents/5da5dcb1f603a01f8bec88c9/w/ca967a8a956dc66b8484bce3/e/ef1ece94c6975fbb49878b31?renderMode=0&uiState=6315320c2f77803a879eb7f9).

![adanet-case](images/adanet-case.png)

## Assembly

First assemble the top and bottom of the case separately:

### Top

1. Attach the Feather board to the FeatherWing display as shown [here](https://learn.adafruit.com/adafruit-2-13-eink-display-breakouts-and-featherwings/wiring) (under "FeatherWing Connection")
2. Screw the assembly into the underside using 4 M2.5 x 6mm screws and 4 M2.5 hex nuts. Make sure that the flexible PCB on the FeatherWing (on the right in the image below) fits into the rectangular slot!

![adanet-assembly-top](images/adanet-assembly-top.jpg)

### Bottom

1. Use 4 M2.5 x 6mm screws to attach the 4 M2.5 x 6mm M-F hex standoffs to the inside of the case (using the holes that border the the sensor slot)
2. Attach the 4-pin STEMMA QT cables to either side of the SCD4x board
3. Press the SCD4x board onto the four exposed standoffs, with the sensor facing "out" of the case, and use 2 M2.5 hex nuts to secure to the bottom two standoffs
4. Connect the DPS310 to the 4-pin STEMMA QT cable on the "right" (when facing the non-sensor side) of the SCD4x board
5. Use 2 M2.5 hex nuts to attach the DPS310 to the top two standoffs, back-to-back with the SCD4x so that the sensor is facing "in" (note: first apply Kapton/electrical tape to the back of the DPS310 to avoid shorting to the SCD4x)
6. Carefully insert the battery, which should fit snugly lengthwise, and adjacent to the bottom standoffs holding the SCD4x (note: you can use double-sided tape securely affix the battery to the case)

![adanet-assembly-bottom](images/adanet-assembly-bottom.jpg)

Once both the top and bottom are assembled, connect the remaining 4-pin STEMMA QT and battery to the Feather board (middle and side connectors respectively). Close the lid to ensure a good fit, but don't install the 4 M2.3 x 5mm self-tapping screws until loading the firmware (as the BOOT/DFU and Reset buttons are not externally accessible)!

Once complete, your final assembly should look like this:

![adanet-assembled](images/adanet-assembled.jpg)

## Firmware

The Arduino firmware (adanet-co2-monitor.ino) has been tested using the following software (and corresponding versions):

- Arduino IDE (v1.8.19 or v2.0.0)
- Adafruit DPS310 (v1.1.5)
- Adafruit EPD (v4.6.7)
- Adafruit LC709203F (v1.3.4)
- ESP32 Arduino (v3.3.5)
- Sensirion I2C SCD4x (v1.1.0)

### Development environment

To prepare your development environment:

1. Install [Arduino IDE](https://www.arduino.cc/en/software/) (and optionally the [VS Code extension](https://github.com/microsoft/vscode-arduino))
2. Follow [these instructions](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html) to install the ESP32 Arduino library
3. Using the Library Manager (Tools/Manage Libraries...), install the remaining libraries listed above
4. Under Tools/Board (or Arduino: Board Config), select the "Adafruit Feather ESP32-S3 2MB PSRAM" option
5. In the same menu, change "USB Mode" to "Hardware CDC and JTAG" (see [here](https://github.com/espressif/arduino-esp32/issues/6762)) and "Upload Mode" to "UART0/Hardware CDC"
6. Plug in your Feather using the USB-C connector, and set the Port to match the one assigned by your OS (e.g. `COM5` on Windows, `/dev/ttyACM0` on Linux)

### Loading firmware

To load the firmware on the device:

1. Clone this repository somewhere sensible (Arduino projects are typically located in the `$HOME/Documents/Arduino` folder)
2. While holding the BOOT/DFU button, press and release the Reset button, putting the Feather into [ROM bootloader mode](https://learn.adafruit.com/adafruit-esp32-s2-feather/factory-reset)
3. If loading firmware for the first time, initialize and calibrate the sensor using the [adanet-init](adanet-init) program
4. In Arduino (or VS Code using the [Arduino extension](https://github.com/microsoft/vscode-arduino)), open the arduino-co2-monitor.ino file and click Upload (or run the Arduino: Upload task in VS Code)
5. Once finished, you may have to manually press the Reset button again to start the firmware

### Pseudocode

And that's it! The firmware does the following once every 180 seconds (the [fastest update rate](https://learn.adafruit.com/adafruit-2-13-eink-display-breakouts-and-featherwings/usage-expectations) supported by the E Ink screen):

1. Enable the SCD4x and DPS310 sensors, start measurements
2. Read battery charge state from the LC709203F sensor
3. Light sleep for 4 seconds, then poll the SCD4x "data ready" flag every 250 ms (up to 4 more seconds) while the initial CO₂ and pressure measurements are taking place
4. Update SCD4x with ambient pressure (the [nominal reason](http://www.co2meters.com/Documentation/AppNotes/AN149-Senseair-Pressure-Dependence.pdf) for the DPS310 sensor!)
5. Discard initial measurements (as per [SCD4x Low Power Operation](https://sensirion.com/media/documents/077BC86F/62BF01B9/CD_AN_SCD4x_Low_Power_Operation_D1.pdf)) and repeat step 3
6. Save new measurements and disable I2C power (turns off all sensors)
7. Update the E Ink screen only if something on it changed meaningfully (see [When the screen refreshes](#when-the-screen-refreshes))
8. Buffer the reading and, every 5th wake, upload buffered readings to Adafruit IO over Wi-Fi
9. Deep sleep for the rest of the 180-second cycle and repeat

## What's different in this fork

Version 0.2.4. All changes are in the firmware and the new `tools/` folder; the hardware and case are unchanged.

| Area | Change |
|---|---|
| Screen | Refreshes only when a reading changes meaningfully, or at least every 15 minutes, instead of every 3 minutes |
| Screen | New status lines, a 24-hour CO₂ graph, one "max" when the day and week maxima match, and quiet hours overnight |
| Screen | CO₂ turns red at 800 ppm and stays red until it drops below 750, so it doesn't flicker near the limit |
| Sensor | Waits for the SCD4x "data ready" flag instead of reading after a fixed 5 seconds, so a slow measurement no longer shows "Not enough data received" |
| Sensor | A failed measurement leaves a gap in the history instead of a discarded reading |
| Sync | Uploads readings to Adafruit IO over Wi-Fi in batches, trying several Wi-Fi networks in order (for a monitor that moves between places) |
| Battery | No Wi-Fi when the battery is critically low; an unchanged error screen is not redrawn |
| Tools | Firmware loading without the BOOT/Reset buttons, and a script that copies readings from Adafruit IO to a CSV file |

### Screen layout

```
 73.4°F                         33.5%
 688
 max             688
           CO2 changed 8:48 AM
 Home                   as of 8:51 AM
 [battery]    ▁▂▃▅▃▂▁▁▂       989 hPa
```

- **Top:** temperature and humidity.
- **Middle:** current CO₂ in large digits, with the day max on the left and the week max on the right. When they're equal, it shows one value labeled "max".
- **Status lines:** when CO₂ last moved by 25 ppm or more; a short name for the place the monitor is (from the Wi-Fi network it last joined, set with `WIFI_LABELS`); and when the screen was drawn. The times appear once the clock has been set over Wi-Fi.
- **Footer:** battery, a graph of the last 24 hours of CO₂ (12-minute averages; 800 ppm and above in red; it fills in from the right after the firmware is loaded), and pressure.

### When the screen refreshes

The monitor still measures every 3 minutes, but a full e-ink refresh flashes for about 15 seconds, so it redraws only when one of these happens:

| Trigger | Threshold |
|---|---|
| CO₂ | Changes by 25 ppm or more, or turns red or back to black |
| Day or week max | Changes by 25 ppm or more, crosses 800 ppm, or switches between one "max" and the day/week pair |
| Temperature | 1 °F (or 0.5 °C) |
| Humidity | 3 % |
| Pressure | 2 hPa |
| Battery | The bar changes by a pixel, or the battery falls below 15 % |
| Error | Appears, changes, or clears (an unchanged error is not redrawn) |
| Time | At least every 15 minutes (`FORCE_REFRESH_WAKES = 5`) |

**Quiet hours:** from midnight to 7 AM local time (`QUIET_START_HOUR`, `QUIET_END_HOUR`), timer wakes don't refresh the screen; the first wake after quiet hours redraws everything. Measuring and uploading continue. A reset or power-on always redraws immediately.

All thresholds are constants near the top of `adanet-co2-monitor.ino`.

### Adafruit IO sync

Readings are kept in RTC memory (which survives deep sleep) and uploaded every 5th wake (about every 15 minutes) with the Adafruit IO batch API over HTTPS, checked against the ESP32's built-in root certificates. Wi-Fi is on for a few seconds per upload. The clock is set from NTP on each upload, and readings taken before the clock was first set are re-timestamped once it is.

| Detail | Value |
|---|---|
| Feeds | Group `adanet`, with feeds `co2`, `temperature`, `humidity`, `pressure`, `battery` |
| Points per upload | Up to 25 (5 readings × 5 feeds), under the free tier's 30 points per minute |
| Buffer | 240 readings (about 12 hours without Wi-Fi); the oldest are dropped when it's full |
| Wi-Fi | 2.4 GHz only. Retries the network that worked last time, otherwise scans and joins the first one in range, in the order listed |
| Time zone | US Central (`LOCAL_TIMEZONE` in `aio_sync.h`) for on-screen times and quiet hours; uploads use UTC |

To set it up:

1. Create a free account at [io.adafruit.com](https://io.adafruit.com/) and copy your username and key (the yellow key icon).
2. Create the group and feeds, either in the web interface (Feeds → New Group `adanet`, then a feed named after each value above inside it) or with the API:

   ```sh
   U=your-username; K=your-key
   curl -H "X-AIO-Key: $K" -H "Content-Type: application/json" \
     -d '{"group":{"name":"adanet"}}' https://io.adafruit.com/api/v2/$U/groups
   for f in co2 temperature humidity pressure battery; do
     curl -H "X-AIO-Key: $K" -H "Content-Type: application/json" \
       -d "{\"feed\":{\"name\":\"$f\"}}" https://io.adafruit.com/api/v2/$U/groups/adanet/feeds
   done
   ```

3. Copy `secrets.example.h` to `secrets.h` and fill in your Wi-Fi networks, the optional `WIFI_LABELS`, and your Adafruit IO username and key. **`secrets.h` is git-ignored; never commit it.** Without it, the firmware builds and runs with syncing turned off.
4. Build and load the firmware.

The free tier keeps data for 30 days. To keep a longer history, run `python3 tools/aio_pull.py`, which appends new readings to `data/readings.csv` (also git-ignored), for example from cron twice a day.

Known limitation: the temperature feed is recorded in the units shown on screen and doesn't store which units those are. Changing units with `adanet-init` would mix °C and °F in the feed.

### Hardware variants

Early units like the one this fork was developed on use the **LC709203F** fuel gauge and the **ThinkInk_213_Tricolor_RW** panel driver. Later units use the MAX17048 and the MFGNR panel. In this fork, `USE_MAX17048` and `USE_TRICOLOR_MFGNR` are commented out in both `adanet-co2-monitor.ino` and `adanet-init/adanet-init.ino`; **uncomment both in both files for later units.** With the wrong setting, the screen shows a battery sensor error or stays blank.

### Tools

See [`tools/README.md`](tools/README.md). The main one is `flash_and_log.sh`, which loads firmware without opening the case: the ESP32-S3's USB port appears for a few seconds on each wake, and the script catches it then. Build with `arduino-cli`:

```sh
arduino-cli compile \
  -b "esp32:esp32:adafruit_feather_esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,UploadMode=default,PartitionScheme=tinyuf2" \
  --output-dir build .
zsh tools/flash_and_log.sh build/adanet-co2-monitor.ino.bin 10
```

The `tinyuf2` partition scheme matches the layout already on the board, with the app at `0x10000`. Before loading anything, back up the existing firmware with `esptool read-flash 0 0x400000 backup.bin`.

### Troubleshooting

| Error on screen | Likely cause |
|---|---|
| `0001020E` "Not enough data received" | The CO₂ sensor isn't answering. On the unit this fork was developed on, the Kapton tape between the DPS310 and the SCD4x had worn through and shorted the boards; re-taping fixed it. |
| `000100FF` "CO2 sensor not ready" | The sensor didn't report data within 8 seconds; check the wiring and insulation |
| `00030000` | Battery sensor not found: check the `USE_MAX17048` setting (see [Hardware variants](#hardware-variants)) |
