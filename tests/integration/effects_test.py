#!/usr/bin/env python3
"""Stage 4 end-to-end test: effects change the real audio as intended.

V1 -> B1 only; plays test signals into "SpudMix V1" and records "SpudMix B1".
Nothing is played on real speakers.
Run:  python3 -I tests/integration/effects_test.py [path/to/spudmix-engine]
"""
import math
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spudmix_testlib as t  # noqa: E402


def db(x):
    return 20 * math.log10(max(x, 1e-9))


def main():
    check = t.Checker()
    engine = sys.argv[1] if len(sys.argv) > 1 else t.DEFAULT_ENGINE
    work = tempfile.mkdtemp()
    w = lambda n: os.path.join(work, n)  # noqa: E731
    t.write_tone(w("hi.wav"), 10000, db=-12)
    t.write_tone(w("loud.wav"), 200, db=-6)
    t.write_tone(w("quiet.wav"), 440, db=-60)
    t.write_tone(w("mid.wav"), 440, db=-20)
    t.write_tone(w("burst.wav"), 440, secs=0.5, db=-12)
    t.write_noise(w("noise.wav"), db=-30)

    proc = t.start_engine(engine)
    try:
        c = t.Client()
        st = c.call({"cmd": "get_state"})["state"]
        for s in st["strips"]:
            c.call({"cmd": "set_strip", "strip": s["name"], "routes": {b: False for b in s["routes"]}})
        c.call({"cmd": "set_strip", "strip": "V1", "routes": {"B1": True}})
        go = lambda wav, name="r.wav", tail=0.3: t.through("spudmix_v1", "spudmix_b1", w(wav), work, name, tail)  # noqa: E731

        print("EQ")
        flat = t.tone_level(go("hi.wav"), 10000)
        c.call({"cmd": "set_strip", "strip": "V1", "eq": {"high": -12}})
        cut = t.tone_level(go("hi.wav"), 10000)
        check(-13.5 < db(cut) - db(flat) < -10.0, f"treble -12 dB cuts a 10 kHz tone by {db(cut) - db(flat):.1f} dB")
        c.call({"cmd": "set_strip", "strip": "V1", "eq": {"high": 0}})

        print("limiter (protects against clipping)")
        c.call({"cmd": "set_strip", "strip": "V1", "gain_db": 12})  # -6 dBFS + 12 dB = +6 dBFS
        p = t.peak(go("loud.wav"))
        check(p <= 0.895, f"limiter on: peak {p:.3f} stays under -1 dBFS (0.891)")
        c.call({"cmd": "set_bus", "bus": "B1", "limiter": False})
        p = t.peak(go("loud.wav"))
        check(p > 0.99, f"limiter off: the same signal clips ({p:.3f})")
        c.call({"cmd": "set_bus", "bus": "B1", "limiter": True})
        c.call({"cmd": "set_strip", "strip": "V1", "gain_db": 0})

        print("gate")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"gate": 6}})  # threshold -50 dB
        q = t.peak(go("quiet.wav"))
        check(q < 0.0002, f"-60 dB hum is gated to silence ({db(q):.0f} dB)")
        m = t.peak(go("mid.wav"))
        check(abs(db(m) - -20) < 0.5, f"-20 dB signal passes the gate ({db(m):.1f} dB)")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"gate": 0}})

        print("reverb tail")
        def tail_energy(samples):
            # Energy in the 300 ms right after the burst ends.
            loud = [i for i, x in enumerate(samples) if abs(x) > 0.1]
            end = loud[-1] if loud else 0
            return t.rms(samples[end + 2400:end + 2400 + 14400])
        dry_tail = tail_energy(go("burst.wav", "dry.wav", 1.0))
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"reverb": 8}})
        wet_tail = tail_energy(go("burst.wav", "wet.wav", 1.0))
        check(dry_tail < 0.0005 and wet_tail > 0.005, f"reverb adds a tail (dry {dry_tail:.5f}, wet {wet_tail:.4f})")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"reverb": 0}})

        print("denoiser")
        if st["capabilities"]["denoise"]:
            before = t.rms(go("noise.wav")[t.RATE // 2:t.RATE * 2])
            c.call({"cmd": "set_strip", "strip": "V1", "fx": {"denoise": 10}})
            after = t.rms(go("noise.wav")[t.RATE // 2:t.RATE * 2])
            check(db(after) - db(before) < -10, f"denoiser removes steady noise ({db(after) - db(before):.1f} dB)")
        else:
            r = c.call({"cmd": "set_strip", "strip": "V1", "fx": {"denoise": 5}})
            check(r["ok"] is False and "not available" in r["error"], "denoiser reported unavailable (RNNoise not installed)")
            print("  SKIP denoiser audio check: RNNoise is not installed where this engine runs")
    finally:
        t.stop_engine(proc)
    return check.finish()


if __name__ == "__main__":
    sys.exit(main())
