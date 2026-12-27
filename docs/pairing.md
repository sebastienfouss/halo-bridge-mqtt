# Pairing

The bridge doesn't pair with the lamp itself. It listens for your remote,
learns the radio address the remote uses to talk to the lamp, and from then on
sends as that remote. Nothing changes on the lamp or on the remote.

The C3 keeps the address in its flash, so it survives restarts and updates. A
paired address overrides an `address:` set under `halo_bridge:` in
`halo-mqtt.yaml`.

In this project the lamp was already paired before these changes. The pairing
code is upstream's; this fork adds the page's button and the MQTT topic. We
have no record of either being tried on a board.

## Before you start

- The radio (S3) must be online: the Bridge tab says so, and MQTT
  `<prefix>/radio` is `1`. Otherwise the page's button stays greyed out and the
  bridge answers `pairing needs the radio online`.
- To pair from the page or the API, change the default `admin` password
  first: until then, they refuse commands. MQTT doesn't depend on it.

## Pairing

1. Bring the lamp's remote close to the bridge.
2. Start a 30-second window, in one of three ways:
   - the page: **Settings → Pairing → Pair**;
   - MQTT: publish `1` to `<prefix>/pair`, without retain;
   - HTTP: `POST /api/pair` (see [API](api.md)).
3. Turn the remote's dial several notches.

The bridge needs to hear **three changes** from the same remote within the
30 seconds. The remote repeats each frame, and repeats don't count, so a
nearby press or a stray frame isn't enough. It keeps track of up to eight
remotes at once, and the first to reach three changes wins.

## What the status says

The page shows these in **Bridge** and **Settings**; MQTT has them in
`<prefix>/radio/status`:

| Status | Meaning |
|---|---|
| `pairing: turn the remote's dial now` | The window is open. |
| `paired: …` | Done. The text ends with the new address, in hex. |
| `pairing: no remote heard` | 30 s went by without a frame from a remote. Bring it closer and try again. |
| `pairing: heard a remote, but too few changes` | A remote was heard, but fewer than three changes. Turn the dial further. |
| `pairing needs the radio online` | The S3 isn't talking to the C3 (see [troubleshooting](troubleshooting.md)). |
| `no lamp address: press Pair` | The bridge has never been paired. |

The address identifies your remote and lamp, so leave it out of public bug
reports and screenshots.

## Pairing again

A new pairing only replaces the saved address when it succeeds. If the window
closes without a remote, the bridge keeps the old address.

## After pairing

Once the S3 gets the new address, it asks the lamp what it shows (see
[protocol](protocol.md#asking-the-lamp-after-boot)), so the states fill in
without touching the remote. This follows the code (`halo_link_init()` and
`radio.c`); it was tested after restarts, not right after a pairing. If a
state stays at `-1`, the S3 asks again 30 s later, and then at intervals that
double up to 10 minutes.

The page also suggests a quick check with the remote: turn the dial one notch
and change the colour temperature one notch. Each change reaches the bridge,
which then knows the lamp's state.

## More than one lamp

One bridge sends on one address. We had a single lamp and didn't test what
happens with lamps that share a remote.
