# HTTP API

The web page uses a small HTTP API on the C3, port 80. You can call it from
scripts too. Everything here comes from `mqtt/components/halo_web/`.

In the examples, `192.0.2.20` stands for the C3's address. With `-u admin`,
curl asks for the page password, so it doesn't stay in your shell history.

## General rules

- **Authentication:** every URL, the page included, needs the page's user name
  and password. HTTP Digest is the default. Set `auth: basic` under `halo_web:`
  in the YAML for Basic, which sends the password with every request (see
  [SECURITY.md](../SECURITY.md)). The user name is `admin` unless the YAML sets
  `username:`. Without valid credentials the answer is `401 Unauthorized`.
- **Default password:** while the page still uses its default password
  (`admin`, unless the YAML sets `password:`), only `GET /`, `GET /api/state`,
  `GET /api/journal` and `POST /api/password` work.
  Every other `/api/` call answers `403`, with the message "Change d'abord le
  mot de passe par défaut de la page".
- **Parameters:** send them as a form body (`application/x-www-form-urlencoded`,
  what `curl -d` does) or in the query string. A POST needs a `Content-Length`
  header, or ESPHome answers `411`. For a POST with no parameters, use
  `curl -d ''`.
- **Origin check:** a POST whose `Origin` header is not `http://` followed by
  the `Host` header is refused with `403`. Browsers always send `Origin` on a
  POST, so another website can't post to the bridge through your browser.
  Scripts that send no `Origin` are not affected.
- **One command at a time:** the C3 hands each command to its main loop and
  waits up to 1.5 s for the result. A second command during that time, or a
  command not handled in time, gets a `409` and nothing is done.
- **Answers** are JSON, with `Cache-Control: no-store`. A command answers
  `200 {"ok":true}` or an error status with `{"ok":false,"error":"…"}`.
