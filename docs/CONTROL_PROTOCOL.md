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
| `{"cmd":"set_strip","strip":"H1","eq":{"low":3,"mid":0,"high":-2},"fx":{"lowcut":4,"denoise":5,"gate":3,"comp":4,"deess":3,"delay":0,"reverb":2},"limiter":true}` | Effects. EQ bands are -12 to +12 dB; effect knobs are 0 (off) to 10; `limiter` is the mic limiter (off by default) |
| `{"cmd":"set_strip","strip":"H1","fx_adv":{"comp":{"threshold":-20,"ratio":4},"gate":null}}` | Advanced settings (0.7). Changing one makes that effect custom; `null` = back to automatic. Limits are in `state.capabilities.fx_params` |
| `{"cmd":"set_bus","bus":"A1","gain_db":0,"mute":true,"eq":{"4":{"gain":-3,"freq":1000,"q":1.4,"type":"peak"}},"limiter":true}` | Any subset of fields. Bus EQ has 6 bands, `"1"`–`"6"` |
| `{"cmd":"subscribe","meters":true}` | Start (or `false` to stop) receiving meter events |
| `{"cmd":"list_devices"}` | Reply: `{"ok":true,"devices":{"inputs":[{"name","description"}],"outputs":[...]}}` |
| `{"cmd":"set_device","strip":"H1","device":"alsa_input..."}` | Connect a hardware strip to an input device (`""` = none) |
| `{"cmd":"set_device","bus":"A1","device":"alsa_output..."}` | Connect a hardware bus to an output device (`""` = none) |

- `gain_db` must be a number from **-60 to +12**. Booleans must be real `true`/`false`.
- **All fields are checked before anything is applied.** One bad field means nothing changes.
- `fx.denoise` is refused when `state.capabilities.denoise` is false (RNNoise not installed).
- **Names and hiding (0.8).** `set_strip` / `set_bus` accept `"label":"Mic"` (text, trimmed, at most
  32 bytes, no control characters; `""` = no name) and `"hidden":true|false` (the GUI hides it; audio
  is unaffected). Both appear in `state` and are saved in the session and profiles. The code (`name`,
  e.g. `H1`) never changes and is what scripts use.
- **Output max level (0.8).** `set_bus` accepts `"limiter_ceiling": -12` (-30 to 0 dB, default -1):
  while the bus limiter is on, nothing on that output gets louder than this. In `state` as
  `limiter_ceiling`; range in `state.capabilities.bus_ceiling`.
