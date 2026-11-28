# SpudMix

A virtual audio mixer for Linux (PipeWire), aiming for full feature parity with
VB-Audio VoiceMeeter Potato: 8 input strips, 8 buses, effects, network audio,
macros, MIDI and remote control. The first target is Bazzite.

> **Status: Stage 1 prototype.** A working command-line audio engine. There is no GUI yet.
> See [docs/DEVELOPMENT_PLAN.md](docs/DEVELOPMENT_PLAN.md) → "Where we left off".

## What works today

- Lists your audio devices.
- Creates **SpudMix V1** (send app audio into it) and **SpudMix B1** (use it as a
  microphone in Discord, OBS and similar apps).
- Mixes V1 and an optional hardware mic (H1) into bus B1, and V1 into an optional
  hardware output (A1), with live level meters in the terminal.
- Re-connects automatically when a device appears. Cleans up fully on exit or crash.

## Quick start

```bash
./scripts/build.sh                                    # build + unit tests (needs spudmix-dev distrobox)
~/.cache/spudmix-build/spudmix-engine --list
~/.cache/spudmix-build/spudmix-engine --hw-in <mic-node-name>
./tests/integration/passthrough_test.sh               # real audio check, silent on speakers
```

Full setup: [docs/INSTALLATION.md](docs/INSTALLATION.md)

## Documentation

- [Architecture](docs/ARCHITECTURE.md): how it works and why
- [Feature checklist](docs/FEATURE_CHECKLIST.md): every Potato feature and its status
- [Development plan](docs/DEVELOPMENT_PLAN.md): stages, next steps and risks

## Tech

C++20 · libpipewire 1.6 · CMake + Ninja · Qt 6/QML (from Stage 2) · JSON config
