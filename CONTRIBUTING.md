# Contributing

Thanks for helping. Issues and pull requests are welcome in English or French.

## Before you open an issue

- Use the issue templates: they ask for the versions and the setup.
- **Never post your lamp's address**, your Wi-Fi or MQTT settings, or your
  page password. The lamp address shows up in the C3's logs and in
  the sniffer's output. Replace it with `<ADDR>` before you
  paste anything.
- Say what you saw on the lamp, not only what MQTT or the page reported: the
  bug this repository fixes was ACKed frames that the lamp didn't show.

## Repository layout

The layout of v1.0.0 is described in
[README.upstream.md](README.upstream.md#development). This repository adds:

| Path | What it is |
|---|---|
| `mqtt/halo-mqtt.yaml` | The C3 configuration: MQTT and the web page |
| `mqtt/components/halo_bridge` | v1.0.0's component, changed for MQTT and `halo_levels` |
| `mqtt/components/halo_mqtt` | Topics, commands and states |
| `mqtt/components/halo_web` | The page's HTTP API, authentication and settings |
| `mqtt/web/index.html` | The page, embedded into the C3 firmware at build time |
| `mqtt/tests` | Host checks for the three components and the page |
| `s3/sdkconfig.sniff` | Sniffer build options |
| `docs/` | Installation, wiring, usage and protocol notes |

## Checks

No hardware or ESP-IDF needed:

```sh
make test                  # host tests for lib/, and the esphome/ copies
sh mqtt/tests/check.sh   # levels, page API, MQTT rules, translations
make check-copies ESPHOME_DIR=mqtt/components/halo_bridge
```

All three must pass before a pull request; CI runs them too.

## Shared files

The C3 components keep copies of five `lib/` files, because ESPHome copies
only the component folder: `halo_lamp.h`, `halo_payload.h`, `halo_payload.c`,
`halo_wire.h`, `halo_wire.c`.

- `make sync` refreshes the copies in `esphome/components/halo_bridge/`, and
  `make test` fails if they drifted.
- `mqtt/components/halo_bridge/` keeps the same copies. Refresh and check
  them with the same targets, which CI runs too:

  ```sh
  make sync ESPHOME_DIR=mqtt/components/halo_bridge
  make check-copies ESPHOME_DIR=mqtt/components/halo_bridge
  ```

- A change to `lib/wire` changes the serial protocol: both boards need the
  new firmware.

## Building

See [docs/installation.md](docs/installation.md) for the exact versions. The
S3 needs one specific ESP-IDF commit, because the radio uses private PHY
functions.

### The sniffer

To see what the lamp and its remote send, build the S3 with the sniffer, in
a shell where ESP-IDF's `export.sh` has run:

```sh
cd s3
idf.py -B build-sniff -D SDKCONFIG=build-sniff/sdkconfig \
  -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.sniff" build
idf.py -B build-sniff -p PORT flash monitor
```

The radio then listens from boot and prints a `SNIFF` line for every frame
heard or sent on the S3's USB console. Those lines include the lamp's
address, so share payloads only. Flash the normal build afterwards:
`idf.py -p PORT flash` from `s3/`.

## Pull requests

- One subject per pull request. Explain why, with what you measured on a lamp
  when the change touches the radio.
- New source files start with an SPDX line:
  `SPDX-License-Identifier: GPL-3.0-only`.
- A file you change says so, with the date, as the GPL asks. In S3 firmware
  sources, put the note on the SPDX line itself. That way no line number
  moves, and an assert's `__LINE__` doesn't change the image.
- Never commit `mqtt/secrets.yaml`, `.esphome/`, firmware images (`*.bin`)
  or logs. `.gitignore` covers the first three.
- Don't reuse the CC BY-NC images of `docs/img` in new documents.

## Licence

By contributing you agree that your work is released under GPL-3.0-only, the
licence of this repository (see [LICENSE](LICENSE)).
