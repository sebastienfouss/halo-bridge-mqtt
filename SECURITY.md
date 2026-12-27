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
- **OTA updates** are protected by `ota_password` from `secrets.yaml`. Anyone
  on your network who knows it can flash any firmware on the C3. Choose a
  long, unique one.
- **`secrets.yaml`** holds your Wi-Fi, MQTT and OTA passwords. It is listed
  in `.gitignore`: never commit it, never paste it in an issue.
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
