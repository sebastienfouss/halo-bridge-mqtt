# Hardware and wiring

## What you need

| Part | Role |
|---|---|
| [ESP32-S3 Super Mini](https://www.espboards.dev/esp32/esp32-s3-super-mini/) | Radio: talks to the lamp at 2405 MHz through its own 2.4 GHz radio |
| [ESP32-C3 Super Mini](https://www.espboards.dev/esp32/esp32-c3-super-mini/) or [Seeed XIAO ESP32C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/) | Wi-Fi: MQTT and the web page. The XIAO takes an external antenna ([below](#seeed-xiao-esp32c3-tested)) |
| 4 wires | 5V, GND and the two serial lines between the boards |
| 1 USB-C cable and a USB power supply | Powers both boards, through either one |
| BenQ ScreenBar Halo (1st generation) and its remote | The lamp, and the remote the bridge pairs with |

We tested with one lamp and one remote, and with each of the two C3 boards.

## Wiring

Unplug the USB cable before you touch the wires.

| ESP32-C3 | XIAO ESP32C3 | direction | ESP32-S3 |
|---|---|:---:|---|
| 5V | VUSB | — | 5V |
| GND | GND | — | GND |
| GPIO8 (TX) | D8 | → | GPIO2 (RX) |
| GPIO7 (RX) | D5 | ← | GPIO1 (TX) |

On the XIAO, the pin labels (D5, D8…) are not GPIO numbers: RX is D5
(GPIO7), and D7 is not GPIO7.

```mermaid
flowchart LR
  subgraph C3["ESP32-C3 (Super Mini or XIAO)"]
    a5["5V (XIAO: VUSB)"]
    ag[GND]
    a8["GPIO8 TX (XIAO: D8)"]
    a7["GPIO7 RX (XIAO: D5)"]
  end
  subgraph S3["ESP32-S3 Super Mini"]
    b5[5V]
    bg[GND]
    b2[GPIO2 RX]
    b1[GPIO1 TX]
  end
  a5 --- b5
  ag --- bg
  a8 --> b2
  b1 --> a7
```

Where the pins come from:
- C3: `uart:` in `mqtt/halo-mqtt.yaml` (`tx_pin: GPIO8`, `rx_pin: GPIO7`,
  `baud_rate: 115200`). Both C3 boards run this file unchanged.
- S3: `s3/main/Kconfig.projbuild` (UART1, TX GPIO1 and RX GPIO2 by default;
  `s3/sdkconfig.defaults` keeps them). The S3 always runs at 115200 baud
  (`s3/components/bridge/src/bridge.c`).

To use other pins, change `uart:` on the C3 and **Halo bridge** in
`(cd s3 && idf.py menuconfig)` on the S3. The Kconfig help lists the S3 pins
to avoid: 43/44 (the ROM prints its boot text there), 19/20 (USB), 26–32
(flash), and 22–25, which the S3 doesn't have.

## Power

**Plug in one USB cable at a time.** Either board powers both through the 5V
wire. We ran the bridge from the C3's cable and from the S3's: both work.
To flash a board, unplug the other board's cable first.

The C3 Super Mini's blue LED is on GPIO8
([espboards.dev](https://www.espboards.dev/esp32/esp32-c3-super-mini/)).
That pin is the C3's TX here, so the LED flickers with serial traffic.
GPIO8 is also a strapping pin; ESPHome warns about it, and it caused no
trouble in our tests.

No reset wire is needed: the S3 restarts itself if it hangs. The task
watchdog catches a stuck task (`s3/sdkconfig.defaults`), and `check_deaf()`
in `s3/components/radio/src/radio.c` restarts the S3 when its radio delivers
no samples for 5 seconds while it should be listening.

## Soldering the two boards together (optional)

The upstream README describes a stack, with drawings, in
[README.upstream.md](../README.upstream.md). In short:
- both boards face up with their USB ends together, so the four pins line up
  on the same edge holes;
- the S3 goes on top, which keeps its USB port reachable for reflashing and its
  antenna clear;
- flash the C3 first, because after that it updates over Wi-Fi;
- solder only the four pins;
- keep more than 3.3 mm between the boards (the height of the C3's USB-C
  socket), with insulating tape under the S3, whose back has bare pads.

With the C3 soldered on, flash the S3 with `--before usb-reset` (see
[installation](installation.md#flash)). We have not built this stack
ourselves.

## A C3 with an external antenna

The C3 is the board that needs a good Wi-Fi signal (see
[troubleshooting](troubleshooting.md#commands-sometimes-get-lost)).

### Seeed XIAO ESP32C3: tested

The [Seeed XIAO ESP32C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/) works with the S3 Super Mini (tested on
2026-12-28, with one lamp and one remote):
- **Antenna**: an external antenna on its U.FL connector.
- **Pins**: TX = D8 (GPIO8), RX = D5 (GPIO7), 5V on VUSB, and GND. D7 is not
  GPIO7.
- **Firmware**: the same `halo-mqtt.yaml`, unchanged, `output_power: 17dB`
  included. Its first flash was over USB (see
  [installation](installation.md#3-the-c3-wi-fi-mqtt-web-page)).

### ESP32-C3 Super Mini Plus: not tested

Another external-antenna board is the
[ESP32-C3 Super Mini Plus](https://www.espboards.dev/esp32/esp32-c3-super-mini-plus/).
Nobody has tried it with this bridge. Here is what its espboards.dev page says
(read on 2026-12-27):
- **Pins**: the same 16 pins in the same order as the Super Mini (5V, GND,
  3V3, GPIO0 to GPIO10, GPIO21, GPIO20). The four wires land on the same pins.
- **Antenna**: a U.FL (IPEX) connector, usually sold with an FPC antenna. The
  page says to "solder the jumper pad to enable" it.
- **GPIO8**: besides the blue LED, it drives a WS2812 RGB LED. With GPIO8 as
  the UART TX pin, expect that LED to react to serial traffic. We don't know
  what it shows or whether it affects the link.
- **Wi-Fi power**: `halo-mqtt.yaml` sets `output_power: 17dB`. Upstream's
  example config lowers it to `8.5dB`, for C3 boards that can't join Wi-Fi at
  full power.

Before you rely on it, check the board you received: its silkscreen, the
jumper, and which LED is on GPIO8.
