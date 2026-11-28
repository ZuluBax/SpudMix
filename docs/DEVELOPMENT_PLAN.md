# SpudMix Development Plan

## Where we left off (2026-11-28)

- **Stage 1 prototype done and verified.** `spudmix-engine` creates "SpudMix V1"
  (virtual input) and "SpudMix B1" (virtual output), and mixes through one
  PipeWire engine node. Unit tests and the stereo end-to-end audio test pass.
- **Not yet done in Stage 1:** listening test on real speakers (A1), an unplug/replug
  device recovery test, and a latency measurement.
- **Next action:** finish those Stage 1 checks, then start Stage 2 (control socket + Qt GUI).
- **Decisions waiting on the owner:** SpudMix licence. Whether to go public on GitHub.

## Stages

Each stage ends with its acceptance checks passing and FEATURE_CHECKLIST.md updated.

### Stage 1 – Audio foundation (current)
1. ✅ Dev container, CMake build, out-of-tree build dir
2. ✅ Connect to PipeWire, list devices
3. ✅ Virtual input and output devices
4. ✅ Engine node + MixerCore (gain, mute, routing, meters, click-free ramps)
5. ✅ LinkManager with automatic re-linking
6. ✅ Unit tests + end-to-end passthrough test
7. ✅ Listening test: V1 → A1 on Xonar Speakers at -36 dBFS (signal confirmed at the sink)
8. ⬜ Unplug/replug a USB headset while running: links must come back
9. ⬜ Measure latency (`pw-top`) at quantum 256 and 1024; target no xruns at 256

**Acceptance:** audio in each ear arrives at the exact level and pitch. Nothing is left
behind after a crash. Desktop defaults are untouched. *(The first three are met.)*

### Stage 2 – Mixer interface
1. Control protocol: JSON lines over a Unix socket in `$XDG_RUNTIME_DIR` (mode 0600)
2. Engine reads commands (set gain, mute, solo, route) and publishes meters (~30/s)
3. Install Qt 6 (qt6-qtbase-devel, qt6-qtdeclarative-devel) in the dev container
4. QML window: strips with labels, faders, VU meters, mute/solo, A/B routing buttons
5. GUI closes → audio keeps running (verified)

**Acceptance:** every control in the GUI changes the audio, as checked by the automated test.
Meters move in real time with under 5% CPU use.

### Stage 3 – Full routing
Potato layout: H1–H5, V1–V3, A1–A5, B1–B3. Pick devices per strip and bus in the GUI.
Multi-device clock test with 3 USB devices for 1 hour with no xruns.

### Stage 4 – Audio processing
Own DSP in `src/effects/`: biquad EQ, compressor, gate, limiter, then denoiser
(RNNoise) and reverb/delay. Each effect gets unit tests with known signals (for example,
a 1 kHz tone through a 1 kHz notch filter must come out at least 30 dB quieter).

### Stage 5 – Advanced features
VBAN (after the licence check), macros, MIDI learn, remote API (off by default,
token-protected), global hotkeys through the Wayland portal, recorder.

### Stage 6 – Final application
Profiles, systemd user service, device recovery after sleep, packaging
(Flatpak and/or RPM/OCI-friendly), update path, full Bazzite test pass.

## Risks

| Risk | Impact | Mitigation |
|------|--------|-----------|
| Dropouts with many devices | High | One engine node, RT rules, test at quantum 256, rely on PipeWire resampling |
| WirePlumber moving our links or defaults | Medium | Own links (`object.linger=false`), low priority virtual devices, tests check defaults |
| Flatpak sandbox blocks engine | Medium | Engine as a user service first, Flatpak later |
| VBAN legal terms | Medium | Verify before implementing |
| Scope (Potato is a big product) | High | Stage gates and the feature checklist |
