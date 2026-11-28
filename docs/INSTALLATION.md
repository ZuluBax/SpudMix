# Installing and building SpudMix (developers)

SpudMix is not packaged yet. These steps build it from source on Bazzite or
another PipeWire-based Linux.

## 1. One-time: create the dev container

Bazzite's base system is read-only, so build tools go into a **distrobox**.
A distrobox is a container that shares your home folder and your audio.

```bash
distrobox create --name spudmix-dev --image registry.fedoraproject.org/fedora-toolbox:45 \
  --additional-packages "cmake ninja-build gcc-c++ pipewire-devel pipewire-utils pkgconf-pkg-config git \
  qt6-qtbase-devel qt6-qtdeclarative-devel json-devel rnnoise-devel alsa-lib-devel alsa-utils"
```

To remove it later: `distrobox rm spudmix-dev`.

## 2. Build and run unit tests

From the project folder, on the host or inside the container:

```bash
./scripts/build.sh
```

Build output goes to `~/.cache/spudmix-build`. It is kept out of the
Google Drive-synced project folder on purpose.

## 3. Run

```bash
~/.cache/spudmix-build/spudmix-engine --list            # see device names
~/.cache/spudmix-build/spudmix-engine                   # virtual V1 -> B1 only
~/.cache/spudmix-build/spudmix-engine --a1 <output-node-name> --hw-in <input-node-name>
```

The engine also runs directly on the Bazzite host, because it only needs `libpipewire`.
The mixer window (`spudmix`) uses the container's Qt 6, so run it through the container:

```bash
./scripts/run.sh            # starts the engine if needed, then opens the window
```

**Safety:** start with your system volume low the first time you use `--a1`.

### Optional: the denoiser

The denoiser uses the RNNoise library, which SpudMix loads only if it's installed.
On Bazzite, the host does not include it. You have two choices:

- run the engine inside the container, where `rnnoise-devel` is installed:
  `distrobox enter spudmix-dev -- ~/.cache/spudmix-build/spudmix-engine`
- or add it to the host with `rpm-ostree install rnnoise` (needs a reboot).

Without it, everything else works, and the Denoise slider is shown as unavailable.

## 4. End-to-end audio test

```bash
./tests/integration/passthrough_test.sh
```

This plays a test tone into "SpudMix V1" and records "SpudMix B1". It never plays
through your speakers. Also:

```bash
python3 -I tests/integration/control_test.py   # control socket + audio follows commands
python3 -I tests/integration/routing_test.py   # 8x8 routing, device switching, replug (uses temporary test devices)
python3 -I tests/integration/effects_test.py   # EQ, limiter, gate, reverb, denoiser on real audio
python3 -I tests/integration/stage5_test.py    # macros, VBAN loopback, VBAN-TEXT, MIDI, remote API
./scripts/asan-check.sh                        # all tests with AddressSanitizer (needs libasan in the container)
```
