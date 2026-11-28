#!/usr/bin/env python3
"""End-to-end test of the engine control socket against the real PipeWire server.

Checks that control commands really change the AUDIO (not just the state), that
the socket is private (0600), that a second engine refuses to start, that bad
input is rejected without killing the connection, and that meters stream.
Nothing is routed to speakers. Run:  python3 -I tests/integration/control_test.py
"""
import json
import math
import os
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import time
import wave

ENGINE = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser("~/.cache/spudmix-build/spudmix-engine")
SOCK = os.path.join(os.environ["XDG_RUNTIME_DIR"], "spudmix", "control.sock")
failures = 0


def check(cond, label):
    global failures
    print(("  ok   " if cond else "  FAIL ") + label)
    if not cond:
        failures += 1


class Client:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(3)
        self.s.connect(SOCK)
        self.buf = b""

    def send(self, obj):
        self.s.sendall((obj if isinstance(obj, str) else json.dumps(obj)).encode() + b"\n")

    def recv(self, want=lambda m: "ok" in m):
        """Return the next message matching `want`, skipping others (events)."""
        deadline = time.time() + 3
        while time.time() < deadline:
            while b"\n" in self.buf:
                line, self.buf = self.buf.split(b"\n", 1)
                msg = json.loads(line)
                if want(msg):
                    return msg
            self.buf += self.s.recv(65536)
        raise TimeoutError("no matching message")

    def call(self, obj):
        self.send(obj)
        return self.recv()


def tone(path, secs=2.0):
    rate, amp = 48000, 10 ** (-12 / 20)
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(b"".join(struct.pack("<hh", v, v) for v in
                               (int(amp * 32767 * math.sin(2 * math.pi * 440 * i / rate))
                                for i in range(int(rate * secs)))))


def recorded_peak(work):
    """Play the tone into V1, record B1, return the peak of the recording."""
    rec = os.path.join(work, "rec.wav")
    r = subprocess.Popen(["pw-record", "--target", "spudmix_b1", "--rate", "48000",
                          "--channels", "2", "--format", "s16", rec])
    time.sleep(0.4)
    subprocess.run(["pw-play", "--target", "spudmix_v1", os.path.join(work, "tone.wav")], check=True)
    time.sleep(0.3)
    r.terminate(); r.wait()
    with wave.open(rec) as w:
        d = w.readframes(w.getnframes())
    return max(abs(x) for x in struct.unpack("<%dh" % (len(d) // 2), d)) / 32768


def main():
    work = tempfile.mkdtemp()
    tone(os.path.join(work, "tone.wav"))
    engine = subprocess.Popen([ENGINE, "--quiet", "--seconds", "40"],
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
                              env=dict(os.environ, XDG_CONFIG_HOME=tempfile.mkdtemp(prefix="spudmix-cfg-")))
    try:
        for _ in range(50):
            if os.path.exists(SOCK):
                break
            time.sleep(0.1)
        time.sleep(1.0)

        print("socket")
        mode = stat.S_IMODE(os.stat(SOCK).st_mode)
        check(mode == 0o600, f"socket is private (mode {oct(mode)})")
        check(stat.S_IMODE(os.stat(os.path.dirname(SOCK)).st_mode) == 0o700, "socket folder is 0700")

        print("single instance")
        second = subprocess.run([ENGINE, "--seconds", "1"], capture_output=True, text=True, timeout=10)
        check(second.returncode != 0 and "already running" in second.stderr, "second engine refuses to start")

        c, watcher = Client(), Client()
        print("state")
        st = c.call({"cmd": "get_state"})["state"]
        v1 = next(s for s in st["strips"] if s["name"] == "V1")
        check(len(st["strips"]) == 8 and len(st["buses"]) == 8, "8 strips and 8 buses")
        check(v1["routes"]["A1"] and v1["routes"]["B1"], "V1 routed to A1 and B1 by default")

        print("audio follows commands")
        p = recorded_peak(work)
        check(abs(p - 0.251) < 0.02, f"unity gain: peak {p:.3f} (expect 0.251)")
        check(c.call({"cmd": "set_strip", "strip": "V1", "gain_db": -6})["ok"], "set V1 to -6 dB")
        ev = watcher.recv(lambda m: m.get("event") == "state")
        ev_v1 = next(s for s in ev["state"]["strips"] if s["name"] == "V1")
        check(ev_v1["gain_db"] == -6.0, "other clients are told about the change")
        p = recorded_peak(work)
        check(abs(p - 0.1259) < 0.01, f"-6 dB: peak {p:.4f} (expect 0.126)")
        c.call({"cmd": "set_strip", "strip": "V1", "mute": True})
        p = recorded_peak(work)
        check(p == 0.0, f"muted: peak {p:.4f} (expect 0)")
        c.call({"cmd": "set_strip", "strip": "V1", "mute": False, "routes": {"B1": False}})
        p = recorded_peak(work)
        check(p == 0.0, f"route V1->B1 off: peak {p:.4f} (expect 0)")
        c.call({"cmd": "set_strip", "strip": "V1", "routes": {"B1": True}, "gain_db": 0})
        c.call({"cmd": "set_bus", "bus": "B1", "mute": True})
        p = recorded_peak(work)
        check(p == 0.0, f"bus B1 muted: peak {p:.4f} (expect 0)")
        c.call({"cmd": "set_bus", "bus": "B1", "mute": False})

        print("bad input")
        r = c.call("this is not json")
        check(r["ok"] is False, "garbage rejected")
        check(c.call({"cmd": "get_state"})["ok"], "connection still works after garbage")
        r = c.call({"cmd": "set_strip", "strip": "V1", "gain_db": 99})
        check(r["ok"] is False and "between" in r["error"], "out-of-range gain rejected")

        print("meters")
        c.call({"cmd": "subscribe", "meters": True})
        t0 = time.time()
        frames = [c.recv(lambda m: m.get("event") == "meters") for _ in range(15)]
        rate = 15 / (time.time() - t0)
        check(len(frames[0]["strips"]) == 8 and len(frames[0]["buses"]) == 8, "meter frame has 8 strips, 8 buses")
        check(20 <= rate <= 40, f"meters arrive at ~30/s (got {rate:.0f}/s)")
    finally:
        engine.terminate()
        engine.wait(timeout=10)
    check(not os.path.exists(SOCK), "socket removed when the engine stops")
    print("PASS" if failures == 0 else f"FAIL ({failures} checks failed)")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
