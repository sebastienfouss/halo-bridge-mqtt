# Security

This bridge is meant for a trusted home network. It has no encryption of its
own. Read this before you install it.

## What to know

- **The web page uses plain HTTP.** There is no TLS. Login uses HTTP Digest by
  default, so the login password itself does not cross the network in clear.
  Everything else does: the lamp's state, its address, and the MQTT settings
  you type. A new page password or MQTT password saved from the page is sent
  in clear too. Do not set `auth: basic` under `halo_web:`: Basic sends the
  password with every request.
- **Change `admin` / `admin` at once.** Until you do, the page refuses lamp
  commands, pairing and MQTT settings, but anyone on your network who tries
  `admin` / `admin` can still read the state and choose the password before
  you. See [the web page guide](docs/web-ui.md#first-login).
- **Cross-site requests:** the C3 refuses a POST whose `Origin` is another
  site, so a web page you visit can't send commands through your logged-in
  browser. Requests with no `Origin` (scripts) only need the password.
- **MQTT is in clear, on port 1883.** The configuration has no TLS. The broker
  user and password, and every topic, cross your network unencrypted. Anyone
  who can publish under the prefix controls the lamp: give the bridge its own
  broker account and use your broker's access rules if it has them.
- **OTA updates** take the page's password (since mqtt-v2.0.0). Anyone on
  your network who knows it can flash any firmware on the C3: choose a long,
  unique one. While the page still has `admin`, the C3 refuses every update
  over Wi-Fi.
- **A Digest header made once** (`tools/loxone_header.py`, for Loxone, which
  only sends Basic) keeps working until the page's password changes: ESPHome
  doesn't track the nonces it gives out. The header is refused on GET, but it
  opens every POST, a new page password included, so it is worth the
  password. It crosses the network in clear with every command. Change the
  page's password to revoke it. See [the Loxone use case](docs/loxone.md#security).
- **The firmware image holds no secret** (since mqtt-v2.0.0): the Wi-Fi
  password, the MQTT settings and the page's password are saved in the C3's
  flash, not built in. Anyone who can read the C3's flash over USB can read
  them.
- **The bridge's own Wi-Fi network has no password.** The C3 opens it on its
  first start, and when it can't reach its saved network 90 s after a start;
  never once connected, until its next start. While it is open, anyone in
  Wi-Fi range can join it and save another network on the bridge, with no
  login, as with ESPHome's own captive portal. The C3 would then join that
  network, and give its MQTT user and password, in clear, to whatever
  answers at the broker's address there. Watch the bridge until it is on your network, and look at **Settings
  → Wi-Fi** if it ever restarts on its own.
- **`secrets.yaml`** is no longer read by `halo-mqtt.yaml`. If you keep one
  for your own builds, never commit it and never paste it in an issue.
- **The radio link is not secured.** The lamp and its remote use an
  unencrypted 2.4 GHz protocol. The bridge learns the lamp's address just by
  listening to the remote, so any similar device in radio range can do the
  same. This project adds no protection there.
- **The lamp's address** appears in the page, in `/api/state` and in the MQTT
  topic `radio/status` after pairing. Leave it out of logs and screenshots you
  publish.

**Never expose the bridge or your MQTT broker to the Internet.** No port
forwarding. For remote access, use a VPN into your home network.

## Reporting a vulnerability

Report security problems privately through GitHub's private vulnerability
reporting on this repository: **Security** tab, then **Report a
vulnerability**. Do not open a public issue for a security problem.

Only the latest release is supported. This software comes with no warranty
(see [LICENSE](LICENSE)).
