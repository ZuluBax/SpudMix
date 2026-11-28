# SpudMix Feature Checklist (VoiceMeeter Potato parity)

Status values: **planned** · **in development** · **implemented** · **tested**
("tested" means it has been verified on real hardware or a real PipeWire graph.)

Last updated: 2026-11-28 (Stage 2 first pass)

## Audio foundation (Stage 1)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| Connect to PipeWire | n/a | **tested** | libpipewire 1.6 |
| Detect audio input/output devices | ✓ | **tested** | `spudmix-engine --list` |
| Virtual input device (apps play into it) | VAIO / AUX / VAIO3 | **tested** | "SpudMix V1". Prototype has 1 of 3 |
| Virtual output device (apps record from it) | B1–B3 | **tested** | "SpudMix B1". Prototype has 1 of 3 |
| Basic routing engine | ✓ | **tested** | 440/660 Hz stereo passthrough test, exact level |
| Hardware input to strip | ✓ | **tested** | Stereo and mono mics link correctly (links verified, not audio) |
| Hardware output bus (A1) | ✓ | **tested** | Quiet tone to Xonar Speakers (AUX0/AUX1 positional mapping), level confirmed at the sink |
| No leftover devices after a crash | n/a | **tested** | `kill -9` leaves 0 ports |
| Never changes desktop default devices | n/a | **tested** | Checked by the integration test |
| Auto re-link when a device reappears | ✓ | implemented | `LinkManager::reconcile`. Needs an unplug/replug test |

## Mixer interface (Stage 2)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| Engine ↔ GUI control socket | n/a | **tested** | Private (0600), single-instance lock, validated JSON. `control_test.py` |
| Commands change the real audio | n/a | **tested** | Gain -6 dB, mute, route off and bus mute measured on a recording |
| Qt 6 / QML main window | ✓ | **tested** | Rendered and checked by screenshot (offscreen) |
| Channel strips with labels | ✓ | **tested** | Screenshot shows H1/V1/A1/B1 |
| Gain faders (-60 to +12 dB) | ✓ | implemented | Double-click = 0 dB. Not yet clicked by a person |
| Live VU / peak meters | ✓ | **tested** | 30/s. Screenshot shows L/R levels during playback |
| Mute | ✓ | implemented (GUI) / **tested** (engine) | |
| Solo | ✓ | implemented (GUI) / **tested** (engine) | |
| Routing buttons per strip | ✓ | implemented (GUI) / **tested** (engine) | |
| GUI reconnects when engine starts later | n/a | **tested** | |
| Closing GUI keeps audio running | n/a | **tested** | Engine is a separate process |
| Bus meter when bus has no device attached | ✓ | planned | Currently empty (engine skips unattached buses) |
| Mono button per strip / bus | ✓ | planned | |
| Pan / stereo position | ✓ | planned | |
| Rename strips (labels) | ✓ | planned | |

## Full routing (Stage 3)

| Feature | Potato | Status |
|---------|--------|--------|
| 5 hardware input strips | ✓ | planned (engine supports up to 16) |
| 3 virtual input strips | ✓ | planned |
| A1–A5 hardware buses | ✓ | planned (brief said A1–A3; Potato has 5) |
| B1–B3 virtual buses | ✓ | planned |
| Multiple simultaneous routes per strip | ✓ | implemented in engine |
| Independent bus gain / mute | ✓ | implemented in engine |
| Multiple devices with different clocks | ✓ | planned (PipeWire resampling, needs testing) |
| Choose A1 master device / sample rate | ✓ | planned |
| Bus modes (mix-down, composite, up-mix...) | ✓ | planned |

## Audio processing (Stage 4)

| Feature | Potato | Status |
|---------|--------|--------|
| Strip EQ (bass/mid/treble, then parametric) | ✓ | planned |
| Bus parametric EQ (6 bands) | ✓ | planned |
| Compressor | ✓ | planned |
| Noise gate | ✓ | planned |
| Noise suppression (denoiser) | ✓ | planned (RNNoise candidate) |
| Limiter | ✓ | planned |
| Reverb / delay FX sends and returns | ✓ | planned |
| Stereo effects / "Intellipan" | ✓ | planned |
| Plugin inserts (LV2) | VST insert | planned |

## Advanced (Stage 5)

| Feature | Potato | Status |
|---------|--------|--------|
| VBAN audio in (8 streams) | ✓ | planned (licence to verify) |
| VBAN audio out (8 streams) | ✓ | planned |
| VBAN-Text remote commands | ✓ | planned |
| Macro buttons (up to 80, toggle or push) | ✓ | planned |
| MIDI controller mapping | ✓ | planned |
| Remote control API | ✓ | planned |
| Global hotkeys (Wayland portal) | ✓ | planned |
| Recorder / player (cassette) | ✓ | planned |

## Final application (Stage 6)

| Feature | Potato | Status |
|---------|--------|--------|
| Save / load profiles (JSON) | ✓ (XML) | planned |
| Start with the desktop session | ✓ | planned (systemd user service) |
| Device recovery after unplug / sleep | ✓ | in development (re-link exists) |
| Restart audio engine button | ✓ | planned |
| Installer and updates | ✓ | planned |
| Bazzite compatibility test pass | n/a | planned |
