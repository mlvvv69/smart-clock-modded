# 11 — Smart Clock Gen 1 : Linux sur le slot A, interface « Liquid Glass »

Ce guide installe Alpine Linux et le cadran « Liquid Glass » sur le **slot A** de l'horloge
(`boot_a` et `system_a`). Android reste sur le **slot B** et n'est jamais modifié : on y
revient d'une commande. La conception est décrite dans
[`superpowers/specs/2026-12-13-liquid-glass-gen1-design.md`](superpowers/specs/2026-12-13-liquid-glass-gen1-design.md).

Ce que fait l'horloge ensuite :

- **Accueil** : l'heure en très grand sur ton fond d'écran, la date en français, une
  pastille de verre dépoli avec la météo et le prochain réveil.
- **Musique depuis le téléphone, en Bluetooth** : le téléphone s'appaire avec « Smart
  Clock » comme avec une enceinte. L'horloge affiche la pochette, le titre, l'artiste, la
  progression et les boutons précédent, lecture/pause et suivant.
- **Météo** d'Open-Meteo (gratuit, sans compte), **réveils**, **volume**.

## Ce qu'il te faut

- Une Lenovo Smart Clock **Gen 1** (CD-24501F). La Gen 2 n'est pas couverte.
- Un câble **USB-A mâle ↔ USB-A mâle** : le port de l'horloge est un port USB-A.
- Un PC **x86-64 sous Linux** (Ubuntu 26.04 ici) : le compilateur du noyau, GCC 4.9, n'existe
  que pour lui. Sur un Mac, une machine virtuelle x86-64 fait l'affaire ([03](03-kernel.md)).
- Une trentaine de Go libres (la sauvegarde en fait déjà 7,3).
- Être à l'aise avec un terminal. **Tu peux rendre l'horloge inutilisable** : sans la
  sauvegarde complète, il n'y a pas de vrai retour en arrière.

Tu as **déjà** une horloge sous ce Linux ? Saute tout ça : les mises à jour passent par le
tableau de bord, sans câble ([`dashboard/LISEZMOI.md`](../dashboard/LISEZMOI.md)).

## Avant de commencer (une seule fois)

1. Fais d'abord la **sauvegarde de l'eMMC** ([02](02-backup.md)) : lance `mtkclient`, qui attend
   l'horloge, puis maintiens **volume +** en branchant son alimentation. Garde cette sauvegarde
   aussi sur un autre disque, et pour toi : elle contient ton mot de passe Wi-Fi. Ensuite seulement, déverrouille le bootloader ([01](01-unlocking.md)), ce qui efface
   les données de l'horloge.
2. **Le Wi-Fi.** L'horloge n'a pas de pile pour garder l'heure : elle la prend sur Internet
   à chaque démarrage. Sans Wi-Fi, elle afficherait une date de 2009, sans météo ni
   pochettes. Dans un terminal (`BUILD` est ton dossier de construction, ici `~/sc-build`) :

   ```sh
   wpa_passphrase "NomDeTonWifi" > ~/sc-build/wifi.conf
   ```

   Tape ton mot de passe Wi-Fi puis Entrée. Le fichier garde le mot de passe en clair dans
   un commentaire : `tools/mkrootfs.sh` ne copie pas ce commentaire dans l'horloge.
   Protège-le avec `chmod 600 ~/sc-build/wifi.conf`.
3. **Ta ville**, pour la météo : dans
   [`rootfs-overlay/etc/clock/weather.conf`](../rootfs-overlay/etc/clock/weather.conf)
   (latitude, longitude et département pour la vigilance ; Lyon par défaut). Les mises à jour n'y
   touchent pas.
4. **Le fond d'écran** (facultatif) : une image en 800×480 dans `~/sc-build/wallpaper.ppm`.
   Depuis n'importe quelle image :

   ```sh
   python3 -c "from PIL import Image, ImageOps; ImageOps.fit(Image.open('mon-image.png').convert('RGB'), (800, 480), Image.LANCZOS).save('$HOME/sc-build/wallpaper.ppm')"
   ```

   Sans fond d'écran, le fond suit l'heure (aube, jour, soir, nuit).
