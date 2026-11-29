# SpudMix Feature Checklist (VoiceMeeter Potato parity)

Status values: **planned** · **in development** · **implemented** · **tested**
("tested" means it has been verified on real hardware or a real PipeWire graph.)

Last updated: 2026-11-28 (Stage 6 complete, version 0.6.0)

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
| Gain faders (-60 to +12 dB) | ✓ | **tested** | Mouse-drag test in `tests/qml` and confirmed by hand by the owner (2026-11-29); dB scale + live level number. 0.6.0 faders did not slide (fixed in 0.6.1) |
| Live VU / peak meters | ✓ | **tested** | 30/s. Screenshot shows L/R levels during playback |
| Mute | ✓ | **tested** | Engine tests + confirmed by hand in the GUI (2026-11-29) |
| Solo | ✓ | **tested** | Engine tests + confirmed by hand in the GUI (2026-11-29) |
| Routing buttons per strip | ✓ | **tested** | Engine tests + confirmed by hand in the GUI (2026-11-29) |
| Rename strips and buses (saved) | ✓ | **tested** | 0.8. Unit + window tests (double-click, ⋯ menu); kept across restart and in profiles |
| Hide unused strips, "+ Add" | – | **tested** (window tests) | 0.8. Hardware strips with no device hidden by default |
| Colour-coded sections, named "Sends to" routing | n/a | **tested** (window tests, screenshot) | 0.8, look "D". Not yet tried by hand |
| Status bar (rate, delay, CPU) and ? help | ✓ (Potato shows rate/CPU) | **tested** (window test) | 0.8 |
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
| Bus EQ: 6-band parametric (type, freq, gain, Q per band) | ✓ | **tested** | 0.7. Live: band 4 -9 dB cuts 1 kHz by 7.8 dB; band 1 as low cut removes 40 Hz by 23 dB. Old 3-band settings map to bands 1/4/6 |
| Low cut (high-pass, 24 dB/oct) | ✓ (in EQ) | **tested** | 0.7. Live: 40 Hz rumble -41 dB, 1 kHz voice ±0.00 dB |
| De-esser | – | **tested** | 0.7. Live: 8 kHz "sss" -13.7 dB, 1 kHz voice ±0.00 dB; unit test: untouched when no sibilance |
| Mic limiter (per strip, optional) | – | **tested** | 0.7. Live: -2 dBFS limited to exactly -12.00 dBFS with a -12 dB ceiling |
| Advanced effect settings (custom / auto) | partial | **tested** | 0.7. Live: custom 20:1 compressor 22.5 dB harder than auto; GUI "Advanced" + "Auto" covered by window tests. Not yet tried by hand |
| Compressor (0–10 knob) | ✓ | **tested** | 4:1 at -20 dB measured within 1.2 dB. Advanced: threshold, ratio, attack, release, makeup |
| Noise gate (0–10 knob) | ✓ | **tested** | -60 dB hum gated to silence, -20 dB passes |
| Noise suppression (denoiser) | ✓ | **tested** | RNNoise, loaded only if installed: -37.6 dB on steady noise |
| Limiter on every bus (on by default, -1 dBFS) | ✓ | **tested** | Output can never exceed the ceiling; clips when switched off |
| Adjustable output max level (ear protection, -30 to 0 dB) | – | **tested** (unit + window) | 0.8. Unit: 0 dBFS capped at exactly -12 dB, changes apply mid-sound. Live PipeWire check still to do (needs the installed engine paused) |
| Reverb (0–10 knob) | ✓ (FX send) | **tested** | Freeverb per strip (insert, not a shared send/return bus) |
| Delay / echo (0–10 knob) | ✓ (FX send) | **tested** | 300 ms, per strip (insert) |
| FX panel in the GUI | n/a | **tested** (by hand 2026-11-29) | Sliders reflect engine state; FX button lights when in use |
| Shared FX send/return buses, as in Potato | ✓ | planned | |
| Stereo effects / "Intellipan" | ✓ | planned | |
| Plugin inserts (LV2) | VST insert | planned | |

## Advanced (Stage 5)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| VBAN audio out (up to 8 streams) | ✓ | **tested** | 16-bit PCM, 256-sample packets; loopback test at exact level |
| VBAN audio in (up to 8 streams, into any strip) | ✓ | **tested** | Jitter buffer 3×256; same sample rate only (no resampling yet) |
| VBAN-TEXT remote commands | ✓ | **tested** | Allowed sender IP required; 300 malformed packets survived |
| Macro buttons (up to 80, push or toggle) | ✓ | **tested** | Script language; saved in macros.json; GUI bar + editor |
| MIDI controller mapping + MIDI learn | ✓ | **tested** | ALSA sequencer; real CC messages via `aseqsend` |
| Remote control API | ✓ | **tested** | TCP + 128-bit token, off by default, token never readable remotely |
| Global hotkeys (Wayland portal) | ✓ | implemented | KDE GlobalShortcuts portal v2 present; binding needs a person to click KDE's dialog |
| Script language (VoiceMeeter-style) | ✓ | **tested** | `Strip[H1].Mute = toggle; Bus[A1].Gain += 3` |
| Recorder / player (cassette) | ✓ | planned (backlog) | |
| VBAN sample-rate conversion, MIDI over VBAN | ✓ | planned (backlog) | |

## Final application (Stage 6)

| Feature | Potato | Status | Notes |
|---------|--------|--------|-------|
| Auto-save and restore the whole setup | ✓ | **tested** | session.json every 2 s if changed, and at shutdown |
| Named profiles: save / load / delete | ✓ (XML) | **tested** | JSON; loading goes through validated commands |
| Start with the desktop session | ✓ | **tested** (transient unit) | systemd user service; `install.sh --autostart` |
| Apps stay on their strip across engine restarts | n/a | **tested** (live) | 0.8.3. Live test with a throwaway sink: fails without the fix, passes with it |
| "Start when I log in" setting (window, minimised, engine) | ✓ | **tested** (unit + window) | 0.8.2. XDG autostart file + `systemctl --user enable/disable`. A real login not tried yet |
| Restart if the engine crashes | n/a | **tested** | `kill -9` → back in ~1.5 s with settings intact |
| "Restart audio engine" button | ✓ | **tested** | Only when running as the service (`--service`) |
| Device recovery after unplug/replug | ✓ | **tested** | Since Stage 3 (`routing_test.py`) |
| Recovery after a PipeWire restart | ✓ | implemented, **not tested** | Engine exits on lost connection; systemd restarts it. Not tested, to avoid cutting the owner's live audio |
| Recovery after sleep / resume | ✓ | implemented, **not tested** | Relies on re-linking; needs a real suspend test |
| Installer (user-level, no root) | ✓ | **tested** (fake home) | `install.sh` / `uninstall.sh`; menu entry + icon |
| Updates | ✓ | implemented | `update.sh`: pull, build, test, install, restart |
| Bazzite compatibility | n/a | **tested** | Engine and GUI run natively on Bazzite 45 (host Qt 6.11.2); SELinux enforcing OK |
| Flatpak package | n/a | planned (backlog) | |
