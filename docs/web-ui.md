# Web page

The C3 serves a control page at `http://<C3 address>/` (port 80). It works on
a phone or a computer, in French or English. The page uses the
[HTTP API](api.md) and asks the bridge for its state every second while it is
visible.

French screenshots: [control](screenshots/control-fr.png),
[test](screenshots/test-fr.png), [bridge](screenshots/bridge-fr.png),
[log](screenshots/log-fr.png), [settings](screenshots/settings-fr.png),
[password](screenshots/password-fr.png),
[the bridge's Wi-Fi page](screenshots/wifi-setup-fr.png).

## The bridge's own Wi-Fi network

<img src="screenshots/wifi-setup-en.png" alt="The bridge's Wi-Fi page, on its own network" width="320">

With no Wi-Fi network saved, or when it can't reach the saved one 90 seconds
after a start, the C3 opens its own Wi-Fi network, with no password:
`halo-bridge-` and the last 6 characters of its MAC address. A phone that
joins it shows the page above (else open `http://192.168.4.1/`), in French
or English after the phone's language. It lists the networks the C3 found,
strongest first, with their signal and whether they need a password; you can
also type a name. **Connect** saves the network: the C3 joins it and closes
its own network until its next start. With a wrong password, its network
stays, and the page says so.

This page needs no login, like ESPHome's that it replaces, and it only
answers while that network is open. The network list and the save are still
ESPHome's (`/config.json`, `/wifisave`). See [SECURITY.md](../SECURITY.md).

## First login

The browser asks for a user name and password. The first time, use
`admin` / `admin` (or the values set by `username:` and `password:` under
`halo_web:` in the YAML).

<img src="screenshots/password-en.png" alt="Choose a password" width="320">

As long as the default password is in use, the page shows only **Choose a
password** and the language buttons. The bridge refuses lamp commands, pairing
and MQTT settings until then. The new password needs at least 8 characters,
no accents, and must differ from the default. Once it is saved, the page
reloads and the browser asks you to log in again with the same user name and
the new password. The password is kept in the C3's flash: it survives restarts and
OTA updates. It is also the password for updates over Wi-Fi
([OTA](installation.md#updates-over-wi-fi-ota)).

## Status

The top right corner shows the bridge's status: **Ready**, **Lamp not
paired**, **Pairing**, **Paired**, **No remote heard**, **Radio offline**,
**Waiting for the radio**, **The lamp didn't answer**, **S3 and C3 versions
differ**, or **Bridge unreachable** when the page gets no answer. **Bridge
unreachable** also shows for a few seconds when you reopen the page, while
the browser asks for the password. Any other
status is shown as the C3 sends it (see the
[status texts](mqtt.md#radiostatus-texts)).

## Control

<img src="screenshots/control-en.png" alt="Control tab" width="320">

- The drawing shows the lamp from the side: front light on the desk, back
  light on the wall, in the current colour temperature.
- **Front** and **Back** turn a zone on or off. **All off** turns both off in
  one command.
- **Auto** (added 2026-12-28) works like the remote's Auto button: the lamp
  blinks slowly once and then sets both levels itself. The button reads
  "Auto…" until the lamp confirms, about 5 s later, then lights up. Pressed
  again, it takes the lamp out of Auto at the levels it shows. It is greyed
  out while both zones are off: the bridge refuses Auto then.
- **Brightness** and **Colour temperature** send their value when you release
  the slider. Moving the brightness slider while both zones are off turns the
  front on.
- The buttons stay greyed out while the bridge is unreachable, the radio is
  offline, no lamp is paired, or pairing is in progress. The colour temperature
  slider is greyed out while both zones are off.
- The Auto button and the **Auto** badges next to Brightness and Colour
  temperature light up when the lamp is in Auto, whether it was started here,
  with the remote or with MQTT `auto/set`. They light up only once the lamp
  has said so, never on a guess. Changing a zone, the brightness or the colour
  temperature here ends Auto, just as the remote's dial does. The other level
  stays as the page showed it.
- A value the bridge doesn't know yet shows as **unknown**. The note under
  the drawing says where the state comes from: "State as the bridge knows it:
  what it sent or heard, and what the lamp answered."

## Test

<img src="screenshots/test-en.png" alt="Test tab" width="320">

A guided check of the bridge with the real lamp. Before you start, use the
remote to set the lamp to front only, then turn the dial one notch. The page
then sends ten commands, one at a time:

1. eight zone changes (`back/set 1`, `front/set 0`, `front/set 1`,
   `back/set 0`, `front/set 0`, `back/set 1`, `back/set 0`, `front/set 1`);
2. a brightness change (to 40 %, or 80 % if the lamp is already at 40 %);
3. a colour temperature change (to 5500 K, or 3000 K if the lamp is at
   4800 K or more).

After each command, you say what you see on the lamp. If a step fails, the page
asks you to set the lamp back with the remote before it goes on. At the end, it
shows the score and a Markdown report with what was sent, expected and seen,
and what the bridge reported. **Copy the report** puts it on the clipboard, for
example for an issue. The test starts only when the bridge is ready and paired.

## Bridge

<img src="screenshots/bridge-en.png" alt="Bridge tab" width="320">

The paired lamp's address, whether the radio (S3) is online, whether MQTT is
connected, the Wi-Fi signal (good above -60 dBm, fair above -72 dBm, weak
otherwise) and how long the C3 has been running.

## Log

<img src="screenshots/log-en.png" alt="Log tab" width="320">

The bridge keeps its log, so it is there whenever you open the page, from any
device: its last 50 entries, newest first, in the C3's memory. A restart of
the C3 empties it, and its first entry then says why the C3 started: power
on, software restart (an update or saved settings), crash, hang, voltage drop
or reset button.

It notes:
- the commands from the page or MQTT, and why the bridge refused one;
- for a `mode` command ([one mode](mqtt.md#one-mode-modeset-modestate)):
  "(already so)" when it changed nothing, "(held: maybe an echo)" when the
  bridge holds it, then "Mode … sent after the wait" or "Mode … dropped: an
  echo of an earlier state";
- pairing and page password changes;
- the zones, with "(remote)" when the remote changed them;
- the remote's brightness and colour temperature: one turn of the dial gives
  one line;
- Auto starting or ending, the bridge's status (**Ready**, **The lamp didn't
  answer**…), Wi-Fi and MQTT connecting or dropping.

The page adds its own lines: the guided test's steps, **Bridge unreachable**,
and a command that never reached the bridge. Those stay in the page only.
Entries from another day show the date. Lines that need attention are red.
The bridge's reads of the lamp, every minute when idle, add a line only when
something changed.

## Settings

<img src="screenshots/settings-en.png" alt="Settings tab" width="320">

- **Pairing:** instructions and the **Pair** button (**Pair again** once a lamp
  is paired, after a confirmation). The bridge listens for 30 seconds while you
  turn the remote's dial. The button stays greyed out while the radio is
  offline. See [pairing](pairing.md).
- **Page password:** changes the password. Same rules as at the first login.
- **Wi-Fi:** the network the C3 is on and its address, and a form to save
  another network (empty password for an open network). **Save** asks for
  confirmation, then restarts the bridge on that network. If it can't connect
  within 90 seconds, it opens its own network to fix it (see
  [above](#the-bridges-own-wi-fi-network)).
- **MQTT client:** broker, port, user, MQTT password and topic prefix. The line
  under the title says whether these are settings saved from the page, the
  firmware's (`halo-mqtt.yaml`), or none: MQTT is then off until you save a
  broker. Leave the MQTT password empty to keep the current one. **Save** and
  the button that undoes the page's settings (**Firmware values**, or **Turn
  MQTT off** when the firmware has no broker) ask for confirmation, then
  restart the bridge: it is offline for about fifteen seconds. All your MQTT
  clients must then use the new prefix (see [MQTT](mqtt.md)).
- **Language:** see below.

## Languages

The page is in French by default. The **Français** and **English** buttons at
the bottom of Settings switch it at once, including a test in progress. The
choice is kept in each browser (`localStorage`), not in the C3, so two devices
can use different languages. The buttons are also there during the forced
password change.

The C3 answers in French. In English, the page translates every message the
bridge can send (39 of them, listed in [the API](api.md#error-messages));
`mqtt/tests/check.sh` fails if one has no translation.

## Connections

Keep the page open in one tab at a time, and close it before an OTA update.
The C3 has 10 network sockets (`CONFIG_LWIP_MAX_SOCKETS=10` in the ESPHome
build), and its web server keeps up to 7 browser connections (ESP-IDF's
default; ESPHome closes the oldest one beyond that). With several tabs of the
page open, both the page and an OTA update failed with "connection reset"
(`esphome upload`: `receiving version response: [Errno 54] Connection reset by
peer`, three times). About 30 seconds after every tab of the bridge was closed,
the page answered again and the OTA update went through.

## Demo mode

Open `mqtt/web/index.html` straight from your disk (`file://`) to see the
page without a bridge, or add `?demo` to the address. A banner says "Demo mode:
no lamp is being controlled": the page simulates a lamp and sends nothing. Add
`&mdp` (`?demo&mdp`) to see the forced password screen.

## Forgotten password

1. Add `reset_password: true` under `halo_web:` in `halo-mqtt.yaml` and flash
   the C3 over USB: an update over Wi-Fi needs the page's password.
2. The page is back to `admin` / `admin` and asks for a new password.
3. Remove `reset_password: true` and flash again, over Wi-Fi now with the new
   password. While the line is there, the password goes back to the default
   at every restart.
