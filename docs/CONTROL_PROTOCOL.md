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
| `{"cmd":"set_bus","bus":"A1","gain_db":0,"mute":true}` | Any subset of fields |
| `{"cmd":"subscribe","meters":true}` | Start (or `false` to stop) receiving meter events |

- `gain_db` must be a number from **-60 to +12**. Booleans must be real `true`/`false`.
- **All fields are checked before anything is applied.** One bad field means nothing changes.
- Errors look like `{"ok":false,"error":"gain_db must be between -60 and 12"}`. The connection stays open.

## Events (sent by the engine)

| Event | When |
|-------|------|
| `{"event":"state","state":{...}}` | To **every** client after any change, so all controllers stay in sync |
| `{"event":"meters","strips":[[L,R],...],"buses":[[L,R],...]}` | About 30 per second to subscribed clients. Peak dB since the last frame (-96 = silence) |

A slow client skips meter frames rather than building a backlog. A client that stops
reading altogether (more than 1 MiB queued) is disconnected.

## State shape

```json
{"strips":[{"name":"V1","gain_db":-6.0,"mute":false,"solo":false,"routes":{"A1":true,"B1":true}}],
 "buses":[{"name":"A1","gain_db":0.0,"mute":false}]}
```

## Try it from a terminal

```bash
python3 -c 'import socket,os;s=socket.socket(socket.AF_UNIX);s.connect(os.environ["XDG_RUNTIME_DIR"]+"/spudmix/control.sock");s.sendall(b"{\"cmd\":\"get_state\"}\n");print(s.recv(65536).decode())'
```
