# Changelog

## 0.8.3 (2026-11-29): apps stay on their strip
- **Fixed:** after the engine restarted (an update, "Restart audio engine", a crash), apps you had
  moved to "SpudMix V2/V3" (or recording from B1-B3) came back on the default device. PipeWire
  stored the choice by the device's serial number, which changes when the device is re-created.
  The engine now rewrites such choices to the device's **name**, so WirePlumber puts the app back by
  itself. Live test `tests/integration/app_placement_test.py` (fails without the fix, passes with it).

## 0.8.2 (2026-11-29): start when I log in
- **Settings → General → "Start when I log in":** open the SpudMix window at login (optionally
  minimised to the taskbar), and switch the audio engine's start-at-login on or off, with a warning
  that SpudMix sound stops after a restart if the engine is off. Uses the standard XDG autostart
  file (`~/.config/autostart/spudmix.desktop`) and `systemctl --user enable/disable`; no admin rights.
- New `spudmix --minimized` option.

## 0.8.1 (2026-11-29): logo and quieter updates
- **New logo** "Spud faders" (a golden potato with three mixer faders), chosen from three options;
  the window also sets it itself, so the taskbar shows it even if the menu entry is not matched.
- The window now reports the real version (it said 0.2.0).
- `install.sh` restarts the engine only if the engine changed (window-only updates no longer cut
  the sound), and tells KDE to reload icons so a new logo shows at once.

## 0.8.0 (2026-11-29): new look ("D")
- One VoiceMeeter-style row of colour-coded sections: **Mics & instruments** (H), **Apps** (V),
  **You hear** (A, blue) and **Apps hear** (B, purple), with plain-English hints.
- **Rename strips** (double-click the name, or ⋯ → Rename). The H1/A1 code stays as a coloured tag.
  Names are saved by the engine (session and profiles).
- **Hide strips** you don't use (⋯ → Hide; they keep working). Hardware strips without a device are
  hidden; **+ Add** in a section shows the next one.
- Inputs route with a **"Sends to" list by name** (dot in the colour of where it goes) instead of
  A1–B3 buttons; buttons say Mute / Solo / Effects.
- **Status bar** (sample rate, buffer delay, engine CPU), a colour legend and a **?** help panel.
- Meters are lined up with the dB scale.
- **Ear protection on every output:** the output limiter's **Max level** is now adjustable
  (-30 to 0 dB, default -1 dB) right in the output's Effects panel, so sudden loud sounds can be
  capped at a comfortable level. Saved in the session and profiles (`limiter_ceiling` on `set_bus`).
- Protocol: `label` and `hidden` on `set_strip` / `set_bus` and in `state`; `engine_info.audio`.

## 0.7.0 (2026-11-29): more filters
- **Mic (input strips):** new **Low cut** (24 dB/octave high-pass for rumble and hum),
  **De-esser** (dynamic treble cut that only acts on "sss" sounds) and an optional **mic limiter**
  (off by default, last in the chain). New chain order: low cut, denoise, gate, EQ, compressor,
  de-esser, delay, reverb, limiter.
- **Advanced settings** for every strip effect (threshold, ratio, attack, release, makeup,
  frequencies, echo time, room size, limiter ceiling). Changing one makes the effect "custom";
  "Auto" (or moving the knob of low cut / gate / comp / de-esser) returns to the knob's settings.
- **Output buses:** 6-band EQ (type, frequency, gain and width per band), replacing the 3-band EQ.
  Old `low`/`mid`/`high` settings, profiles and scripts still work (bands 1, 4 and 6).
- Protocol: `fx.lowcut`, `fx.deess`, strip `limiter`, `fx_adv`, `fx_params`, `fx_custom`,
  bus `eq` bands `"1"`–`"6"`, and effect limits in `state.capabilities`.
- Scripts: `Strip[H1].LowCut`, `.DeEss`, `.Limiter`, `Bus[A1].EQ.1` … `EQ.6`.
- CPU with every filter on, on all 8 inputs and 8 buses: 4.3 % of one core (denoise not included).

## 0.6.1 (2026-11-29): first hands-on fixes
- **Fixed: faders would not slide.** Every engine reply rebuilt all the strips, destroying the
  fader you were dragging. The FX panel also closed itself after each change, and a held "push"
  macro button could stay stuck on. Strips and macro buttons now stay in place and just update.
- **Fixed:** the fader's grab area was much narrower than its handle.
- **New:** a dB scale beside each fader and a live "level" number under each strip.
- **New:** GUI window tests (`tests/qml`): the real QML driven by simulated mouse drags against a
  fake engine. They fail on 0.6.0 and pass now.

## 0.6.0 (2026-11-28): Stage 6, final application
- Auto-saved session and named profiles; systemd user service with crash recovery;
  "Restart audio engine"; user-level install, uninstall and update scripts; menu entry and icon.

## 0.5.0: Stage 5, advanced features
- Macro buttons, VBAN audio in/out and VBAN-TEXT, MIDI with learn, token-protected remote API,
  Wayland global hotkeys, a crash-safe settings store and a VoiceMeeter-style script language.

## 0.4.0: Stage 4, audio processing
- Denoiser (RNNoise, optional), gate, 3-band EQ, compressor, delay and reverb per input; EQ and a
  default-on limiter per bus.

## 0.3.0: Stage 3, full routing
- VoiceMeeter Potato layout (8 inputs, 8 buses), live device selection, feedback protection.

## 0.2.0: Stage 2, mixer interface
- Qt 6 mixer window and private control socket.

## 0.1.0: Stage 1, audio foundation
- PipeWire engine, virtual devices, routing and automatic re-linking.
