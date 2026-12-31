# Use case: Loxone

[Français](loxone.fr.md)

The bridge is made for MQTT, with any broker and any client ([MQTT](mqtt.md)). This page is one use
case: a Loxone Miniserver. You get one tile in the Loxone app, with the moods Off, Front, Back, Both
and Auto. The tile follows the lamp, whether you use the app or the remote.

What it shows holds for any controller that keeps its own copy of the lamp, such as a select or a
scene: link `mode/state` to the controller's choice, and its choice to the mode command
([one mode](mqtt.md#one-mode-modeset-modestate)).

Tested on 2026-12-31:
- a Miniserver Gen 2, with the Loxone Config current at that date, in French;
- the bridge at mqtt-v2.1.0, the first release with the mode.

Names in « » are those of our French Loxone Config. Other languages name them differently. The
examples use the bridge's address `192.0.2.20` and the default prefix `benq/halo`: put in your
own.

## How it works

- **From the lamp to the tile:** the bridge publishes the lamp as one number, `mode/state`. An
  MQTT subscription on the Miniserver reads it. A formula turns it into a mood, on the Lighting
  Controller's Mood input.
- **From the tile to the lamp:** a second formula turns the controller's three circuits (front,
  back, Auto) into one number. A virtual output sends it to the bridge over HTTP:
  `POST /api/set` with `mode=<v>`.
- **The loop:** each mood the bridge reports goes back to it as a command. The bridge spots that
  echo and does nothing: its log reads "already so"
  ([one mode](mqtt.md#one-mode-modeset-modestate)).

Before the mode, we built the tile from the separate topics (`front/state`, `back/state`,
`auto/state`), with edge detectors and formulas. Auto takes 5 to 10 s to confirm, and the states
arrive one by one, so the tile showed each step on the way and sent it back to the lamp. Once,
after Off, the tile showed « personnalisé » for half a second, then Off again. Each fix revealed
another case. The mode removes those steps: use it.

## Why MQTT one way and HTTP the other

- **The state over MQTT:** a subscription brings it in at once. When the remote changed the
  lamp, the tile followed as soon as the bridge published.
- **The commands over HTTP:** `mode/set` would do, but the Miniserver's own MQTT publications
  reached the lamp 2 to 4 s after the click on our Miniserver. Each output was published at most
  about every 2 s, and QoS 1 was worse. A virtual output's HTTP command reached the lamp at once.
  `mode` in `POST /api/set` does the same as `mode/set`, echoes included.
- **The header:** Loxone's virtual outputs only send Basic authentication, and the bridge's page
  only takes Digest. A Digest header computed once does it (step 4), with the risks in
  [security](#security).

## Before you start

- **The bridge:** mqtt-v2.1.0 or later, paired, with a page password of your own (not `admin`)
  and a broker saved in Settings.
- **The Miniserver:** connected to the same broker with Loxone's own MQTT client (Config 15.3 and
  later, not on the Gen 1 Miniserver; see [Loxone's MQTT page](https://www.loxone.com/enen/kb/mqtt/)).
  This setup uses one subscription. The Miniserver takes 16.
- **A computer with Python 3**, to make the header. No package to install.

## 1. The state: one subscription

In the MQTT part of the periphery tree, add a subscription (« Subscription »). Make it analog,
with the topic `benq/halo/mode/state`. We named it « Halo mode ». Once the program is on the
Miniserver, Liveview shows the lamp's mode. For example, `7` means both zones in Auto.

| `mode/state` | The lamp |
|---|---|
| `0` | Off |
| `1`, `2`, `3` | Front only, back only, both |
| `5`, `6`, `7` | The same, in Auto |
| `-1` | Unknown: the radio is offline, or the lamp hasn't been heard yet |

## 2. The tile: a Lighting Controller

Add a Lighting Controller (« Contrôleur d'éclairage »). Ours is named « Halo ».

- **Tab « Circuit d'éclairage »:** add three circuits of type « Tout ou rien » (on/off):
  - Lc1 « Avant » (front);
  - Lc2 « Arrière » (back);
  - Lc3 « Auto ».

  Their outputs drive no light. They only feed the formula of step 4.
- **Tab « Ambiances » (moods):** Off (ID 0) and Lumineux (bright, ID 99) were already there. We
  set Lumineux to Lc1 and Lc2, and added three moods, which got the IDs 1, 2 and 3:

| Mood | ID | Lc1 Avant | Lc2 Arrière | Lc3 Auto |
|---|---|---|---|---|
| Off | 0 | – | – | – |
| Avant | 1 | ● | – | – |
| Arrière | 2 | – | ● | – |
| Auto | 3 | ● | ● | ● |
| Lumineux | 99 | ● | ● | – |

If your moods get other IDs, change the numbers in the formula of step 3.

## 3. From the lamp to the tile: the formula « Ambiance »

Add a Formula block (« Formule »). Link the subscription « Halo mode » to its input I1, and give
it this text:

```
IF(I1==3;99;IF(I1>3;3;I1))
```

Link its output R to the controller's Mood input (« Select mood by ID »). If that input isn't on
the block, tick Mood in the block's « Affichage des valeurs ».

The formula:
- keeps `0`, `1` and `2` (Off, Avant, Arrière);
- turns `3` into `99` (Lumineux);
- turns `5`, `6` and `7` into `3` (Auto).

## 4. From the tile to the lamp: the HTTP command

### The header

On a computer, in this repository:

```sh
python3 tools/loxone_header.py --check http://192.0.2.20 | pbcopy
```

What it does:
- It asks for the page's password.
- It checks the header with the bridge: a POST with no setting, so the lamp doesn't move. It
  should answer `HTTP 400, accepted`.
- It copies the header, on one line, with no line break at the end. `pbcopy` is macOS's. Without
  `| pbcopy`, the tool prints the line instead.

The header works until the page's password changes. After a new password, run the tool again and
paste the new header.

### The virtual output

Add a virtual output (« Sortie virtuelle »). Ours is named « Halo ».
- **Address:** `http://192.0.2.20`, with **no user name or password**. Loxone would send them as
  Basic, and the bridge refuses Basic (`401`).
- **Under it, a command:** ours is named « Halo mode ».

| Field | Value |
|---|---|
| « Commande avec ON » | `/api/set` |
| « HTTP body pour ON » | `mode=<v>` |
| « HTTP header quand ON » | the line from the tool: `Content-Type: application/x-www-form-urlencoded\r\nAuthorization: Digest …` |
| HTTP method | `POST` |
| « Utiliser comme sortie numérique » | unchecked, so the command sends the value |

About the header field:
- **The `\r\n`** stays as typed, four characters, between the two headers.
- **No line break at the end.** With one, the body moved down a line and the bridge answered
  `400`.
- **The Content-Type is needed.** Without it, Loxone sent `text/xml`, the bridge found no
  parameter, and it answered `400`.

### The formula « Mode »

Add a second Formula block. Link the controller's outputs to its inputs: I1 ← Lc1 (Avant),
I2 ← Lc2 (Arrière), I3 ← Lc3 (Auto). Give it this text:

```
IF(I3>0;IF(I1+I2>1;4;4+I1+2*I2);I1+2*I2)
```

Link its output R to the command « Halo mode ».

What it sends:
- `0` to `3` for the zones.
- `4` for the Auto mood: Auto with the zones lit now, or both if none is lit. From Avant, the lamp
  goes to Auto with the front only, as with the remote. From Off or Lumineux, both zones turn on.
- `5` or `6` if you leave a single zone on with Auto, from the tile's circuits.

Don't link the subscription to the command directly. The tile is the only link between them, and
the bridge takes care of the echo.

## 5. Checking

- **When you send the program to the Miniserver:** in Liveview, « Halo mode », « Ambiance » and
  « Mode » show the values you expect. The program restarts and the command goes out again: the
  page's log shows `mode … (already so)`, and the lamp doesn't move.
- **In the app and with the remote:** what we tested on 2026-12-31. Each action sent one command
  or none, and the tile showed no step on the way:

| Action | What happened |
|---|---|
| App: Off, from Auto | One `mode=0`. The lamp turned off, and the tile stayed on Off. |
| App: Auto, from Off | One `mode=4`. Both zones turned on, then Auto, confirmed 5 s later. The tile stayed on Auto throughout. |
| Remote: the dial, in Auto | The lamp left Auto, and the tile went to Lumineux. Loxone's echo: "already so". |
| App: Auto, then Off within a second | `mode=4`, then `mode=0`. The lamp turned off, and the tile went to Off directly. |
| Remote: power on, and the lamp resumes Auto | The tile went to Auto about 6 s later. Loxone's echo: "already so". |
| Remote: the front off, in Auto | The lamp left Auto with the back only. The tile went to Arrière, and the front stayed off. |
| Remote: zones and Auto, one after the other | The tile followed each change. Loxone's echoes: "already so". |
| App: Avant, from Auto | One `mode=1`. The front only, out of Auto, and the tile on Avant. |

## What to know

- **Auto with a single zone lit** shows as the Auto mood, and the tile's circuits then show both
  zones.
- **The remote's power button:** when the lamp comes on and resumes Auto, the tile follows about
  6 s later. The bridge learns the zones only at its next read of the lamp.
- **"The lamp didn't answer"** sometimes showed in the log for a moment, after a command. Each
  time, the bridge then showed "Ready", with the lamp as asked.
- **Not tested with Loxone:**
  - The radio going offline. `mode/state` then reads `-1`, a Mood of `-1` counts as Off, so the
    tile shows Off. The bridge refuses commands until the radio is back. Then a late `0` from
    Loxone is held, like an echo ([one mode](mqtt.md#one-mode-modeset-modestate)).
  - Brightness and colour temperature. A mood sets every circuit of the controller, even a
    dimmer: each mood would reset the brightness. Use a separate block for them.

## Security

- **The header is worth the page's password on every POST:**
  - lamp commands;
  - pairing;
  - the MQTT and Wi-Fi settings;
  - a new page password, which also opens the updates over Wi-Fi.

  It is refused on GET. We checked both on the bridge.
- **It crosses the network in clear,** with every command, like the rest of the bridge's HTTP.
  ESPHome doesn't track the nonces it gives out ("stateless … does not defend against replay", in
  its `web_server_idf`). So anyone who records the header can reuse it.
- **It is saved in your Loxone project,** with the virtual output. Treat the project file and its
  backups like the password.
- **To revoke it,** change the page's password in Settings, then make a new header for Loxone.
- **It relies on ESPHome's current check** (2026.9.1). An ESPHome that tracked nonces would refuse
  it: Loxone's commands would then get `401`.

See also [SECURITY.md](../SECURITY.md).
