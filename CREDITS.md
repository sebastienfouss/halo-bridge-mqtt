# Credits

## The base

- [ESPBoards/screenbar-halo-bridge](https://github.com/ESPBoards/screenbar-halo-bridge),
  by ESPBoards: everything this repository is built on. That is the S3 radio
  firmware, the C3 ESPHome component, the serial protocol between them, the
  lamp library and its tests, the wiring diagrams and photos in `docs/img`.
  This repository starts from its
  [v1.0.0](https://github.com/ESPBoards/screenbar-halo-bridge/releases/tag/v1.0.0)
  and keeps its history.
  - Full write-up with wiring diagrams and Home Assistant setup:
    [BenQ ScreenBar Halo in Home Assistant](https://www.espboards.dev/blog/benq-screenbar-halo-home-assistant/)
    on espboards.dev.
  - Board pages:
    [ESP32-S3 Super Mini](https://www.espboards.dev/esp32/esp32-s3-super-mini/)
    and [ESP32-C3 Super Mini](https://www.espboards.dev/esp32/esp32-c3-super-mini/).

## Upstream's own credits

The upstream README credits these projects for the S3 radio code. Their roles
are copied from it:

- [ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr) (f86da81): radio
  initialisation and tuning, DC calibration tracking, the reserved RF SRAM
  layout and linker guards.
- [cyber-murmel/esp-sdr-zephyr](https://github.com/cyber-murmel/esp-sdr-zephyr)
  (v0.1.3): DAC register sequencing and SRAM bank playback.
- [Junyi-99/halo-esp32s3](https://github.com/Junyi-99/halo-esp32s3) (121344e):
  the ESP32-S3 extraction that `s3/components/phy_s3/src/phy_s3.c` follows.
- [Junyi-99/halo-nrf52840](https://github.com/Junyi-99/halo-nrf52840): the
  colour temperature range.
- [Djoko-cli/benq-screenbar-halo-matter](https://github.com/Djoko-cli/benq-screenbar-halo-matter):
  first documented the Halo 1 frame format. Upstream uses only protocol facts,
  checked against its own captures, with no code or text copied.

esp-sdr and esp-sdr-zephyr also document the ADC's ring (circular) capture
mode. Upstream found it on its own; the cycle-timed bank flips are upstream's.

## What this repository adds

- **S3:** state frames sent the way the remote sends them, so the lamp shows
  every command; the lamp query after boot; zones set while the lamp is still
  off, so turning it on with other zones doesn't light the old ones first; and
  a sniffer build. The changes are worked out from captures of the lamp and its
  own remote, made with that sniffer: see [docs/protocol.md](docs/protocol.md).
- **C3:** the `mqtt/` ESPHome configuration, built on upstream's `halo_bridge`
  component:
  - `halo_mqtt`: MQTT instead of the Home Assistant API, for any broker and
    client;
  - `halo_web`: a web server on the C3 with a page to control the lamp, run a
    guided test, see the bridge's status and change the settings (pairing,
    MQTT client and topic prefix, page password), in French or English, behind
    Digest authentication;
  - `halo_levels`: states that echo the brightness or colour temperature that
    was sent.
- Tests for these components, and CI that also builds both firmwares.

The bug this fixes is
[ESPBoards/screenbar-halo-bridge#1](https://github.com/ESPBoards/screenbar-halo-bridge/issues/1).

## Tools

- [ESP-IDF](https://github.com/espressif/esp-idf) builds the S3 firmware.
- [ESPHome](https://esphome.io) builds the C3 firmware.

## Licences

GPL-3.0-only (see [LICENSE](LICENSE)), as upstream. The exception is the
wiring diagrams in `docs/img`: (c) espboards.dev, CC BY-NC 4.0 (see
[docs/img/README.md](docs/img/README.md)).
