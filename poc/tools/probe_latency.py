"""B3: how long a GO takes to become sound.

Both ends of the subtraction come from the same clock. The GO is stamped with
os_gettime_ns inside the request handler, before the reader is touched; the
sound is stamped from the QPC position IAudioCaptureClient reports for the
packet, which is the device's instant and not the instant we read it. os_gettime
is QueryPerformanceCounter converted to ns (libobs/util/platform-windows.c), so
the two are the same counter.

What is NOT measured here is the exclusive chain: loopback capture cannot hear
an exclusive stream, verified in verify_exclusive_deafness.md.

  python probe_latency.py <device_id> <shots> [threshold]
"""
import json
import os
import re
import subprocess
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
MANUAL = os.path.join(HERE, "..", "build_x64", "RelWithDebInfo", "wasapi-manual.exe")
DEPS = os.path.join(HERE, "..", ".deps", "obs-deps-2026-07-15-x64", "bin")
POC = "http://127.0.0.1:42839"


def _env():
    e = dict(os.environ)
    e["PATH"] = DEPS + os.pathsep + e["PATH"]
    return e


def one_shot(device_id, threshold, settle_s=1.6, capture_s=4.0):
    """One GO, one figure. Returns (latency_ns, floor, peak) or None."""
    # The recorder starts first: it needs its own floor window before the GO,
    # and a floor measured while the tone is already playing reads the take as
    # silent -- which is exactly what happened the first time in s113.
    # The reader is put at the first sample of the tone, not at the start of the
    # file: material-48000-burst.wav opens with 500 ms of silence, and firing
    # into that would measure the material instead of the chain.
    urllib.request.urlopen(POC + "/seek?ms=500", timeout=5).read()

    proc = subprocess.Popen(
        [MANUAL, "loopback", device_id, str(capture_s)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=_env())
    time.sleep(settle_s)

    with urllib.request.urlopen(POC + "/go", timeout=5) as r:
        go_ns = json.loads(r.read())["go_ns"]

    out = proc.communicate(timeout=capture_s + 30)[0]
    first = int(re.search(r"first_sound_ns: (\d+)", out).group(1))
    floor = float(re.search(r"floor peak    : ([\d.]+)", out).group(1))
    peak = float(re.search(r"peak after arm: ([\d.]+)", out).group(1))

    # A take with nothing over its own floor is a failure, not a zero.
    if first == 0 or peak <= floor * 4:
        return None
    # Reset for the next shot: the source has to be silent again before the GO.
    urllib.request.urlopen(POC + "/stop", timeout=5).read()
    return (first - go_ns, floor, peak)


def main():
    device_id = sys.argv[1]
    shots = int(sys.argv[2]) if len(sys.argv) > 2 else 10
    threshold = float(sys.argv[3]) if len(sys.argv) > 3 else 0.05

    good, failed = [], 0
    for i in range(shots):
        r = one_shot(device_id, threshold)
        if r is None:
            failed += 1
            print(f"  shot {i+1}: FAILED (nothing over the floor)")
            continue
        ns, floor, peak = r
        good.append(ns)
        print(f"  shot {i+1}: {ns/1e6:8.2f} ms   floor {floor:.5f} peak {peak:.5f}")
        time.sleep(0.5)

    if not good:
        print("no usable shots")
        return 1
    s = sorted(good)
    median = s[len(s) // 2] if len(s) % 2 else (s[len(s)//2 - 1] + s[len(s)//2]) / 2
    print(f"\nshots   : {len(good)} usable, {failed} failed")
    print(f"median  : {median/1e6:.2f} ms")
    print(f"min/max : {s[0]/1e6:.2f} / {s[-1]/1e6:.2f} ms")
    print(f"spread  : {(s[-1]-s[0])/1e6:.2f} ms")
    return 0


if __name__ == "__main__":
    sys.exit(main())
