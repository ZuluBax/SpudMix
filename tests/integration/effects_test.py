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
    t.write_tone(w("rumble.wav"), 40, db=-12)
    t.write_tone(w("voice.wav"), 1000, db=-12)
    t.write_tone(w("ess.wav"), 8000, db=-10)
    t.write_tone(w("hot.wav"), 300, db=-2)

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
            c.call({"cmd": "set_strip", "strip": "V1", "fx": {"denoise": 0}})  # later checks need a clean chain
        else:
            r = c.call({"cmd": "set_strip", "strip": "V1", "fx": {"denoise": 5}})
            check(r["ok"] is False and "not available" in r["error"], "denoiser reported unavailable (RNNoise not installed)")
            print("  SKIP denoiser audio check: RNNoise is not installed where this engine runs")

        v1 = next(x for x in c.call({"cmd": "get_state"})["state"]["strips"] if x["name"] == "V1")
        check(all(v == 0 for v in v1["fx"].values()) and not v1["limiter"], f"V1 effects all off before 0.7 checks {v1['fx']}")
        print("low cut (0.7)")
        rumble = t.tone_level(go("rumble.wav"), 40)
        voice = t.tone_level(go("voice.wav"), 1000)
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"lowcut": 5}})  # 130 Hz
        rumble_cut = t.tone_level(go("rumble.wav"), 40)
        voice_cut = t.tone_level(go("voice.wav"), 1000)
        check(db(rumble_cut) - db(rumble) < -30, f"40 Hz rumble removed ({db(rumble_cut) - db(rumble):.1f} dB)")
        check(abs(db(voice_cut) - db(voice)) < 0.5, f"1 kHz voice kept ({db(voice_cut) - db(voice):+.2f} dB)")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"lowcut": 0}})

        print("de-esser (0.7)")
        ess = t.tone_level(go("ess.wav"), 8000)
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"deess": 8}})  # threshold -33 dB
        ess_cut = t.tone_level(go("ess.wav"), 8000)
        voice_de = t.tone_level(go("voice.wav"), 1000)
        check(db(ess_cut) - db(ess) < -6, f"8 kHz 'sss' reduced ({db(ess_cut) - db(ess):.1f} dB)")
        check(abs(db(voice_de) - db(voice)) < 0.5, f"1 kHz voice kept ({db(voice_de) - db(voice):+.2f} dB)")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"deess": 0}})

        print("mic limiter with custom ceiling (0.7)")
        c.call({"cmd": "set_bus", "bus": "B1", "limiter": False})  # so only the strip limiter acts
        r = c.call({"cmd": "set_strip", "strip": "V1", "limiter": True, "fx_adv": {"limiter": {"ceiling": -12}}})
        check(r["ok"] is True, "strip limiter + custom ceiling accepted")
        p = t.peak(go("hot.wav"))
        check(db(p) <= -11.9, f"-2 dBFS input limited to {db(p):.2f} dBFS (ceiling -12)")
        c.call({"cmd": "set_strip", "strip": "V1", "limiter": False, "fx_adv": {"limiter": None}})
        c.call({"cmd": "set_bus", "bus": "B1", "limiter": True})

        print("advanced compressor settings change the sound (0.7)")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"comp": 1}})
        auto_level = t.tone_level(go("loud.wav"), 200)
        c.call({"cmd": "set_strip", "strip": "V1",
                "fx_adv": {"comp": {"threshold": -30, "ratio": 20, "makeup": 0}}})
        custom_level = t.tone_level(go("loud.wav"), 200)
        check(db(custom_level) - db(auto_level) < -15,
              f"custom 20:1 at -30 dB squashes harder than auto ({db(custom_level) - db(auto_level):.1f} dB)")
        c.call({"cmd": "set_strip", "strip": "V1", "fx": {"comp": 0}})

        print("bus 6-band EQ (0.7)")
        c.call({"cmd": "set_bus", "bus": "B1", "eq": {"4": {"gain": -9}}})  # 1.2 kHz bell
        bell = t.tone_level(go("voice.wav"), 1000)
        check(-10.0 < db(bell) - db(voice) < -6.0, f"band 4 -9 dB at 1.2 kHz cuts 1 kHz by {db(bell) - db(voice):.1f} dB")
        c.call({"cmd": "set_bus", "bus": "B1", "eq": {"4": {"gain": 0}, "1": {"type": "low_cut", "freq": 150}}})
        rumble_bus = t.tone_level(go("rumble.wav"), 40)
        voice_bus = t.tone_level(go("voice.wav"), 1000)
        check(db(rumble_bus) - db(rumble) < -15, f"band 1 as low cut removes 40 Hz ({db(rumble_bus) - db(rumble):.1f} dB)")
        check(abs(db(voice_bus) - db(voice)) < 0.5, f"...and keeps 1 kHz ({db(voice_bus) - db(voice):+.2f} dB)")
    finally:
        t.stop_engine(proc)
    return check.finish()


if __name__ == "__main__":
    sys.exit(main())
