# SpudMix Development Plan

## Where we left off (2026-11-29)

- **Version 0.6.1 is installed on the owner's PC** (engine runs at login). Mic on H1, speakers
  on A1, headset on A2. The first hands-on try found that faders would not slide; fixed in 0.6.1
  with GUI window tests (`tests/qml`) that drive the real QML with the mouse.
- All six stages are done and pushed to GitHub.
- All automated tests pass: 9 test suites (incl. GUI window tests) and 6 end-to-end tests on real PipeWire,
  ALSA and sockets. Everything except the systemd test also passes under AddressSanitizer/UBSan.
- **Not verified yet (needs a person or a risky action):**
  1. The owner is now trying the GUI by hand; faders, mute, solo, routing, FX panel (gate, denoise, delay, reverb, EQ) and bus controls all confirmed working by hand on 2026-11-29. Still untried by hand: macros, Settings tabs (VBAN, remote, MIDI, hotkeys), profiles.
  2. KDE's hotkey dialog (needs a person to confirm).
  3. Recovery after a PipeWire restart or sleep/resume (not tested, to avoid cutting live audio).
  4. A 1-hour run with several devices (only 60 s so far).
- **Known, not reproduced:** a one-off engine exit code 143 during Stage 3 testing (8 retries clean).
- **0.8.0 (2026-11-29): new look "D"** (chosen by the owner from 4 mockups): colour-coded one-row
  console, rename/hide strips, named "Sends to" routing, status bar, ? help. Window tests pass.
  **Not yet tried by hand.** The README screenshot still shows the old look (needs a screenshot
  without the owner's device names).
- **0.7.0 (2026-11-29): more filters.** Mic: low cut, de-esser, mic limiter; advanced settings for
  every effect; output buses: 6-band EQ. Unit, window and live PipeWire tests pass; CPU 4.3 % of one
  core with everything on. **Not yet tried by hand by the owner.**
- **Known issue (found 2026-11-29):** when the engine restarts (an update, "Restart audio engine",
  a crash), apps the user had moved to V2/V3 come back on the default device (V1), because the
  virtual devices disappear for a moment. Fix idea: the engine remembers which app was on which
  strip and moves it back when the devices return.
- **Backlog:** recorder/player, auto level (AGC), 6-band mic EQ, voice changer, output loudness /
  stereo / headphone surround, effect presets, shared FX send/return buses, LV2 inserts,
  VBAN resampling, MIDI over VBAN, Flatpak, choosing the clock master device, bus modes.
- **Decided:** MIT licence, public repo at github.com/ZuluBax/SpudMix (2026-11-28). The VBAN base
  protocol is "free to use AS IS" (VB-Audio spec rev 13, licensing section).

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

### Stage 5 – Advanced features (done)
1. ✅ Script language shared by macros, MIDI, VBAN-TEXT (`src/api/Script.cpp`)
2. ✅ Settings store: crash-safe JSON files, 0600 (`src/configuration/`)
3. ✅ Macro buttons: push/toggle, up to 80, GUI bar + editor
4. ✅ VBAN: licence checked; packet codec (strict); lock-free rings; out/in streams; text commands
5. ✅ MIDI: ALSA sequencer client, hot-plug auto-connect, learn, mappings to scripts or macros
6. ✅ Remote API: TCP, token auth (3 strikes), blocked settings commands, peer broadcasts
7. ✅ Hotkeys: KDE GlobalShortcuts portal (needs a person to confirm KDE's dialog)
8. ✅ `stage5_test.py` end to end (network loopback, real ALSA, real sockets), all under ASan
9. ⬜ Backlog: recorder/player, VBAN resampling, MIDI over VBAN, LED feedback to controllers

### Stage 6 – Final application (done)
1. ✅ ProfileManager: auto-saved session + named profiles (validated on load)
2. ✅ systemd user service (Restart=always), `--service` flag, `restart_engine`, `engine_info`
3. ✅ `install.sh` / `uninstall.sh` / `update.sh` (user-level, no root), menu entry, icon
4. ✅ Crash recovery test via a transient unit (`service_test.sh`)
5. ✅ Bazzite check: host Qt 6.11.2 runs the GUI natively; SELinux enforcing is fine
6. ✅ GUI General tab: profiles, engine info, restart
7. ⬜ Person-in-the-loop checks listed under "Where we left off"

## Risks

| Risk | Impact | Mitigation |
|------|--------|-----------|
| Dropouts with many devices | High | One engine node, RT rules, test at quantum 256, rely on PipeWire resampling |
| WirePlumber moving our links or defaults | Medium | Own links (`object.linger=false`), low priority virtual devices, tests check defaults |
| Flatpak sandbox blocks engine | Medium | Engine as a user service first, Flatpak later |
| VBAN legal terms | Medium | Verify before implementing |
| Scope (Potato is a big product) | High | Stage gates and the feature checklist |
