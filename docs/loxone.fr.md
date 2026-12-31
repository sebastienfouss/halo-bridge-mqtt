# Cas d'usage : Loxone

[English](loxone.md)

Le pont est fait pour MQTT, avec n'importe quel broker et n'importe quel client
([MQTT](mqtt.md), en anglais). Cette page présente un cas d'usage : un Miniserver Loxone. Tu
obtiens une seule tuile dans l'app Loxone, avec les ambiances Off, Avant, Arrière, Lumineux et
Auto. La tuile suit la lampe, que tu passes par l'app ou par la télécommande.

Ce qu'elle montre vaut pour tout contrôleur qui garde sa propre copie de la lampe, comme une liste
de choix ou une scène : relie `mode/state` au choix du contrôleur, et son choix à la commande de
mode ([le mode](mqtt.md#one-mode-modeset-modestate), en anglais).

Testé le 2026-12-31 :
- un Miniserver Gen 2, avec le Loxone Config à jour à cette date, en français ;
- le pont en mqtt-v2.1.0, la première version avec le mode.

Les noms entre « » sont ceux de notre Loxone Config en français. Les exemples utilisent l'adresse
du pont `192.0.2.20` et le préfixe par défaut `benq/halo` : mets les tiens.

## Le principe

- **De la lampe vers la tuile :** le pont publie la lampe en un seul nombre, `mode/state`. Un
  abonnement MQTT du Miniserver le lit. Une formule le traduit en ambiance, sur l'entrée Mood du
  contrôleur d'éclairage.
- **De la tuile vers la lampe :** une seconde formule traduit les trois circuits du contrôleur
  (avant, arrière, Auto) en un seul nombre. Une sortie virtuelle l'envoie au pont en HTTP :
  `POST /api/set` avec `mode=<v>`.
- **La boucle :** chaque ambiance que le pont annonce lui revient comme une commande. Le pont
  reconnaît cet écho et ne fait rien : son journal indique « déjà fait »
  ([le mode](mqtt.md#one-mode-modeset-modestate), en anglais).

Avant le mode, nous avions construit la tuile à partir des sujets séparés (`front/state`,
`back/state`, `auto/state`), avec des détections de front et des formules. Auto met 5 à 10 s à se
confirmer, et les états arrivent un par un. La tuile montrait donc chaque étape intermédiaire, et la
renvoyait à la lampe. Une fois, après Off, la tuile a affiché « personnalisé » une demi-seconde, puis
Off à nouveau. Chaque correction faisait apparaître un autre cas. Le mode supprime ces étapes :
utilise-le.

## Pourquoi MQTT dans un sens, HTTP dans l'autre

- **L'état en MQTT :** un abonnement le fait entrer tout de suite. Quand la télécommande changeait
  la lampe, la tuile suivait dès que le pont publiait.
- **Les commandes en HTTP :** `mode/set` conviendrait, mais sur notre Miniserver, ses propres
  publications MQTT atteignaient la lampe 2 à 4 s après le clic. Chaque sortie n'était publiée
  qu'environ toutes les 2 s, et QoS 1 était pire. Une commande HTTP de sortie virtuelle atteignait
  la lampe tout de suite. `mode` dans `POST /api/set` fait la même chose que `mode/set`, échos
  compris.
- **L'en-tête :** les sorties virtuelles de Loxone n'envoient que l'authentification Basic, et la
  page du pont n'accepte que Digest. Un en-tête Digest calculé une fois suffit (étape 4), avec les
  risques décrits dans [sécurité](#sécurité).

## Avant de commencer

- **Le pont :** mqtt-v2.1.0 ou plus récent, appairé, avec un mot de passe de page à toi (pas
  `admin`) et un broker enregistré dans Réglages.
- **Le Miniserver :** relié au même broker par le client MQTT de Loxone (Config 15.3 et plus
  récent, pas sur le Miniserver Gen 1 ; voir [la page MQTT de Loxone](https://www.loxone.com/enen/kb/mqtt/), en anglais).
  Ce montage utilise un abonnement. Le Miniserver en accepte 16.
- **Un ordinateur avec Python 3**, pour fabriquer l'en-tête. Aucun paquet à installer.

## 1. L'état : un abonnement

Dans la partie MQTT de l'arborescence de la périphérie, ajoute un abonnement (« Subscription »).
Mets-le en analogique, avec le sujet `benq/halo/mode/state`. Nous l'avons appelé « Halo mode ».
Une fois le programme sur le Miniserver, la Liveview montre le mode de la lampe. Par exemple, `7`
veut dire les deux zones en Auto.

| `mode/state` | La lampe |
|---|---|
| `0` | Éteinte |
| `1`, `2`, `3` | Avant seul, arrière seul, les deux |
| `5`, `6`, `7` | Pareil, en Auto |
| `-1` | Inconnue : la radio est hors ligne, ou la lampe n'a pas encore été entendue |

## 2. La tuile : un contrôleur d'éclairage

Ajoute un « Contrôleur d'éclairage ». Le nôtre s'appelle « Halo ».

- **Onglet « Circuit d'éclairage » :** ajoute trois circuits de type « Tout ou rien » :
  - Lc1 « Avant » ;
  - Lc2 « Arrière » ;
  - Lc3 « Auto ».

  Leurs sorties ne commandent aucune lumière. Elles alimentent seulement la formule de l'étape 4.
- **Onglet « Ambiances » :** Off (ID 0) et Lumineux (ID 99) existaient déjà. Nous avons réglé
  Lumineux sur Lc1 et Lc2, et ajouté trois ambiances, qui ont reçu les ID 1, 2 et 3 :

| Ambiance | ID | Lc1 Avant | Lc2 Arrière | Lc3 Auto |
|---|---|---|---|---|
| Off | 0 | – | – | – |
| Avant | 1 | ● | – | – |
| Arrière | 2 | – | ● | – |
| Auto | 3 | ● | ● | ● |
| Lumineux | 99 | ● | ● | – |

Si tes ambiances reçoivent d'autres ID, change les nombres dans la formule de l'étape 3.

## 3. De la lampe vers la tuile : la formule « Ambiance »

Ajoute un bloc « Formule ». Relie l'abonnement « Halo mode » à son entrée I1, et donne-lui ce
texte :

```
IF(I1==3;99;IF(I1>3;3;I1))
```

Relie sa sortie R à l'entrée Mood du contrôleur (« Select mood by ID »). Si cette entrée
n'apparaît pas sur le bloc, coche Mood dans son « Affichage des valeurs ».

La formule :
- garde `0`, `1` et `2` (Off, Avant, Arrière) ;
- traduit `3` en `99` (Lumineux) ;
- traduit `5`, `6` et `7` en `3` (Auto).

## 4. De la tuile vers la lampe : la commande HTTP

### L'en-tête

Sur un ordinateur, dans ce dépôt :

```sh
python3 tools/loxone_header.py --check http://192.0.2.20 | pbcopy
```

Ce que fait l'outil :
- Il demande le mot de passe de la page.
- Il vérifie l'en-tête auprès du pont : un POST sans réglage, donc la lampe ne bouge pas. La réponse
  attendue est `HTTP 400, accepted`.
- Il copie l'en-tête, sur une ligne, sans saut de ligne à la fin. `pbcopy` est celui de macOS. Sans
  `| pbcopy`, l'outil affiche la ligne à la place.

L'en-tête reste valable tant que le mot de passe de la page ne change pas. Après un nouveau mot de
passe, relance l'outil et colle le nouvel en-tête.

### La sortie virtuelle

Ajoute une « Sortie virtuelle ». La nôtre s'appelle « Halo ».
- **Adresse :** `http://192.0.2.20`, **sans utilisateur ni mot de passe**. Loxone les enverrait
  en Basic, et le pont refuse Basic (`401`).
- **En dessous, une commande :** la nôtre s'appelle « Halo mode ».

| Champ | Valeur |
|---|---|
| « Commande avec ON » | `/api/set` |
| « HTTP body pour ON » | `mode=<v>` |
| « HTTP header quand ON » | la ligne donnée par l'outil : `Content-Type: application/x-www-form-urlencoded\r\nAuthorization: Digest …` |
| Méthode HTTP | `POST` |
| « Utiliser comme sortie numérique » | décoché, pour que la commande envoie la valeur |

À propos du champ d'en-tête :
- **Le `\r\n`** reste tel quel, quatre caractères, entre les deux en-têtes.
- **Pas de saut de ligne à la fin.** Avec un saut de ligne, le corps descendait d'une ligne, et le
  pont répondait `400`.
- **Le Content-Type est nécessaire.** Sans lui, Loxone envoyait `text/xml`, le pont ne trouvait
  aucun paramètre, et il répondait `400`.

### La formule « Mode »

Ajoute un second bloc « Formule ». Relie les sorties du contrôleur à ses entrées : I1 ← Lc1
(Avant), I2 ← Lc2 (Arrière), I3 ← Lc3 (Auto). Donne-lui ce texte :

```
IF(I3>0;IF(I1+I2>1;4;4+I1+2*I2);I1+2*I2)
```

Relie sa sortie R à la commande « Halo mode ».

Ce qu'elle envoie :
- `0` à `3` pour les zones.
- `4` pour l'ambiance Auto : Auto avec les zones allumées, ou les deux si aucune ne l'est. Depuis
  Avant, la lampe passe en Auto avec l'avant seul, comme avec la télécommande. Depuis Off ou
  Lumineux, les deux zones s'allument.
- `5` ou `6` si tu laisses une seule zone avec Auto, depuis les circuits de la tuile.

Ne relie pas l'abonnement directement à la commande. La tuile est le seul lien entre les deux, et
le pont s'occupe de l'écho.

## 5. Vérifier

- **Quand tu envoies le programme au Miniserver :** dans la Liveview, « Halo mode », « Ambiance » et
  « Mode » affichent les valeurs attendues. Le programme redémarre, et la commande repart : le
  journal de la page affiche `mode … (déjà fait)`, et la lampe ne bouge pas.
- **Dans l'app et à la télécommande :** voici ce que nous avons testé le 2026-12-31. Chaque action a
  envoyé une commande ou aucune, et la tuile n'a montré aucune étape intermédiaire :

| Action | Résultat |
|---|---|
| App : Off, depuis Auto | Un seul `mode=0`. La lampe s'est éteinte, et la tuile est restée sur Off. |
| App : Auto, depuis Off | Un seul `mode=4`. Les deux zones se sont allumées, puis Auto, confirmé 5 s plus tard. La tuile est restée sur Auto tout du long. |
| Télécommande : la molette, en Auto | La lampe est sortie d'Auto, et la tuile est passée à Lumineux. Écho de Loxone : « déjà fait ». |
| App : Auto, puis Off moins d'une seconde après | `mode=4`, puis `mode=0`. La lampe s'est éteinte, et la tuile est passée directement à Off. |
| Télécommande : allumage, et la lampe reprend Auto | La tuile est passée à Auto environ 6 s plus tard. Écho de Loxone : « déjà fait ». |
| Télécommande : l'avant éteint, en Auto | La lampe est sortie d'Auto avec l'arrière seul. La tuile est passée à Arrière, et l'avant est resté éteint. |
| Télécommande : zones et Auto, l'un après l'autre | La tuile a suivi chaque changement. Échos de Loxone : « déjà fait ». |
| App : Avant, depuis Auto | Un seul `mode=1`. L'avant seul, hors Auto, et la tuile sur Avant. |

## À savoir

- **Auto avec une seule zone allumée** s'affiche avec l'ambiance Auto, et les circuits de la tuile
  montrent alors les deux zones.
- **Le bouton d'allumage de la télécommande :** quand la lampe s'allume et reprend Auto, la tuile
  suit environ 6 s plus tard. Le pont n'apprend les zones qu'à sa lecture suivante de la lampe.
- **« La lampe n'a pas répondu »** est parfois apparu un instant dans le journal, après une commande.
  Chaque fois, le pont a ensuite affiché « Prêt », avec la lampe comme demandé.
- **Pas testé avec Loxone :**
  - La radio hors ligne. `mode/state` vaut alors `-1`, et une Mood de `-1` compte comme Off : la
    tuile affiche donc Off. Le pont refuse les commandes jusqu'au retour de la radio. Ensuite, un `0`
    tardif de Loxone est mis en attente, comme un écho ([le mode](mqtt.md#one-mode-modeset-modestate)).
  - La luminosité et la température de couleur. Une ambiance règle tous les circuits du contrôleur,
    même un variateur : chaque ambiance remettrait la luminosité à sa valeur. Utilise un bloc à part
    pour elles.

## Sécurité

- **L'en-tête vaut le mot de passe de la page pour chaque POST :**
  - les commandes de la lampe ;
  - l'appairage ;
  - les réglages MQTT et Wi-Fi ;
  - un nouveau mot de passe de page, qui ouvre aussi les mises à jour par le réseau.

  Il est refusé en GET. Nous avons vérifié les deux sur le pont.
- **Il circule en clair sur le réseau,** avec chaque commande, comme le reste du HTTP du pont.
  ESPHome ne garde pas trace des nonces qu'il distribue (« stateless … does not defend against
  replay », dans son `web_server_idf`). Quiconque enregistre l'en-tête peut donc le réutiliser.
- **Il est enregistré dans ton projet Loxone,** avec la sortie virtuelle. Traite le fichier du
  projet et ses sauvegardes comme le mot de passe.
- **Pour le révoquer,** change le mot de passe de la page dans Réglages, puis fabrique un nouvel
  en-tête pour Loxone.
- **Il repose sur la vérification actuelle d'ESPHome** (2026.9.1). Un ESPHome qui suivrait les nonces
  le refuserait : les commandes de Loxone recevraient alors `401`.

Voir aussi [SECURITY.md](../SECURITY.md) (en anglais).