5. **SSH** (facultatif) : avec une clé publique (`SSH_PUBKEY=~/.ssh/id_ed25519.pub` à la
   construction), tu peux te connecter en `ssh root@<adresse de l'horloge>`. Sans clé, il
   reste la console série USB (plus bas), qui s'ouvre **sans mot de passe** : quelqu'un qui
   branche un câble sur l'horloge en a le contrôle, Wi-Fi compris.
6. **Vérifie de quel côté est ton Android.** Ce guide écrit sur le slot A et compte sur l'Android
   du slot B. En mode fastboot (plus bas), `fastboot getvar current-slot` doit répondre `b`. S'il
   répond `a`, fais `fastboot set_active b` puis `fastboot reboot`, et ne continue que si Android
   démarre bien ainsi.

## Préparer le PC

Les outils :

```sh
sudo apt install build-essential bc bison flex libssl-dev git python3 python3-pil cpio \
    kmod device-tree-compiler lz4 e2fsprogs curl jq golang-go fastboot wpasupplicant \
    gcc-aarch64-linux-gnu g++-aarch64-linux-gnu qemu-user-binfmt
```

Le noyau demande en plus `python2`, qui n'existe plus dans les Ubuntu récents : construis-le sous
Ubuntu 22.04, dans une machine virtuelle ou un conteneur, comme dans [03](03-kernel.md).

Le dossier de construction, `~/sc-build`, est en dehors du projet et doit contenir :

| Dans `~/sc-build` | D'où ça vient |
|---|---|
| `lvgl/` | `git clone -b v9.6.0 https://github.com/lvgl/lvgl ~/sc-build/lvgl` |
| `gcc49/` et `kernel/` | les deux `git clone` de [03](03-kernel.md), faits dans `~/sc-build` |
| `initramfs-src/bb/bin/busybox` | un busybox **statique pour arm64** : celui du paquet `busybox-static` (arm64) d'Ubuntu, sorti avec `dpkg-deb -x` |
| `wifi.conf`, `wallpaper.ppm`… | l'étape d'avant |

Et dans le projet, un dossier pour les images : `mkdir -p build`.

## Construire

Dans le dossier du projet, avec `BUILD=~/sc-build` (sans espace dans le chemin). Le noyau se
construit **deux fois** : la première donne `gen_init_cpio`, l'outil dont l'initramfs a besoin,
et la seconde met cet initramfs dedans.

```sh
# 1. Le noyau, une première fois, comme dans 03 : les correctifs de kernel/patches, la
#    configuration d'origine, et kernel/smartclock.config SAUF la ligne CONFIG_INITRAMFS_SOURCE

# 2. L'initramfs, qui monte system_a
BUILD=~/sc-build CLOCK_SLOT=a sh tools/mkinitramfs.sh

# 3. Le noyau encore, avec l'initramfs intégré (ARCH et CROSS_COMPILE exportés comme dans 03)
(cd ~/sc-build/kernel &&
    scripts/config --file out/.config --set-str INITRAMFS_SOURCE "$HOME/sc-build/initramfs.list" &&
    make O=out olddefconfig && make O=out -j8)

# 4. L'image de démarrage, à partir de l'en-tête d'origine (le fichier de sauvegarde n'est que lu)
K=~/sc-build/kernel/out/arch/arm64/boot
python3 tools/repack_boot.py "<sauvegarde>/parts/boot_b.bin" $K/Image.gz \
    $K/dts/mediatek/mt8167s_ref.dtb build/boot_a-linux.img \
    --cmdline "bootopt=64S3,32N2,64N2 buildvariant=user keep_initramfs"

# 5. Le programme du tableau de bord pour l'horloge (facultatif : dashboard/LISEZMOI.md)
BUILD=$HOME/sc-build sh dashboard/build.sh

# 6. Le système (Alpine, le cadran, le Wi-Fi, ton fond d'écran)
sudo BUILD=$HOME/sc-build CLOCK_SLOT=a VENDOR="<sauvegarde>/parts/vendor_b.bin" \
    TZ_NAME=Europe/Paris sh tools/mkrootfs.sh
```

