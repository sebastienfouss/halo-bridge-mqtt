# Development

## Layout

| Folder | What it holds |
|---|---|
| `lib/` | Pure C without ESP-IDF, tested on a PC. Each folder is also an ESP-IDF component: `lamp` (the lamp's radio frames, payload bits, lamp state), `modem` (modulator, demodulator, frame detector, listener), `link` (what to send to the lamp, retries, copies, wake-ups, questions), `wire` (the serial protocol between the C3 and the S3). |
| `s3/` | The S3's ESP-IDF project. `components/phy_s3` is the radio access, adapted from other projects and frozen. `components/listener` captures and decodes. `components/radio` is the radio task, with the optional sniffer in `sniff.c`. `components/bridge` is the serial link to the C3. |
| `esphome/` | Upstream's C3 firmware for Home Assistant. Only its copies of `lib/` files changed (`halo_lamp.h`, `halo_payload.c`, `halo_payload.h`, `halo_wire.c`); `make sync` keeps them in step and `make test` checks them. |
| `mqtt/` | This fork's C3 firmware: `halo-mqtt.yaml`; `components/halo_bridge` (upstream's component, with `halo_levels` and the changes for MQTT); `components/halo_mqtt` (topics and settings); `components/halo_web` (web page and API); `web/index.html`; `tests/`. |
| `test/` | Host tests for `lib/`, with a simulated radio channel. |
| `tools/` | Upstream's dev tools: a PC stand-in for the C3, an S3 bench firmware, a capture replay ([tools/README.md](../tools/README.md)). |
| `docs/` | These pages. `docs/img` holds upstream's pictures, with their own licence ([docs/img/README.md](img/README.md)). |

## Tests

From the repository root:

```sh
make test                                                    # lib/ on the PC, and esphome/'s copies of lib/ files
make check-copies ESPHOME_DIR=mqtt/components/halo_bridge  # the same copies in mqtt/
sh mqtt/tests/check.sh                                     # mqtt/'s C3 code
make replay                                                  # builds the capture replay tool
```

`make test` runs eight suites. `mqtt/tests/check.sh` needs `cc` and `c++`.
It passes with Apple clang and with GCC 15. It checks:
- the value conversions and level round trips of `halo_bridge.cpp`;
- the mode (`halo_mode.cpp`): what `mode/state` shows after commands, the
  remote and Auto, and which echoes are held or dropped;
- the web API logic (`halo_web_logic.cpp`);
- the MQTT logic (`halo_mqtt_logic.cpp`);
- that the page has an English translation for every message the C3's API can
  send.

The script cuts the functions from `int HaloBridge::observed` up to
`void HaloBridge::start_pairing` out of `halo_bridge.cpp`, so keep them in
that order.

**Copies of `lib/` files.** ESPHome only copies a component's own folder, so
the C3 components keep copies of five `lib/lamp` and `lib/wire` files. After
you change one, refresh both copies:

```sh
make sync
make sync ESPHOME_DIR=mqtt/components/halo_bridge
```

We ran the second form with `check-copies`, not with `sync`. The CI checks
both copies. `halo_bridge.cpp` and `halo_bridge.h` differ between `esphome/`
and `mqtt/` on purpose.

## The web page

The page is one file, `mqtt/web/index.html`. When you build the C3,
`halo_web` gzips it into the firmware, with a fixed timestamp so that an
unchanged page gives the same bytes.

Open the file straight from disk, or add `?demo` to its address, and it runs
in demo mode: it contacts no bridge and simulates one. The texts live in
`TEXTES.fr` and `TEXTES.en`. The C3's API answers in French, and the page
translates its messages (`ERREURS_EN`). `check.sh` fails if a message has no
translation.

For screenshots with headless Chrome, use a window at least 500 px wide.
Narrower windows came out cropped.

## The sniffer build

`CONFIG_HALO_SNIFF` (in `s3/sdkconfig.sniff`) makes the S3 listen from boot,
without waiting for the C3, and print one line per frame on its USB console:
the remote's frames and wake-ups, the lamp's ACKs, and the S3's own frames.

```sh
(cd s3 && idf.py -B build-sniff -D SDKCONFIG=build-sniff/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.sniff" build)
(cd s3/build-sniff && esptool --chip esp32s3 -p PORT --before usb-reset write-flash @flash_args)
```

The lines start with:
- `SNIFF RX`: a frame heard;
- `SNIFF TX`: a frame sent, with its try number and whether it was ACKed;
- `SNIFF CAP`: the frames found in the capture right after a send, where the
  ACK should be;
- `SNIFF LOST`: lines dropped.

Each frame shows its address, PID, `no_ack` flag and payload. We read them with a small pyserial script; any
serial monitor on the S3's port works. The sniffer build still works as the
bridge: we ran the eight-step test with it. To go back, flash the normal
build.

The lines include your remote's address. Remove it before you share a capture.
[Protocol notes](protocol.md) only show payloads.

## Comparing a rebuilt S3 image

To check a board without writing to it, run this from `s3/build`:

```sh
esptool --chip esp32s3 -p PORT --before usb-reset verify-flash \
  0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 halo_bridge_s3.bin
```

To compare two app images, skip two parts:
- bytes 32 to 287, the app description: version from `git describe`, build
  date and time;
- the last 48 bytes, the checksum and hash.

Our rebuilds of the same sources matched byte for byte outside those parts.

A comment can change the binary. When lines move, the line numbers in
`configASSERT` and `ESP_ERROR_CHECK` change too. That's why the modification
notices in the firmware's C files share line 1 with the SPDX comment. With
them there, the rebuild matched the flashed image.

## Conventions

- Every source file starts with `SPDX-License-Identifier: GPL-3.0-only`.
- An upstream file changed here carries a dated notice, such as
  `Modified 2026-12-27 (halo-bridge-mqtt): …`. New files and blocks say
  `Added 2026-12-27`.
- `lib/` builds as C11 with `-Wall -Wextra -Wpedantic -Werror`. The `mqtt/`
  tests build as C++17 with `-Wall -Wextra -Werror`.
- `phy_s3.c` is frozen: its header says to change nothing without testing on
  real hardware.
- Comments say why, not what.
- Git never gets `secrets.yaml`, `.esphome/`, logs or `.bin` files
  (`.gitignore`).
- On hardware: one change at a time, and one USB cable at a time.
