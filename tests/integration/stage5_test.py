#!/usr/bin/env python3
"""Stage 5 end-to-end test: macros, VBAN audio over the network (loopback),
VBAN-TEXT commands, hostile packets, MIDI via the ALSA sequencer, remote API.

Uses 127.0.0.1 only and a throwaway settings folder. Nothing on real speakers.
Run:  python3 -I tests/integration/stage5_test.py [path/to/spudmix-engine]
"""
import json
import os
import random
import socket
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spudmix_testlib as t  # noqa: E402


def text_packet(stream, text):
    hdr = b"VBAN" + bytes([0x52, 0, 0, 0x10]) + stream.encode().ljust(16, b"\0") + struct.pack("<I", 1)
    return hdr + text.encode()


def strip_state(c, name):
    return next(s for s in c.call({"cmd": "get_state"})["state"]["strips"] if s["name"] == name)


def main():
    check = t.Checker()
    engine = sys.argv[1] if len(sys.argv) > 1 else t.DEFAULT_ENGINE
    work = tempfile.mkdtemp()
    cfg_dir = tempfile.mkdtemp(prefix="spudmix-cfg-")
    t.write_tone(os.path.join(work, "tone.wav"), 440, secs=3.0)
    vport = random.randint(20000, 40000)
    rport = vport + 1
    proc = t.start_engine(engine, config_dir=cfg_dir)
    try:
        c = t.Client()
        print("macros")
        m = c.call({"cmd": "save_macro", "macro": {"label": "Mute mic", "mode": "toggle", "on": "Strip[H1].Mute = 1", "off": "Strip[H1].Mute = 0"}})
        check(m["ok"], "macro saved")
        c.call({"cmd": "trigger_macro", "id": m["id"]})
        check(strip_state(c, "H1")["mute"] is True, "toggle macro mutes H1")
        c.call({"cmd": "trigger_macro", "id": m["id"]})
        check(strip_state(c, "H1")["mute"] is False, "pressing again unmutes")
        check(os.path.exists(os.path.join(cfg_dir, "spudmix", "macros.json")), "macros saved to the settings folder")

        print("VBAN audio loopback (B1 -> network -> V2 -> B2)")
        st = c.call({"cmd": "get_state"})["state"]
        for s in st["strips"]:
            c.call({"cmd": "set_strip", "strip": s["name"], "routes": {b: False for b in s["routes"]}})
        c.call({"cmd": "set_strip", "strip": "V1", "routes": {"B1": True}})
        c.call({"cmd": "set_strip", "strip": "V2", "routes": {"B2": True}})
        r = c.call({"cmd": "set_vban", "config": {
            "port": vport,
            "outputs": [{"bus": "B1", "host": "127.0.0.1", "port": vport, "stream": "Loop"}],
            "inputs": [{"strip": "V2", "stream": "Loop", "from": "127.0.0.1"}],
            "text": {"enabled": True, "stream": "Command1", "from": "127.0.0.1"}}})
        check(r["ok"], f"VBAN configured on UDP {vport}")
        x = t.through("spudmix_v1", "spudmix_b2", os.path.join(work, "tone.wav"), work, "vban.wav", 0.5)
        lvl = t.tone_level(x, 440)
        check(abs(lvl - 0.251) < 0.01, f"tone came back over VBAN at {lvl:.3f} (expect 0.251)")
        status = c.call({"cmd": "get_vban"})["status"]
        check(status["outputs"][0]["packets"] > 100 and status["inputs"][0]["packets"] > 100,
              f"packets sent {status['outputs'][0]['packets']}, received {status['inputs'][0]['packets']}")

        print("VBAN-TEXT and hostile packets")
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u.sendto(text_packet("Command1", "Strip[H2].Mute = 1; Strip[H2].Gain = -9"), ("127.0.0.1", vport))
        time.sleep(0.3)
        h2 = strip_state(c, "H2")
        check(h2["mute"] is True and h2["gain_db"] == -9.0, "text command applied")
        u.sendto(text_packet("WrongName", "Strip[H2].Mute = 0"), ("127.0.0.1", vport))
        for _ in range(300):  # garbage, truncated headers, wrong sizes
            junk = bytes(random.getrandbits(8) for _ in range(random.randint(0, 1500)))
            u.sendto(random.choice([junk, b"VBAN" + junk[:20], b"VBAN" + junk]), ("127.0.0.1", vport))
        time.sleep(0.5)
        check(strip_state(c, "H2")["mute"] is True, "wrong stream name is ignored")
        check(proc.poll() is None, "engine survived 300 malformed packets")
        r = c.call({"cmd": "set_vban", "config": {"text": {"enabled": True, "stream": "Command1", "from": ""}}})
        check(r["ok"] is False and "sender IP" in r["error"], "text commands without an allowed IP are refused")
        check(c.call({"cmd": "set_vban", "config": {"outputs": [{"bus": "B1", "host": "not-an-ip", "stream": "x"}]}})["ok"] is False,
              "bad host refused")

        print("MIDI (ALSA sequencer)")
        midi = c.call({"cmd": "get_midi"})
        check(midi["connected"], "SpudMix MIDI port is open")
        c.call({"cmd": "midi_learn", "script": "Strip[H3].Gain = @midi"})
        send = lambda hexbytes: subprocess.run(["aseqsend", "-p", "SpudMix", hexbytes], capture_output=True)  # noqa: E731
        send("B0 07 40")  # learn: channel 1, CC 7
        time.sleep(0.3)
        send("B0 07 7F")
        time.sleep(0.3)
        check(strip_state(c, "H3")["gain_db"] == 12.0, "CC7 = 127 moves H3 to +12 dB")
        send("B0 07 00")
        time.sleep(0.3)
        check(strip_state(c, "H3")["gain_db"] == -60.0, "CC7 = 0 moves H3 to -60 dB")

        print("remote API")
        r = c.call({"cmd": "set_remote", "enabled": True, "bind": "127.0.0.1", "port": rport})
        check(r["ok"] and r["listening"], f"remote API listening on 127.0.0.1:{rport}")
        token = r["config"]["token"]
        check(len(token) == 32, "128-bit token generated")
        mode = os.stat(os.path.join(cfg_dir, "spudmix", "remote.json")).st_mode & 0o777
        check(mode == 0o600, f"remote.json is private ({oct(mode)})")

        def tcp():
            s = socket.create_connection(("127.0.0.1", rport), timeout=3)
            f = s.makefile("rwb")
            def call(obj):
                f.write((json.dumps(obj) + "\n").encode()); f.flush()
                while True:
                    msg = json.loads(f.readline())
                    if "ok" in msg:
                        return msg
            return s, call
        s1, call = tcp()
        check(call({"cmd": "get_state"})["ok"] is False, "commands refused before authentication")
        check(call({"cmd": "auth", "token": token})["ok"], "correct token accepted")
        check(call({"cmd": "get_state"})["ok"], "commands work after authentication")
        r = call({"cmd": "get_remote"})
        check(r["ok"] is False and "remote" in r["error"], "token cannot be read remotely")
        call({"cmd": "set_strip", "strip": "H4", "mute": True})
        ev = c.recv(lambda m: m.get("event") == "state" and next(s for s in m["state"]["strips"] if s["name"] == "H4")["mute"])
        check(ev is not None, "remote change is pushed to the local GUI connection")
        s1.close()
        s2, call2 = tcp()
        for _ in range(2):
            call2({"cmd": "auth", "token": "wrong"})
        try:
            call2({"cmd": "auth", "token": "wrong"})
            call2({"cmd": "get_state"})
            dropped = False
        except Exception:
            dropped = True
        check(dropped, "connection dropped after 3 wrong tokens")
        c.call({"cmd": "set_remote", "enabled": False})
    finally:
        t.stop_engine(proc)
    print("persistence")
    proc = t.start_engine(engine, config_dir=cfg_dir)
    try:
        c = t.Client()
        check(len(c.call({"cmd": "list_macros"})["macros"]) == 1, "macro still there after restart")
        check(c.call({"cmd": "get_vban"})["config"]["outputs"][0]["stream"] == "Loop", "VBAN settings restored")
        check(len(c.call({"cmd": "get_midi"})["mappings"]) == 1, "MIDI mapping restored")
    finally:
        t.stop_engine(proc)
    return check.finish()


if __name__ == "__main__":
    sys.exit(main())
