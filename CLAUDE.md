# SpudMix: project instructions

Linux virtual audio mixer on PipeWire, aiming for VoiceMeeter Potato feature parity. Public repo (MIT): github.com/ZuluBax/SpudMix.

## Start here
Read `docs/DEVELOPMENT_PLAN.md` → "Where we left off", then `docs/FEATURE_CHECKLIST.md`.

## Commands
- Build + unit tests: `./scripts/build.sh` (runs inside the `spudmix-dev` distrobox automatically)
- GUI window tests: `tests/qml/run.sh` (also run by build.sh via ctest). Any `Repeater` over engine
  state must use the list's `.length` as model, or delegates get rebuilt mid-drag.
- End-to-end audio test: `./tests/integration/passthrough_test.sh`
- Run: `~/.cache/spudmix-build/spudmix-engine --help`

## Rules
- **Never build inside the project folder.** It is synced by Google Drive/rclone. Build dir is `~/.cache/spudmix-build`.
- **Never install packages on the Bazzite host.** Use the `spudmix-dev` distrobox.
- **RT thread rules** (`MixerCore::process`, `EngineNode::onProcess`): no allocation, locks, I/O or exceptions.
- Do not route to real speakers/headsets in automated tests. Ask the owner before any audible test, and start quiet.
- Tests must never change the desktop default sink/source (the integration test checks this).
- Keep `docs/FEATURE_CHECKLIST.md` statuses honest: "tested" only after a real-graph or hardware check.
- Verify PipeWire API details against `/usr/include/pipewire-0.3` in the container, not from memory.
