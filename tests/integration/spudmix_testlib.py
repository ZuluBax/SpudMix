"""Shared helpers for SpudMix end-to-end tests (real PipeWire, nothing on speakers)."""
import json
import math
import os
import socket
import struct
import subprocess
import time
import wave

SOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "spudmix", "control.sock")
DEFAULT_ENGINE = os.path.expanduser("~/.cache/spudmix-build/spudmix-engine")
RATE = 48000


class Checker:
    def __init__(self):
        self.failures = 0

    def __call__(self, cond, label):
        print(("  ok   " if cond else "  FAIL ") + label, flush=True)
        if not cond:
            self.failures += 1

    def finish(self):
        print("PASS" if self.failures == 0 else f"FAIL ({self.failures} checks failed)")
        return 0 if self.failures == 0 else 1


class Client:
    """Line-based JSON client for the engine's control socket."""

    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(3)
        self.s.connect(SOCK)
        self.buf = b""

    def send(self, obj):
        self.s.sendall((obj if isinstance(obj, str) else json.dumps(obj)).encode() + b"\n")

    def recv(self, want=lambda m: "ok" in m, timeout=3):
        deadline = time.time() + timeout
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


def start_engine(engine=DEFAULT_ENGINE, seconds=120, extra=(), config_dir=None):
    # Tests use a throwaway settings folder, never the user's ~/.config/spudmix.
    env = dict(os.environ, XDG_CONFIG_HOME=config_dir or __import__("tempfile").mkdtemp(prefix="spudmix-cfg-"))
    proc = subprocess.Popen([engine, "--quiet", "--seconds", str(seconds), *extra],
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, env=env)
    for _ in range(50):
        if os.path.exists(SOCK):
            break
        time.sleep(0.1)
    time.sleep(1.0)  # let PipeWire finish creating devices and links
    return proc


def stop_engine(proc):
    proc.terminate()
    proc.wait(timeout=10)


def write_tone(path, freq, secs=2.0, db=-12.0):
    amp = 10 ** (db / 20)
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE)
        frames = bytearray()
        for i in range(int(RATE * secs)):
            v = int(amp * 32767 * math.sin(2 * math.pi * freq * i / RATE))
            frames += struct.pack("<hh", v, v)
        w.writeframes(bytes(frames))


def start_record(target, path):
    return subprocess.Popen(["pw-record", "--target", target, "--rate", str(RATE),
                             "--channels", "2", "--format", "s16", path],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def stop_record(proc):
    proc.terminate()
    proc.wait(timeout=5)


def play(target, path):
    return subprocess.Popen(["pw-play", "--target", target, path],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def left_channel(path):
    with wave.open(path) as w:
        data = w.readframes(w.getnframes())
        ch = w.getnchannels()
    return [s / 32768 for s in struct.unpack("<%dh" % (len(data) // 2), data)][0::ch]


def peak(samples):
    return max((abs(x) for x in samples), default=0.0)


def tone_level(samples, freq):
    """Amplitude of one frequency (Goertzel) over the loudest 1 s of the recording."""
    n = RATE
    if len(samples) > n:
        step = RATE // 10
        start = max(range(0, len(samples) - n, step), key=lambda i: sum(abs(x) for x in samples[i:i + n:16]))
        samples = samples[start:start + n]
    k = 2 * math.cos(2 * math.pi * freq / RATE)
    s1 = s2 = 0.0
    for x in samples:
        s1, s2 = x + k * s1 - s2, s1
    power = s1 * s1 + s2 * s2 - k * s1 * s2
    return 2 * math.sqrt(max(power, 0.0)) / max(len(samples), 1)


def defaults():
    out = []
    for target in ("@DEFAULT_AUDIO_SINK@", "@DEFAULT_AUDIO_SOURCE@"):
        info = subprocess.run(["wpctl", "inspect", target], capture_output=True, text=True).stdout
        out.append(next((l for l in info.splitlines() if "node.name" in l), ""))
    return out


class TestDevice:
    """A throwaway device made with pw-loopback: audio played into `<name>_in`
    comes out of the source `<name>` (or vice versa for outputs). Never routed to
    real speakers, and low priority so it is never made the desktop default."""

    def __init__(self, name):
        self.name = name
        self.sink = name + "_in"
        props = "priority.session=1 priority.driver=1 audio.position=[FL FR]"
        self.proc = subprocess.Popen(
            ["pw-loopback",
             f"--capture-props=media.class=Audio/Sink node.name={self.sink} node.description=SpudMixTest-{name}-in {props}",
             f"--playback-props=media.class=Audio/Source node.name={name} node.description=SpudMixTest-{name} {props}"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.8)

    def remove(self):
        self.proc.terminate()
        self.proc.wait(timeout=5)
        time.sleep(0.5)


def write_noise(path, secs=2.0, db=-20.0, seed=1):
    """White noise at a given peak level (repeatable)."""
    import random
    rnd = random.Random(seed)
    amp = 10 ** (db / 20)
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE)
        frames = bytearray()
        for _ in range(int(RATE * secs)):
            v = int(amp * 32767 * (rnd.random() * 2 - 1))
            frames += struct.pack("<hh", v, v)
        w.writeframes(bytes(frames))


def rms(samples):
    return math.sqrt(sum(x * x for x in samples) / max(len(samples), 1))


def through(target_in, target_out, wav, work, name="through.wav", tail=0.3):
    """Play wav into target_in while recording target_out; return left samples."""
    path = os.path.join(work, name)
    rec = start_record(target_out, path)
    time.sleep(0.4)
    play(target_in, wav).wait()
    time.sleep(tail)
    stop_record(rec)
    return left_channel(path)
