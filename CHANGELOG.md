# Changelog

Changes in halo-bridge-mqtt since
[ESPBoards screenbar-halo-bridge v1.0.0](https://github.com/ESPBoards/screenbar-halo-bridge/releases/tag/v1.0.0)
(2026-11-14). Commit hashes refer to this repository's history.

## mqtt-v2.1.0 (2026-12-31)

**Upgrading from mqtt-v2.0.0:** update the C3 over Wi-Fi; the S3 doesn't
change. Settings and pairing are kept. See
[upgrading](docs/installation.md#upgrading-from-mqtt-v200).

### C3: the lamp as one mode (2026-12-31)

- **`mode/set` and `mode/state`**, and `mode` in `POST /api/set` and
  `GET /api/state`: the zones and Auto in one value, `0` to `7` (bit 0 the
  front, bit 1 the back, bit 2 Auto). For a controller that shows the lamp as
  one choice and keeps its own copy of it, such as a lighting scene or a
  select. See [one mode](docs/mqtt.md#one-mode-modeset-modestate).
- `mode/state` shows no steps on the way. After a command it reads what was
  asked once commands stop for 2 s, until the lamp shows it, the remote
  changes it, or 15 s go by. It never reads `-1` while Auto starts, and after
  a start of the C3 it isn't published as `-1`.
- A `mode` command equal to the state changes nothing. One asking for a value
  the state had in the last 4 s, but not now, may be a controller's late echo
  of it: the bridge holds it until the state has stayed the same for 3 s, and
  drops it if the controller echoes the current state meanwhile. The page's
  log shows each case.
- The other topics and fields are unchanged.
- Tested on the host (`mqtt/tests/mode_check.cpp`, 16 sequences) and on our
  lamp, through the Loxone use case below.

### Use case: Loxone (2026-12-31)

- [docs/loxone.md](docs/loxone.md) ([en français](docs/loxone.fr.md)): one
  tile in the Loxone app for the zones and Auto. A Miniserver Gen 2 reads
  `mode/state` over MQTT and sends `mode` through `POST /api/set`. The page
  gives each step, the two formulas, eight tests from the app and the remote
  (one command or none each, no step on the way), and what the header gives
  access to.
- `tools/loxone_header.py` makes the Digest header Loxone needs, since its
  virtual outputs only send Basic, and checks it with the bridge.
- SECURITY.md: such a header works until the page's password changes, and it
  opens every POST.

### Images

- `halo-bridge-s3.bin` is mqtt-v2.0.0's, unchanged: the S3 code is the same.
- `halo-bridge-c3.factory.bin`: its app is the build our C3 ran for the tests,
  and the rest is byte for byte mqtt-v2.0.0's image. Not written over USB.

### Docs

- docs/mqtt.md: a command makes the bridge publish all eight states, not six.

## mqtt-v2.0.0 (2026-12-29)

**Upgrading from mqtt-v1.2.0 or earlier takes a few steps:** the C3 forgets
its Wi-Fi and, if it came from `secrets.yaml`, its MQTT broker, and updates
over Wi-Fi now take the page's password. See
[upgrading](docs/installation.md#upgrading-from-mqtt-v120-or-earlier).

### Images to flash, with no toolchain (2026-12-29)

- The release has two images, each written at 0x0 with esptool:
  `halo-bridge-s3.bin` and `halo-bridge-c3.factory.bin`. Their SHA-256 sums
  are in the release notes. Steps: [the release images](docs/installation.md#the-release-images).
- Tested on our S3 Super Mini and XIAO ESP32C3: both boards erased, both
  images written, then the whole first start, up to driving the lamp. The
  C3 image was then rebuilt for the fix below, and written without erasing:
  the C3 kept its settings and drove the lamp.

### C3: one image for every bridge; Wi-Fi from its own network (2026-12-29)

- **No secret in the image.** `halo-mqtt.yaml` no longer reads
  `secrets.yaml`, and `secrets.example.yaml` is gone. CI checks the
  configuration with no secrets file.
- **The bridge's own Wi-Fi network.** With no network saved, the C3 opens
  the network `halo-bridge-xxxxxx`, with no password. It also opens it when
  it can't reach its network 90 s after a start, and never again once
  connected, until the next start. A phone that joins it gets a page in the
  bridge's style, in French or English, that lists the networks and saves
  one through ESPHome's captive portal. Each bridge has its own name and
  `<name>.local` (`name_add_mac_suffix`).
- **Settings → Wi-Fi** shows the network and the address, and saves another
  one, then restarts. `GET` and `POST /api/wifi`.
- **MQTT stays off until the page saves a broker**; **Turn MQTT off** goes
  back to that. `GET /api/mqtt` gains `firmware`.
- **Updates over Wi-Fi take the page's password**, and are refused while it
  is still `admin`. `esphome upload` gets it with
  `-s ota_password "$PW"`: the `ota_password` substitution is empty in the
  image.
- Tested on the XIAO ESP32C3: the upgrade from mqtt-v1.2.0, the first start
  through its own network, a wrong Wi-Fi password saved from Settings (its
  network came back, and the right password fixed it from the phone), the old
  OTA password refused and the page's accepted.
- Files: `mqtt/halo-mqtt.yaml`, `mqtt/components/halo_web/`,
  `mqtt/components/halo_mqtt/`, `mqtt/web/index.html`, `mqtt/web/setup.html`,
  `mqtt/tests/`, `.github/workflows/`.

### C3: the bridge keeps its log (2026-12-29)

- The log was the page's: a reload emptied it, and it saw nothing while the
  page was closed. The C3 now keeps its last 50 entries in memory
  (`GET /api/journal`, `journal` in `/api/state`): why it started, the
  commands from the page or MQTT and why one was refused, pairing, the
  zones (with "(remote)"), the remote's levels (one turn of the dial, one
  line), Auto, the bridge's status, Wi-Fi and MQTT. A restart of the C3
  empties it.
- The page merges it with its own notes (the guided test, a bridge it can't
  reach). `mqtt/tests/check.sh` checks that the refusals the page leaves to
  the bridge are ones the bridge sends.
- Tested on the XIAO ESP32C3: the log was still there after reopening the
  page, and a turn of the dial gave one line.
- Files: `mqtt/components/halo_web/`, `mqtt/components/halo_bridge/`,
  `mqtt/components/halo_mqtt/`, `mqtt/web/index.html`,
  `mqtt/tests/web_check.cpp`, `mqtt/tests/check.sh`.

### S3: reads the lamp every minute when idle (2026-12-29)

- Before, a lamp that stopped answering showed only at the next command,
  and "lamp didn't answer" stayed until a command went through. Now, with
  everything known, the S3 asks the lamp once nothing went on the air for a
  minute, the remote included: the remote's own read, which changes nothing
  on the lamp. Two rounds with no answer: "lamp didn't answer", with no
  command. The next round it answers: "ready". After a miss, it asks again
  30 s later, doubling up to 10 minutes.
- The C3 needs no change for this, and the S3-C3 protocol is unchanged
  (version 1).
- Tested on the lamp: no visible change while it was read every minute, Auto
  included; unplugged, the status said "lamp didn't answer" about 40 s
  later; plugged back in, "ready" at the next try.
- Files: `lib/link/`, `s3/components/radio/src/radio.c`,
  `s3/components/bridge/src/bridge.c`, `test/test_link.c`.

### C3 page: Wi-Fi block hidden during the forced password change (2026-12-29)

Found while redoing the screenshots.

- While the page still used `admin`, Settings showed the Wi-Fi block stuck on
  "Chargement…" (its API answers `403` until then). It is hidden now, like
  the MQTT block. `mqtt/tests/check.sh` checks every block of Settings.

### Docs: the Seeed XIAO ESP32C3 is tested (2026-12-28)

- The [Seeed XIAO ESP32C3](docs/wiring.md#seeed-xiao-esp32c3-tested), with an
  external antenna on its U.FL connector, works with the S3 Super Mini on the
  same `halo-mqtt.yaml`. Wiring: TX = D8 (GPIO8), RX = D5 (GPIO7), 5V on
  VUSB, GND; D7 is not GPIO7.
- The first flash of a C3 over USB is now tested, on that board
  ([installation](docs/installation.md#3-the-c3-wi-fi-mqtt-web-page)).
- The ESP32-C3 Super Mini Plus is still not tested.
- Files: `README.md`, `README.fr.md`, `docs/wiring.md`,
  `docs/installation.md`, `docs/troubleshooting.md`.

## mqtt-v1.2.0 (2026-12-28)

### C3: an Auto button on the web page (2026-12-28)

- **Auto button** in the Control tab, next to All off: it starts Auto like
  the remote's button, reads "Auto…" until the lamp confirms, then lights up
  with the badges; pressed again, it ends Auto at the levels shown. Greyed out
  while both zones are off. In French and English, and in demo mode.
- **`POST /api/set` takes `auto`** (`0` or `1`), applied after the zones, so
  `front=1&auto=1` lights the front and then starts Auto. `auto=1` while both
  zones are off answers `409` ("Allume une zone avant de lancer Auto"), and
  `auto` with `brightness` or `temperature` answers `400`.
- Only the C3 changes: the S3 of mqtt-v1.1.0 already sends Auto on request.
  Files: `mqtt/components/halo_web/`, `mqtt/web/index.html`,
  `mqtt/tests/web_check.cpp`, `mqtt/tests/check.cpp`.
- Control screenshots with the button; the other screenshots are unchanged (checked pixel by pixel).

## mqtt-v1.1.0 (2026-12-28)

### Auto: shown on the web page, MQTT `auto/state` and `auto/set`; the lamp read again after a favourite (2026-12-28)

Measured with the sniffer build first; see "Auto and favourite" in
[docs/protocol.md](docs/protocol.md).

- **S3: Auto from the lamp's answers.** The mode in bits `0x60` of the lamp's
  `FA` answer says Auto (`01`), set by hand (`11`) or favourite (`10`). The S3
  shows Auto only once the lamp has said so, and only until a brightness,
  temperature or favourite frame ends it; after any other frame it is unknown.
  STATE carries it (see below). The wire version is unchanged. Files: `lib/lamp/include/halo_lamp.h`, `lib/link/`,
  `lib/wire/src/halo_wire.c`.
- **S3: asks once the remote is quiet.** When the remote's frames leave
  something unknown (Auto, the levels after a favourite, the level Auto put back), the
  S3 asks the lamp once the remote has been quiet for 5 s. Before, after a
  favourite the levels stayed unknown until the next command or turn of the
  dial. Files: `lib/link/`, `s3/components/radio/src/radio.c`.
- **S3: a command that ends Auto keeps the other level.** On the way out of
  Auto, the lamp puts the other level back to its value before Auto. The S3 now
  sends the target's other level after it, so the lamp ends as the command said.
- **C3: Auto badge.** Next to Brightness and Colour temperature in the Control
  tab, in French and English. `/api/state` gains `"auto"`. Files:
  `mqtt/components/halo_bridge/`, `mqtt/components/halo_web/`,
  `mqtt/web/index.html`.
- **MQTT `auto/state` and `auto/set`.** `auto/state`: `1`, `0`, `-1` unknown,
  retained like the other states. `auto/set` = `1` puts the lamp in Auto with
  the zones lit now (ignored when both are off), `0` takes it out at the
  levels it shows. The S3 sends the remote's Auto frame (`E1 01`, or `E0 01`
  with the front only), then asks the lamp 5 s later. STATE now also says
  whether Auto is known (bit `0x10`), and SET asks for Auto (bit `0x20`).
  Files: `lib/lamp/src/halo_payload.c`, `lib/link/`, `lib/wire/`,
  `mqtt/components/halo_bridge/`, `mqtt/components/halo_mqtt/`.
- No command for favourite.
- Tests: `test/test_link.c` (a simulated lamp with Auto and favourite, the
  bench's frames), `test/test_wire.c`, `test/test_payload.c`, `mqtt/tests/`.
- **Documentation.** The READMEs open with the fix and the table of what this
  project adds to v1.0.0. Corrected: `esphome/` is no longer unchanged (its
  copies of `lib/` files follow), and `lib/wire` gained the Auto bits
  (compatibility in [docs/installation.md](docs/installation.md#7-going-back)).
  Control screenshots with the Auto badge, and `auto/state` = `-1` in
  [docs/troubleshooting.md](docs/troubleshooting.md). `halo_payload.h` gains
  its modification notice.

## mqtt-v1.0.0 (2026-12-28)

### S3 firmware: zone, brightness and temperature changes now show on the lamp

Fixes [ESPBoards/screenbar-halo-bridge#1](https://github.com/ESPBoards/screenbar-halo-bridge/issues/1).
With v1.0.0 most commands were ACKed but not shown on the lamp. On the bench,
2 of 8 zone steps worked, and those were the two "all off" steps. The lamp only
shows a new state once another frame follows it; only the power bit acts on a
single frame. See [docs/protocol.md](docs/protocol.md).

- **Send like the remote** (e3ebd01, 2026-12-27). When nothing went out for 3 s, two
  `FF 00` wake-ups 100 ms apart, then every state 3 times, 100 ms apart, each
  copy with a new PID and its own ACK. The state counts as shown once two
  copies are ACKed. A remote frame that changes the lamp cancels the copies
  still to come. Files: `lib/link/include/halo_link.h`,
  `lib/link/src/halo_link.c`, `s3/components/radio/src/radio.c`.
- **ACKs with data** (e3ebd01, 2026-12-27). The lamp's ACKs often carry 2 bytes;
  `halo_esb_is_ack()` now accepts them as well as empty ones, so they no longer
  count as missing. Files: `lib/lamp/include/halo_esb.h`,
  `lib/lamp/src/halo_esb.c`.
- **Sniffer build** (e3ebd01, 2026-12-27). `CONFIG_HALO_SNIFF`, off by default and
  layered with `s3/sdkconfig.sniff`: the radio listens from boot and prints
  every frame heard or sent on the S3's USB console. Files:
  `s3/components/radio/src/sniff.c`, `sniff.h`, `CMakeLists.txt`,
  `s3/main/Kconfig.projbuild`, `s3/sdkconfig.sniff`, and
  `listener_block_us()` in `s3/components/listener/`.
- **Ask the lamp what it shows** (ea97f18, 2026-12-27). After boot, after a command the
  lamp didn't answer, and when the C3 sends its config again, the S3 asks the
  way the remote does (`FE 00`, `FF 00`, `FD 00`, `FF 00`) and reads the
  answers in the lamp's ACKs. If something is still unknown, it asks again
  30 s later, the wait doubling up to 10 minutes. It also learns from the
  lamp's answers to the remote's own questions. Before, after a restart the
  bridge knew nothing about the lamp until the next command or a turn of the
  remote. Files: `lib/link/`, `s3/components/radio/src/radio.c`.
- **Learned state reported as a sync** (ea97f18, 2026-12-27). The S3 sends what it learned
  as a STATE with event SYNC, so the C3 and the serial protocol are unchanged.
  File: `s3/components/bridge/src/bridge.c`.
- **Turning on with other lights, without a flash** (b3d71ba, 2026-12-27).
  The power bit acts at once, with the lights the lamp remembers: off with both
  lights, then "back on", lit both and dropped the front about 100 ms later.
  When the lamp is off and must come on with other lights, the S3 now first
  sends an off frame carrying the new lights, with its copies, then the frame
  that turns it on. That adds about 0.3 s, on those changes only. On the
  lamp, the same sequence now lights the back only. `test_on_with_other_lights`
  fails without the change. Files: `lib/link/src/halo_link.c`,
  `test/test_link.c`.
- **Tests** (e3ebd01, ea97f18). `test/test_esb.c` covers ACKs with data.
  `test/test_link.c` covers copies, wake-ups and asking the lamp, and adds a
  soak against a lamp model that only applies a state on the next frame.
- **Modification notices** (e51e12c, 2026-12-27). Each firmware file changed since v1.0.0
  says so, with the date. The note shares the SPDX line, so no line number
  moves and the image is the same byte for byte.

### C3: MQTT and a web page (`mqtt/`, 845d065, 2026-12-27)

A new ESPHome configuration, `mqtt/halo-mqtt.yaml`, built on v1.0.0's
`halo_bridge` component, for MQTT clients such as Loxone instead of the Home
Assistant API. The upstream configuration `esphome/halo-bridge.yaml` is
unchanged.

- **`halo_mqtt`**: commands on `front/set`, `back/set`, `brightness/set` and
  `temperature/set`, retained states on the matching `/state` topics, plus
  `available`, `radio`, `radio/status`, `rssi` and `pair`, all under one
  prefix (`benq/halo` by default).
- **`halo_web`**: a page on port 80 with HTTP Digest authentication.
  - Starts as `admin`/`admin`; commands stay blocked until a new password is
    set.
  - Tabs: Control, Test (a guided test), Bridge (status), Log, and Settings
    (pairing with instructions; MQTT broker, port, user, password and
    prefix; the page password; the language).
  - French by default, English on request; the choice is kept in the
    browser.
  - A forgotten password: build with `reset_password: true` to bring back
    `admin`/`admin`, then remove it and flash again.
- **`halo_levels`**: the states echo the colour temperature or brightness
  that was sent (3400 K stays 3400, not 3401). After a change with the
  remote, they show the roundest value in the lamp's step, which sent back
  as a command leaves the lamp where it is.
- **`halo_bridge`**: a copy of v1.0.0's component, changed to work with
  `halo_mqtt` and `halo_levels`.
- **`mqtt/tests/check.sh`**: level round trips for every percent and
  kelvin, the page's API, the MQTT rules, and an English translation for every
  message the API can send.
- `mqtt/secrets.example.yaml` holds placeholders only; `mqtt/secrets.yaml`
  is ignored by git.
- **Page texts** (8a3a0ef, 2026-12-28).
  - The note under the lamp now says where the state comes from: what the
    bridge sent or heard, and what the lamp answered.
  - The guided test says "Copy the report, for example for an issue."
  - The MQTT settings error, "Impossible d'enregistrer les réglages MQTT",
    has an English text ("Couldn't save the MQTT settings").
  - `check.sh` now also reads the messages `halo_mqtt` returns, so a new
    message without an English text fails the tests.

### Documentation and repository

- English and French READMEs; `docs/` (installation, wiring, pairing, web
  page, MQTT (with a Loxone section), API, protocol, troubleshooting, development,
  screenshots); this changelog, `CREDITS.md`, `CONTRIBUTING.md`, `SECURITY.md`
  and issue templates.
- **CI** (`.github/workflows/test.yml`). On top of upstream's host tests and
  Home Assistant C3 build, it runs:
  - `mqtt/tests/check.sh`, and
    `make check-copies ESPHOME_DIR=mqtt/components/halo_bridge`;
  - the `mqtt/` C3 build with ESPHome 2026.9.1 and the example secrets;
  - the S3 build, normal and sniffer, at the pinned ESP-IDF commit.

  No binaries are published.
- Upstream's README (main at de2406e) is kept as [README.upstream.md](README.upstream.md).
- `.gitignore`: `mqtt/secrets.yaml`, `mqtt/.esphome/` and `*.bin`.

### Not merged from upstream

`upstream/main` has two commits after v1.0.0. Both change documentation and
comments only, and neither touches the fix:

- 67deba5 (2026-11-15): credits, ring mode documented upstream too, author
  of the PHY warning.
- de2406e (2026-12-12): README, lamps paired to the same remote are switched
  together.

README.upstream.md is taken from `upstream/main`, so it includes both.