L'image de démarrage doit faire moins de 16 Mio : l'initramfs écrit son journal juste après.

**Voir le cadran sur le PC avant de flasher** : `BUILD=~/sc-build sh tools/clocksim.sh`
dessine chaque écran (accueil, musique, prévisions, réveils, sonnerie, volume) en PNG dans
`build/clocksim/`. Et une mise à jour s'essaie à la souris sur la page *Simulateur* du tableau
de bord ([`dashboard/LISEZMOI.md`](../dashboard/LISEZMOI.md)).

## Installer

1. Mets l'horloge en **mode fastboot** : débranche-la, maintiens le bouton **volume +**,
   puis rebranche-la (garde le bouton appuyé jusqu'à ce que `fastboot devices` la montre).
2. Essai sans rien changer au démarrage normal :

   ```sh
   sh tools/install-slot-a.sh
   ```

   Le script vérifie que c'est bien l'horloge (`mt8167s`, déverrouillée). Il écrit ensuite
   `boot_a` et `system_a`, puis démarre Linux une fois depuis la RAM. Il demande
   confirmation à chaque étape (`--yes` pour ne rien demander, `--dry-run` pour seulement
   afficher les commandes). Au redémarrage suivant, c'est Android qui revient.
3. Si tout va bien, pour démarrer sur Linux à chaque fois :

   ```sh
   sh tools/install-slot-a.sh --commit
   ```

   Il réécrit les deux partitions puis fait `fastboot set_active a`. Une minute après le
   démarrage, `abmark` indique au bootloader que le slot A a bien démarré. Si Linux ne
   démarre pas, le bootloader repasse tout seul sur Android au bout de quelques essais.

Le script n'écrit jamais une partition du slot B.

## Premier démarrage

- Le cadran s'affiche en quelques secondes. L'heure est juste dès que le Wi-Fi a trouvé un
  serveur de temps (moins d'une minute en général). La météo arrive juste après.
- **Appairer le téléphone** : dans les réglages Bluetooth du téléphone, choisis « Smart
  Clock ». Il n'y a pas de code. Lance une musique : l'écran musique s'ouvre avec la
  pochette, cherchée en ligne d'après le titre et l'artiste.
- L'horloge est visible en Bluetooth dès le démarrage (le centre de contrôle affiche
  « Bluetooth : visible »). Une fois tes appareils appairés, tu peux la masquer aux autres
  avec `touch /var/lib/clock/bt-hidden` sur la console (et `rm` pour la rendre de nouveau
  visible) : sinon, n'importe qui à portée peut s'y connecter.

## Utilisation

| Geste | Effet |
|---|---|
| Toucher l'écran, sur l'horloge | les six onglets arrivent en bas : **Réveils**, **Horloge**, **Météo**, **Musique**, **Minuteur**, **Réglages** ; ils repartent seuls après 6 s, ou en touchant encore. Sur les autres pages, ils restent |
| Glisser vers la gauche ou la droite | la page d'à côté, dans l'ordre des onglets |
| Glisser du haut vers le bas, sur n'importe quelle page | le centre de contrôle : luminosité (curseur, ou Auto pour le capteur de lumière) et volume, avec les onglets dessous. Toucher à côté ou glisser vers le haut le referme |
| Laisser le doigt sur l'horloge | choisir le cadran et sa couleur |
| Toucher la météo ou la cloche, dans la pastille | les prévisions ; les réveils (ou le minuteur qui tourne) |
| Toucher un réveil | l'heure, les jours et le son |
| La flèche en haut à gauche, ou glisser vers la droite | revenir d'où l'on vient |
| Toucher la pochette | retour à l'horloge, le morceau reste dans la pastille du bas |
| Toucher la pastille musique | l'écran musique (sans musique, elle rappelle de se connecter en Bluetooth à « Smart Clock ») |
| Les deux boutons de volume ensemble | lecture/pause |
| Volume + / − | le volume, affiché dans une capsule en haut ; aussi pendant que le réveil sonne |

Sans toucher l'écran, les réveils, la météo et le minuteur (s'il ne tourne pas) laissent la place
à l'horloge au bout de 30 s, les réglages au bout de 2 minutes, et l'écran musique 30 s après l'arrêt
de la lecture. Quand un réveil sonne, la musique du téléphone se met en pause.

