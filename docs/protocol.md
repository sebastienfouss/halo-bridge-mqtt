# Protocol notes

How the pieces talk to each other, what the remote does on the air, and why
the fix in this repository sends frames the way it does.

Radio examples below are **payloads only** (the two bytes after the control
field). Frames are never shown with an address or a CRC.

## Architecture

```mermaid
flowchart LR
  M[MQTT client: Loxone, Node-RED, a script…] <-->|MQTT, TCP 1883 by default| B[MQTT broker]
  B <--> C3[ESP32-C3<br>ESPHome]
  N[Browser] <-->|HTTP, port 80| C3
  C3 <-->|UART 115200| S3[ESP32-S3<br>ESP-IDF]
  S3 <-->|2405 MHz| H[ScreenBar Halo]
  R[Remote] --> H
```

- The C3 runs ESPHome with `mqtt/halo-mqtt.yaml`: MQTT client, web page,
  and the serial link to the S3 (UART TX GPIO8, RX GPIO7, 115200 baud).
- The S3 runs the ESP-IDF firmware in `s3/`: UART1, TX GPIO1, RX GPIO2
  (Kconfig defaults, `s3/main/Kconfig.projbuild`), 115200 baud fixed in
  `s3/components/bridge/src/bridge.c`. Its radio plays and captures the lamp's
  2405 MHz signal through the Wi-Fi radio (`s3/components/phy_s3`).
- The remote talks to the lamp directly. The S3 hears it too, so changes made
  with the remote reach the C3.

## C3 ⇄ S3 serial link

Defined in `lib/wire/include/halo_wire.h`, shared by both boards (the C3 keeps
a copy in `mqtt/components/halo_bridge/`).

```text
frame:  framing 1 | type 1 | seq 1 | len 1 | payload (up to 24) | CRC-16 CCITT 2
wire:   COBS(frame) 0x00
```

COBS means `0x00` only ever ends a frame, so the reader resynchronises at the
next zero after any error.

| Type | Direction | Meaning |
|---|---|---|
| `0x01` HELLO_REQ | C3 → S3 | Ask for HELLO and a STATE (answered with ACK, or ACK BUSY: ask again) |
| `0x02` CONFIG | C3 → S3 | Lamp address, gain, retry gain, max attempts, listen |
| `0x03` SET | C3 → S3 | What the lamp should look like; latest wins |
| `0x04` PAIR | C3 → S3 | Report every remote command heard, any address, for n seconds |
| `0x81` HELLO | S3 → C3 | At boot and on request: wire version, firmware, reset reason, address |
| `0x82` ACK | S3 → C3 | Answer to each C3 message: OK, unknown type, bad length, busy |
| `0x83` STATE | S3 → C3 | Whenever what the S3 knows about the lamp changes |
| `0x84` HEARD | S3 → C3 | While pairing: a remote command heard |
| `0x85` HEARTBEAT | S3 → C3 | Every second: uptime, frame counters, listener health |

A STATE carries an event (SYNC, DONE, FAILED, REMOTE, CANCELLED) and what is
known about the lamp, field by field (lights, brightness, temperature, each
known or not). Since 2026-12-28 it also carries Auto: bit `0x10` of its lights
byte says Auto is known, bit `0x20` that the lamp is in Auto. Auto counts as
known only once the lamp has said so, and only until something may have changed
it. In SET, bit `0x20` of the lights byte asks for Auto
(`lib/wire/src/halo_wire.c`). The wire version did not change. An older C3
ignores these bits. An older S3 never sets them, so Auto reads as unknown, and
it ignores the request. The C3 sends HELLO_REQ every 2 s until the radio is
online and has sent a STATE.

When the S3 learns the lamp's state by asking it (see below), it reports a
SYNC.

## The lamp's radio frames

ESB-style frames at 2405 MHz (`lib/lamp/include/halo_esb.h`):

```text
preamble 8 | address 32 | len 6 | pid 2 | no_ack 1 | payload 8*len | crc 16
```

A command has a 2-byte payload. The lamp answers with an ACK that has
`no_ack` set and either no payload or 2 data bytes. The PID (0 to 3) lets the
lamp drop a repeated frame.

### Command payloads: `[flags][value]`