- **Messages** are in French in the firmware. The page translates all 39 of
  them; the English versions are in [the table below](#error-messages).

## `GET /api/state`

The bridge's view of the lamp and of itself. The C3 refreshes it every 250 ms
and right after a command.

```sh
curl --digest -u admin http://192.0.2.20/api/state
```

```json
{"front":1,"back":0,"brightness":72,"temperature":4000,"auto":false,"mode":1,"radio":true,"status":"ready","mqtt":true,"rssi":-61,"address":"1A2B3C4D","pairing":false,"uptime":4210,"user":"admin","default_password":false,"journal":7}
```

| Field | Type | Meaning |
|---|---|---|
| `front`, `back` | number | `1` on, `0` off, `-1` unknown |
| `brightness` | number | `1` to `100`; `0` when the lamp or both zones are off; `-1` unknown |
| `temperature` | number | `2700` to `6500` K; `-1` unknown |
| `auto` | boolean | The lamp said it is in Auto, and nothing since may have ended it; `false` when unknown (added 2026-12-28) |
| `mode` | number | The same value as the MQTT topic `mode/state` ([one mode](mqtt.md#one-mode-modeset-modestate)); `-1` unknown (added 2026-12-31) |
| `radio` | boolean | The C3 and the S3 talk to each other |
| `status` | string | Same texts as the MQTT topic `radio/status` ([list](mqtt.md#radiostatus-texts)) |
| `mqtt` | boolean | Connected to the broker |
| `rssi` | number or `null` | The C3's Wi-Fi signal in dBm; `null` when Wi-Fi is down |
| `address` | string | The paired lamp's address in 8 hex digits; `""` when none |
| `pairing` | boolean | A pairing window is open |
| `uptime` | number | Seconds since the C3 started |
| `user` | string | The page's user name |
| `default_password` | boolean | The page still uses its default password |
| `journal` | number | The log's version: it moves whenever the log changes, so the page reloads `GET /api/journal` only then (added 2026-12-29) |

The levels follow the same rules as MQTT: `-1` cases and the values that come
back are described in [MQTT](mqtt.md#what--1-means).

## `POST /api/set`

Changes the lamp. Give at least one parameter. All the parameters of one
request leave in a single radio command.

| Parameter | Values |
|---|---|
| `front` | `0` or `1` |
| `back` | `0` or `1` |
| `brightness` | `1` to `100`. If both zones are off, the front also turns on. |
| `temperature` | `2700` to `6500`. Refused while both zones are off. |
| `auto` | `1` starts Auto with the zones lit, `0` takes the lamp out of Auto at the levels it shows (added 2026-12-28). `1` is refused while both zones are off, and `auto` can't go with `brightness` or `temperature` in the same request (`400`): in Auto the lamp sets both levels itself. |
| `mode` | `0` to `7`, alone in its request (`400` otherwise): the zones and Auto in one value, as the MQTT topic `mode/set` ([one mode](mqtt.md#one-mode-modeset-modestate)). Added 2026-12-31. |

```sh
curl --digest -u admin -d front=1 -d brightness=60 http://192.0.2.20/api/set
curl --digest -u admin -d front=0 -d back=0 http://192.0.2.20/api/set   # all off
```

- Unlike MQTT, `brightness=0` is not accepted here. To turn everything off,
  send `front=0&back=0`.
- Values follow the MQTT rule: digits and dots only, at most 10 characters, a
  whole number in range. If one value is wrong, nothing is applied (`400`).
- The fields are applied in this order: front, back, brightness, temperature,
  auto. A request that turns both zones off and sets a temperature applies the
  zones, then answers `409` for the temperature. `front=1&auto=1` lights the
  front, then starts Auto with it.

## `POST /api/pair`

Opens a 30-second pairing window. Then turn the remote's dial several notches,
close to the bridge (see [pairing](pairing.md)). Follow the result in `status`
and `pairing` from `/api/state`.

```sh
curl --digest -u admin -d '' http://192.0.2.20/api/pair
```

## `POST /api/password`

Sets the page password and saves it in the C3's flash. This call works even
with the default password: it's how the page makes you choose one.

| Parameter | Values |
|---|---|
| `password` | 8 to 64 printable ASCII characters (no accents), different from the default password |

The new password applies to the next request, so the browser asks you to log
in again. The user name does not change. The password travels in clear over
HTTP: see [SECURITY.md](../SECURITY.md).

## `GET /api/mqtt`

The MQTT settings in use since the C3 started.

```json
{"broker":"192.0.2.10","port":1883,"username":"halo","password_set":true,"prefix":"benq/halo","custom":true,"firmware":false}
```

| Field | Meaning |
|---|---|
| `broker`, `port`, `username`, `prefix` | The connection and the topic prefix; `broker` is `""` while MQTT is off |
| `password_set` | An MQTT password is set. The password itself is never sent. |
| `custom` | `true`: settings saved from the page; `false`: the firmware's (`halo-mqtt.yaml`) |
| `firmware` | The firmware has a broker of its own. `halo-mqtt.yaml` has none: MQTT is off until the page saves one (added 2026-12-29) |

## `POST /api/mqtt`

Saves new MQTT settings in the C3's flash. On success the C3 restarts about
1 s after answering, and it is offline for about fifteen seconds.

| Parameter | Required | Values |
|---|---|---|
| `broker` | yes | Host name or IPv4 address: letters, digits, `.` and `-`, not starting with `.` or `-`, at most 63 characters |
| `port` | yes | `1` to `65535` |
| `username` | no | At most 64 printable ASCII characters. Left out: unchanged. Empty: anonymous connection, which also clears the password. |
| `password` | no | At most 64 printable ASCII characters. Left out: unchanged. |
| `prefix` | no | Letters, digits, `-`, `_`, `.` and `/`, with no `/` at the start, at the end or doubled, at most 64 characters. Left out: unchanged. |
| `reset` | no | `1`: forget the saved settings and go back to the firmware's, so MQTT off when the firmware has no broker. The other parameters are then ignored. |

If the prefix changes while the C3 is connected, it first deletes its retained
states under the old prefix. `available` stays at `0` there.

```sh
curl --digest -u admin -d broker=192.0.2.10 -d port=1883 -d prefix=home/halo http://192.0.2.20/api/mqtt
curl --digest -u admin -d reset=1 http://192.0.2.20/api/mqtt
```

## `GET /api/wifi`

Added 2026-12-29. The C3's name and the network it is on. The network's
password is never sent.

```json
{"name":"halo-bridge-a1b2c3","connected":true,"ssid":"Home","ip":"192.0.2.20"}
```

| Field | Meaning |
|---|---|
| `name` | The C3's name: its own network's name, and `<name>.local` |
| `connected` | Connected to a Wi-Fi network |
| `ssid`, `ip` | That network and the C3's IPv4 address; `""` while not connected |

## `POST /api/wifi`

Added 2026-12-29. Saves a Wi-Fi network in the C3's flash, then restarts the
C3 about 1 s after answering: ESPHome would otherwise stay on the network it
is on. If the C3 can't connect within 90 s after that start, it opens its own
network ([web page](web-ui.md#the-bridges-own-wi-fi-network)).

| Parameter | Required | Values |
|---|---|---|
| `ssid` | yes | 1 to 32 bytes, no control characters |
| `password` | yes | 8 to 63 printable ASCII characters, 64 hex digits, or empty for an open network |

Every error of this call answers `400`, the two "busy" messages included
(`409` on the other calls).

```sh
read -rs PW
curl --digest -u admin --data-urlencode ssid=Home --data-urlencode "password=$PW" http://192.0.2.20/api/wifi
unset PW
```

## `GET /api/journal`

Added 2026-12-29. The bridge's log, which the page shows in its Log tab: its
last 50 entries, oldest first, in the C3's memory. A restart of the C3 empties
it.

```json
{"now":4210,"version":7,"entries":[{"t":0,"k":"start","reason":"power"},{"t":4,"k":"wifi","up":true},{"t":3650,"k":"cmd","src":"mqtt","temperature":4000,"ok":true}]}
```

`now` and each entry's `t` count seconds since the C3 started; `version`
is the one in `GET /api/state`. Each entry has a kind `k`:

| `k` | Fields | Meaning |
|---|---|---|
| `start` | `reason`: `power`, `restart`, `crash`, `watchdog`, `brownout`, `reset` or `other` | Why the C3 started; `restart` is a restart by software (an update, saved settings) |
| `cmd` | `src`: `web` or `mqtt`; the fields sent (`front`, `back`, `brightness`, `temperature`, `auto`, `mode`); `ok`; `error` when refused; for a `mode` that went through, `note`: `same` (nothing to do) or `wait` (held as a possible echo) | A command that reached the bridge. One slider dragged within 3 s gives one entry. |
| `pair` | `src`, `ok`, `error` when refused | Pairing started |
| `zones` | `front`, `back`: `0` or `1`; `remote` | The zones changed; `remote`: the remote changed them |
| `level` | `brightness` (%) or `temperature` (K) | The remote changed a level; one turn of the dial within 3 s gives one entry |
| `auto` | `on` | Auto started or ended |
| `held` | `mode`; `applied` | A held `mode` command: sent after the wait (`true`), or dropped as an echo (`false`). Added 2026-12-31. |
| `status` | `status`: a [status text](mqtt.md#radiostatus-texts) | The bridge's status changed |
| `wifi`, `mqtt` | `up` | Connected, or the connection dropped |
| `password` | — | The page's password changed |

## Status codes

| Code | When |
|---|---|
| `200` | Success |
| `400` | A parameter is missing or invalid |
| `401` | Missing or wrong credentials |
| `403` | `Origin` from another site, or the default password is still in use |
| `404` | Unknown URL |
| `405` | Wrong method: `/`, `/index.html`, `/api/state` and `/api/journal` take GET; `/api/set`, `/api/pair` and `/api/password` take POST; `/api/mqtt` and `/api/wifi` take both |
| `409` | The bridge could not carry out the command (the radio, the lamp, pairing, already busy, too slow, or the flash) |
| `411` | POST without `Content-Length` |

## Error messages

| Code | Message (firmware) | English |
|---|---|---|
| 400 | Aucun réglage reconnu : front, back, brightness, temperature, auto ou mode | No known setting: front, back, brightness, temperature, auto or mode |
| 400 | front doit valoir 0 ou 1 | front must be 0 or 1 |
| 400 | back doit valoir 0 ou 1 | back must be 0 or 1 |
| 400 | brightness doit être un entier de 1 à 100 | brightness must be a whole number from 1 to 100 |
| 400 | temperature doit être un entier de 2700 à 6500 | temperature must be a whole number from 2700 to 6500 |
| 400 | auto doit valoir 0 ou 1 | auto must be 0 or 1 |
| 400 | auto ne se combine ni avec brightness ni avec temperature | auto can't be combined with brightness or temperature |
| 400 | mode doit être un entier de 0 à 7 | mode must be a whole number from 0 to 7 |
| 400 | mode ne se combine avec aucun autre réglage | mode can't be combined with any other setting |
| 400 | Mot de passe manquant | Missing password |
| 400 | Le mot de passe doit faire de 8 à 64 caractères | The password must be 8 to 64 characters long |
| 400 | Le mot de passe ne doit contenir ni accents ni caractères spéciaux invisibles | The password must not contain accents or invisible special characters |
| 400 | Choisis un autre mot de passe que celui par défaut | Choose a password other than the default one |
| 400 | Broker : un nom d'hôte ou une adresse IP, 63 caractères au plus | Broker: a host name or an IP address, 63 characters at most |
| 400 | Port : un entier de 1 à 65535 | Port: a whole number from 1 to 65535 |
| 400 | Utilisateur MQTT : 64 caractères au plus, sans accents | MQTT user: 64 characters at most, no accents |
| 400 | Mot de passe MQTT : 64 caractères au plus, sans accents | MQTT password: 64 characters at most, no accents |
| 400 | Préfixe : lettres, chiffres, - _ . et /, sans / au début, à la fin ni doublé, 64 caractères au plus | Prefix: letters, digits, - _ . and /, with no / at the start, at the end or doubled, 64 characters at most |
| 403 | Requête venue d'un autre site : refusée | Request from another site: refused |
| 403 | Change d'abord le mot de passe par défaut de la page | Change the page's default password first |
| 404 | Adresse inconnue | Unknown address |
| 405 | Utilise GET | Use GET |
| 405 | Utilise POST | Use POST |
| 409 | Radio hors ligne : commande ignorée | Radio offline: command ignored |
| 409 | Aucune lampe appairée | No lamp paired |
| 409 | Le pont attend encore l'état du S3 | The bridge is still waiting for the S3's state |
| 409 | Appairage en cours : commande ignorée | Pairing in progress: command ignored |
| 409 | Allume une zone avant de régler la teinte | Turn a zone on before setting the colour temperature |
| 409 | Allume une zone avant de lancer Auto | Turn a zone on before starting Auto |
| 409 | Commande refusée par le pont | Command refused by the bridge |
| 409 | Radio hors ligne : appairage impossible | Radio offline: can't pair |
| 400 | Réseau Wi-Fi : de 1 à 32 octets | Wi-Fi network: 1 to 32 bytes |
| 400 | Réseau Wi-Fi : pas de caractères invisibles | Wi-Fi network: no invisible characters |
| 400 | Mot de passe Wi-Fi manquant | Wi-Fi password missing |
| 400 | Mot de passe Wi-Fi : de 8 à 63 caractères sans accents, ou vide pour un réseau ouvert | Wi-Fi password: 8 to 63 characters without accents, or empty for an open network |
| 400 | Ce firmware n'a pas de Wi-Fi | This firmware has no Wi-Fi |
| 409 | Le pont traite déjà une commande, réessaie | The bridge is already handling a command, try again |
| 409 | Le pont n'a pas traité la commande à temps : rien n'a été fait | The bridge didn't handle the command in time: nothing was done |
| 409 | Impossible d'enregistrer le mot de passe | Couldn't save the password |
| 409 | Impossible d'enregistrer les réglages MQTT | Couldn't save the MQTT settings |
| 409 | Commande inconnue | Unknown command |

The last message should never appear: it would mean an internal error in the
C3.
