<p align="center"><img src="docs/logo/logo-256.png" width="160" alt="Logo"></p>

# 👆 NOUVEAU : CONTRÔLE TON HORLOGE À DISTANCE, DEPUIS LE SITE

# 📱 Son écran en direct, à toucher depuis un ordinateur ou un téléphone

# 🎙️ Écoute son micro, si tu l'autorises : l'horloge le dit tant que ça dure

![L'onglet À distance, pendant l'écoute du micro](docs/images/tableau-a-distance.jpg)

---

# Lenovo Smart Clock (Gen 1) sous Linux : cadran « Liquid Glass »

Une Lenovo Smart Clock Gen 1 (CD-24501F, MT8167S) sans Google : Alpine Linux, un cadran en
verre dépoli façon iOS, la musique du téléphone en Bluetooth, des réveils qui sonnent même
sans Internet, et un tableau de bord sur le serveur de la maison pour tout régler.

![Le cadran, sur mon fond d'écran](docs/images/cadran-accueil-neon.png)

> **Projet de base.** Tout le travail de fond (déverrouillage, noyau, Wi-Fi, son, écran,
> Bluetooth, Home Assistant) vient du projet de **kortregt**,
> [kortregt/lenovo-smart-clock-linux](https://github.com/kortregt/lenovo-smart-clock-linux), avec
> l'historique de ce travail ; son README d'origine est dans [README-original.md](README-original.md).
> Son projet n'a pas de licence : ses fichiers restent à lui, et la licence de ce dépôt ne les
> couvre pas.

> **Tu reprends mon travail ? Tu dois me créditer.** Voir [Licence](#licence--me-créditer-est-obligatoire).

## Ce qui change par rapport au projet de base

| | |
|---|---|
| **Double démarrage** | Linux sur le slot A, Android d'origine intact sur le slot B. Le programme [bascule/](bascule/) passe de l'un à l'autre en un clic (Windows et Linux). |
| **Cadran Liquid Glass** | Heure géante, plaques de verre « liquide » transparent, qui garde les couleurs du fond (le bord les courbe comme une vraie lentille et prend la lumière, qui tourne avec l'heure comme le soleil ; GLASS=frosted pour l'ancien verre dépoli), fond qui suit l'heure du jour ou un fond d'écran, version nuit en noir et gris quand la pièce est sombre. |
| **12 cadrans** | Liquide, Titan, Flottant, Aiguilles, Californie, Solaire, Anneaux, Modulaire, Calendrier, Monde, En lettres et Volets, chacun avec sa couleur au choix. |
| **6 onglets** | Réveils, Horloge, Météo, Musique, Minuteur et Réglages, dans une barre de gros boutons en bas de l'écran. Sur l'horloge elle est cachée : on touche l'écran pour la faire venir. Ou on glisse vers la gauche et la droite, d'une page à l'autre. |
| **Animations** | Les pages glissent et se posent, ce qu'on ouvre arrive par la droite, la bulle blanche des onglets s'étire d'un bouton à l'autre, le verre s'éclaire sous le doigt. Elles restent légères : si l'écran ne suivait plus, l'horloge les simplifie toute seule. |
| **Réglages** | Sept grandes cases, qui disent chacune ce qui est choisi : cadran, fond d'écran, écran et son, météo, réveil, nuit et appareil. 16 fonds d'écran dégradés, ou ta photo. Les choix sont gardés après une mise à jour. |
| **Musique** | Le téléphone envoie sa musique en Bluetooth ; écran « en cours de lecture » teinté par la pochette. |
| **Réveils** | Le premier onglet. Trois réveils, chacun avec son son : sonneries personnelles, Deezer, **le journal de 9h de France Inter** (téléchargé dès sa sortie, vers 9h13, et gardé sur l'horloge jusqu'au suivant), volume qui monte jusqu'au volume de l'horloge (50 au minimum), sonneries en secours sans Internet, **simulateur d'aube** (l'écran s'éclaire jusqu'à 45 min avant), Répéter / Arrêter à l'écran. **Répéter** attend de 1 à 60 min, au choix (Réglages › Réveil). |
| **Un seul volume** | Le même pour la musique et les réveils, sur une grande barre : dans le centre de contrôle, dans les réglages, et **pendant que le réveil sonne**, pour le baisser sans l'arrêter. Les boutons de l'horloge marchent aussi à ce moment-là. |
| **Port USB** | Au choix (Réglages › Appareil) : **PC**, pour relier l'horloge à un ordinateur, **Fichiers**, pour en échanger avec un PC comme avec un téléphone Android (ou tenir **+ et −** pendant 2 secondes), ou **Chargeur**, pour recharger un téléphone. En Chargeur, il ne faut jamais y brancher un ordinateur, même éteint. Pas encore essayé sur une vraie horloge. |
| **Écran de nuit** | De 22 h à 7 h : fond noir, l'heure seule, rétroéclairage au plus bas (un peu plus avec une lampe). Un toucher remet l'écran normal 1 min 30 ; l'aube et la sonnerie passent avant. |
| **Ciel étoilé** | À la place du noir, si on le choisit (Réglages › Nuit) : le vrai ciel au-dessus de l'horloge, comme par une fenêtre. Étoiles, constellations, planètes et Lune, calculées par l'horloge elle-même, avec leur nom ; et la **Station spatiale** quand elle passe, avec sa trace et l'heure de son prochain passage visible. On glisse le doigt pour regarder ailleurs, on touche pour fermer. |
| **Météo** | Open-Meteo, gratuit et sans compte, prévisions sur 5 jours ; sous les prévisions, **vigilance Météo-France** du département (via MeteoAlarm), **qualité de l'air, UV et pollens** du jour, chacun avec sa couleur ; un triangle jaune, orange ou rouge à côté de la météo quand une vigilance est en cours. **« Pluie dans 20 min »** sur l'accueil quand la pluie ou la neige approche (au quart d'heure près), et un **ciel animé** derrière les prévisions : soleil, gouttes, neige, brouillard, orage, étoiles ; il réagit au doigt. |
| **Bilan du matin** | Quand on arrête le réveil : la météo du jour et quoi prendre (parapluie, manteau), lever et coucher du soleil, lune, temps de demain et prochain jour férié. |
| **Minuteur et sieste** | Un onglet pour les deux : minuteur (molettes ou 1 à 30 min, +1 min, pause), compte à rebours sur l'accueil, écran « Minuteur terminé » ; sieste de 10 min à 1 h qui sonne comme un réveil. |
| **Tableau de bord** | Un programme pour ZimaOS (ou tout serveur) : voir l'écran en direct, choisir le cadran, sa couleur et le fond d'écran, régler réveils, luminosité, volume et sonneries, envoyer ses photos, envoyer un message, mettre à jour, plusieurs horloges. Il se met aussi à jour lui-même : on dépose le fichier, il l'essaie, l'installe et redémarre tout seul. Voir [dashboard/LISEZMOI.md](dashboard/LISEZMOI.md). |
| **Contrôle à distance** | Dans le tableau de bord, onglet *À distance* : l'écran de l'horloge en direct, à toucher, glisser ou garder appuyé comme si on était devant, à la souris ou au doigt depuis un téléphone, avec les touches **+** et **−**. Un petit signe s'affiche sur l'horloge pendant ce temps, et chaque horloge peut l'interdire (Réglages › Appareil). Si on l'autorise, on entend aussi la pièce par ses **micros** : l'horloge affiche « Micro écouté » tant que ça dure, et son interrupteur, derrière, les coupe. Pas encore essayé sur une vraie horloge. |
| **Simulateur** | Dans le tableau de bord : essayer une mise à jour avant de l'installer, sur une horloge virtuelle qui fait tourner son vrai écran, à la souris, avec l'heure et la météo qu'on veut. |
| **Mises à jour sûres** | Depuis le tableau de bord, avec une barre de progression en verre sur l'horloge, retour à la version précédente, et **vérification après redémarrage** : si l'horloge ne redémarre pas correctement 3 fois, l'ancienne version revient toute seule. |
| **Mode secours** | Si le cadran plante en boucle, un écran de secours affiche l'adresse, le Wi-Fi et comment réparer. |
| **Wi-Fi sans câble** | Changer de réseau depuis le tableau de bord (avec retour à l'ancien en cas d'erreur) ; Wi-Fi perdu → l'horloge ouvre son propre Wi-Fi et affiche un **QR code** : le téléphone le scanne, et une page s'ouvre pour choisir le réseau. |

## Le cadran

Les images sont dessinées par le simulateur du cadran ([tools/clocksim.sh](tools/clocksim.sh)),
avec le même code que sur l'horloge (800 × 480).

### Accueil, selon l'heure du jour

| Aube | Jour |
|---|---|
| ![](docs/images/cadran-accueil-aube.png) | ![](docs/images/cadran-accueil-jour.png) |
| **Soir** | **Nuit** |
| ![](docs/images/cadran-accueil-soir.png) | ![](docs/images/cadran-accueil-nuit.png) |

### Les onglets et les réglages

| On touche l'horloge : les onglets | Les réglages |
|---|---|
| ![](docs/images/cadran-onglets.png) | ![](docs/images/cadran-reglages.png) |
| **Réglages › Nuit** | **Réglages › Fond d'écran** |
| ![](docs/images/cadran-reglages-nuit.png) | ![](docs/images/cadran-reglages-fonds.png) |
| **Réglages › Écran et son** | **On glisse : la page d'à côté arrive** |
| ![](docs/images/cadran-reglages-ecran.png) | ![](docs/images/cadran-reveils-glisser.png) |

### Les 12 cadrans

À choisir dans Réglages › Cadran, avec leur couleur ; ou en laissant le doigt sur l'horloge.

![Les 12 cadrans](docs/images/cadran-les-cadrans.png)

| Réglages › Cadran | « Pluie dans 20 min » |
|---|---|
| ![](docs/images/cadran-reglages-cadrans.png) | ![](docs/images/cadran-pluie-arrive.png) |

### Les 16 fonds d'écran

À choisir dans Réglages › Fond d'écran, ou sur le tableau de bord. « Auto » passe de l'aube au
jour, au soir et à la nuit.

![Les 16 fonds d'écran](docs/images/cadran-les-fonds.jpg)

### Mes fonds d'écran

Ceux de mes horloges, et de la plupart des images de cette page. Pour les mettre sur la tienne :
télécharge-les, puis dépose-les sur la page *Fonds et sonneries* du tableau de bord.

| Le jour : [neon-jour.webp](fonds-ecran/neon-jour.webp) | La nuit : [neon-nuit.webp](fonds-ecran/neon-nuit.webp) |
|---|---|
| ![](fonds-ecran/neon-jour.webp) | ![](fonds-ecran/neon-nuit.webp) |

### Le ciel animé des prévisions

| Soleil | Pluie |
|---|---|
| ![](docs/images/cadran-ciel-soleil.png) | ![](docs/images/cadran-ciel-pluie.png) |
| **Neige** | **Le bilan, après « Arrêter »** |
| ![](docs/images/cadran-ciel-neige.png) | ![](docs/images/cadran-bilan.png) |

### Le ciel étoilé, la nuit

| Le ciel d'un soir de décembre | La Station spatiale passe |
|---|---|
| ![](docs/images/cadran-ciel-etoile.png) | ![](docs/images/cadran-station.png) |

À activer dans Réglages › Nuit (« Voir » le montre à toute heure) ou dans l'onglet
*Cadran* du tableau de bord. Le ciel est celui de la position écrite dans
[weather.conf](rootfs-overlay/etc/clock/weather.conf), qui ne sort pas de l'horloge pour ça : elle
calcule tout sur place. Seule la trajectoire de la station vient d'Internet, deux fois par jour
(CelesTrak, gratuit et sans compte) ; sans elle, le reste du ciel s'affiche quand même. L'écran
regarde vers le sud, et se tourne tout seul vers la station quand elle passe ; sa trace est verte
quand le Soleil l'éclaire (on la voit alors à l'œil nu), grise quand elle est dans l'ombre de la
Terre. Les nuages, eux, ne sont pas montrés.

### Musique

| Pochette chaude | Pochette froide |
|---|---|
| ![](docs/images/cadran-musique.png) | ![](docs/images/cadran-musique-froide.png) |
| **Sans pochette** | **Accueil avec la musique** |
| ![](docs/images/cadran-musique-sans-pochette.png) | ![](docs/images/cadran-accueil-musique.png) |

### Réveils et simulateur d'aube

| Les réveils | Régler un réveil |
|---|---|
| ![](docs/images/cadran-reveils.png) | ![](docs/images/cadran-edition.png) |
| **Réglages › Réveil : l'aube, le bilan et « Répéter »** | **Ça sonne** |
| ![](docs/images/cadran-reglages-matin.png) | ![](docs/images/cadran-sonnerie.png) |
| **Choisir le son** | |
| ![](docs/images/cadran-son.png) | |

Chaque réveil a son propre son. Toucher un son le fait écouter. Ce que fait le réveil est noté dans
`/var/log/clock-alarm.log` (« Journaux » du tableau de bord).

**Les 23 radios en direct sont coupées pour le moment**, trop instables le matin. Un réveil encore réglé
sur une radio joue toutes les sonneries. Elles sont toujours dans
[rootfs-overlay/etc/clock/radios.conf](rootfs-overlay/etc/clock/radios.conf)
(`id|catégorie|nom|flux MP3`) : enlever le `#` devant une ligne remet la radio.

L'aube, 25 min, 10 min puis 1 min avant le réveil :

| | | |
|---|---|---|
| ![](docs/images/cadran-aube-debut.png) | ![](docs/images/cadran-aube-milieu.png) | ![](docs/images/cadran-aube-fin.png) |

### Le reste

| Prévisions | Centre de contrôle (glisser vers le bas) |
|---|---|
| ![](docs/images/cadran-previsions.png) | ![](docs/images/cadran-centre.png) |
| **Minuteur** | **Sieste** |
| ![](docs/images/cadran-minuteur-en-cours.png) | ![](docs/images/cadran-sieste.png) |
| **Volume** | **Réglages › Appareil : Wi-Fi, tableau de bord, mises à jour, port USB, contrôle à distance** |
| ![](docs/images/cadran-volume.png) | ![](docs/images/cadran-appareil.png) |
| **Écran de nuit (22 h – 7 h, luminosité au plus bas)** | **Mise à jour en cours** |
| ![](docs/images/cadran-ecran-nuit.png) | ![](docs/images/cadran-mise-a-jour.png) |
| **Mode nuit** | **Mode nuit avec la musique** |
| ![](docs/images/cadran-nuit.png) | ![](docs/images/cadran-nuit-musique.png) |

### Wi-Fi perdu : scanner pour reconnecter l'horloge

![Le QR code qui reconnecte l'horloge](docs/images/cadran-wifi-qr.png)

### Mode secours

![Mode secours](docs/images/mode-secours.png)

## Le tableau de bord

Il tourne sur le serveur de la maison (ZimaOS ici) et trouve les horloges tout seul sur le
réseau. Les images viennent d'un tableau de bord de démonstration avec des horloges de test.

| Les horloges | Une horloge : écran en direct et message |
|---|---|
| ![](docs/images/tableau-horloges.jpg) | ![](docs/images/tableau-general.jpg) |
| **Le cadran et le fond d'écran, à distance** | **Associer une horloge avec son code** |
| ![](docs/images/tableau-cadran.jpg) | ![](docs/images/tableau-associer.jpg) |
| **Réveils et aube** | **Écran et son** |
| ![](docs/images/tableau-reveils.jpg) | ![](docs/images/tableau-ecran-son.jpg) |
| **Fonds d'écran et sonneries** | **Système et Wi-Fi** |
| ![](docs/images/tableau-fonds-sonneries.jpg) | ![](docs/images/tableau-systeme-wifi.jpg) |
| **Le simulateur** | **Mettre à jour le site** |
| ![](docs/images/tableau-simulateur.jpg) | ![](docs/images/tableau-site.jpg) |
| **Contrôler à distance, et écouter le micro** | |
| ![](docs/images/tableau-a-distance.jpg) | |

## Installer

### L'horloge est encore sous Android

Il faut une Gen 1, un câble USB-A ↔ USB-A, un PC sous Linux et l'habitude du terminal. Dans
l'ordre :

1. **Sauvegarder toute la mémoire** de l'horloge : [docs/02-backup.md](docs/02-backup.md) (en
   anglais). C'est le seul vrai retour en arrière.
2. La déverrouiller : [docs/01-unlocking.md](docs/01-unlocking.md) (en anglais). Ça efface ses
   données.
3. Construire et installer Linux sur le slot A : [docs/11-gen1-slot-a.md](docs/11-gen1-slot-a.md).
   Ce guide dit tout ce qu'il faut préparer, puis l'installe avec `tools/install-slot-a.sh`,
   d'abord à l'essai.
4. Mettre le tableau de bord sur le serveur : [dashboard/LISEZMOI.md](dashboard/LISEZMOI.md).

Il n'y a pas d'image toute prête à télécharger : le système contient les pilotes Wi-Fi de
Lenovo, que chacun tire de sa propre sauvegarde.

### L'horloge est déjà sous ce Linux

Pas de câble : envoyer le paquet `smartclock-update-….tar.gz` du dossier [MAJ/](MAJ/) sur la page
*Mises à jour* du tableau de bord, puis sur l'horloge Réglages › Appareil › *Rechercher* et
*Installer*. Avec plusieurs horloges : *Tout mettre à jour*, sur cette même page. Si elle ne
redémarre pas bien, l'ancienne version revient toute seule.

Depuis une version d'avant, l'horloge peut rester bloquée à 100 % sur « Redémarrage de
l'horloge » : la débrancher 10 secondes et la rebrancher. Ça n'arrive qu'une fois, c'est corrigé
depuis « Le journal de 9h toujours prêt ».

Le tableau de bord aussi se met à jour sans rien démonter : déposer `smartclock-site-….tar.gz` dans
son onglet *Site*. Il redémarre tout seul, en quelques secondes. Un tableau de bord qui n'a pas
encore cet onglet se remplace une dernière fois à la main :
[comment faire](dashboard/LISEZMOI.md#mettre-à-jour-le-tableau-de-bord).

### Revenir à Android

[bascule/LISEZMOI.md](bascule/LISEZMOI.md) (`sh bascule/build.sh` fabrique les programmes Windows
et Linux).

## Dossiers

| Dossier | Contenu |
|---|---|
| [userspace/clockface/](userspace/clockface/) | Le cadran (C, LVGL 9), et ses simulateurs : en images sur PC, et dans le navigateur (`web/`) |
| [dashboard/](dashboard/) | Le tableau de bord (Go) et l'agent qui tourne sur l'horloge |
| [rootfs-overlay/](rootfs-overlay/) | Les fichiers ajoutés à Alpine : démarrage, réveils, météo, Bluetooth |
| [initramfs/](initramfs/) | Le premier programme au démarrage, dont le retour automatique en arrière |
| [kernel/patches/](kernel/patches/) | Les corrections du noyau (dont le Wi-Fi point d'accès) |
| [fonds-ecran/](fonds-ecran/) | Mes deux fonds d'écran, jour et nuit |
| [tools/](tools/) | Construction des images, installation, simulateur |
| [tests/](tests/) | Tests sur PC : cadran, ciel étoilé, tableau de bord, simulateur, Wi-Fi, météo, Bluetooth |
| [bascule/](bascule/) | Choisir Linux ou Android au démarrage |
| [docs/](docs/) | Toute la documentation, dans l'ordre |

## Avertissements

- Faire la **sauvegarde complète** d'abord : c'est le seul vrai retour en arrière.
- Testé sur une seule horloge Gen 1 ; la Gen 2 n'est pas couverte.
- Rien ici n'est soutenu par Lenovo ou Google.

## Licence : me créditer est obligatoire

Ce que j'ai ajouté au projet de base (cadran, tableau de bord, réveils, bascule, tests, guides,
images…) est sous [licence Apache 2.0](LICENSE). Tu peux le reprendre et le modifier, mais si tu
le partages, tu dois :

- **me citer** : garder le fichier [NOTICE](NOTICE), avec mon pseudo et le lien de ce projet ;
- joindre la licence ;
- indiquer les fichiers que tu as changés.

Par exemple, dans ton README :

> Basé sur [smart-clock-modded](https://github.com/mlvvv69/smart-clock-modded) de mlvvv69.

Cette licence ne couvre que mon travail. Pour les fichiers de **kortregt**, c'est à lui qu'il faut
demander, et les éléments d'autres auteurs (polices, icônes, étoiles, noyau…) gardent leur propre
licence : la liste est dans [NOTICE](NOTICE). Elle ne couvre pas non plus les deux images de
[fonds-ecran/](fonds-ecran/).

## Remerciements

- **Olaf Frohn** pour le catalogue d'étoiles et les tracés des constellations de
  [d3-celestial](https://github.com/ofrohn/d3-celestial) (licence BSD, dans
  [stars-data/](userspace/clockface/stars-data/)), et **[CelesTrak](https://celestrak.org)** pour la
  trajectoire de la Station spatiale.
- **kortregt** pour [tout le projet de base](https://github.com/kortregt/lenovo-smart-clock-linux).
- Les crédits complets (déverrouillage, noyau, LVGL, Inter, Meteocons, BlueZ…) sont dans
  [README-original.md](README-original.md#credits).
