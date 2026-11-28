# SpudMix Development Plan

## Where we left off (2026-11-28)

- **Stage 1 done** (except the unplug/replug and latency checks below).
- **Stage 2 first pass done:** private control socket, solo, and a Qt 6 mixer window with
  strips, faders, live meters, mute/solo and A1/B1 routing. All automated tests pass,
  including under AddressSanitizer (`scripts/asan-check.sh`).
- **Bugs found and fixed this session:** left channel wired into both inputs (port
  announce race); SIGTERM/Ctrl+C killed the engine without cleanup (signal setup
  order); GUI use-after-free on close (found with ASan).
- **Next actions:**
  1. Owner tries the GUI by hand: `scripts/run.sh` (faders, buttons, meters)
  2. Stage 1 leftovers: unplug/replug test, latency at quantum 256
  3. Stage 3: full Potato layout (H1–H5, V1–V3, A1–A5, B1–B3) and device pickers in the GUI
- **Decided:** MIT licence, public repo at github.com/ZuluBax/SpudMix (2026-11-28).

## Stages

Each stage ends with its acceptance checks passing and FEATURE_CHECKLIST.md updated.

### Stage 1 – Audio foundation (done apart from items 8–9)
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

### Stage 2 – Mixer interface (first pass done)
1. ✅ Control protocol: JSON lines over a Unix socket (docs/CONTROL_PROTOCOL.md)
2. ✅ Engine handles set gain/mute/solo/route and streams meters at 30/s
3. ✅ Qt 6.11 + nlohmann/json in the dev container
4. ✅ QML window: strips, faders, meters, mute/solo, routing buttons, reconnect
5. ✅ GUI closes → audio keeps running
6. ⬜ Hands-on check by the owner (faders and buttons have not yet been clicked by a person)
7. ⬜ Strip renaming, mono, pan; bus meter when the bus has no device (backlog)
8. ⬜ Desktop launcher (.desktop file) so SpudMix opens from the app menu

**Acceptance:** every control changes the audio (✅ for the protocol, measured on recordings).
Meters move in real time (✅). CPU use under 5% (✅ engine <1%, GUI ~1% of one core, measured 2026-11-28).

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
