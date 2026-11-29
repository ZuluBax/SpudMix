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

## Streaming with OBS

SpudMix can split your sound so your stream, your Discord call and your own headset each get
a different mix. The **B buses (B1–B3)** are virtual microphones: each one carries only the
inputs you send to it, and OBS or Discord can record from it like a normal mic.

**1. Send each app to its own input.** In your desktop's volume settings (or in the app
itself), set the output of your game to **SpudMix V2** and your music player or browser to
**SpudMix V3**. Everything else plays on **SpudMix V1** if you make it your default output.

**2. Choose what goes where.** Use each strip's **Sends to** buttons. A common setup:

| Input | Your headset (A) | Stream (B1) | Discord (B2) |
|---|---|---|---|
| Mic (H1) | – | ✓ | ✓ |
| PC sound (V1) | ✓ | ✓ | – |
| Game (V2) | ✓ | ✓ | – |
| Music (V3) | ✓ | – | – |

Viewers hear the game and your voice but not your music, your Discord friends only hear
you, and you hear everything. Double-click a bus name to rename it (e.g. B1 "Stream",
B2 "Discord") so the mixer shows what each one is for.

**3. Add it to OBS.** In Sources, click **+** → **Audio Input Capture (PipeWire or
PulseAudio)** → choose **SpudMix B1**.

**4. Set Discord's mic.** Discord → Settings → Voice & Video → Input Device → **SpudMix B2**.

**5. Save it.** Settings → General → save a profile called "Streaming", so you can switch
between your streaming and everyday setups in one click.

Tips:
- **Separate tracks for editing:** add B1, B2 and B3 as three OBS sources and give each one
  its own track (Edit → Advanced Audio Properties). You can then change the game volume in
  your recording later without changing your voice.
- **Use the B buses, not "Monitor of SpudMix V…":** OBS also lists those, but they carry the
  app's sound before SpudMix's fader, mute and effects.
- **Ear protection:** each output has a limiter with an adjustable **Max level**, so a sudden
  loud noise can't blast you or your viewers.
- **Three mixes at most:** there are three B buses, so up to three separate mixes.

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
