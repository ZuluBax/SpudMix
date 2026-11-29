# SpudMix 🥔🎚️

**A virtual audio mixer for Linux, built on PipeWire.**

SpudMix lets you mix and route all the audio on your PC: microphones, games, music,
browser and voice chat. You can send each source to any combination of outputs
(speakers, headset, stream, Discord) at its own volume, with live level meters.

It aims to be a full Linux alternative to **VoiceMeeter Potato**, a popular Windows
mixer that doesn't run on Linux.

> SpudMix is an independent open-source project. It is **not affiliated with or
> endorsed by VB-Audio**. "VoiceMeeter" is a trademark of VB-Audio Software, and
> is used here only to describe the feature set we are aiming for.

![SpudMix mixer window: 8 input strips and 8 buses with faders, meters and routing buttons](docs/images/mixer.png)

## Who is it for?

- **Streamers:** send game audio and mic to OBS, but keep music off the stream.
- **Gamers on Linux** (Bazzite, SteamOS-like distros, Fedora): one place to control every sound.
- **Voice chat users:** feed Discord a clean mic mix that includes a soundboard or music.
- **Anyone moving from Windows** who misses VoiceMeeter.

## Status

🧪 **Version 0.6.0: all six planned stages are built and pass automated tests. It hasn't had
much real-world use yet, so expect rough edges and please report problems.**

| Stage | What | Status |
|-------|------|--------|
| 1 | Audio engine: PipeWire connection, virtual devices, routing | ✅ Done |
| 2 | Mixer window: faders, meters, mute/solo, routing buttons | ✅ Done |
| 3 | Full layout: 8 inputs, 8 buses (A1–A5, B1–B3), pick devices live | ✅ Done |
| 4 | Effects: EQ, compressor, gate, noise suppression, limiter, reverb, delay | ✅ Done |
| 5 | VBAN network audio, macro buttons, MIDI, remote API, hotkeys | ✅ Done |
| 6 | Profiles, autostart, crash recovery, installer and updates | ✅ Done |

Every target feature and its status: [docs/FEATURE_CHECKLIST.md](docs/FEATURE_CHECKLIST.md)

### What works today

- **8 inputs:** 5 hardware (pick any mic or line-in) and 3 virtual (**SpudMix V1–V3**,
  which you can select as the output in any app).
- **8 buses:** 5 hardware outputs (A1–A5: speakers, headsets, HDMI...) and 3 virtual
  microphones (**SpudMix B1–B3**) for Discord, OBS and similar apps.
- Send any input to any combination of buses, each with its own fader, mute and solo.
- A mixer window with device pickers, faders, live meters and routing buttons.
- Devices that are unplugged and plugged back in are reconnected automatically.
- **Profiles:** your setup is saved automatically, and you can keep named setups (Streaming,
  Gaming...). The engine runs as a background service that restarts itself if it ever crashes.
- **Effects** per input: low cut, noise suppression (RNNoise), noise gate, 3-band EQ, compressor,
  de-esser, echo, reverb and an optional mic limiter, each with a simple knob and "Advanced"
  settings. Per bus: a 6-band EQ and a **limiter that is on by default**, so nothing can
  get dangerously loud.
- **Macro buttons** (push-to-talk, mute toggles, volume steps...), **MIDI controllers** with
  "MIDI learn", **global hotkeys** (via your desktop), **VBAN** network audio to and from other
  PCs (VoiceMeeter-compatible), and an optional **token-protected remote API**. All network
  features are off until you switch them on.
- If the engine stops or crashes, its devices are removed. Your normal default speakers and mic are never changed.

## How it works

```
apps ──► "SpudMix V1" ──┐                          ┌──► speakers / headset (A buses)
mic ────────────────────┼──► SpudMix engine (mix) ─┤
                        │                          └──► "SpudMix B1" ──► Discord / OBS (B buses)
mixer window ◄─────────── private control socket ──►
```

- One engine process does all the mixing in a single PipeWire real-time callback.
  This keeps every output in sync with no added delay.
- The mixer window is a separate program. Closing it never cuts your audio.
- Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)

## Install

```bash
git clone https://github.com/ZuluBax/SpudMix.git && cd SpudMix
./scripts/build.sh && ./scripts/install.sh --autostart
```

This is a user-level install, with no root needed (it works on Bazzite and other immutable systems). Details,
updates and uninstalling: [docs/INSTALLATION.md](docs/INSTALLATION.md).

## Building from source

Requirements: Linux with **PipeWire 1.0+**, CMake, a C++20 compiler, Qt 6.5+ and nlohmann/json.
Optional: RNNoise for the denoiser.
On Bazzite and other immutable systems, use a distrobox. See
[docs/INSTALLATION.md](docs/INSTALLATION.md).

```bash
./scripts/build.sh                                  # build + unit tests
./scripts/run.sh                                    # start the engine and open the mixer
~/.cache/spudmix-build/spudmix-engine --list        # list your audio devices
```

Tests:

```bash
tests/qml/run.sh                                    # mixer window driven by simulated mouse drags
./tests/integration/passthrough_test.sh             # real audio through SpudMix (silent on speakers)
python3 -I tests/integration/control_test.py        # control commands really change the audio
python3 -I tests/integration/routing_test.py        # 8x8 routing, device switching, replug
python3 -I tests/integration/effects_test.py        # effects change the real audio as intended
python3 -I tests/integration/app_placement_test.py  # apps return to their strip after a restart
python3 -I tests/integration/stage5_test.py         # macros, VBAN, MIDI, remote API end to end
./tests/integration/service_test.sh                 # crash recovery under systemd
./scripts/asan-check.sh                             # all tests with memory-error detection
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md): design and key decisions
- [Feature checklist](docs/FEATURE_CHECKLIST.md): every target feature and its status
- [Development plan](docs/DEVELOPMENT_PLAN.md): stages, next steps and risks
- [Control protocol](docs/CONTROL_PROTOCOL.md): script the mixer over its local socket
- [Installation](docs/INSTALLATION.md): building and running

## Tech

C++20 · PipeWire (libpipewire 1.6) · Qt 6 / QML · CMake + Ninja · JSON

## Licence

[MIT](LICENSE)
