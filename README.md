# Halo Bridge MQTT

**English** · [Français](README.fr.md)

MQTT and a web page for the first-generation BenQ ScreenBar Halo, with its own
remote still working. Any MQTT client can drive it: Loxone, Node-RED, Home
Assistant through MQTT, or a script.

**It fixes commands the lamp didn't apply.** On our lamp, ESPBoards'
[screenbar-halo-bridge](https://github.com/ESPBoards/screenbar-halo-bridge)
v1.0.0 got an ACK for every command, but only 2 of 8 zone steps showed: the
two "all off" ones. The lamp applies the zones, brightness and colour
temperature of a frame only once another frame follows, and v1.0.0 sends one
frame per state ([issue #1](https://github.com/ESPBoards/screenbar-halo-bridge/issues/1)
upstream). This fork's S3 sends states the way the remote does: 8 of 8 zone
steps, with brightness and colour temperature applied.

**MQTT client** ⇄ broker ⇄ Wi-Fi ⇄ **ESP32-C3** (ESPHome) ⇄ UART ⇄ **ESP32-S3** ⇄ 2405 MHz ⇄ **lamp** and its remote

Built on ESPBoards' work: its S3 radio, its C3 component and the serial
protocol between them are the base of this fork (see [Credits](#credits)).
Its README is kept as [README.upstream.md](README.upstream.md).

Unofficial: not affiliated with or endorsed by BenQ or ESPBoards (see
[Disclaimer](#disclaimer)). Built and tested with one Halo 1, one remote and
one bridge.

## What this project adds

Compared with ESPBoards v1.0.0, on one lamp. The captures, the causes and the
bench results are in [docs/protocol.md](docs/protocol.md), each change in the
[CHANGELOG](CHANGELOG.md).

| | ESPBoards v1.0.0 | This project |
|---|---|---|
| **Commands applied**, on our lamp | 2 of 8 zone steps (the two "all off" ones) | 8 of 8 over MQTT, brightness and colour temperature too; the guided test 10 of 10 |
| Sending a state (S3) | one frame | like the remote: two wake-ups after a rest, then 3 copies 100 ms apart, each with a new PID |
| The lamp's ACKs that carry data | counted as missing | accepted, and read |
| State after a restart or power cut | shown off or unknown until the next command or a turn of the remote | read from the lamp: the first state published is the real one |
| Lamp unplugged or out of range | noticed at the next command | read every minute when idle: the status says "lamp didn't answer" with no command (about 40 s after we unplugged it), "ready" once it answers again |
| Levels after the remote's favourite button | unknown until the next command or a turn of the dial | read from the lamp once the remote has been quiet for 5 s |
| Auto | not tracked | read from the lamp, shown on the page and in `auto/state`; started or ended with the page's Auto button or `auto/set` |
| Turning on with other zones | came on with the zones it remembered | the new zones are set while the lamp is still off: no flash |
| Integration | Home Assistant API (ESPHome) | MQTT, any broker and client; retained states, `-1` when unknown; the zones and Auto as one mode (`mode/set`, `mode/state`), for controllers that keep their own copy of the lamp's state |
| Web page | none | control, guided test, status, log and settings, in French and English, behind Digest authentication; the log is kept by the bridge (its last 50 entries) |
| C3 image | built with your Wi-Fi, keys and passwords (`secrets.yaml`) | holds no secret, so one image fits every bridge: the Wi-Fi from the bridge's own network, the rest from the page; updates over Wi-Fi take the page's password |
| Settings | in the YAML, then reflash | Wi-Fi network, broker, port, user, password, topic prefix and page password from the web page, without reflashing |
| Pairing | Home Assistant button | page button or the `pair` topic |
| Levels sent back | — | a state echoes the level that was sent (3400 K stays 3400) |
| Tests and CI | host tests, C3 build | also the C3 component tests, the MQTT C3 build, and the S3 build at the pinned ESP-IDF commit |

<img src="docs/screenshots/control-en.png" alt="The Control tab of the bridge's web page, in demo mode, with the lamp in Auto" width="320"> <img src="docs/screenshots/settings-en.png" alt="The Settings tab: pairing, password, Wi-Fi, MQTT client and language" width="320">

## Hardware

- [ESP32-S3 Super Mini](https://www.espboards.dev/esp32/esp32-s3-super-mini/): the radio.
- [ESP32-C3 Super Mini](https://www.espboards.dev/esp32/esp32-c3-super-mini/) or [Seeed XIAO ESP32C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/), which has a U.FL connector for an external antenna: Wi-Fi, MQTT and the web page.
- 4 wires and one USB-C cable. Either board powers both.
- A BenQ ScreenBar Halo (first generation) and its remote.

The ESP32-C3 Super Mini Plus, another external-antenna board, was not tested
([wiring](docs/wiring.md#esp32-c3-super-mini-plus-not-tested)).

## Wiring

| ESP32-C3 | XIAO ESP32C3 | | ESP32-S3 |
|---|---|:---:|---|
| 5V | VUSB | — | 5V |
| GND | GND | — | GND |
| GPIO8 (TX) | D8 | → | GPIO2 (RX) |
| GPIO7 (RX) | D5 | ← | GPIO1 (TX) |

On the XIAO, use the D labels in the table: D7 is not GPIO7 (details in
[wiring](docs/wiring.md#seeed-xiao-esp32c3-tested)).

The link runs at 115200 baud. Plug in **one USB cable at a time**: each
board powers the other through the 5V wire. Diagram and details:
[docs/wiring.md](docs/wiring.md).

## Quick start

Tested on macOS (Apple silicon) only; Linux and Windows were not tried. The
full steps, versions and pitfalls are in [docs/installation.md](docs/installation.md).

**Without building anything:** from mqtt-v2.0.0 on, each
[release](https://github.com/sebastienfouss/halo-bridge-mqtt/releases) has
an image for each board, written with esptool
([how](docs/installation.md#the-release-images)). Then go to step 4.

1. **Get the code.**

   ```sh
   git clone https://github.com/sebastienfouss/halo-bridge-mqtt
   cd halo-bridge-mqtt
   ```

2. **The S3** needs ESP-IDF at commit
   `25fe69f946311abdaf9ad56591f25fedbc20ac98`: its radio uses private PHY
   functions, which change between ESP-IDF versions
   ([why](docs/installation.md#why-one-exact-esp-idf-commit)). Once that
   ESP-IDF is installed and its `export.sh` has run, plug in only the S3:

   ```sh
   (cd s3 && idf.py build)
   ls /dev/cu.usbmodem*        # the S3's port
   (cd s3/build && esptool --chip esp32s3 -p PORT --before usb-reset write-flash @flash_args)
   ```

   The ESPBoards v1.0.0 image doesn't have the fix: build the S3 from this
   repository.

3. **The C3** builds with ESPHome 2026.9.1 (`pip install esphome==2026.9.1`).
   Use a new shell, where ESP-IDF's `export.sh` hasn't run, and plug in only
   the C3:

   ```sh
   cd mqtt
   esphome config halo-mqtt.yaml
   esphome run halo-mqtt.yaml --device PORT
   ```

   The image holds no secret. Later updates go over Wi-Fi, with the page's
   password and every tab of the page closed
   ([OTA](docs/installation.md#updates-over-wi-fi-ota)).

4. **First start.** The bridge opens its own Wi-Fi network, `halo-bridge-`
   and 6 characters. Join it with a phone: a page opens, where you pick your
   home network and enter its password. Then open
   `http://halo-bridge-xxxxxx.local/` (or the address your router gives the
   bridge), log in with `admin` / `admin` and choose a new password. In
   **Settings**: pair the remote ([pairing](docs/pairing.md)), enter the MQTT
   broker (MQTT stays off until then) and the topic prefix (`benq/halo` by
   default), and pick the language.

   Coming from mqtt-v1.2.0 or earlier? See
   [upgrading](docs/installation.md#upgrading-from-mqtt-v120-or-earlier).

## MQTT

Topics sit under the prefix (`benq/halo` by default). The two zones share one
brightness and one colour temperature, as on the lamp. Publish commands
**without retain**.

| Command | Payload | State | Payload |
|---|---|---|---|
| `front/set` | `0` or `1` | `front/state` | `1`, `0`, or `-1` unknown |
| `back/set` | `0` or `1` | `back/state` | `1`, `0`, or `-1` unknown |
| `brightness/set` | `0`–`100` (`0` turns the lamp off) | `brightness/state` | `1`–`100`, `0` off, or `-1` unknown |
| `temperature/set` | `2700`–`6500` | `temperature/state` | `2700`–`6500`, or `-1` unknown |
| `auto/set` | `1` Auto, `0` out of Auto | `auto/state` | `1`, `0`, or `-1` unknown |
| `mode/set` | `0`–`7`: zones and Auto in one value | `mode/state` | `0`–`7`, or `-1` unknown |
| `pair` | `1` | `radio`, `radio/status`, `available`, `rssi` | the bridge's status |

**Never send a state back to a `/set` topic**, except `mode/state` to
`mode/set`: the bridge allows for that echo there
([one mode](docs/mqtt.md#one-mode-modeset-modestate)). A rule that copies
`front/state` to `front/set` turns the bridge's own reports into commands. In
our tests, such an automation switched the lamp off on its own. All the rules
(retain, QoS, ignored commands, status texts) are in
[docs/mqtt.md](docs/mqtt.md).

### Use case: Loxone

An example of a controller that keeps its own copy of the lamp, tested with a
Miniserver Gen 2. One tile in the Loxone app, with the moods Off, Front,
Back, Both and Auto, follows the lamp from the app and from the remote. The
Miniserver reads `mode/state` over MQTT, and sends the mode back through the
HTTP API, which was faster on our Miniserver than its own MQTT publications. Each step, the formulas, the
tests and the security notes: [docs/loxone.md](docs/loxone.md)
([en français](docs/loxone.fr.md)).

## Web page

Five tabs: **Control**, **Test** (the guided 10-step test, with a report to
copy), **Bridge** (paired lamp, radio, MQTT, Wi-Fi signal, uptime), **Log**
(kept by the bridge, emptied when it restarts) and **Settings**. French by
default, English in Settings, kept per browser. A demo mode (`?demo`) runs
without a bridge. Details and the HTTP API are in
[docs/web-ui.md](docs/web-ui.md) and [docs/api.md](docs/api.md).

The page and MQTT are not encrypted: keep the bridge on your home network and
change the default password. See [SECURITY.md](SECURITY.md).

## Limits

- One lamp per bridge. From the original project: lamps paired to the same
  remote count as one, and the bridge switches them together.
- The C3 has 10 network sockets. A few open tabs of the page can use them up.
  The page and OTA updates are then refused, while MQTT keeps working: close
  the tabs and wait about 30 s
  ([troubleshooting](docs/troubleshooting.md#page-or-ota-refused-while-ping-and-mqtt-work)).
- A lamp without power answers nothing. The states stay `-1`, and the bridge
  asks again after 30 s, then less and less often, at most every 10 minutes.
- From the original project, not re-tested here: the remote's dial goes on
  from its own last value until the remote sleeps and wakes.
- Auto and the favourite were measured with one remote and one favourite. The
  remote seems to send the favourite's levels itself; that is not proven
  ([protocol](docs/protocol.md#auto-and-favourite)). There is no command for
  the favourite.
- Not tested: the ESP32-C3 Super Mini Plus, Linux and Windows, several lamps,
  running for days, and the Home Assistant configuration
  (`esphome/halo-bridge.yaml`) with the new S3.

## Sources

| Path | What it holds |
|---|---|
| `s3/` | The S3 radio firmware (ESP-IDF). The sending fix is in `s3/components/radio`. |
| `lib/` | C code shared by the S3, the C3 and the host tests: the lamp's payloads (`lamp`), sending and asking (`link`), the modem (`modem`), and the C3–S3 serial format (`wire`). |
| `mqtt/halo-mqtt.yaml` | The C3 configuration (ESPHome). |
| `mqtt/components/halo_bridge` | The C3's side of the S3 link and the lamp state, from v1.0.0, plus `halo_levels`: a state echoes the level that was sent. |
| `mqtt/components/halo_mqtt` | The MQTT topics, the client settings and the prefix. |
| `mqtt/components/halo_web` | The web page's server, its HTTP API and its password. |
| `mqtt/web/index.html` | The web page, built into the C3 firmware. |
| `mqtt/tests` | Tests of the C3 components (`check.sh`). |
| `esphome/` | The original Home Assistant configuration for the C3. Only its copies of `lib/` files changed (`halo_lamp.h`, `halo_payload.c`, `halo_payload.h`, `halo_wire.c`), kept in step by `make sync`. CI builds it; not tested on a lamp. |
| `test/`, `tools/` | Host tests (with the new lamp simulator cases) and tools. |

## Documentation

[Installation](docs/installation.md) · [Wiring](docs/wiring.md) ·
[Pairing](docs/pairing.md) · [Web page](docs/web-ui.md) ·
[MQTT](docs/mqtt.md) · [HTTP API](docs/api.md) · [Use case: Loxone](docs/loxone.md) ·
[Protocol](docs/protocol.md) · [Troubleshooting](docs/troubleshooting.md) ·
[Development](docs/development.md) · [Changelog](CHANGELOG.md) ·
[Contributing](CONTRIBUTING.md) · [Security](SECURITY.md) · [Credits](CREDITS.md)

## Disclaimer

- Unofficial: not affiliated with, endorsed or supported by BenQ or
  ESPBoards. BenQ and ScreenBar are trademarks of BenQ Corporation, named
  here only to say what this works with.
- Nothing on the lamp is opened or changed, and this repository contains no
  BenQ code or firmware. The radio protocol was worked out from the traffic
  between a lamp and its own remote, and from the projects in
  [Credits](CREDITS.md). The link isn't encrypted, so nothing is bypassed.
- Use at your own risk; there is no warranty (see [LICENSE](LICENSE)).
- The S3 drives its radio through private, undocumented PHY functions. The
  esp-sdr-zephyr and halo-esp32s3 authors warn this "may permanently alter the
  radio's analog characteristics", and it means the module's radio
  certification may not cover this use. Follow your local radio rules, and use
  the lowest transmit power that works.

## Credits

The base is [ESPBoards/screenbar-halo-bridge](https://github.com/ESPBoards/screenbar-halo-bridge)
([v1.0.0](https://github.com/ESPBoards/screenbar-halo-bridge/releases/tag/v1.0.0),
[write-up](https://www.espboards.dev/blog/benq-screenbar-halo-home-assistant/)).
Its S3 radio code stands on esp-sdr, esp-sdr-zephyr, halo-esp32s3,
halo-nrf52840 and benq-screenbar-halo-matter; their roles are in
[CREDITS.md](CREDITS.md). The fix answers
[issue #1](https://github.com/ESPBoards/screenbar-halo-bridge/issues/1)
upstream.

## License

GPL-3.0-only (see [LICENSE](LICENSE)), like the original. Files changed since
v1.0.0 say so, with the date. The exception is the wiring diagrams in
`docs/img`: (c) espboards.dev, CC BY-NC 4.0 (see
[docs/img/README.md](docs/img/README.md)). The new documents don't use them.
