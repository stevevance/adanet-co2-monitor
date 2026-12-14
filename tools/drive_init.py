"""Talk to adanet-init over USB serial: log everything, answer its prompts.

Answers: units -> f (keep Fahrenheit), calibration/exit -> c (runs the
5-minute measurement loop), factory reset -> n, forced recalibration -> n.
"""
import glob, sys, time
import serial

ANSWERS = [
    ("temperature display units", "f"),
    ("[c]alibration or [e]xit", "c"),
    ("factory reset", "n"),
    ("forced recalibration?", "n"),
]
deadline = time.time() + 480

def find_port():
    while time.time() < deadline:
        ports = glob.glob("/dev/cu.usbmodem*")
        if ports:
            return ports[0]
        time.sleep(0.1)
    sys.exit("board never appeared")

time.sleep(1.5)  # let the old (bootloader) port vanish after the reset
port = find_port()
s = None
while s is None and time.time() < deadline:
    try:
        s = serial.Serial(port, 115200, timeout=0.5)
    except serial.SerialException:
        time.sleep(0.05)
print(f"=== {time.strftime('%X')} opened {port}", flush=True)
buf = ""
pending = list(ANSWERS)
while time.time() < deadline:
    try:
        chunk = s.read(512).decode(errors="replace")
    except serial.SerialException as e:
        print(f"\n=== {time.strftime('%X')} port lost: {e}", flush=True)
        break
    if chunk:
        sys.stdout.write(chunk)
        sys.stdout.flush()
        buf += chunk
        for i, (prompt, ans) in enumerate(pending):
            if prompt.lower() in buf.lower():
                time.sleep(0.3)
                s.write((ans + "\n").encode())
                print(f"\n>>> answered '{ans}' to '{prompt}'", flush=True)
                buf = ""
                pending.pop(i)
                break
    if "Done." in buf or ("Forced recalibration correction" in buf) or ("Failed" in buf and not pending):
        time.sleep(2)
        sys.stdout.write(s.read(2048).decode(errors="replace"))
        break
print(f"\n=== {time.strftime('%X')} finished", flush=True)