From `lib/lamp/include/halo_payload.h` and `halo_lamp.h`:

| Flag | Bit | Meaning |
|---|---|---|
| POWER | `0x80` | Lamp on |
| FRONT | `0x40` | Front light lit while on |
| AUTO | `0x20` | Remote's auto button (value: press number) |
| STREAM | `0x10` | With FAVOURITE: sent while auto mode runs |
| FAVOURITE | `0x08` | Favourite button |
| BRIGHTNESS | `0x04` | The value is a brightness |
| TEMPERATURE | `0x02` | The value is a colour temperature |
| BACK | `0x01` | Back light lit while on |

- Brightness: raw `0x4C` to `0xFE` (76 to 254, 179 steps). The lamp ignores
  anything lower.
- Colour temperature: `0` (cold, 6500 K) to `100` (warm, 2700 K), linear in
  mired from 154 to 370: 101 steps.
- Every state frame is absolute: power, both lights and one setting. Off is a
  frame without POWER that keeps the lights, so the remote's power button
  brings the same ones back.
- Examples: `C4D5` is on, front, brightness `0xD5`; `C215` is on, front,
  temperature 21 (5025 K); `835E` is on, back, temperature 94 (2801 K).
- `FF 00`, `FE 00` and `FD 00` carry no state (flags `0xFD` or more, value 0):
  the remote sends them to wake the lamp up and to ask it what it shows.
- The bridge sends brightness and temperature frames, and, since 2026-12-28,
  Auto exactly as the remote does (`E1 01` or `E0 01`, lit, value 1). Favourite
  stays with the remote.

### Data in the lamp's ACKs

Once asked, the lamp puts 2 bytes in its ACKs (`lib/link/src/halo_link.c`):

| First byte | Second byte |
|---|---|
| `FA` | Lights: `0x80` power, `0x10` back, `0x08` front; the mode in `0x60` (below); low bits 0 |
| `FB` | Brightness, raw, same scale as the frames |
| `FC` | Colour temperature, 0 to 100, same scale as the frames |

`FA` values seen: `F8` both lights, `E8` front, `F0` back, and `78`, `68`, `70`
for the same lights with the lamp off. The lamp answers while off too.

Bits `0x60` of `FA` give the mode (bench, 2026-12-28): `11` set by hand (`F8`,
`E8`, `F0`), `01` in Auto (`B8`, `A8`), `10` after a favourite (`D8`). `00` was
never seen.

The answers come one frame late. `FA` comes in the ACKs of `FE 00` and
`FD 00`, `FC` in the ACK of the frame after `FE 00`, `FB` in the ACK of the
frame after `FD 00`. The lamp prepares its ACK data one frame ahead, so the
ACK of a state frame, and of the frame right after it, still shows the old
state.

v1.0.0's `halo_esb_is_ack()` only accepted empty ACKs, so an ACK carrying data
counted as missing. The fix accepts both.

### Auto and favourite

Measured with the sniffer build on 2026-12-28, one gesture at a time:

- **Auto starts** with the remote's Auto button: `E1 01`, 3 times. The lamp sets
  both levels itself and blinks slowly once. On the bench it went from 56 % to
  100 %, and from 2700 K to 3700 K. About 3.1 s later the remote reads the lamp,
  and `FA` says Auto (`B8`). In Auto the lamp still answers `FB` and `FC` with
  the levels it shows.
- **No frame says Auto ended.** A brightness or temperature frame ends it,
  whether it comes from the remote or from the bridge, and so does a favourite.
  `FA` then reads `F8` or `D8`. On the way out, the lamp puts the other level
  back to its value before Auto: after a temperature frame, the brightness went
  from 100 % back to 94 % (93 % before Auto). The temperature after a brightness
  frame was not measured. A zone change sent from the bridge is a brightness
  frame, so it ends Auto too.
