# Changelog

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
