#!/usr/bin/env bash
# End-to-end audio test against the user's real PipeWire server.
#
# Proves audio actually flows: app -> "SpudMix V1" -> engine (V1 strip -> B1 bus)
# -> "SpudMix B1" -> recording app. Plays 440 Hz left / 660 Hz right at -12 dBFS
# and checks each channel has the right pitch AND level (unity gain path), so a
# swapped or duplicated channel is caught too.
#
# Safe by design: no hardware output is linked, so nothing plays on speakers.
# Also checks that the user's default speaker/mic are unchanged afterwards.
set -euo pipefail

ENGINE="${1:-$HOME/.cache/spudmix-build/spudmix-engine}"
WORK="$(mktemp -d)"
trap 'kill "${ENGINE_PID:-}" 2>/dev/null || true; rm -rf "$WORK"' EXIT

defaults() { wpctl inspect @DEFAULT_AUDIO_SINK@ | grep -m1 node.name; wpctl inspect @DEFAULT_AUDIO_SOURCE@ | grep -m1 node.name; }
BEFORE="$(defaults)"

python3 -I - "$WORK/tone.wav" <<'EOF'
import math, struct, sys, wave
rate, secs, amp = 48000, 3, 10 ** (-12 / 20)
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)
    frames = bytearray()
    for i in range(rate * secs):
        l = int(amp * 32767 * math.sin(2 * math.pi * 440 * i / rate))
        r = int(amp * 32767 * math.sin(2 * math.pi * 660 * i / rate))
        frames += struct.pack("<hh", l, r)
    w.writeframes(bytes(frames))
EOF

XDG_CONFIG_HOME="$WORK/config" "$ENGINE" --seconds 8 --quiet >"$WORK/engine.log" 2>&1 &  # throwaway settings
ENGINE_PID=$!
sleep 1.5

echo "--- links created by SpudMix ---"
pw-link -l | grep -A1 -E '^(spudmix_v1|spudmix_engine|spudmix_b1)' | grep -E 'spudmix' || true

pw-record --target spudmix_b1 --rate 48000 --channels 2 --format s16 "$WORK/rec.wav" &
REC_PID=$!
sleep 0.5
pw-play --target spudmix_v1 "$WORK/tone.wav"
sleep 0.3
kill -INT "$REC_PID"; wait "$REC_PID" 2>/dev/null || true
wait "$ENGINE_PID" || { echo "FAIL: engine exited with error"; cat "$WORK/engine.log"; exit 1; }
ENGINE_PID=""

AFTER="$(defaults)"
if [[ "$BEFORE" != "$AFTER" ]]; then
  echo "FAIL: SpudMix changed the desktop default devices"; echo "$BEFORE"; echo "$AFTER"; exit 1
fi
if pw-link -o | grep -q '^spudmix'; then echo "FAIL: SpudMix ports still present after exit"; exit 1; fi

python3 -I - "$WORK/rec.wav" <<'EOF'
import struct, sys, wave
with wave.open(sys.argv[1]) as w:
    rate, ch = w.getframerate(), w.getnchannels()
    data = w.readframes(w.getnframes())
samples = [s / 32768 for s in struct.unpack("<%dh" % (len(data) // 2), data)]
win = rate * 2
ok = True
for name, chan, expect in (("left", 0, 440), ("right", 1, 660)):
    x = samples[chan::ch]
    # Use the loudest 2-second stretch (the tone), ignoring silence before/after.
    best = max(range(0, max(1, len(x) - win), rate // 10), key=lambda i: sum(abs(v) for v in x[i:i + win]))
    seg = x[best:best + win]
    peak = max(abs(v) for v in seg)
    freq = sum(1 for a, b in zip(seg, seg[1:]) if a < 0 <= b) / (len(seg) / rate)
    good = abs(peak - 0.251) < 0.02 and abs(freq - expect) < 5
    ok = ok and good
    print(f"{name}: peak={peak:.3f} (expect 0.251)  freq={freq:.1f} Hz (expect {expect})  {'ok' if good else 'WRONG'}")
print("PASS: audio passed through SpudMix correctly" if ok else "FAIL: wrong level, pitch or channel")
sys.exit(0 if ok else 1)
EOF