- **`engine_info`** also returns `audio`: `{"rate":48000,"quantum":1024,"latency_ms":21.3,"cpu_percent":0.8}`
  (CPU is the engine's own use since the previous call, in percent of one core).
- **Strip effects (0.7).** In `state`, each strip has `fx` (knobs), `limiter`, `fx_params` (the
  settings in use, e.g. `fx_params.comp.ratio`) and `fx_custom` (effects with custom settings).
  Advanced settings and their ranges:

  | Effect | Settings |
  |--------|----------|
  | `lowcut` | `freq` 20–400 Hz |
  | `gate` | `threshold` -90–0 dB, `release` 10–1000 ms |
  | `comp` | `threshold` -60–0 dB, `ratio` 1–20, `attack` 0.1–200 ms, `release` 10–2000 ms, `makeup` 0–24 dB |
  | `deess` | `freq` 2000–12000 Hz, `threshold` -60–0 dB |
  | `delay` | `time` 20–500 ms, `feedback` 0–90 % |
  | `reverb` | `size` 0–100 %, `damping` 0–100 % |
  | `limiter` | `ceiling` -20–0 dB |

  Moving the knob of `lowcut`, `gate`, `comp` or `deess` returns it to automatic. For `delay` and
  `reverb` the knob is only the mix level, so their custom settings stay. A request may set
  knobs and `fx_adv` together; knobs are applied first.
- **Bus EQ (0.7).** Each band: `type` (`peak`, `low_shelf`, `high_shelf`, `low_cut`, `high_cut`),
  `freq` 20–20000 Hz, `gain` -12–12 dB, `q` 0.3–10. Defaults: 80 Hz low shelf, 200, 500, 1200 and
  3000 Hz bells, 8 kHz high shelf, all at 0 dB. The old names still work: `low` = band 1 gain,
  `mid` = band 4, `high` = band 6.
- `set_device` only works on hardware channels (H1–H5, A1–A5). The device must exist and be
  the right kind (input or output). SpudMix's own devices (`spudmix_*`) are refused,
  because routing SpudMix into itself would create a feedback loop.
- Errors look like `{"ok":false,"error":"gain_db must be between -60 and 12"}`. The connection stays open.

## Macros, VBAN, MIDI and remote (Stage 5)

| Request | Effect |
|---------|--------|
| `{"cmd":"list_macros"}` | Reply: `macros` list (`id`, `label`, `mode`, `on`, `off`, `active`) |
| `{"cmd":"save_macro","macro":{"label":"Mute mic","mode":"toggle","on":"Strip[H1].Mute = 1","off":"Strip[H1].Mute = 0"}}` | Create (no `id`) or update (with `id`). Scripts are checked before saving |
| `{"cmd":"trigger_macro","id":"m1","pressed":true}` | Press (`true`) / release (`false`) |
| `{"cmd":"delete_macro","id":"m1"}` | |
| `{"cmd":"get_vban"}` / `{"cmd":"set_vban","config":{...}}` | VBAN settings + live status. See below |
| `{"cmd":"get_midi"}` | Mappings, last event, whether MIDI is available |
| `{"cmd":"midi_learn","script":"Strip[H1].Gain = @midi"}` or `{"cmd":"midi_learn","macro":"m1"}` | The next control you move/press is mapped |
| `{"cmd":"midi_learn_cancel"}` / `{"cmd":"delete_midi_mapping","id":"k1"}` | |
| `{"cmd":"get_remote"}` / `{"cmd":"set_remote","enabled":true,"bind":"0.0.0.0","port":7980,"new_token":true}` | Local socket only |

VBAN config: `{"port":6980,"outputs":[{"bus":"B1","host":"192.0.2.10","port":6980,"stream":"Stream1"}],
"inputs":[{"strip":"V3","stream":"Phone","from":""}],"text":{"enabled":true,"stream":"Command1","from":"192.0.2.10"}}`

### Script language

`Strip[0].Gain = -6; Strip[H1].Mute = toggle; Strip[V1].B1 = 1; Bus[A1].Gain += 3; Strip[H1].EQ.Low = 4;
Strip[H1].Comp = 5; Bus[B1].Limiter = 0`. Use `;` or new lines between statements, and indexes from 0 or names.
`@midi` (MIDI mappings only) is the control's position scaled to the property's range.

Properties: strips have `Gain`, `Mute`, `Solo`, `A1`…`B3`, `EQ.Low/Mid/High`, the knobs `LowCut`,
`Denoise`, `Gate`, `Comp`, `DeEss`, `Delay`, `Reverb` (0–10) and `Limiter` (on/off). Buses have
`Gain`, `Mute`, `Limiter` and `EQ.1`…`EQ.6` (band gain; `EQ.Low/Mid/High` still mean bands 1/4/6).
Advanced settings are not scriptable yet; use `fx_adv` on the socket.

### Remote API (TCP)

When enabled, connect with TCP and send `{"cmd":"auth","token":"<token>"}` first. Everything else is the
same protocol. `get_remote`/`set_remote` are refused remotely, so the token can't be read over the network.
3 wrong tokens close the connection. The traffic is not encrypted, so use it only on trusted networks.

## Events (sent by the engine)

| Event | When |
|-------|------|
| `{"event":"state","state":{...}}` | To **every** client after any change, so all controllers stay in sync |
| `{"event":"meters","strips":[[L,R],...],"buses":[[L,R],...]}` | About 30 per second to subscribed clients. Peak dB since the last frame (-96 = silence) |
| `{"event":"devices","devices":{...}}` | To every client when a device is plugged in or removed (checked twice a second) |
| `{"event":"macros","macros":[...]}` | After macros change or are triggered |
| `{"event":"vban","config":{...}}` / `{"event":"midi",...}` | After VBAN or MIDI settings change |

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
