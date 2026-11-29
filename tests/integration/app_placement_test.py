#!/usr/bin/env python3
"""Live test: an app moved onto a SpudMix device comes back after the device is
re-created (as happens when the engine restarts).

Uses a throwaway null sink "spudtest_a", a SILENT test stream and the
app_placement_probe helper (AppPlacement with the test prefix "spudtest_"),
so the real SpudMix engine and devices are never touched.
Run:  python3 -I tests/integration/app_placement_test.py [path/to/app_placement_probe]
"""
import json
import os
import subprocess
import sys
import tempfile
import time
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spudmix_testlib as t  # noqa: E402

PROBE = os.path.expanduser("~/.cache/spudmix-build/app_placement_probe")


def sh(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout.strip()


def load_sink():
    return sh("pactl", "load-module", "module-null-sink", "sink_name=spudtest_a",
              "sink_properties=device.description=SpudMix-test")


def stream_index():
    """pactl index of our test stream (pw-play)."""
    for block in sh("pactl", "list", "sink-inputs").split("Sink Input #")[1:]:
        if 'application.name = "pw-play"' in block:
            return block.split("\n", 1)[0].strip()
    return None


def stream_node_id():
    for o in json.loads(sh("pw-dump")):
        p = (o.get("info") or {}).get("props") or {}
        if p.get("media.class") == "Stream/Output/Audio" and p.get("application.name") == "pw-play":
            return o["id"]
    return None


def linked_to():
    out = sh("pw-link", "-l").splitlines()
    for i, line in enumerate(out):
        if line.startswith("pw-play:output_FL") and i + 1 < len(out):
            return out[i + 1].split("-> ")[-1].split(":")[0]
    return None


def metadata_for(node_id):
    """{key: value} of the default metadata entries for one subject."""
    out = sh("pw-metadata", str(node_id))
    entries = {}
    for line in out.splitlines():
        if "key:'" in line:
            key = line.split("key:'")[1].split("'")[0]
            value = line.split("value:'")[1].split("'")[0]
            entries[key] = value
    return entries


def main():
    import shutil
    missing = [tool for tool in ("pactl", "pw-play", "pw-dump", "pw-link", "pw-metadata") if shutil.which(tool) is None]
    if missing:
        print("FAIL: missing tools: " + ", ".join(missing) + " (pactl comes from the pulseaudio-utils package)")
        return 1
    check = t.Checker()
    probe = sys.argv[1] if len(sys.argv) > 1 else PROBE
    work = tempfile.mkdtemp()
    silence = os.path.join(work, "silence.wav")
    with wave.open(silence, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000)
        w.writeframes(b"\0" * 48000 * 4 * 40)

    module = load_sink()
    helper = player = None
    try:
        helper = subprocess.Popen([probe, "spudtest_", "30"], stdout=subprocess.PIPE, text=True)
        check(helper.stdout.readline().strip() == "ready", "AppPlacement helper started")
        player = subprocess.Popen(["pw-play", "--target", "spudtest_a", silence],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
        idx, node = stream_index(), stream_node_id()
        check(idx is not None and node is not None, "silent test stream is playing")
        # What the KDE volume applet / pavucontrol / pactl do when you move an app:
        sh("pactl", "move-sink-input", idx, "spudtest_a")
        time.sleep(1.0)
        meta = metadata_for(node)
        check(meta.get("target.object") == "spudtest_a",
              f"target rewritten to the device NAME ({meta.get('target.object')!r})")
        check("target.node" not in meta, "stale numeric target.node removed")

        print("re-create the device (like an engine restart)")
        sh("pactl", "unload-module", module)
        time.sleep(2.0)
        check(linked_to() not in (None, "spudtest_a"), f"while gone, the app plays elsewhere ({linked_to()})")
        module = load_sink()
        back = None
        for _ in range(30):
            time.sleep(0.2)
            back = linked_to()
            if back == "spudtest_a":
                break
        check(back == "spudtest_a", f"app is back on its device after the restart ({back})")
    finally:
        if player:
            player.terminate(); player.wait(timeout=5)
        if helper:
            helper.terminate(); helper.wait(timeout=5)
        subprocess.run(["pactl", "unload-module", module], capture_output=True)
    return check.finish()


if __name__ == "__main__":
    sys.exit(main())