- **Favourite:** the remote sends `C3 36`, `C5 FE`, `D1 00` twice, `C9 F9`, then
  `C9 E0` twice. From Auto it sends `D1 01` and `C9 E0` instead. The first two
  are ordinary temperature and brightness frames for both lights. On the bench
  they carried 3700 K and 100 %, the levels the lamp showed afterwards, though
  the lamp had been at 3000 K and 94 % before. So the remote seems to keep the
  favourite's zones and levels and send them as ordinary frames, followed by
  frames with FAVOURITE set (`C9`) whose values (`F9`, `E0`) are not levels.
  Only one favourite was tried (both lights, 100 %, 3700 K, the same levels
  Auto picked), so this is not proven. The lamp then reports the favourite
  mode in `FA` (`D8`). The remote does not read the lamp afterwards. The
  bridge drops what it knows of the levels on a FAVOURITE frame, and with no
  question asked they stayed unknown for 2 minutes.

What the bridge does (`lib/link/src/halo_link.c`):
- It shows Auto only once the lamp has said so in `FA`. A brightness, temperature
  or favourite frame ends it. After any other frame, Auto is unknown until the
  lamp says again.
- On request (`auto/set` = `1`), it sends the remote's Auto frame with the
  lights lit now, 3 copies as for a state, then asks the lamp 5 s later.
  On the bench, the lamp blinked slowly once and answered `FA B8`, or `FA A8`
  with the front only. It sends nothing if the lamp already said it is in
  Auto, and refuses Auto while the lamp is off: never seen. `auto/set` = `0`
  sends a brightness frame at the level the lamp shows.
- When its own frame ends Auto, it then sends the target's other level, so the
  lamp ends up as the command said. On the bench, a temperature change from the
  page kept the lamp at 100 %, with no dip anyone could see.
- When the remote's frames leave something unknown (Auto, the levels after a
  favourite, the level Auto put back), it asks the lamp once the remote has been quiet for
  5 s (`QUIET_MS` in `s3/components/radio/src/radio.c`). It never asks before
  the remote's own read.

## What the remote does

Captured with the sniffer build (`CONFIG_HALO_SNIFF`, `s3/sdkconfig.sniff`):
the S3 listens from boot and prints every frame on its USB console. Five
remote actions were captured twice each: zone changes, off then on, one notch
of the dial, one notch of colour temperature, and one press after at least
2 minutes of rest.

1. **Wake-up.** When it leaves sleep (after about 10 s without activity; not
   yet after 3.4 s), it sends `FF 00`, then `FF 00` again 100 to 101 ms later.
   Its PID restarts at 0 on every wake-up (11 out of 11).
2. **State.** 3.3 to 4.4 ms after the second `FF 00`, it sends the state
   **3 times, 100 to 101 ms apart, each copy with a new PID**. Already awake,
   it sends the 3 copies straight away.
3. **Off.** The state without POWER was seen once, at the start, without a
   wake-up. The lamp turns off anyway.
4. **Dial.** One frame every 112 ms, each with a new value; the last one
   repeated 2 to 3 times.
5. **Questions** after each press: `FF 00`, `FE 00` (+100 ms), `FF 00`
   (+50 ms), `FD 00` (+100 ms), `FF 00` (+50 ms). The lamp's answers in its
   ACKs are how the remote keeps its dial in step.
6. **No ACK.** The same PID again 1.8 ms later, up to 3 times.
7. **ACK.** 0.8 ms after the frame, often with 2 data bytes.

A zone change carries the last setting changed with the remote: a brightness
frame in one capture, a temperature frame (`835E`, `C35E`, `C25E`) in another.

The sniffer misses a few frames (an ACK without its frame, a skipped PID).
The overall pattern was the same in every run.

## The lamp applies a state when another frame follows

With v1.0.0 on the bench (MQTT commands, lamp starting on front only), every
frame was ACKed and the bridge reported the requested state, but:

| Case | Lamp right first time | After one more frame (brightness 83 then 85 %) |
|---|---|---|
| Zone change, lamp on | 0 of 4: no change | 4 of 4 |
| All off | 2 of 2 | not needed |
| On from off | 0 of 2: on, but with the previous zones | 2 of 2 |

So the lamp acts on a lone frame's POWER bit only, with the lights it
remembers. The rest of the state (lights, brightness, temperature) shows up
when another frame arrives.

A test build that, like v1.0.0, sent one frame per state but used a
temperature frame for zone changes did no better: 0 of 6 zone changes, and a
brightness change to 40 % sent alone was not applied.

The captures can't tell whether the lamp needs a copy of the same state or any
next frame. The fix does what the remote does: wake-ups and 3 copies.

