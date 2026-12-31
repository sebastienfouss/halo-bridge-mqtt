# Halo Bridge MQTT

[English](README.md) · **Français**

MQTT et une page web pour la BenQ ScreenBar Halo de première génération, sans
perdre sa télécommande. N'importe quel client MQTT peut la piloter : Loxone,
Node-RED, Home Assistant via MQTT, ou un script.

**Il corrige les commandes que la lampe n'appliquait pas.** Sur notre lampe,
la v1.0.0 de [screenbar-halo-bridge](https://github.com/ESPBoards/screenbar-halo-bridge)
d'ESPBoards recevait un ACK pour chaque commande, mais seuls 2 pas de zone sur
8 s'affichaient : les deux extinctions. La lampe n'applique les zones, la
luminosité et la teinte d'une trame qu'une fois qu'une autre trame la suit, et
la v1.0.0 envoie une seule trame par état
([issue #1](https://github.com/ESPBoards/screenbar-halo-bridge/issues/1) du
projet d'origine). Le S3 de ce fork envoie les états comme la télécommande :
8 pas de zone sur 8, avec la luminosité et la teinte appliquées.

**Client MQTT** ⇄ broker ⇄ Wi-Fi ⇄ **ESP32-C3** (ESPHome) ⇄ UART ⇄ **ESP32-S3** ⇄ 2405 MHz ⇄ **lampe** et sa télécommande

Construit sur le travail d'ESPBoards : sa radio S3, son composant C3 et le
protocole série entre les deux sont la base de ce fork (voir les
[crédits](#crédits)). Son README est conservé dans
[README.upstream.md](README.upstream.md) (en anglais).

Non officiel : sans lien avec BenQ ni ESPBoards, ni approuvé par eux (voir
l'[avertissement](#avertissement)). Construit et testé avec une Halo 1, une
télécommande et un pont.

## Ce que ce projet apporte

Par rapport à ESPBoards v1.0.0, sur une lampe. Les captures, les causes et les
résultats au banc sont dans [docs/protocol.md](docs/protocol.md), chaque
changement dans le [CHANGELOG](CHANGELOG.md) (en anglais).

| | ESPBoards v1.0.0 | Ce projet |
|---|---|---|
| **Commandes appliquées**, sur notre lampe | 2 pas de zone sur 8 (les deux extinctions) | 8 sur 8 par MQTT, luminosité et teinte aussi ; le test guidé 10 sur 10 |
| Émission d'un état (S3) | une trame | comme la télécommande : deux réveils après un repos, puis 3 copies espacées de 100 ms, chacune avec un nouveau PID |
| Réponses de la lampe avec données (ACK) | comptées comme manquantes | acceptées, et lues |
| État après un redémarrage ou une coupure de courant | affiché éteint ou inconnu jusqu'à la prochaine commande ou un tour de télécommande | lu à la lampe : le premier état publié est le vrai |
| Lampe débranchée ou hors de portée | remarqué à la commande suivante | lue chaque minute au repos : le statut dit « La lampe n'a pas répondu » sans aucune commande (environ 40 s après l'avoir débranchée), « Prêt » dès qu'elle répond de nouveau |
| Niveaux après le bouton Favori de la télécommande | inconnus jusqu'à la prochaine commande ou un tour de molette | lus à la lampe quand la télécommande se tait depuis 5 s |
| Auto | non suivi | lu à la lampe, affiché sur la page et dans `auto/state` ; lancé ou arrêté par le bouton Auto de la page ou `auto/set` |
| Allumer sur d'autres zones | s'allumait sur les zones mémorisées | les nouvelles zones sont réglées pendant que la lampe est encore éteinte : pas de clignotement |
| Intégration | API Home Assistant (ESPHome) | MQTT, n'importe quel broker et client ; états retenus, `-1` si inconnu ; les zones et Auto en un seul mode (`mode/set`, `mode/state`), pour les contrôleurs qui gardent leur propre copie de l'état de la lampe |
| Page web | aucune | pilotage, test guidé, état, journal et réglages, en français et en anglais, derrière une authentification Digest ; le journal est gardé par le pont (ses 50 dernières entrées) |
| Image du C3 | compilée avec ton Wi-Fi, tes clés et tes mots de passe (`secrets.yaml`) | ne contient aucun secret, donc la même image pour tous les ponts : le Wi-Fi depuis le réseau du pont, le reste depuis la page ; les mises à jour par le Wi-Fi prennent le mot de passe de la page |
| Réglages | dans le YAML, puis reflasher | réseau Wi-Fi, broker, port, utilisateur, mot de passe, préfixe des sujets et mot de passe de la page depuis la page web, sans reflasher |
| Appairage | bouton Home Assistant | bouton de la page ou sujet `pair` |
| Niveaux renvoyés | — | l'état reprend le niveau envoyé (3400 K reste 3400) |
| Tests et CI | tests sur PC, compilation du C3 | aussi les tests des composants du C3, la compilation du C3 MQTT et celle du S3 au commit ESP-IDF imposé |

<img src="docs/screenshots/control-fr.png" alt="L'onglet Piloter de la page web du pont, en mode démo, lampe en Auto" width="320"> <img src="docs/screenshots/settings-fr.png" alt="L'onglet Réglages : appairage, mot de passe, Wi-Fi, client MQTT et langue" width="320">

## Matériel

- [ESP32-S3 Super Mini](https://www.espboards.dev/esp32/esp32-s3-super-mini/) : la radio.
- [ESP32-C3 Super Mini](https://www.espboards.dev/esp32/esp32-c3-super-mini/) ou [Seeed XIAO ESP32C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/), qui a un connecteur U.FL pour une antenne externe : Wi-Fi, MQTT et la page web.
- 4 fils et un câble USB-C. Chaque carte alimente les deux.
- Une BenQ ScreenBar Halo (première génération) et sa télécommande.

L'ESP32-C3 Super Mini Plus, une autre carte à antenne externe, n'a pas été
testé ([câblage](docs/wiring.md#esp32-c3-super-mini-plus-not-tested)).

## Câblage

| ESP32-C3 | XIAO ESP32C3 | | ESP32-S3 |
|---|---|:---:|---|
| 5V | VUSB | — | 5V |
| GND | GND | — | GND |
| GPIO8 (TX) | D8 | → | GPIO2 (RX) |
| GPIO7 (RX) | D5 | ← | GPIO1 (TX) |

Sur le XIAO, suis les noms D du tableau : D7 n'est pas GPIO7 (détails dans le
[câblage](docs/wiring.md#seeed-xiao-esp32c3-tested)).

La liaison tourne à 115200 bauds. Ne branche **qu'un câble USB à la fois** :
chaque carte alimente l'autre par le fil 5V. Schéma et détails :
[docs/wiring.md](docs/wiring.md).

## Démarrage rapide

Testé sous macOS (Apple silicon) seulement ; ni Linux ni Windows n'ont été
essayés. Les étapes complètes, les versions et les pièges sont dans
[docs/installation.md](docs/installation.md).

**Sans rien compiler :** à partir de mqtt-v2.0.0, chaque
[release](https://github.com/sebastienfouss/halo-bridge-mqtt/releases) a
une image pour chaque carte, à écrire avec esptool
([comment](docs/installation.md#the-release-images)). Passe ensuite à
l'étape 4.

1. **Récupère le code.**

   ```sh
   git clone https://github.com/sebastienfouss/halo-bridge-mqtt
   cd halo-bridge-mqtt
   ```

2. **Le S3** exige ESP-IDF au commit
   `25fe69f946311abdaf9ad56591f25fedbc20ac98` : sa radio utilise des
   fonctions PHY privées, qui changent d'une version d'ESP-IDF à l'autre
   ([pourquoi](docs/installation.md#why-one-exact-esp-idf-commit)). Une fois
   cet ESP-IDF installé et son `export.sh` lancé, branche seulement le S3 :

   ```sh
   (cd s3 && idf.py build)
   ls /dev/cu.usbmodem*        # le port du S3
   (cd s3/build && esptool --chip esp32s3 -p PORT --before usb-reset write-flash @flash_args)
   ```

   L'image ESPBoards v1.0.0 n'a pas le correctif : compile le S3 depuis ce
   dépôt.

3. **Le C3** se compile avec ESPHome 2026.9.1 (`pip install esphome==2026.9.1`).
   Ouvre un nouveau terminal, où le `export.sh` d'ESP-IDF n'a pas été lancé,
   et branche seulement le C3 :

   ```sh
   cd mqtt
   esphome config halo-mqtt.yaml
   esphome run halo-mqtt.yaml --device PORT
   ```

   L'image ne contient aucun secret. Les mises à jour suivantes passent par le
   Wi-Fi, avec le mot de passe de la page et tous ses onglets fermés
   ([OTA](docs/installation.md#updates-over-wi-fi-ota), en anglais).

4. **Premier démarrage.** Le pont ouvre son propre réseau Wi-Fi,
   `halo-bridge-` suivi de 6 caractères. Connecte-toi dessus avec un
   téléphone : une page s'ouvre, où tu choisis le réseau de la maison et
   entres son mot de passe. Ouvre ensuite `http://halo-bridge-xxxxxx.local/`
   (ou l'adresse que ta box donne au pont), connecte-toi avec `admin` /
   `admin` et choisis un nouveau mot de passe. Dans **Réglages** : appaire la
   télécommande ([appairage](docs/pairing.md)), indique le broker MQTT (MQTT
   reste coupé jusque-là) et le préfixe des sujets (`benq/halo` par défaut),
   et choisis la langue.

   Tu viens de mqtt-v1.2.0 ou d'avant ? Voir la
   [mise à jour](docs/installation.md#upgrading-from-mqtt-v120-or-earlier)
   (en anglais).

## MQTT

Les sujets sont sous le préfixe (`benq/halo` par défaut). Les deux zones
partagent une même luminosité et une même teinte, comme sur la lampe. Publie
les commandes **sans retain**.

| Commande | Charge | État | Charge |
|---|---|---|---|
| `front/set` | `0` ou `1` | `front/state` | `1`, `0`, ou `-1` inconnu |
| `back/set` | `0` ou `1` | `back/state` | `1`, `0`, ou `-1` inconnu |
| `brightness/set` | `0`–`100` (`0` éteint la lampe) | `brightness/state` | `1`–`100`, `0` éteinte, ou `-1` inconnu |
| `temperature/set` | `2700`–`6500` | `temperature/state` | `2700`–`6500`, ou `-1` inconnu |
| `auto/set` | `1` Auto, `0` sortie d'Auto | `auto/state` | `1`, `0`, ou `-1` inconnu |
| `mode/set` | `0`–`7` : zones et Auto en une valeur | `mode/state` | `0`–`7`, ou `-1` inconnu |
| `pair` | `1` | `radio`, `radio/status`, `available`, `rssi` | l'état du pont |

**Ne renvoie jamais un état vers un sujet `/set`**, sauf `mode/state` vers
`mode/set` : le pont tient compte de cet écho
([un seul mode](docs/mqtt.md#one-mode-modeset-modestate), en anglais). Une règle qui recopie
`front/state` dans `front/set` transforme les retours du pont en commandes.
Pendant nos tests, une telle automatisation a éteint la lampe toute seule.
Toutes les règles (retain, QoS, commandes ignorées, textes d'état) sont dans
[docs/mqtt.md](docs/mqtt.md).

### Cas d'usage : Loxone

Un exemple de contrôleur qui garde sa propre copie de la lampe, testé avec un
Miniserver Gen 2. Une seule tuile dans l'app Loxone, avec les ambiances Off,
Avant, Arrière, Lumineux et Auto, suit la lampe depuis l'app comme depuis la
télécommande. Le Miniserver lit `mode/state` en MQTT, et renvoie le mode par
l'API HTTP, plus rapide sur notre Miniserver que ses propres publications MQTT. Chaque étape, les
formules, les tests et les points de sécurité :
[docs/loxone.fr.md](docs/loxone.fr.md), en français.

## Page web

Cinq onglets : **Piloter**, **Tester** (le test guidé en 10 étapes, avec un
rapport à copier), **Pont** (lampe appairée, radio, MQTT, signal Wi-Fi,
durée de fonctionnement), **Journal** (gardé par le pont, vidé quand il
redémarre) et **Réglages**. En français par défaut, en anglais
depuis Réglages, choix gardé par navigateur. Un mode démo (`?demo`)
fonctionne sans pont. Détails et API HTTP : [docs/web-ui.md](docs/web-ui.md)
et [docs/api.md](docs/api.md).

La page et MQTT ne sont pas chiffrés : garde le pont sur ton réseau
domestique et change le mot de passe par défaut. Voir [SECURITY.md](SECURITY.md).

## Limites

- Une lampe par pont. D'après le projet d'origine, des lampes appairées à la
  même télécommande comptent pour une seule, et le pont les commande ensemble.
- Le C3 n'a que 10 sockets réseau. Quelques onglets ouverts sur la page
  peuvent les épuiser. La page et les mises à jour OTA sont alors refusées,
  alors que MQTT continue de marcher : ferme les onglets et attends environ
  30 s ([dépannage](docs/troubleshooting.md#page-or-ota-refused-while-ping-and-mqtt-work)).
- Une lampe sans courant ne répond rien. Les états restent à `-1`, et le pont
  la réinterroge après 30 s, puis de plus en plus rarement, au plus toutes
  les 10 minutes.
- D'après le projet d'origine, non retesté ici : la molette de la
  télécommande repart de sa propre dernière valeur tant que la télécommande
  ne s'est pas endormie puis réveillée.
- Auto et le favori ont été mesurés avec une télécommande et un seul favori.
  La télécommande semble envoyer elle-même les niveaux du favori ; ce n'est
  pas prouvé ([protocole](docs/protocol.md#auto-and-favourite)). Aucune
  commande ne déclenche le favori.
- Non testé : l'ESP32-C3 Super Mini Plus, Linux et Windows, plusieurs lampes,
  un fonctionnement sur plusieurs jours, et la configuration Home Assistant
  (`esphome/halo-bridge.yaml`) avec le nouveau S3.

## Sources

| Chemin | Contenu |
|---|---|
| `s3/` | Le firmware radio du S3 (ESP-IDF). Le correctif d'émission est dans `s3/components/radio`. |
| `lib/` | Code C partagé par le S3, le C3 et les tests sur PC : les charges de la lampe (`lamp`), l'émission et l'interrogation (`link`), le modem (`modem`) et le format série C3–S3 (`wire`). |
| `mqtt/halo-mqtt.yaml` | La configuration du C3 (ESPHome). |
| `mqtt/components/halo_bridge` | Le côté C3 de la liaison avec le S3 et l'état de la lampe, repris de la v1.0.0, plus `halo_levels` : l'état reprend le niveau envoyé. |
| `mqtt/components/halo_mqtt` | Les sujets MQTT, les réglages du client et le préfixe. |
| `mqtt/components/halo_web` | Le serveur de la page web, son API HTTP et son mot de passe. |
| `mqtt/web/index.html` | La page web, intégrée au firmware du C3. |
| `mqtt/tests` | Les tests des composants du C3 (`check.sh`). |
| `esphome/` | La configuration Home Assistant d'origine pour le C3. Seules ses copies de fichiers de `lib/` ont changé (`halo_lamp.h`, `halo_payload.c`, `halo_payload.h`, `halo_wire.c`), tenues à jour par `make sync`. La CI la compile ; pas testée sur une lampe. |
| `test/`, `tools/` | Les tests sur PC (avec les nouveaux cas du simulateur de lampe) et les outils. |

## Documentation (en anglais)

[Installation](docs/installation.md) · [Câblage](docs/wiring.md) ·
[Appairage](docs/pairing.md) · [Page web](docs/web-ui.md) ·
[MQTT](docs/mqtt.md) · [API HTTP](docs/api.md) · [Cas d'usage : Loxone (en français)](docs/loxone.fr.md) ·
[Protocole](docs/protocol.md) · [Dépannage](docs/troubleshooting.md) ·
[Développement](docs/development.md) · [Changelog](CHANGELOG.md) ·
[Contribuer](CONTRIBUTING.md) · [Sécurité](SECURITY.md) · [Crédits](CREDITS.md)

## Avertissement

- Non officiel : sans lien avec BenQ ni ESPBoards, ni approuvé ou pris en
  charge par eux. BenQ et ScreenBar sont des marques de BenQ Corporation,
  citées ici seulement pour dire avec quoi cela fonctionne.
- Rien n'est ouvert ni modifié sur la lampe, et ce dépôt ne contient ni code
  ni firmware de BenQ. Le protocole radio a été reconstitué à partir du trafic
  entre une lampe et sa propre télécommande, et des projets cités dans les
  [crédits](CREDITS.md). La liaison n'est pas chiffrée : rien n'est
  contourné.
- À utiliser à tes risques ; aucune garantie (voir [LICENSE](LICENSE)).
- Le S3 pilote sa radio par des fonctions PHY privées et non documentées. Les
  auteurs d'esp-sdr-zephyr et de halo-esp32s3 préviennent que cela « may
  permanently alter the radio's analog characteristics » (peut modifier
  définitivement les caractéristiques analogiques de la radio). La
  certification radio du module peut donc ne pas couvrir cet usage. Respecte
  les règles radio de ton pays, et utilise la plus faible puissance
  d'émission qui fonctionne.

## Crédits

La base est [ESPBoards/screenbar-halo-bridge](https://github.com/ESPBoards/screenbar-halo-bridge)
([v1.0.0](https://github.com/ESPBoards/screenbar-halo-bridge/releases/tag/v1.0.0),
[article](https://www.espboards.dev/blog/benq-screenbar-halo-home-assistant/)).
Son code radio S3 s'appuie sur esp-sdr, esp-sdr-zephyr, halo-esp32s3,
halo-nrf52840 et benq-screenbar-halo-matter ; leurs rôles sont dans
[CREDITS.md](CREDITS.md). Le correctif répond à
l'[issue #1](https://github.com/ESPBoards/screenbar-halo-bridge/issues/1) du
projet d'origine.

## Licence

GPL-3.0-only (voir [LICENSE](LICENSE)), comme l'original. Les fichiers
modifiés depuis la v1.0.0 l'indiquent, avec la date. Exception : les schémas
de câblage de `docs/img`, (c) espboards.dev, CC BY-NC 4.0 (voir
[docs/img/README.md](docs/img/README.md)). Les nouveaux documents ne les
utilisent pas.
