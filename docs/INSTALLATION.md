# Installing and building SpudMix (developers)

SpudMix is not packaged yet. These steps build it from source on Bazzite or
another PipeWire-based Linux.

## 1. One-time: create the dev container

Bazzite's base system is read-only, so build tools go into a **distrobox**.
A distrobox is a container that shares your home folder and your audio.

```bash
distrobox create --name spudmix-dev --image registry.fedoraproject.org/fedora-toolbox:45 \
  --additional-packages "cmake ninja-build gcc-c++ pipewire-devel pipewire-utils pkgconf-pkg-config git"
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

The binary also runs directly on the Bazzite host, because it only needs `libpipewire`.

**Safety:** start with your system volume low the first time you use `--a1`.

## 4. End-to-end audio test

```bash
./tests/integration/passthrough_test.sh
```

This plays a test tone into "SpudMix V1" and records "SpudMix B1". It never plays
through your speakers.