## How the bridge sends a state

v1.0.0: one frame per state, the same PID again only when no ACK came back.

```mermaid
sequenceDiagram
  participant S as Bridge (S3) v1.0.0
  participant H as Lamp
  S->>H: state, PID n
  H-->>S: ACK (empty)
  Note over H: shows the power bit only, until the next frame
```

With the fix (`s3/components/radio/src/radio.c`, `lib/link/src/halo_link.c`):

```mermaid
sequenceDiagram
  participant S as Bridge (S3)
  participant H as Lamp
  Note over S,H: nothing sent for 3 s or more
  S->>H: wake-up FF 00
  S->>H: wake-up FF 00 (100 ms later)
  S->>H: state, copy 1 (4 ms later)
  S->>H: state, copy 2 (100 ms, new PID)
  S->>H: state, copy 3 (100 ms, new PID)
  Note over S,H: each frame waits for its ACK, or is retried with the same PID
```

| Setting | Value | Where |
|---|---|---|
| Wake-ups when idle | 2 `FF 00`, 100 ms apart | `WAKE_FRAMES`, `COPY_GAP_MS` |
| Idle before waking | 3 s (the remote: about 10 s, so the bridge wakes at least as often) | `WAKE_IDLE_MS` |
| Last wake-up to first copy | 4 ms | `WAKE_LEAD_MS` |
| Copies per state | 3, each ACKed, each with a new PID, 100 ms apart | `COPIES`, `COPY_GAP_MS` |
| Retry without ACK | same PID; 5 to 15 ms, then 3 times wider each try, capped at 1 s | `RETRY_MIN_MS`, `RETRY_MAX_MS` |
| Tries per frame | 5, then "lamp didn't answer" | C3 option `max_attempts` |
| Transmit gain | 4 for the first two tries, 6 from the third | C3 options `gain`, `retry_gain` |

Details:

- A zone change goes out in a brightness frame carrying the target brightness.
  If the temperature differs too, a temperature frame follows, with its own
  3 copies.
- The state counts as shown once two copies are ACKed.
- A frame that gets no ACK after every try makes what it carried unknown, and
  the S3 then asks the lamp (below).
- **The remote wins.** The S3 listens in the 100 ms gaps. A remote frame that
  changes the lamp's state cancels the copies still to come, and a frame
  waiting for its retry gap is withdrawn. The C3 gets CANCELLED, and the
  remote's state stays. `test_copies_and_targets` in `test/test_link.c` checks
  this. The remote also repeats its own state 3 times, so its last copy lands
  after anything of the bridge's that was already on the air.

## Turning on with other lights

The POWER bit acts at once, with the lights the lamp remembers from before it
went off. Before b3d71ba, turning the lamp on with other lights made the old
ones flash. On the lamp: both lights, all off, then back on. Both lights came
on, and the front one went out about 100 ms later, when the next copy arrived.

Now, when the lamp is known to be off and must come on with other lights, the
S3 first sends an off frame that carries the new lights, with its copies,
then the frame that turns the lamp on (`plan()` in `lib/link/src/halo_link.c`).
That adds about 0.3 s, and only to those changes. Example, from off with both
lights to back only, at brightness `xx`:

```mermaid
sequenceDiagram
  participant S as Bridge (S3)
  participant H as Lamp
  Note over H: off, remembers front and back
  S->>H: 05 xx, copies 1 to 3 (off, back, brightness)
  Note over H: still off, takes the new lights
  S->>H: 85 xx, copies 1 to 3 (on, back, brightness)
  Note over H: back only, no flash
```

Before the fix, the first frame was `85 xx`, so the lamp came on with both
lights.

- **On the lamp, with the fix:** both lights, all off, then back on gave only
  the back light, with no flash (one run). The control case, back only, all
  off, then back on, was unchanged (one run). After that, the web page's
  guided test gave 10 of 10 steps with no flash at steps 6 and 8, the two
  steps that turn the lamp on with other lights.
- **Host tests:** `test_on_with_other_lights` (in `test/test_link.c`) counts a
  light that shows when the frame doesn't want it. Without the change it fails
  at 3 of its 4 transitions; with it, it passes. The three link soaks are
  unchanged: 1, 3 and 3 commands failed, and no step broke a promise.