Les animations se règlent toutes seules : si l'horloge n'arrive plus à dessiner assez d'images
pendant qu'une page glisse, elle enlève d'abord les ombres et les effets, puis le mouvement
(`clockface: … lighter motion` dans son journal).

### Réveil sur une playlist Deezer (sans téléphone)

Avec un serveur à la maison qui fait tourner Home Assistant et Music Assistant (en conteneurs,
par exemple sous ZimaOS), le réveil peut jouer une playlist Deezer sur le haut-parleur de
l'horloge, qui est un lecteur Music Assistant (squeezelite) :

1. Music Assistant : fournisseur de musique **Deezer** (connexion par le jeton « ARL ») et
   fournisseur de lecteurs **Squeezelite** ; l'horloge apparaît comme « Smart Clock ».
2. Home Assistant : l'intégration **Music Assistant**, le paquet
   [`homeassistant/smart_clock.yaml`](../homeassistant/smart_clock.yaml) (voir
   [09](09-home-assistant.md#alarms)), et un jeton d'accès longue durée.
3. `$BUILD/ha.conf` (modèle : `ha.conf.example`, avec `HA_WEATHER` vide pour garder
   Open-Meteo), puis reconstruire et installer : il est copié dans `/etc/clock/ha.conf`.
4. Dans Home Assistant, **Smart Clock alarm music** : le lien de la playlist Deezer (ou son
   nom), type `playlist`. Sur l'horloge, l'onglet Réveils, un réveil, puis Son → **Deezer**.

La playlist est jouée en ordre aléatoire et répétée jusqu'à Arrêter, avec la même montée du volume ; si elle ne démarre
pas dans les 15 s (serveur ou internet coupé), ce sont les sonneries de l'horloge.

### Le fond de nuit

Le fond passe à celui de la nuit (`$BUILD/wallpaper-night.ppm` à la construction) quand la
pièce est sombre, selon le capteur de lumière, ou après 10 minutes sans toucher l'écran. Un
toucher dans une pièce éclairée ramène celui du jour, et monter la luminosité à la main
(centre de contrôle) le ramène même dans le noir, jusqu'à ce que la pièce s'éclaire puis
redevienne sombre, ou 10 minutes sans toucher. Réglable dans `clockface.conf`
(`NIGHT_DARK`, `NIGHT_IDLE_MIN`).

### Le réveil

- Il ne se répète ou ne s'arrête qu'avec **Répéter** / **Arrêter** à l'écran : les boutons
  changent seulement son volume, et les tapes sur le boîtier ne font rien pendant qu'il sonne.
  Sans réponse, il s'arrête seul au bout de 30 minutes.
- **Répéter** attend 9 minutes, ou ce qu'on choisit dans Réglages → Réveil, de 1 à 60 minutes
  (laisser le doigt sur − ou + pour aller vite). Le bouton rappelle la durée pendant la sonnerie.
- **Son** (en touchant un réveil) : une des sonneries, « Toutes à la suite », en boucle jusqu'à
  Arrêter, ou le journal de 9h. Les radios sont coupées pour le moment (`/etc/clock/radios.conf`).
  Les sonneries viennent de `$BUILD/wake-sounds` à la construction (`N-Nom.wav`, 48 kHz 16 bits stéréo : N donne l'ordre, Nom ce que l'écran affiche).
- **Volume** : le même que celui de la musique. Il part 15 dB plus bas et monte en continu (un cran
  de 0,5 dB à la fois) en une minute, jusqu'au volume de l'horloge, ou jusqu'à 50 s'il est plus bas :
  un volume oublié à zéro ne fait pas rater le réveil. Pendant qu'il sonne, la barre à l'écran et les
  boutons le changent : il ne monte plus, et il reste où on l'a mis, même après Arrêter. Sinon, il
  revient ensuite où il était.
- **Simulateur d'aube** (Réglages → Réveil, 15, 30 ou 45 min) : avant le réveil, l'écran passe du
  rouge profond à l'orange puis au blanc, et le rétroéclairage monte de façon exponentielle
  de son minimum à son maximum ; il reste au maximum pendant la sonnerie, et revient à la
  luminosité normale pendant la répétition. Un réveil réglé moins de 5 minutes à l'avance n'a
  pas d'aube, et un réveil réglé pendant la fenêtre la fait partir du minimum sur le temps
  qui reste. Toucher l'aube, ou le réglage de luminosité du centre de contrôle, la range
  jusqu'au réveil suivant. 30 minutes par défaut : c'est la durée
  étudiée par [van de Werken et al. (2010)](https://pure.rug.nl/ws/portalfiles/portal/6750196/2010JSleepResvdWerken.pdf),
  où 30 min de lumière croissante avant le réveil réduisaient l'inertie du sommeil mieux
  qu'une lumière allumée au réveil ; voir aussi [Giménez et al.](https://pubmed.ncbi.nlm.nih.gov/20653451/)
  et [Gabel et al. (2013)](https://pubmed.ncbi.nlm.nih.gov/23841684/). Ces études
  utilisaient 250 à 300 lux, bien plus qu'un petit écran : pose l'horloge près de ton
  visage, tournée vers toi.

## Réglages

Dans `/etc/clock/clockface.conf` sur l'horloge (ou dans `rootfs-overlay/` avant de
construire) ; puis `kill $(pidof clockface)`, il redémarre seul :

- `BACKGROUND=wallpaper` (ton image, par défaut), `auto` (le fond suit l'heure), ou toujours
  le même : `dawn`, `day`, `evening`, `night`, `boreal`, `ocean`, `lagoon`, `forest`,
  `lavender`, `rose`, `coral`, `dune`, `ember`, `cherry`, `cosmos` ou `graphite` (aussi au
  choix sur l'horloge, Réglages → Fond d'écran, et sur le tableau de bord, onglet *Cadran*) ;
- `WALLPAPER=/etc/clock/wallpaper.ppm` : l'image (PPM, ou JPEG simple ; recadrée au centre) ;
- `ICON_STYLE=line` (icônes au trait) ou `ha` (icônes couleur de Home Assistant) ;
- `TIME_FORMAT=24` ou `12`.

La ville de la météo : `/etc/clock/weather.conf`.

Le son passe par un égaliseur réglé pour le petit haut-parleur, par-dessus le réglage de
l'ampli fait par Lenovo : +5 dB dans les basses qu'il sait encore jouer (90-180 Hz), un peu
plus de voix et d'aigus, puis un limiteur qui rend le volume d'origine et empêche les basses
fortes de saturer. Il s'applique à tout :
Bluetooth, Music Assistant, sonneries. Il est dans `/etc/asound.conf` (`pcm.soundeq`) ; pour
l'enlever, y mettre `slave.pcm "speaker"` dans `pcm.!default`. Si les plugins manquent, la
sonnerie passe directement par le haut-parleur.

## Le tableau de bord

Toutes les horloges depuis une page web sur le serveur de la maison (ZimaOS) : réveils,
luminosité, volume, fonds d'écran, sonneries, messages, écran en direct, et les **mises à
jour sans câble**, que l'horloge va chercher quand on le lui demande (Réglages → Appareil →
*Rechercher*, puis *Installer*). Chaque horloge y est
reconnue par son numéro de série, affiché sur ce même écran, et s'y associe avec un code à 6 chiffres.
Installation et utilisation : [`dashboard/LISEZMOI.md`](../dashboard/LISEZMOI.md).

Tant que Linux n'est installé qu'à l'essai (sans `--commit`, voir *Installer*), un
redémarrage, y compris depuis le tableau de bord, ramène l'horloge sous Android.

Sans câble aussi : **changer de Wi-Fi** (depuis le tableau de bord, ou avec le Wi-Fi
`SmartClock-XXXX` que l'horloge ouvre quand elle n'a plus de réseau), le **mode secours** quand
le cadran plante, et la **vérification après redémarrage** des mises à jour qui touchent au
démarrage. Détails dans le même [`LISEZMOI`](../dashboard/LISEZMOI.md).

## Se connecter à l'horloge

Par le câble USB, l'horloge est à la fois un port série et une carte réseau
([05](05-usb-and-alpine.md)) :

```sh
screen /dev/ttyACM0 115200       # console, connecté en root directement
```

Le réseau USB (`192.168.7.2`) bloque sur les gros transferts : pour copier des fichiers,
passe par le Wi-Fi (`scp`, avec une clé SSH).

### Recharger un téléphone sur le port USB

Réglages → Appareil → **Port USB** : **PC** (au départ) relie l'horloge à un ordinateur, **Chargeur**
met du courant sur le port. **En Chargeur, ne branche jamais un ordinateur, même éteint** : les deux
donneraient du courant sur le même fil, ce qui peut abîmer son port.

L'horloge refuse de passer en Chargeur si elle a vu un ordinateur depuis son démarrage : débranche-le,
puis redémarre-la. Elle ne peut pas voir un ordinateur éteint. Si elle s'arrête en passant en
Chargeur, elle revient à PC au démarrage suivant. Détails dans
[05](05-usb-and-alpine.md#the-port-as-a-charger).

## Revenir à Android

En mode fastboot (volume + en branchant), ou depuis Linux avec `reboot-to bootloader` :

```sh
fastboot set_active b
fastboot reboot
```

Pour revenir à Linux ensuite : `fastboot set_active a`.

Sans taper de commande, depuis Windows ou Linux : le programme
[`bascule/`](../bascule/LISEZMOI.md) (`Bascule-SmartClock.exe` ou `bascule-smartclock`) fait la
même chose avec un menu, et vérifie que c'est bien l'horloge avant de toucher à quoi que ce soit.

## En cas de problème

- **L'horloge reste sur le logo** : rebranche-la en mode fastboot et fais
  `fastboot set_active b` pour retrouver Android. Le journal de l'initramfs est à 16 Mio
  dans `boot_a` ([`tools/read_diag.py`](../tools/read_diag.py)).
- **Pas d'heure ni de météo** : le Wi-Fi. Après 5 minutes sans réseau connu, l'horloge
  ouvre son propre Wi-Fi `SmartClock-XXXX` pour en choisir un autre depuis un téléphone
  (mot de passe affiché sur l'écran). Sinon, depuis la console : `wpa_passphrase
  "NomDeTonWifi" >> /etc/wpa_supplicant/wpa_supplicant.conf` puis redémarre.
- **Écran « Mode secours »** : le cadran plantait. Touche l'écran pour le relancer, ou passe
  par le tableau de bord (version précédente, journaux).
- **Le téléphone ne se reconnecte pas après un redémarrage** : `clock-bt-trust`, ou oublie
  « Smart Clock » sur le téléphone et appaire-le de nouveau ([10](10-bluetooth.md)).
