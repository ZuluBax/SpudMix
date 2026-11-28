# SpudMix Development Plan

## Where we left off (2026-11-28)

- **Stages 1–4 done** and pushed to GitHub.
- Stage 4: per-strip denoiser (RNNoise, optional), gate, 3-band EQ, compressor,
  delay and reverb; per-bus EQ and a limiter that is on by default. Worst case
  (every effect on, all 8 strips): 8% of one CPU core, 0 xruns.
- All tests pass, also under AddressSanitizer/UBSan (`scripts/asan-check.sh`).
- **Known, not reproduced:** a one-off engine exit code 143 during Stage 3 testing (8 retries clean).
- **Not yet done:** a person clicking through the GUI; a 1-hour multi-device run;
  settings are lost when the engine restarts (profiles = Stage 6).
- **Next action:** Stage 5 (VBAN, macro buttons, MIDI, remote API, hotkeys).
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

### Stage 4 – Audio processing (done)
1. ✅ DSP blocks (`src/effects/Dsp.hpp`): RBJ biquads, gate, compressor, limiter, delay, Freeverb
2. ✅ Denoiser via RNNoise, loaded with dlopen (optional; reported in `capabilities`)
3. ✅ Strip chain: denoise → gate → EQ → comp → delay → reverb (pre-fader)
4. ✅ Bus chain: EQ → fader → limiter (on by default, -1 dBFS)
5. ✅ Protocol: `eq`, `fx`, `limiter`; GUI FX panel
6. ✅ Unit tests with known signals + `effects_test.py` on real audio
7. ✅ Denormals flushed to zero in the RT thread; worst-case CPU 8% of one core
8. ⬜ Potato extras moved to backlog: 6-band parametric bus EQ, shared FX send/return buses, LV2 inserts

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
