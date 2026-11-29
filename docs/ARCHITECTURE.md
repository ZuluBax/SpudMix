# SpudMix Architecture

SpudMix is a Linux virtual audio mixer, built to match **VB-Audio VoiceMeeter Potato**
(8 input strips, 8 buses, effects, network audio, macros, MIDI and a remote API) on
PipeWire-based desktops, with Bazzite as the first target.

## 1. Big picture

```
 ┌──────────────── user session ────────────────────────────────────────────────┐
 │                                                                              │
 │  Apps (Spotify, games, browser)          Apps that record (Discord, OBS)     │
 │        │ play into                              ▲ record from                │
 │        ▼                                        │                            │
 │  "SpudMix V1..V3"  (virtual inputs)      "SpudMix B1..B3" (virtual outputs)  │
 │        │ monitor ports                          ▲                            │
 │        ▼                                        │                            │
 │  ┌──────────────── spudmix-engine (one process) ────────────────────────┐    │
 │  │  EngineNode: ONE PipeWire filter node, all strips in, all buses out  │    │
 │  │     strips H1..H5, V1..V3 ──► MixerCore (RT) ──► buses A1..A5, B1..B3│    │
 │  │  GraphRegistry (watches devices)   LinkManager (keeps wires in place)│    │
 │  │  Control API (Stage 2+): JSON over a local socket                    │    │
 │  └──────────────────────────────────────────────────────────────────────┘    │
 │        ▲ hardware mics                          │ hardware speakers/headsets │
 │        │                                        ▼                            │
 │   ALSA devices via PipeWire                 ALSA devices via PipeWire        │
 │                                                                              │
 │  spudmix (Qt 6 / QML GUI, Stage 2+): separate process, talks to the engine   │
 └──────────────────────────────────────────────────────────────────────────────┘
```

## 2. Key decisions (with trade-offs)

| # | Decision | Why | Trade-off |
|---|----------|-----|-----------|
| D1 | **Talk to PipeWire directly with libpipewire** (C API from C++20) | It is the audio server on Bazzite; gives real-time callbacks, virtual devices and links in one API | Low-level C API, so we wrap it in small RAII classes |
| D2 | **One engine node with many ports**, all mixing in one callback | Every bus is sample-aligned and there is no extra latency between strips and buses. Matches VoiceMeeter's design | The engine must never block; all DSP is our own code in the RT thread |
| D3 | **Virtual devices are PipeWire `null-audio-sink` nodes**, owned by the engine connection (`object.linger=false`) | They appear as normal devices in every app. If the engine crashes, PipeWire removes them, so nothing is left behind (verified with `kill -9`) | Devices disappear while the engine is stopped. That is intended |
| D4 | **SpudMix creates its own links** (LinkManager) instead of relying on WirePlumber auto-routing | WirePlumber routes ordinary app streams, not a multi-port mixer. We need exact, repeatable wiring | We must handle devices coming and going ourselves. `reconcile()` does this |
| D5 | **Engine and GUI are separate processes** | Closing or crashing the GUI never interrupts audio. The engine can run headless at login. Remote API, MIDI and macros reuse the same control channel | Needs a small IPC protocol (Stage 2) |
| D6 | **Mixing core (`MixerCore`) has no PipeWire dependency** | Unit-testable with plain buffers, and reusable if a backend changes | One extra layer (`EngineNode`) copies pointers in and out |
| D7 | **Lock-free atomics for parameters and meters** | The RT thread must never wait on a lock, or audio drops out | Parameters are per-value atomic, not one atomic "scene"; a scene change may apply over 1–2 blocks (inaudible because of ramps) |
| D8 | **All gain changes ramp across one block** | Prevents clicks and zipper noise on faders and mutes | Gain changes take one quantum (about 21 ms at 1024/48k) |
| D9 | **Build in a distrobox; output in `~/.cache/spudmix-build`** | Bazzite is immutable, and the source tree is in a Google Drive-synced folder | Developers need the `spudmix-dev` container (see INSTALLATION.md) |
| D10 | **Default layout matches Potato: 5 HW + 3 virtual strips, A1–A5 + B1–B3** | That is the product goal. Counts are configurable (max 16 + 16) | Stage 1 prototype uses 2 strips / 2 buses only |

## 3. Components

