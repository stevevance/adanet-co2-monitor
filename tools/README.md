# Tools

Helpers used to diagnose and update this monitor without opening the case.

| File | What it does |
|---|---|
| `flash_and_log.sh` | Waits for the monitor to wake, loads a firmware `.bin`, restarts it, then logs serial output. Usage: `zsh tools/flash_and_log.sh firmware/<file>.bin <log-minutes>` |
| `aio_pull.py` | Copies readings from Adafruit IO into `data/readings.csv` (only new ones each run). Usage: `python3 tools/aio_pull.py`. Run it at least every few weeks: the free tier deletes data after 30 days. |
| `drive_init.py` | Answers the `adanet-init` setup sketch's prompts over USB serial (keeps °F, no factory reset) |
| `scd4x-probe/` | Minimal sketch that reads the SCD40 directly, for checking the sensor on its own |

## Build

```sh
arduino-cli compile \
  -b "esp32:esp32:adafruit_feather_esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,UploadMode=default,PartitionScheme=tinyuf2" \
  --output-dir build .
```

Add `--build-property "compiler.cpp.extra_flags=-DLOG_REFRESH"` for a build that prints one status line per wake over USB.

## Notes

- The monitor is only reachable over USB during its ~7-second wake every 3 minutes. `flash_and_log.sh` retries on each wake.
- If loading fails with "No serial data received" or "multiple access on port", another program is holding the port: check `lsof /dev/cu.usbmodem*`.
- To restore the original firmware, write `backup/backup-ota0.bin` at address `0x10000`.
- `firmware/` and `backup/` are git-ignored.
