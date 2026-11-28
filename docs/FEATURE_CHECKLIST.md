# SpudMix Feature Checklist (VoiceMeeter Potato parity)

Status values: **planned** · **in development** · **implemented** · **tested**
("tested" means it has been verified on real hardware or a real PipeWire graph.)

Last updated: 2026-11-28 (Stage 4 complete)

## Audio foundation (Stage 1)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| Connect to PipeWire | n/a | **tested** | libpipewire 1.6 |
| Detect audio input/output devices | ✓ | **tested** | `spudmix-engine --list` |
| Virtual input devices (apps play into them) | VAIO / AUX / VAIO3 | **tested** | "SpudMix V1–V3" |
| Virtual output devices (apps record from them) | B1–B3 | **tested** | "SpudMix B1–B3" |
| Basic routing engine | ✓ | **tested** | 440/660 Hz stereo passthrough test, exact level |
| Hardware input to strip | ✓ | **tested** | Stereo and mono mics link correctly (links verified, not audio) |
| Hardware output bus (A1) | ✓ | **tested** | Quiet tone to Xonar Speakers (AUX0/AUX1 positional mapping), level confirmed at the sink |
| No leftover devices after a crash | n/a | **tested** | `kill -9` leaves 0 ports |
| Never changes desktop default devices | n/a | **tested** | Checked by the integration test |
| Auto re-link when a device reappears | ✓ | **tested** | Unplug/replug simulated in `routing_test.py` |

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
| Bus meter when bus has no device attached | ✓ | **tested** | Scratch buffers; `routing_test.py` |
| Mono button per strip / bus | ✓ | planned | |
| Pan / stereo position | ✓ | planned | |
| Rename strips (labels) | ✓ | planned | |

## Full routing (Stage 3)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| 5 hardware input strips (H1–H5) | ✓ | **tested** | |
| 3 virtual input strips (V1–V3) | ✓ | **tested** | |
| A1–A5 hardware buses | ✓ | **tested** | |
| B1–B3 virtual buses | ✓ | **tested** | |
| Pick a device per hardware strip / A bus (live) | ✓ | **tested** | `set_device`, GUI drop-downs |
| Multiple simultaneous routes, no leakage | ✓ | **tested** | 3 tones at once, 0 leakage measured |
| Independent bus gain / mute | ✓ | **tested** | |
| Feedback-loop protection (own devices refused) | n/a | **tested** | |
| Device list updates live (plug/unplug) | ✓ | implemented | `devices` event every 0.5 s on change |
| Multiple devices with different clocks | ✓ | **tested** (60 s) | Xonar + Corsair + Radeon HDMI + QuadCast: 0 new xruns. A 1-hour run is still to do |
| Choose A1 master device / sample rate | ✓ | planned | PipeWire currently picks the clock master |
| Bus modes (mix-down, composite, up-mix...) | ✓ | planned | |

## Audio processing (Stage 4)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| Strip EQ: bass / mid / treble (±12 dB) | ✓ | **tested** | 10 kHz tone cut by 10.8 dB at treble -12 |
| Bus EQ: bass / mid / treble | ✓ (6-band parametric) | **tested** (unit) | Potato's 6-band parametric bus EQ: planned |
| Compressor (0–10 knob) | ✓ | **tested** | 4:1 at -20 dB measured within 1.2 dB |
| Noise gate (0–10 knob) | ✓ | **tested** | -60 dB hum gated to silence, -20 dB passes |
| Noise suppression (denoiser) | ✓ | **tested** | RNNoise, loaded only if installed: -37.6 dB on steady noise |
| Limiter on every bus (on by default, -1 dBFS) | ✓ | **tested** | Output can never exceed the ceiling; clips when switched off |
| Reverb (0–10 knob) | ✓ (FX send) | **tested** | Freeverb per strip (insert, not a shared send/return bus) |
| Delay / echo (0–10 knob) | ✓ (FX send) | **tested** | 300 ms, per strip (insert) |
| FX panel in the GUI | n/a | **tested** (screenshot) | Sliders reflect engine state; FX button lights when in use |
| Shared FX send/return buses, as in Potato | ✓ | planned | |
| Stereo effects / "Intellipan" | ✓ | planned | |
| Plugin inserts (LV2) | VST insert | planned | |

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
