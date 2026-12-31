"""What Hyperion costs an Android device: the whole device's power, the GPU's load and Hyperion's
share of the processor, averaged over some seconds, as the device is now.

  python engine/tools/android_power.py --serial <serial> [--seconds 15] [label ...]

The device is on its charger, its battery not yet full or full: the power is what the charger gives
less what goes into the battery, so the screens and the rest of the system are in it. Compare runs
of one sitting, with the launcher measured too, at the same brightness. The screen has to be on: a
sleeping device measures as under 1 W. GPU work is the busy share times the clock, in MHz.
The files read are Qualcomm's (kgsl); a device without them shows the power alone.
"""
import argparse
import os
import shutil
import statistics
import subprocess
import sys

PACKAGE = "dev.hyperionhq.hyperion"
SCRIPT = r"""
P=$(pidof %s); B=/sys/class/power_supply; G=/sys/class/kgsl/kgsl-3d0; i=0
cpu() { [ -n "$P" ] && awk '{print $14+$15}' /proc/$P/stat || echo 0; }
up() { cut -d. -f1 /proc/uptime; }
dumpsys power | grep -o 'mWakefulness=[A-Za-z]*' | head -1
c=$(cpu); t=$(up)
while [ $i -lt %d ]; do
echo "S $(cat $B/usb/current_now) $(cat $B/usb/voltage_now) $(cat $B/battery/current_now) $(cat $B/battery/voltage_now) $(awk '{print ($2>0)?100*$1/$2:0}' $G/gpubusy 2>/dev/null || echo 0) $(cat $G/gpuclk 2>/dev/null || echo 0) $(cat $G/temp 2>/dev/null || echo 0)"
sleep 0.4; i=$((i+1)); done
echo "C $(($(cpu)-c)) $(($(up)-t))"
"""


def adb_path():
    found = shutil.which("adb")
    if found:
        return found
    home = os.environ.get("ANDROID_HOME") or os.path.join(os.environ.get("LOCALAPPDATA", ""), "Android", "Sdk")
    return os.path.join(home, "platform-tools", "adb")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("label", nargs="*", default=["now"])
    parser.add_argument("--serial", required=True)
    parser.add_argument("--seconds", type=int, default=15)
    args = parser.parse_args()
    out = subprocess.run([adb_path(), "-s", args.serial, "shell", SCRIPT % (PACKAGE, args.seconds * 2)],
                         capture_output=True, text=True).stdout.split("\n")
    rows = [[float(x) for x in line.split()[1:]] for line in out if line.startswith("S ") and len(line.split()) == 8]
    if not rows:
        sys.exit("no readings from the device")
    if not any("mWakefulness=Awake" in line for line in out):
        print("the device is asleep: these are a sleeping device's readings")
    mean = lambda values: statistics.mean(list(values))
    power = mean(r[0] * r[1] / 1e12 - r[2] * r[3] / 1e12 for r in rows)
    ticks = [line.split() for line in out if line.startswith("C ")]
    cpu = float(ticks[0][1]) / max(float(ticks[0][2]), 1.0) if ticks else 0.0
    print("%-28s %5.2f W   GPU %5.1f%% at %3.0f MHz, work %3.0f, %2.0f C   Hyperion %5.1f%% of a core" % (
        " ".join(args.label), power, mean(r[4] for r in rows), mean(r[5] for r in rows) / 1e6,
        mean(r[4] * r[5] / 1e8 for r in rows), mean(r[6] for r in rows) / 1000, cpu))


if __name__ == "__main__":
    main()
