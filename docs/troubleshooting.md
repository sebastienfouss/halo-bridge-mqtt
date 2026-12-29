# Troubleshooting

Everything here was either seen during our tests or read in the code.

## Where to look first

- **`<prefix>/radio/status`** on MQTT, or the **Bridge** tab: the bridge's own
  words. The texts are listed in
  [MQTT](mqtt.md#radiostatus-texts).
- **`<prefix>/available`**: `1` while the C3 is on the broker, `0` from its
  last will. **`<prefix>/radio`**: `1` while the S3 answers the C3.
  **`<prefix>/rssi`**: the C3's Wi-Fi signal in dBm, every 60 s.
- **The C3's log** is only on its USB port: `halo-mqtt.yaml` has no `api:` and
  sets `log_topic: null`. `esphome logs halo-mqtt.yaml --device PORT` should
  show it; we didn't use it.
- **The S3's USB console** shows its boot and crash output. The sniffer build
  prints every frame (see [development](development.md#the-sniffer-build)).

## The radio

### `radio firmware mismatch` (page: "S3 and C3 versions differ")

The S3 speaks another version of the serial protocol between the boards
(`HALO_WIRE_VERSION`). This repository keeps version 1, the same as
ESPBoards v1.0.0. Flash both boards from the same release. We never saw it.

### `waiting for the radio`, `<prefix>/radio` = `0`

The C3 hears nothing from the S3. Check the wiring: TX on one board goes to
RX on the other ([wiring](wiring.md)). Then check that the S3 was flashed and
is powered. The S3 restarts itself if it hangs, so a lasting `0` usually means
wiring or firmware.

### `lamp didn't answer`

The S3 got no acknowledgement from the lamp after `max_attempts` tries (5 by
default). The bridge then shows what the lamp last confirmed. If part of the
lamp's state is unknown, the S3 asks the lamp again once it's idle.

Since mqtt-v2.0.0, the S3 also reads the lamp every minute when nothing has
been sent for a minute (by the bridge or the remote). Two reads in a row with
no answer give this status, with no command; the next read the lamp answers
brings back `ready`. After a miss, it tries again 30 s later, then twice as
late each time, up to 10 minutes. On our bench, with the lamp unplugged, the
status changed about 40 s later; plugged back in, `ready` came at the next try.
The reads change nothing on the lamp, Auto included.

Possible causes:
- the lamp has no power;
- it is out of range: raise `gain` and `retry_gain` under `halo_bridge:` (0 to
  10, defaults 4 and 6);
- the bridge has the wrong address: pair again ([pairing](pairing.md)).

We saw this twice during testing, with nothing obviously wrong, and not again
in the next 50 frames. We don't know the cause.

## The lamp

### A light flashes when the lamp turns on

For example: both lights on, *All off*, then *Back on*. The front light comes
on for about 100 ms, then goes out. The lamp acts on the power bit at once,
with the lights it remembers, and only applies the rest of a frame when
another frame follows. S3 commit `b3d71ba` fixes this: when the lamp is off
and should come on with other lights, the S3 first sends an off frame with
the new lights, then the frame that turns it on, which takes about 0.3 s
longer. An S3 built from an earlier commit of this repository still
flashes. Rebuild and flash the S3 from this repository
([installation](installation.md#2-the-s3-radio)). After the fix, our ten-step
guided test passed with no flash.

## The states

### A state is `-1`

The bridge doesn't know it yet: see
[what `-1` means](mqtt.md#what--1-means). We measured this after
cutting the bridge's power:
- The first states it published after boot were already the lamp's real
  state. That was true with the lamp on one zone, off, and on both zones at
  minimum brightness, even when it had been changed with the remote while the
  bridge was off.
- With the lamp itself unplugged, every state stayed at `-1`, and nothing was
  made up. After we plugged it back in, the bridge learned its state at the
  S3's second question, the one 30 s after the first.

`brightness/state` = `0` means the lamp is off, not that the value is unknown.

**`auto/state` stays at `-1`.** Auto is known only from the lamp's answers.
- An S3 older than mqtt-v1.1.0 never reports Auto: the other states work, and
  `auto/state` stays `-1`. The serial protocol version is the same, so there
  is no `radio firmware mismatch`. Flash the S3 from the same release as the
  C3.
- Otherwise the lamp hasn't answered yet. After a restart, after the remote's
  Auto button or a favourite, and after `auto/set`, the S3 asks it within a
  few seconds; a lamp without power never answers.

### Values come back slightly different

The lamp has 101 colour-temperature steps and 179 brightness steps. The
bridge publishes the value you sent when the lamp took it. After a change made
with the remote, it publishes a round value within the lamp's step. See
[levels](mqtt.md#levels-what-comes-back).

### The remote's dial jumps back

This is an upstream limitation. The remote only picks up changes made by the
bridge after it has gone to sleep and woken up again. Until then, its dial
continues from the old value.

## MQTT

### Commands sometimes get lost

When `<prefix>/available` is `0`, the C3 is off the broker, and a command
published at that moment is lost: the C3 subscribes with QoS 0, so the broker
keeps nothing for it.

With our C3, the drops were frequent. In 2 hours we counted 72
reconnections, 44 of them with `available` = `0`, lasting from 1 to 70 s.
The signal was -74 to -86 dBm. The drops were the same with ESPBoards v1.0.0,
and neither board restarted. We have not solved this. The ideas below are
untested:
- move the bridge or the access point;
- lower `output_power` in `halo-mqtt.yaml`: ours is `17dB`, and upstream's
  example uses `8.5dB` for C3 boards that struggle at full power;
- try another USB power supply;
- use a C3 with an external antenna. The
  [XIAO ESP32C3](wiring.md#seeed-xiao-esp32c3-tested) works with the bridge,
  but we haven't measured whether it reduces these drops.

Meanwhile, have your MQTT clients wait for `available` = `1`, or send again.

### The lamp changes or turns off by itself

Look for another client publishing to `<prefix>/…/set`, for example by
watching `<prefix>/#` ([with Mosquitto](mqtt.md#trying-it-with-mosquitto)).
During testing, an automation published `front/set` = `0` a few seconds after
`temperature/state` changed, and it turned the lamp off twice. It stopped
once the automation was disabled. Never send a state back to `/set`: see
[why](mqtt.md#never-send-a-state-back-to-set).

### An old command comes back after a reconnection

The command was published with retain. The broker hands a retained message
to the C3 every time it subscribes again, which happens at each reconnection.
Publish commands without retain. To delete a retained one, publish an empty
retained message to the same topic: the C3 ignores empty payloads.

### Old topics after changing the prefix

When you save a new prefix in the page, the C3 first empties its retained
states under the old prefix, if it is connected at that moment. Then it
restarts, which leaves `available` = `0` under the old prefix. A client still
reading the old prefix sees the bridge offline. Point it at the new prefix.

## The web page

| What you see | Why | What to do |
|---|---|---|
| "Bridge unreachable" | The page can't reach the C3; it asks once a second. | Check that the C3 is on Wi-Fi, and its IP address. |
| "Bridge unreachable" for a few seconds when you reopen the page | The browser is asking for the password: until you log in, the page's reads fail. | Nothing: it goes once you're logged in. |
| The bridge is no longer on your network, a `halo-bridge-…` network shows up | The C3 couldn't reach its saved network 90 s after a start (new router, wrong password saved). | Join that network and save the right one ([web page](web-ui.md#the-bridges-own-wi-fi-network)). |
| The Log tab is nearly empty | The C3 restarted: its log lives in its memory. The first line says why. | Nothing; see [Log](web-ui.md#log). |
| A login prompt (`401`) | The page needs its user and password (digest authentication). | `admin` / `admin` until you change it. |
| `403`: change the default password first | The default password is still in use. | Choose a new one in the page. |
| `403`: request from another site | A command came from a page served by another host. | Open the page from the bridge itself. |
| Password forgotten | | See [installation](installation.md#5-forgotten-page-password). |

### Page or OTA refused while ping and MQTT work

The C3 has 10 network sockets (`CONFIG_LWIP_MAX_SOCKETS=10` in the ESPHome
build). Its web server keeps up to 7 browser connections open (ESP-IDF's
`HTTPD_DEFAULT_CONFIG`). ESPHome turns on closing the oldest connection, but
that only happens once all 7 are in use. Browser tabs left open on the bridge
can therefore use up the sockets.

What we measured, with tabs open on the bridge:
- `curl` failed with exit code 56 on 5 tries out of 6;
- `esphome upload` failed 3 times with `receiving version response:
  [Errno 54] Connection reset by peer`;
- ping and MQTT kept working.

About 30 s after every tab of the bridge was closed, the page answered `401`
three times in a row, and the OTA went through (upload 12.5 s).

Fix: close every tab of the bridge, on every browser and the phone too, wait
about 30 s, then try again. Keep a single tab open on the bridge.

## Flashing

- **esptool can't connect to the S3**: plug in only the S3's cable, keep
  `--before usb-reset`, and if it still fails, hold BOOT while plugging it in
  ([installation](installation.md#flash)).
- **`idf.py build` fails because cmake is missing**: see
  [installation](installation.md#6-problems-we-actually-hit).
- **A slow OTA**: with a weak signal, one upload took 198 s instead of
  11.5 s. Leave it running.
- **`Authentication invalid. Is the password correct?`** on `esphome upload`:
  since mqtt-v2.0.0, the C3 takes the page's password; give it with
  `-s ota_password` ([installation](installation.md#updates-over-wi-fi-ota)).
  The first update from mqtt-v1.2.0 or earlier still takes the old one
  ([upgrading](installation.md#upgrading-from-mqtt-v120-or-earlier)).
- **`esphome upload` fails with `Connection reset by peer`**: close the
  bridge's page everywhere first (see
  [above](#page-or-ota-refused-while-ping-and-mqtt-work)).
