#!/bin/zsh
# Usage: flash_and_log.sh <app.bin> <log-minutes>
# Waits for the Adanet board to wake, writes <app.bin> to 0x10000 (retrying on each
# wake until it succeeds), restarts it, then logs serial output across wakes.
setopt nullglob
trap 'pkill -P $$ 2>/dev/null' EXIT INT TERM HUP
BIN=$1
LOG_MIN=${2:-45}
P="$(pipx environment --value PIPX_LOCAL_VENVS)/esptool/bin/python"
end=$((SECONDS + 1800))
flashed=0
while [ $SECONDS -lt $end ] && [ $flashed = 0 ]; do
  ports=(/dev/cu.usbmodem*)
  if [ ${#ports} -gt 0 ]; then
    p=${ports[1]}
    echo "=== $(date +%T) found $p, flashing"
    if esptool --port "$p" --connect-attempts 3 --before default-reset --after no-reset write-flash 0x10000 "$BIN" 2>&1 | grep -E "Hash of data verified"; then
      flashed=1
    else
      echo "=== $(date +%T) flash attempt failed; waiting for next wake"
      while [ ${#${(f)"$(print -l /dev/cu.usbmodem*)"}} -gt 0 ] && ls /dev/cu.usbmodem* >/dev/null 2>&1; do sleep 0.2; done
    fi
  fi
  sleep 0.05
done
[ $flashed = 0 ] && { echo "gave up: never flashed"; exit 1; }
ports=(/dev/cu.usbmodem*)
esptool --port "${ports[1]}" --before no-reset --after watchdog-reset chip-id 2>&1 | tail -1
"$P" -I -u - "$LOG_MIN" <<'PY' &
import glob, time, serial, sys
t = time.time() + float(sys.argv[1]) * 60
s = None
time.sleep(1.0)
while time.time() < t:
    if s is None:
        ps = glob.glob('/dev/cu.usbmodem*')
        try:
            s = serial.Serial(ps[0], 115200, timeout=0.5) if ps else None
        except Exception:
            s = None
        if s is None:
            time.sleep(0.02)
            continue
    try:
        c = s.read(1024).decode(errors='replace')
    except Exception:
        s = None
        continue
    for line in c.splitlines(keepends=True):
        sys.stdout.write((time.strftime('%X ') if line.startswith(('v0', 'aio')) else '') + line)
PY
wait $!
echo "=== logging finished $(date +%T)"
