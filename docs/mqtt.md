# MQTT

The C3 connects to an MQTT broker and puts every topic under one prefix. The
prefix is `benq/halo` by default. You can change it in `halo-mqtt.yaml`
(`halo_mqtt: prefix:`) or in the web page ([Settings tab](web-ui.md#settings)).
Every client that talks to the bridge must use the same prefix.

Since mqtt-v2.0.0, `halo-mqtt.yaml` has no broker: MQTT stays off until you
save one in the page (**Settings → MQTT client**).

The rules below come from `mqtt/components/halo_mqtt/`,
`mqtt/components/halo_bridge/halo_bridge.cpp` and, for the mode,
`mqtt/components/halo_bridge/halo_mode.h`.

## Topics

All topics are relative to `<prefix>/`.

### Commands (you publish)

| Topic | Payload | Effect |
|---|---|---|
| `front/set` | `0` or `1` | Turns the front zone off or on. |
| `back/set` | `0` or `1` | Turns the back zone off or on. |
| `brightness/set` | `0` to `100` | `0` turns both zones off. `1` to `100` sets the brightness. If both zones are off, a positive value also turns the front on. |
| `temperature/set` | `2700` to `6500` | Sets the colour temperature in kelvin. Ignored when both zones are off. |
| `auto/set` | `0` or `1` | `1` puts the lamp in Auto with the zones lit now, like the remote's Auto button: the lamp then sets both levels itself. Ignored when both zones are off. `0` takes it out of Auto at the levels it shows. Any other command also ends Auto, as on the remote. (Added 2026-12-28.) |
| `mode/set` | `0` to `7` | The zones and Auto in one command (added 2026-12-31): see [one mode](#one-mode-modeset-modestate). |
| `pair` | `1` | Starts a 30-second pairing window (see [pairing](pairing.md)). Any other payload is ignored. |

- Publish commands **without retain**. A retained command is sent to the bridge
  again every time it reconnects to the broker, so an old command is applied
  again after every reboot. To delete one: `mosquitto_pub -t <topic> -r -n`.
- The bridge subscribes at QoS 0.
- There is no command for the remote's favourite button.
- A payload must contain only digits and dots, be at most 10 characters long
  and be a whole number in range. `50` and `50.0` are accepted. `50.5`, `50,0`,
  `-1`, `on` and `true` are ignored without any reply.
- The bridge also ignores a valid command, logging `Commande <topic> ignoree`
  on the C3's serial log, when:
  - the radio (S3) is offline;
  - no lamp is paired yet;
  - the bridge is still waiting for the S3's first state after a boot;
  - pairing is in progress;
  - it is a `temperature/set` or an `auto/set` = `1` and both zones are off.
- A `mode/set` is ignored in the same cases, except the last: with both zones
  off, `4` to `7` light the zones first.

### States (the bridge publishes)

| Topic | Payload |
|---|---|
| `front/state` | `1` on, `0` off, `-1` unknown |
| `back/state` | `1` on, `0` off, `-1` unknown |
| `brightness/state` | `1` to `100`; `0` when the lamp or both zones are off; `-1` unknown |
| `temperature/state` | `2700` to `6500`; `-1` unknown |
| `auto/state` | `1` in Auto, `0` not, `-1` unknown (added 2026-12-28) |
| `mode/state` | `0` to `7` except `4`, `-1` unknown (added 2026-12-31): see [one mode](#one-mode-modeset-modestate) |
| `radio` | `1` when the C3 and the S3 talk to each other, `0` otherwise |
| `radio/status` | A status text (see below) |
| `available` | `1` when connected; `0` when the C3 disconnects or restarts |
| `rssi` | The C3's Wi-Fi signal in dBm, for example `-61` |

- The eight topics from `front/state` to `mode/state` are retained, at QoS 1.
  The bridge checks them every 300 ms and publishes the ones that changed. It
  publishes all eight when it connects and after every command it receives, so
  a message does not always mean the value changed.
- `auto/state` is `1` only once the lamp has said it is in Auto, and `0` once it
  has said it isn't, or after a frame that ends Auto. After a frame that may
  have changed it, it stays `-1` until the lamp answers again.
- `available` is retained, at QoS 0. The broker publishes `0` as the last will
  if the C3 drops off. The C3 also publishes `0` itself before it restarts.
- `rssi` is retained, at QoS 0, sent when the C3 connects and then every 60 s.
- `radio` = `1` does not prove that the lamp is there: it only covers the wire
  between the C3 and the S3. If the lamp stops answering, `radio/status` says
  `lamp didn't answer`.

### What `-1` means

Every `/state` value is `-1` when the bridge does not know it:
- the radio is offline;
- no lamp is paired;
- the bridge has not received the S3's first state since it started;
- the lamp has not reported that value yet.

After a power cut, the S3 asks the lamp for its state. The values stay at
`-1` until the lamp answers, or until someone uses the remote.

After Auto (the remote's button or `auto/set` = `1`) or a favourite,
`brightness/state`, `temperature/state` and `auto/state` read `-1` for a few
seconds. After the remote's Auto, the remote reads the lamp about 3 s later.
After `auto/set` = `1` or a favourite, the S3 asks the lamp 5 s later. In Auto,
the levels are the ones the lamp last reported; it may change them on its own
afterwards.

### One mode (`mode/set`, `mode/state`)

Added 2026-12-31, for a controller that shows the lamp as one choice (a
Loxone lighting mood, a select) and keeps its own copy of it. With the
separate states, such a controller sees each step on the way: Auto takes 5 to
10 s to confirm, `auto/state` reads `-1` meanwhile, and the zones and Auto
arrive one by one. Each step it shows can go back out as a command.

The mode is one number: bit 0 the front, bit 1 the back, bit 2 Auto.

| Mode | The lamp |
|---|---|
| `0` | Off |
| `1` | Front only |
| `2` | Back only |
| `3` | Front and back |
| `4` | Command only: Auto with the zones lit now, or both if none is lit. The state then reads `5`, `6` or `7`. |
| `5` | Front only, in Auto |
| `6` | Back only, in Auto |
| `7` | Front and back, in Auto |

`mode/set` sets the zones and Auto in a single radio command, as `front`,
`back` and `auto` in one web request would.

`mode/state` follows the commands, and it does not show the steps on the way:
- **After a command** it reads what was asked once no command has come for
  2 s, without waiting for the lamp. It keeps that value until the lamp shows
  it, the remote changes the lamp, or 15 s go by. After 15 s, it reads what the
  lamp shows: for example the lamp didn't take Auto.
- **The remote** changes it at once.
- **Auto, before the lamp has said:** after the remote's Auto, or a remote
  button pressed in Auto, the zones change at once and the Auto bit stays as it
  was until the lamp answers.
- **`-1`** only when the bridge knows nothing (see [above](#what--1-means)).
  Unlike `auto/state`, it is never `-1` while Auto starts. After the C3
  starts, the bridge leaves the retained value as it is until it knows the
  mode, rather than publish `-1`.

A controller that keeps its own copy may send a state back as a command, late.
The bridge allows for that on `mode/set` only:
- A command equal to what the bridge is showing or bringing the lamp to
  changes nothing. In the page's log it reads "already so".
- A command asking for a value `mode/state` had in the last 4 s, but not now,
  may be the late echo of it. The bridge holds it until `mode/state` has stayed
  the same for 3 s. A controller that echoes an old value echoes the current
  one right after, and that drops the held command. Without one, the held
  command goes out. Any other command, or the remote, drops it too.
- `-1` counts as `0` there: a controller shows an unknown lamp as off. So a
  `0` that comes just after `mode/state` was `-1` is held too.

So you can link `mode/state` to the controller's choice and its choice to
`mode/set`. This holds for `mode/set` only: [never send another state
back](#never-send-a-state-back-to-set).

### Levels: what comes back

The lamp has 101 colour temperature steps and 179 brightness steps, so it
cannot take every value exactly. The C3 publishes a value that sends the lamp
back to the step it is on (`mqtt/components/halo_bridge/halo_levels.h`):

- **Colour temperature:** if the lamp is still on the step of the last
  temperature you sent, you get that value back exactly. Send `3400` and you
  read `3400`. Otherwise, for example after a change with the remote, you get
  the roundest value of the lamp's step: a multiple of 100 if the step contains
  one, otherwise a multiple of 50, otherwise a multiple of 10.
- **Brightness:** the percent whose step the lamp is on. The remote's dial
  moves in finer steps than 1 %. When the lamp is on a step that no percent
  maps to, you get the nearest percent.

### `radio/status` texts

| Text | Meaning |
|---|---|
| `waiting for the radio` | Just after boot, before the S3 answers. |
| `ready` | Ready, with a paired lamp. |
| `no lamp address: press Pair` | The radio works, but no lamp is paired yet. |
| `radio offline` | The S3 has not been heard for 3.5 s. |
| `radio firmware mismatch` | The S3 and the C3 run firmware with different link versions. |
| `lamp didn't answer` | The S3 gave up on a command: the lamp did not acknowledge it. |
| `pairing: turn the remote's dial now` | Pairing window open. |
| `paired: XXXXXXXX` | Pairing worked. `XXXXXXXX` is the lamp's address. |
| `pairing: no remote heard` | The window closed without hearing a remote. |
| `pairing: heard a remote, but too few changes` | A remote was heard, but not enough dial changes. |
| `pairing needs the radio online` | Pairing was asked while the radio was offline. |

`paired: XXXXXXXX` contains your lamp's address. Leave it out of logs and
screenshots that you publish.

## Never send a state back to `/set`

Do not write a rule that publishes to a `/set` topic because a `/state`
message arrived. Send commands only when someone actually does something: a
button, a slider, a schedule.

- Every command makes the bridge publish all six states again. A rule that
  reacts to "a state message arrived" sends a new command each time, and each
  command brings a new burst of states. The loop never stops, and each round
  is a radio transmission to the lamp.
- States lag a little behind the lamp (up to 300 ms, more over a busy network).
  A rule that copies a state back can send an old value after someone used the
  remote, and undo their change.
- A rule that turns `-1` into `0` switches the lamp off whenever the bridge
  restarts or the radio drops.

This happened during testing: an automation that published `front/set` = `0`
a few seconds after a `temperature/state` change turned the lamp off twice.
The states are built so that a value sent back does not move the lamp (see
above), but the loop and the race remain.

## Trying it with Mosquitto

```sh
# watch everything (Ctrl-C to stop)
mosquitto_sub -h 192.0.2.10 -u USER -P PASSWORD -t 'benq/halo/#' -v

# commands: never with -r
mosquitto_pub -h 192.0.2.10 -u USER -P PASSWORD -t benq/halo/front/set -m 1
mosquitto_pub -h 192.0.2.10 -u USER -P PASSWORD -t benq/halo/brightness/set -m 40
mosquitto_pub -h 192.0.2.10 -u USER -P PASSWORD -t benq/halo/temperature/set -m 5000
```

`192.0.2.10` stands for your broker's address.

## Loxone

This project was tested with plain MQTT clients and the web page. The Loxone
side was **not verified** with a Miniserver here, so this section describes a
pattern, not exact menu names. Check the documentation of whatever links your
Miniserver to MQTT (a gateway or plugin that maps MQTT topics to virtual inputs
and outputs).

- **From the bridge to Loxone:** map each `/state` topic to a virtual input.
  Treat `-1` as "unknown": show it as such, or keep the last value, and never
  act on it. Use `available` and `radio` to show whether the bridge works.
- **From Loxone to the bridge:** map buttons and sliders to the `/set` topics.
  Send whole numbers, without retain, and only on a user action. Never connect
  a virtual input that receives a state to an output that sends a command (see
  [above](#never-send-a-state-back-to-set)).
- **Brightness:** `0` turns both zones off. A positive value turns the front on
  if both zones were off.
- **Colour temperature:** send it after a zone is on. The bridge ignores it
  while both zones are off.
- **Auto:** `auto/set` = `1` once a zone is on; `auto/state` tells whether the
  lamp is in Auto. Any brightness, temperature or zone command ends Auto.
- **Prefix:** if you change it in the web page, change it in every topic on the
  Loxone side too. When the prefix changes, the bridge deletes the retained
  states under the old prefix and leaves `available` = `0` there, so stale
  values don't look live.
