# SpudMix Development Plan

## Where we left off (2026-11-28)

- **Stages 1–3 done** and pushed to GitHub. Full Potato layout (H1–H5, V1–V3, A1–A5,
  B1–B3), devices chosen live from the GUI, unplug/replug recovery, 60 s
  multi-device stability run with no new xruns.
- All tests pass, also under AddressSanitizer/UBSan (`scripts/asan-check.sh`).
- **Known, not reproduced:** once, during a manual test, the engine reported exit code
  143 (killed by SIGTERM without clean shutdown). 8 attempts to reproduce it (same
  devices, same steps) all shut down cleanly. Watch for it.
- **Not yet done:** a person clicking through the GUI; a 1-hour multi-device run;
  device and routing choices are lost when the engine restarts (profiles = Stage 6).
- **Next action:** Stage 4 (effects).
- **Decided:** MIT licence, public repo at github.com/ZuluBax/SpudMix (2026-11-28).

## Stages

Each stage ends with its acceptance checks passing and FEATURE_CHECKLIST.md updated.

### Stage 1 – Audio foundation (done)
1. ✅ Dev container, CMake build, out-of-tree build dir
2. ✅ Connect to PipeWire, list devices
3. ✅ Virtual input and output devices
4. ✅ Engine node + MixerCore (gain, mute, routing, meters, click-free ramps)
5. ✅ LinkManager with automatic re-linking
6. ✅ Unit tests + end-to-end passthrough test
7. ✅ Listening test: V1 → A1 on Xonar Speakers at -36 dBFS (signal confirmed at the sink)
8. ✅ Unplug/replug recovery (simulated device, `routing_test.py`)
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

### Stage 3 – Full routing (done)
1. ✅ Potato layout: H1–H5, V1–V3, A1–A5, B1–B3 (6 virtual devices)
2. ✅ Device per hardware strip / A bus, chosen live (`set_device`, GUI drop-downs)
3. ✅ Named, replaceable links; old wires removed when a device is changed
4. ✅ Feedback protection: SpudMix's own devices cannot be chosen
5. ✅ Bus meters work with no device attached
6. ✅ `routing_test.py`: independence, device switching, replug, disconnect
7. ✅ 60 s silent stability run across 4 real devices: 0 new xruns
8. ⬜ 1-hour stability run; choose clock master; bus modes (moved to backlog)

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
