#!/usr/bin/env python3
"""Stage 3 end-to-end test: full Potato layout, independent routing, picking
devices at runtime, unplug/replug recovery and unattached-bus meters.

Uses only virtual/test devices; nothing is played on real speakers.
Run:  python3 -I tests/integration/routing_test.py [path/to/spudmix-engine]
"""
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spudmix_testlib as t  # noqa: E402

FREQS = {"V1": 440, "V2": 550, "V3": 660}


def all_routes_off(c, state):
    for s in state["strips"]:
        c.call({"cmd": "set_strip", "strip": s["name"], "routes": {b: False for b in s["routes"]}})


def main():
    check = t.Checker()
    engine = sys.argv[1] if len(sys.argv) > 1 else t.DEFAULT_ENGINE
    work = tempfile.mkdtemp()
    for name, f in FREQS.items():
        t.write_tone(os.path.join(work, f"{name}.wav"), f)
    t.write_tone(os.path.join(work, "mic.wav"), 880)
    before = t.defaults()

    proc = t.start_engine(engine)
    mic = out = None
    try:
        c = t.Client()
        state = c.call({"cmd": "get_state"})["state"]

        print("layout")
        check([s["name"] for s in state["strips"]] == ["H1", "H2", "H3", "H4", "H5", "V1", "V2", "V3"], "8 input strips H1-H5, V1-V3")
        check([b["name"] for b in state["buses"]] == ["A1", "A2", "A3", "A4", "A5", "B1", "B2", "B3"], "8 buses A1-A5, B1-B3")
        nodes = subprocess.run(["pw-link", "-o"], capture_output=True, text=True).stdout
        for n in ["spudmix_v1", "spudmix_v2", "spudmix_v3", "spudmix_b1", "spudmix_b2", "spudmix_b3"]:
            check(f"{n}:" in nodes, f"virtual device {n} exists")

        print("independent routing (3 tones at once, each to a different bus)")
        all_routes_off(c, state)
        plan = {"V1": "B2", "V2": "B3", "V3": "B1"}
        for strip, bus in plan.items():
            c.call({"cmd": "set_strip", "strip": strip, "routes": {bus: True}})
        recs = {bus: t.start_record(f"spudmix_{bus.lower()}", os.path.join(work, f"{bus}.wav")) for bus in plan.values()}
        time.sleep(0.4)
        players = [t.play(f"spudmix_{s.lower()}", os.path.join(work, f"{s}.wav")) for s in plan]
        for p in players:
            p.wait()
        time.sleep(0.3)
        for r in recs.values():
            t.stop_record(r)
        for strip, bus in plan.items():
            x = t.left_channel(os.path.join(work, f"{bus}.wav"))
            levels = {s: t.tone_level(x, f) for s, f in FREQS.items()}
            mine = levels[strip]
            leak = max(v for s, v in levels.items() if s != strip)
            check(abs(mine - 0.251) < 0.03, f"{strip} -> {bus}: {FREQS[strip]} Hz at {mine:.3f} (expect 0.251)")
            check(leak < 0.0025, f"{bus} has no other strip's tone (max leak {leak:.5f})")

        print("unattached bus still mixes and meters")
        all_routes_off(c, c.call({"cmd": "get_state"})["state"])
        c.call({"cmd": "set_strip", "strip": "V1", "routes": {"A3": True}})
        c.call({"cmd": "subscribe", "meters": True})
        p = t.play("spudmix_v1", os.path.join(work, "V1.wav"))
        time.sleep(1.0)
        a3 = max(max(c.recv(lambda m: m.get("event") == "meters")["buses"][2]) for _ in range(10))
        p.wait()
        c.call({"cmd": "subscribe", "meters": False})
        check(a3 > -15, f"A3 meter shows the tone with no device attached ({a3} dB)")

        print("pick devices at runtime")
        mic = t.TestDevice("sptest_mic")
        out = t.TestDevice("sptest_spk")
        devs = c.call({"cmd": "list_devices"})["devices"]
        check(any(d["name"] == "sptest_mic" for d in devs["inputs"]), "test mic appears in list_devices inputs")
        check(any(d["name"] == "sptest_spk_in" for d in devs["outputs"]), "test output appears in list_devices outputs")
        check(not any(d["name"].startswith("spudmix_") for d in devs["inputs"] + devs["outputs"]), "SpudMix's own devices are not offered")
        r = c.call({"cmd": "set_device", "bus": "A1", "device": "spudmix_v1"})
        check(r["ok"] is False and "feedback" in r["error"], "feedback loop refused")

        all_routes_off(c, c.call({"cmd": "get_state"})["state"])
        check(c.call({"cmd": "set_device", "strip": "H1", "device": "sptest_mic"})["ok"], "H1 <- test mic")
        check(c.call({"cmd": "set_device", "bus": "A2", "device": "sptest_spk_in"})["ok"], "A2 -> test output")
        c.call({"cmd": "set_strip", "strip": "H1", "routes": {"B1": True, "A2": True}})
        time.sleep(0.5)

        def mic_reaches(target):
            path = os.path.join(work, "dev.wav")
            rec = t.start_record(target, path)
            time.sleep(0.4)
            t.play("sptest_mic_in", os.path.join(work, "mic.wav")).wait()
            time.sleep(0.3)
            t.stop_record(rec)
            return t.tone_level(t.left_channel(path), 880)

        lvl = mic_reaches("spudmix_b1")
        check(abs(lvl - 0.251) < 0.03, f"mic -> H1 -> B1: 880 Hz at {lvl:.3f}")
        lvl = mic_reaches("sptest_spk")
        check(abs(lvl - 0.251) < 0.03, f"mic -> H1 -> A2 -> test output: 880 Hz at {lvl:.3f}")

        print("unplug and replug")
        mic.remove()
        mic = t.TestDevice("sptest_mic")  # same name, new device: like replugging USB
        time.sleep(0.5)
        lvl = mic_reaches("spudmix_b1")
        check(abs(lvl - 0.251) < 0.03, f"after replug, mic reaches B1 again: {lvl:.3f}")

        print("disconnect")
        check(c.call({"cmd": "set_device", "strip": "H1", "device": ""})["ok"], "H1 set to no device")
        time.sleep(0.5)
        links = subprocess.run(["pw-link", "-l"], capture_output=True, text=True).stdout
        # Only SpudMix ever links to the test mic, so no "<- sptest_mic" may remain.
        check(not any(l.strip().startswith("|<- sptest_mic") for l in links.splitlines()), "old mic links removed")
        lvl = mic_reaches("spudmix_b1")
        check(lvl < 0.002, f"B1 silent after disconnect ({lvl:.4f})")
    finally:
        for d in (mic, out):
            if d is not None:
                d.remove()
        t.stop_engine(proc)
    check(t.defaults() == before, "desktop default speaker/mic unchanged")
    return check.finish()


if __name__ == "__main__":
    sys.exit(main())
