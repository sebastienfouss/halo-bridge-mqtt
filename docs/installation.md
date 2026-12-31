# Installation

Two ways to put the firmware on the boards:

- **The release images** (mqtt-v2.0.0 and later): esptool and two USB
  writes, no toolchain. See [the release images](#the-release-images).
- **From source**: sections 1 to 3.

Then set the bridge up from its own Wi-Fi network and its web page
([first start](#4-first-start)). Wire the boards first: see
[wiring](wiring.md).

The ESPBoards v1.0.0 S3 image doesn't have this fork's fix: use this
repository's image, or build it here.

## What was tested

Everything on this page ran on one machine:

| Item | Version |
|---|---|
| System | macOS 26.5.2 (25F84), Apple silicon (arm64) |
| ESP-IDF | commit `25fe69f946311abdaf9ad56591f25fedbc20ac98` (master, `v6.1-dev-6376`) |
| Python for ESP-IDF | 3.12.14 (Homebrew `python@3.12`) |
| ESP-IDF tools | `xtensa-esp-elf-gcc` 16.1.0 (`esp-16.1.0_20260609`), cmake 4.0.3, ninja 1.12.1 |
| ESPHome | 2026.9.1, in a virtualenv with Python 3.12.14 |
| esptool, for the S3 and the release images | 5.3.1, which ESPHome 2026.9.1 pins and installs |

Not tested: Linux and Windows. The CI builds both firmwares on Ubuntu, but
nobody has flashed a board from Linux or Windows.

## The release images

Each release from mqtt-v2.0.0 on has two images, each written at 0x0:

| File | Board | Holds |
|---|---|---|
| `halo-bridge-s3.bin` | ESP32-S3 | bootloader, partition table, app |
| `halo-bridge-c3.factory.bin` | ESP32-C3 | bootloader, partition table, OTA data, app |

Neither holds a secret: the Wi-Fi comes from the bridge's own network, the
rest from the page. Check them against the SHA-256 sums in the release notes:
`shasum -a 256 *.bin`.

You need esptool (`pip install esptool`; we used 5.3.1). Plug in **only** the
S3's USB cable (finding `PORT`: [below](#flash)):

```sh
esptool --chip esp32s3 -p PORT erase-flash
esptool --chip esp32s3 -p PORT --before usb-reset write-flash 0x0 halo-bridge-s3.bin
```

Unplug it, then plug in **only** the C3's cable:

```sh
esptool --chip esp32c3 -p PORT erase-flash
esptool --chip esp32c3 -p PORT write-flash 0x0 halo-bridge-c3.factory.bin
```

`erase-flash` also clears what the boards saved: the paired lamp, the page's
password, the Wi-Fi and the MQTT settings. Then go to
[first start](#4-first-start).

Tested on 2026-12-29 on our S3 Super Mini and XIAO ESP32C3, with esptool
5.3.1 on macOS:
- **From scratch:** the S3 with these two commands; the C3 with the same
  erase and write, run with `--before no-reset` right after a read of its
  flash. The bridge then went through first start (access point, Wi-Fi,
  password, pairing, MQTT) and drove the lamp. The S3 image is the
  release's; the C3 image was built one commit earlier, whose page still
  showed the Wi-Fi block during the forced password change.
- **Without erasing:** the release's C3 image, written over that one with
  the `write-flash` command above. The C3 kept its Wi-Fi, page password,
  MQTT settings and pairing, was back on MQTT 11 s later, and drove the
  lamp.

Writing the S3 image without erasing was not tested.

**mqtt-v2.1.0:** the S3 image is mqtt-v2.0.0's, unchanged (same SHA-256): the S3
code is the same. In the C3 image, the app is byte for byte the build our C3
ran for the tests of 2026-12-31, which we put on over Wi-Fi. The rest of the
image (bootloader, partition table, OTA data) is byte for byte mqtt-v2.0.0's.
We didn't write this C3 image over USB.

## 1. Get the code

```sh
git clone https://github.com/sebastienfouss/halo-bridge-mqtt
cd halo-bridge-mqtt
```

Run the later blocks from the repository root unless they say otherwise.

## 2. The S3 (radio)

### Why one exact ESP-IDF commit

The radio code (`s3/components/phy_s3/src/phy_s3.c`) calls private PHY
functions such as `force_tx_gain`, `set_chanfreq` and `set_rf_freq_offset`,
and wraps two more at link time (`chip_v7_set_chan_ana`,
`set_rx_gain_cal_dc`). They are not a public API. `s3/sdkconfig.defaults`
turns on `CONFIG_ESP_PHY_ENABLE_CERT_TEST` and `CONFIG_ESP_PHY_DEBUG`,
because those calls only exist with these options. The upstream README warns
that the functions only exist in this build and that another version can fail
silently. We built with no other version.

### Install ESP-IDF at that commit

Use a shell without the ESPHome virtualenv active. We ran this with
Homebrew's Python 3.12 first in `PATH`:

```sh
mkdir -p ~/esp/esp-idf-halo
cd ~/esp/esp-idf-halo
git init -q
git remote add origin https://github.com/espressif/esp-idf
git fetch --depth 1 origin 25fe69f946311abdaf9ad56591f25fedbc20ac98
git checkout -q FETCH_HEAD
git submodule update --init --recursive --depth 1 --jobs 8
./install.sh esp32s3
python3 tools/idf_tools.py install cmake ninja
. ./export.sh
```

This fetches only that commit, not the whole history. `install.sh esp32s3`
did not install cmake or ninja, so the first build failed until the
`idf_tools.py` line added them. A full `git clone` followed by
`git checkout 25fe69f946311abdaf9ad56591f25fedbc20ac98` and
`git submodule update --init --recursive` should give the same tree; we did
not try it.

Without the tags, ESP-IDF calls itself `v6.2.0` (from its version header)
instead of `v6.1-dev-6376`. Only the version text in the image changes.

On Windows, ESP-IDF uses `install.bat esp32s3` and `export.bat` instead (not
tested).

### Build

In the shell where `export.sh` ran, from the repository root:

```sh
(cd s3 && idf.py build)
```

Our build had no compiler warnings. The app is about 660 KB
(`s3/build/halo_bridge_s3.bin`), with 36 % of its partition free.

### Flash

Plug in **only** the S3's USB cable. Each board powers both, so never
connect the two cables at the same time.

```sh
(cd s3/build && esptool --chip esp32s3 -p PORT --before usb-reset write-flash @flash_args)
```

This writes the bootloader (0x0), the partition table (0x8000) and the app
(0x10000), checks each hash, and restarts the S3. It does not touch the NVS.
`--before usb-reset` resets the S3 into its bootloader over USB. It also works
when the C3 is soldered to it, where the normal reset fails (upstream README).
We always flashed this way; `idf.py flash` was not tried.

**Finding `PORT`.** On macOS, with only the S3 plugged in:

```sh
ls /dev/cu.usbmodem*
```

One port appears. Linux uses `/dev/ttyACM…` and Windows `COM…` (upstream
README; not tested).

**Bootloader mode.** We never needed the buttons. If esptool still can't
connect, hold the S3's BOOT button while you plug in the cable: that starts
the chip's standard download mode.

## 3. The C3 (Wi-Fi, MQTT, web page)

Open a **new** shell, where ESP-IDF's `export.sh` has not run. Otherwise,
says the upstream README, ESPHome picks up the wrong IDF. We always ran
ESPHome with `IDF_PATH` unset.

```sh
python3.12 -m venv ~/.venv-esphome
. ~/.venv-esphome/bin/activate
pip install esphome==2026.9.1
```

This also installs esptool 5.3.1, used above for the S3. Our virtualenv already
existed, so these three lines were not run from scratch. Then:

```sh
cd mqtt
esphome config halo-mqtt.yaml
esphome compile halo-mqtt.yaml
```

`halo-mqtt.yaml` holds no secret and needs no `secrets.yaml`: the Wi-Fi comes
from the bridge's own network at first start, the MQTT settings and the page's
password from the page. The same image fits every bridge.

`esphome config` reports the configuration valid, with three warnings:
- GPIO8 is a strapping pin: it is the UART TX pin, and it worked in our tests.
- Two notes about how ESPHome redacts the fields named `password` and
  `reset_password` in its output. They don't affect the build.

`esphome compile` built without warnings: RAM 34.4 %, flash 58.3 %. The first
compile downloads ESPHome's own ESP-IDF, 2.8 GB on our Mac (in
`~/Library/Caches/esphome`).

**First flash, over USB.** Plug in only the C3's cable:

```sh
esphome run halo-mqtt.yaml --device PORT
```

We tested it once, on a new
[Seeed XIAO ESP32C3](wiring.md#seeed-xiao-esp32c3-tested): the image built by
`esphome compile`, uploaded with `esphome upload halo-mqtt.yaml --device PORT`.
We had erased the board first with `esptool --port PORT erase_flash`
(esptool 5.3.1); we didn't try without. The port shows up the same way as the
S3's (`/dev/cu.usbmodem…` on macOS).

### Updates over Wi-Fi (OTA)

First close every tab open on the bridge's page, on every browser and the
phone, and wait about 30 s. With tabs open, the C3 can run out of network
sockets and refuse the upload (see
[troubleshooting](troubleshooting.md#page-or-ota-refused-while-ping-and-mqtt-work)).

The C3 takes updates with the **page's password**. `esphome upload` reads it
from the `ota_password` substitution, which is empty in the image:

```sh
esphome compile halo-mqtt.yaml
read -rs PW    # the page's password, not shown as you type
esphome -s ota_password "$PW" upload halo-mqtt.yaml --device 192.0.2.20
unset PW
```

`192.0.2.20` stands for the C3's IP address, which you can find in your
router. The upload goes to port 3232. We tested the page's password (accepted)
and a wrong one (`Authentication invalid`). While the page's password is
still `admin`, the C3 refuses every update over Wi-Fi: its OTA password is
then random (from the code, `update_ota_password_()`; not tried on a board).
An upload took between 7 s and 198 s, depending on the Wi-Fi signal. The C3
then restarts; MQTT was back less than half a minute later.

### Upgrading from mqtt-v2.0.0

Update the C3 over Wi-Fi, as above. The S3 doesn't change. Our C3 kept its
Wi-Fi, page password, MQTT settings and pairing, and published its states
again less than half a minute after the upload (2026-12-31).

### Upgrading from mqtt-v1.2.0 or earlier

Up to mqtt-v1.2.0, the C3 was built with `secrets.yaml`: the Wi-Fi, the MQTT
broker and the OTA password. From mqtt-v2.0.0 on, the image holds none of
them. This is what our bridge went through on 2026-12-29:

1. Update the S3 over USB (section 2). Its lamp pairing is kept: the C3
   holds it.
2. Update the C3 over Wi-Fi one last time with the **old** password:
   `esphome -s ota_password "$OLD" upload halo-mqtt.yaml --device <address>`,
   with `OLD` set to the `ota_password` the running C3 was built with.
3. The C3 restarts with no Wi-Fi saved and opens its own network: set the
   Wi-Fi from it ([first start](#4-first-start), step 2).
4. If the MQTT broker came from `secrets.yaml`, enter it in **Settings →
   MQTT client**: MQTT stays off until then. Settings saved from the page
   before are kept.
5. The page's password is kept, and from now on it is also the OTA password.
   `secrets.yaml` is no longer read.

## 4. First start

1. Power the bridge with one USB cable, on either board.
2. **Wi-Fi.** With no network saved, the C3 opens its own Wi-Fi network,
   with no password: `halo-bridge-` and the last 6 characters of its MAC
   address. Join it with a phone: the phone shows the bridge's Wi-Fi page (else open
   `http://192.168.4.1/`). Pick your network, enter its password and press
   **Connect**. The C3 joins it and closes its own network. With a wrong
   password, its network stays: join it again and check the password.
3. Open `http://halo-bridge-xxxxxx.local/`, with the same 6 characters, or
   the C3's address from your router.
4. Log in with `admin` / `admin`. The page then asks for a new password:
   8 to 64 characters, no accents, other than `admin`. Until you change it, the page's
   commands answer `403`. MQTT works either way.
5. **Settings → Pairing**: press Pair, then turn the remote's dial several
   notches within 30 seconds (see [pairing](pairing.md)).
6. **Settings → MQTT client**: broker, port, user, password and topic prefix
   (default `benq/halo`). MQTT stays off until a broker is saved. Saving
   restarts the bridge, which is offline for about fifteen seconds.
   **Turn MQTT off** goes back to no broker. Topics: [MQTT](mqtt.md).
7. **Settings → Language**: Français (the default) or English. Each browser
   keeps its own choice.

The page is described in [web page](web-ui.md).

## 5. Forgotten page password

In `halo-mqtt.yaml`:

```yaml
halo_web:
  page: web/index.html
  reset_password: true
```

1. Flash the C3 **over USB** with that line: an update over Wi-Fi needs the
   page's password.
2. Log in with `admin` / `admin` and choose a new password. While the line
   is there, every restart brings the password back to `admin`.
3. Remove the line, or set it to `false`, and flash again: over Wi-Fi now,
   with the new password.

This follows the code (`load_password_()` and `update_ota_password_()` in
`mqtt/components/halo_web/halo_web.cpp`); it was not tried on a board.

## 6. Problems we actually hit

- **`idf.py build` fails because cmake is missing.** `install.sh esp32s3`
  doesn't install it. Fix: `python3 tools/idf_tools.py install cmake ninja`
  in the ESP-IDF folder, then `. ./export.sh` again.
- **ESP-IDF reports `v6.2.0`.** This is expected with a fetch that has no
  tags (see above).
- **A slow OTA (198 s)** with a weak signal; the same upload took 11.5 s
  later.
- **The C3 dropping off the MQTT broker** every 20 to 40 s with a weak
  signal. See [troubleshooting](troubleshooting.md#commands-sometimes-get-lost).

## 7. Going back

**The S3, to ESPBoards v1.0.0.** Download
`screenbar-halo-bridge-s3-v1.0.0.bin` from the
[v1.0.0 release](https://github.com/ESPBoards/screenbar-halo-bridge/releases/tag/v1.0.0),
then, with only the S3 plugged in:

```sh
esptool --chip esp32s3 -p PORT --before usb-reset write-flash 0x0 screenbar-halo-bridge-s3-v1.0.0.bin
```

This is upstream's command. That merged image also covers the NVS. We did not
run it: we only checked, read-only with `esptool verify-flash`, that the S3
matched v1.0.0's bootloader, partition table and app before our first flash.
The C3 and the S3 speak serial protocol version 1 in both versions, so each
accepts the other. Since mqtt-v1.1.0, `lib/wire/src/halo_wire.c` adds two bits
for Auto to the lights byte (`0x10` and `0x20`), which older code ignores:
with an S3 older than mqtt-v1.1.0, `auto/state` stays `-1` and `auto/set` is
ignored; with an older C3, Auto just doesn't show. An earlier version of this repository's C3
firmware ran against the v1.0.0 S3 during our diagnosis, with the zone-change
bug this fork fixes.

**The C3, to upstream's Home Assistant firmware.** Check out the `v1.0.0` tag
of [ESPBoards/screenbar-halo-bridge](https://github.com/ESPBoards/screenbar-halo-bridge)
and follow its README (`esphome/halo-bridge.yaml`, which needs its own
`secrets.yaml` with an API key). Not tested here.