| Folder | Component | Stage | Responsibility |
|--------|-----------|-------|----------------|
| `src/audio/` | `MixerCore` | 1 ✅ | RT mixing: per-strip gain/mute, routing bitmask, bus gain/mute, peak meters |
| `src/audio/` | `EngineNode` | 1 ✅ | The PipeWire filter node; hands port buffers to `MixerCore` |
| `src/devices/` | `GraphRegistry` | 1 ✅ | Live copy of PipeWire nodes, ports and links |
| `src/routing/` | `VirtualDevice` | 1 ✅ | Creates virtual inputs (Audio/Sink) and outputs (Audio/Source/Virtual) |
| `src/routing/` | `LinkManager` | 1 ✅ | Named desired wires; re-created when devices reappear, torn down when replaced |
| `src/routing/` | `EngineRouting` | 3 ✅ | `DeviceRouter` implementation: lists devices, wires H strips / A buses to chosen devices |
| `src/effects/` | `Dsp.hpp`, `ChannelFx`, `Denoiser` | 4 ✅ | Biquad EQ, low cut, de-esser, gate, compressor, limiter, delay, Freeverb; RNNoise denoiser via dlopen; strip chain (knob → settings mapping on the control thread, RT only reads finished settings) and bus chain (6-band EQ, limiter) |
| `src/network/` | `VbanManager`, `VbanPacket`, `SpscRing` | 5 ✅ | VBAN out/in via lock-free rings + sender thread; strict packet codec; VBAN-TEXT |
| `src/midi/` | `MidiManager` | 5 ✅ | ALSA sequencer client, hot-plug auto-connect, learn, mappings |
| `src/macros/` | `MacroManager` | 5 ✅ | Push/toggle macro buttons running scripts |
| `src/api/` | `Script`, `RemoteApi` | 5 ✅ | Shared command language; token-protected TCP control server |
| `src/gui/` | `Hotkeys` | 5 ✅ | Wayland global shortcuts via the desktop portal |
| `src/api/` | `CommandHandler` | 2 ✅ | Validates and applies control commands (no sockets, unit-tested) |
| `src/api/` | `ControlServer` | 2 ✅ | Private Unix socket on the main loop; single-instance lock; meter streaming |
| `src/configuration/` | `SettingsStore` | 5 ✅ / 6 | Crash-safe JSON files in `~/.config/spudmix/` (0600); profiles in Stage 6 |
| `src/gui/` | Qt 6 / QML app | 2 ✅ | `EngineClient` (socket, auto-reconnect) + QML strips, faders, meters, buttons |

## 4. Real-time rules (must never be broken)

Inside `EngineNode::onProcess` / `MixerCore::process`:

- no memory allocation, no locks, no file/network/console I/O, no exceptions;
- only atomics with `memory_order_relaxed` for parameters and meters;
- all buffers and pointer arrays are allocated before the node connects.

## 5. Clocking and multiple devices

Each hardware device has its own clock. PipeWire picks one driver per graph and
adaptively resamples follower devices. This is what VoiceMeeter does by hand on
Windows. SpudMix relies on PipeWire for it. Stage 3 will test A1–A3 on three
different USB devices at once for drift and dropouts (xruns).

## 6. Bazzite / immutable OS constraints

- No `dnf install` on the host. Build tools live in the `spudmix-dev` distrobox.
- The engine binary only needs `libpipewire-0.3`, which is in the base image.
- Packaging (Stage 6): the engine runs as a **systemd user service**, so it needs no
  root access. Flatpak for the GUI is possible. The engine inside a Flatpak would need
  `--filesystem=xdg-run/pipewire-0`. This still needs testing.
- Wayland: global hotkeys must use the **xdg-desktop-portal GlobalShortcuts** portal,
  which KDE supports. Apps cannot grab keys directly on Wayland.

## 7. Security notes

- The local control socket is created in `$XDG_RUNTIME_DIR/spudmix/` (folder 0700,
  socket 0600 via umask, so there is no permission race). Only the same user can control the mixer.
  It limits line length (64 KiB), clients (8) and queued output (1 MiB).
- Any network feature (VBAN, remote API) is **off by default**. It must bind to a chosen
  interface, and the remote API must require a token. VBAN has no encryption, so
  the docs will say to use it only on trusted LANs.
- All input from sockets, MIDI and network packets is validated before use.

## 8. Control flow (Stage 2)

GUI fader → `EngineClient` → JSON line → `ControlServer` → `CommandHandler` →
`MixerCore` atomics → next audio block (ramped). The engine then broadcasts the new
state to every client. **The GUI only shows what the engine reports**: buttons do not
flip themselves, so the screen can never disagree with the audio.

Meters: the engine reads peaks 30 times a second (the only reader), sends them to
subscribed clients and keeps a slower summary for the console.

## 9. Open items to verify

- VBAN licensing terms (VB-Audio publishes the specification; we must confirm the
  terms before shipping a compatible implementation).
- ~~SpudMix licence~~: decided, MIT (2026-11-28).
- Engine-in-Flatpak behaviour on Bazzite.
