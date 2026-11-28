# SpudMix control protocol (v1)

The engine listens on a **Unix socket**: `$XDG_RUNTIME_DIR/spudmix/control.sock`.

- Only your user can use it. The folder is mode 0700 and the socket is 0600. It is not reachable over the network.
- Each message is **one JSON object on one line** (ending in `\n`), in both directions.
- A line may be at most 64 KiB. At most 8 clients can connect at once.
- Any request may include `"id"`. The reply echoes it back.

The GUI uses this socket. MIDI, macro buttons and the remote API (Stage 5) will use
the same commands.

## Commands

| Request | Effect |
|---------|--------|
| `{"cmd":"get_state"}` | Reply: `{"ok":true,"state":{...}}` |
| `{"cmd":"set_strip","strip":"V1","gain_db":-6,"mute":false,"solo":true,"routes":{"A1":true,"B1":false}}` | Any subset of fields. `strip` is a name or a 0-based index |
| `{"cmd":"set_strip","strip":"H1","eq":{"low":3,"mid":0,"high":-2},"fx":{"denoise":5,"gate":3,"comp":4,"delay":0,"reverb":2}}` | Effects. EQ bands are -12 to +12 dB; effects are 0 (off) to 10 |
| `{"cmd":"set_bus","bus":"A1","gain_db":0,"mute":true,"eq":{"mid":-3},"limiter":true}` | Any subset of fields |
| `{"cmd":"subscribe","meters":true}` | Start (or `false` to stop) receiving meter events |
| `{"cmd":"list_devices"}` | Reply: `{"ok":true,"devices":{"inputs":[{"name","description"}],"outputs":[...]}}` |
| `{"cmd":"set_device","strip":"H1","device":"alsa_input..."}` | Connect a hardware strip to an input device (`""` = none) |
| `{"cmd":"set_device","bus":"A1","device":"alsa_output..."}` | Connect a hardware bus to an output device (`""` = none) |

- `gain_db` must be a number from **-60 to +12**. Booleans must be real `true`/`false`.
- **All fields are checked before anything is applied.** One bad field means nothing changes.
- `fx.denoise` is refused when `state.capabilities.denoise` is false (RNNoise not installed).
- `set_device` only works on hardware channels (H1–H5, A1–A5). The device must exist and be
  the right kind (input or output). SpudMix's own devices (`spudmix_*`) are refused,
  because routing SpudMix into itself would create a feedback loop.
- Errors look like `{"ok":false,"error":"gain_db must be between -60 and 12"}`. The connection stays open.

## Events (sent by the engine)

| Event | When |
|-------|------|
| `{"event":"state","state":{...}}` | To **every** client after any change, so all controllers stay in sync |
| `{"event":"meters","strips":[[L,R],...],"buses":[[L,R],...]}` | About 30 per second to subscribed clients. Peak dB since the last frame (-96 = silence) |
| `{"event":"devices","devices":{...}}` | To every client when a device is plugged in or removed (checked twice a second) |

A slow client skips meter frames rather than building a backlog. A client that stops
reading altogether (more than 1 MiB queued) is disconnected.

## State shape

```json
{"strips":[{"name":"H1","kind":"hardware","device":"alsa_input.usb-...","gain_db":-6.0,
             "mute":false,"solo":false,"routes":{"A1":false,"A2":false,"B1":true}}],
 "buses":[{"name":"A1","kind":"hardware","device":"alsa_output.usb-...","gain_db":0.0,"mute":false}]}
```

## Try it from a terminal

```bash
python3 -c 'import socket,os;s=socket.socket(socket.AF_UNIX);s.connect(os.environ["XDG_RUNTIME_DIR"]+"/spudmix/control.sock");s.sendall(b"{\"cmd\":\"get_state\"}\n");print(s.recv(65536).decode())'
```