## Asking the lamp after boot

```mermaid
sequenceDiagram
  participant S as Bridge (S3)
  participant H as Lamp
  S->>H: wake-up FF 00 (two when idle, else one)
  S->>H: FE 00
  H-->>S: ACK FA (lights)
  S->>H: FF 00
  H-->>S: ACK FC (temperature)
  S->>H: FD 00
  H-->>S: ACK FA (lights)
  S->>H: FF 00
  H-->>S: ACK FB (brightness)
```

- Frames are 100 ms apart (`COPY_GAP_MS`).
- The S3 asks when it is idle and something about the lamp is unknown: after
  boot, after a command the lamp didn't answer, and when the C3 sends its
  CONFIG again (a C3 restart).
- If something is still unknown, it asks again 30 s later, the wait doubling
  up to 10 minutes (`QUERY_RETRY_MS`, `HALO_LINK_QUERY_CAP_MS`).
- Since mqtt-v2.0.0 it also asks every minute when everything is known and
  nothing went on the air for a minute, the remote included (`poll_ms`), so a
  lamp that stops answering shows with no command. A round the lamp ACKs
  none of stops after its first frame's tries. Two such rounds in a row:
  SILENT, which the C3 shows as `lamp didn't answer`. The next round the lamp
  ACKs: ANSWERED, shown as `ready` (`HALO_LINK_SILENT_ROUNDS`, events
  `HALO_LINK_SILENT` and `HALO_LINK_ANSWERED`; the serial link carries them
  as FAILED and DONE, so protocol 1 is unchanged).
- It also learns from the lamp's answers to the remote's own questions.
- ACK data is only believed from the second frame without state the lamp
  ACKed, and never while a command is going out.
- Asking stops as soon as a command arrives.

Measured, with the bridge unplugged while the lamp was changed with the
remote (back only and dimmer, off, both lights near the minimum): each time,
the first state the bridge published after boot was already the real one.
With the lamp's own power unplugged too, the bridge published every state as
unknown (`-1`), then the real state at the next question, 30 s later, once
the lamp had power again.

## Brightness and colour temperature on the C3

`mqtt/components/halo_bridge/halo_levels.*`. The lamp has 101 colour
temperature steps, from about 15 K wide at the warm end to 108 K at the cold
end, and 179 brightness steps. A value sent
comes back as its step's own value (3400 K as 3401 K, 10 % as 11 %) unless
the C3 corrects it:

- **Colour temperature.** The C3 publishes the last value commanded, as long
  as the lamp stays on that value's step. Otherwise (the remote, a restart) it
  publishes the roundest value in the step: a multiple of 100 K if there is
  one, else of 50, else of 10 (every step has one), the closest to the step's
  own value. Sent back as a command, that value lands on the same step.
- **Brightness.** The percent whose step this is. Percents 1 to 100 reach 100
  different steps; for a step only the remote's dial reaches, the nearest
  percent, which sent back lands on an adjacent step.

`mqtt/tests/check.sh` checks every value from 1 to 100 % and 2700 to 6500 K
comes back exactly, and every step of both scales.

## Results on the bench

One lamp (Halo, first generation), one bridge, no remote use during the runs.

| | v1.0.0 | With the fix |
|---|---|---|
| 8-step zone sequence | 2 of 8 (the two "all off" steps) | 8 of 8 over MQTT; 10 of 10 in the web page's guided test, before and after b3d71ba |
| Brightness 40 % alone | not applied (one-frame test build) | applied |
| Colour temperature 5000 K alone | not tested cleanly | applied |
| State after a bridge restart | not kept: shown off or unknown until the next command or a turn of the remote | asked from the lamp |
| Off with both lights, then back on | came on with the lights it remembered (see above) | back only, no flash (since b3d71ba; before it, the front flashed for about 100 ms) |

In the MQTT run: 10 commands, 50 new frames (2 wake-ups and 3 copies each),
all ACKed, plus 17 retries; no command failed. ACKs were often missing on the
first try, mostly on wake-ups after a quiet spell (up to 4 tries); retries
with the same PID were enough.

In the very first run of the fix, one command failed: its first copy got no
ACK in 5 tries. That was before the captures were analysed; it has not
happened again since, and its cause is unknown.
