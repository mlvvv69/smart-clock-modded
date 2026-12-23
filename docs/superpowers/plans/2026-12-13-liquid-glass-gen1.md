# Gen 1 « Liquid Glass » + musique Bluetooth : plan d'implémentation

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Alpine sur le slot A de cette horloge, avec un cadran Liquid Glass en français, la
météo Open-Meteo et l'écran musique alimenté par le téléphone en Bluetooth.

**Architecture:** On garde le modèle du projet : des petits services shell écrivent des
fichiers clé=valeur dans `/run/clock`, et le cadran LVGL (C) les lit. L'initramfs choisit le
slot à monter, avec un garde-fou sur l'étiquette ext4. Un programme C (`abmark`) marque le
démarrage réussi.

**Tech Stack:** C (LVGL 9.6, TinyTTF, TJpgDec), BusyBox sh + jq + dbus-send + wget, BlueZ /
bluez-alsa / obexd, noyau Google 4.4 (gcc 4.9), Alpine 3.24 aarch64.

**Spec:** `docs/superpowers/specs/2026-12-13-liquid-glass-gen1-design.md`

## Global Constraints

- Ne jamais écrire sur une partition `*_b`. Ne monter que l'ext4 étiqueté `clockroot`.
- Construire : `BUILD=$HOME/sc-build`. Firmwares tirés de
  `<sauvegarde>/parts/vendor_b.bin`.
- Fuseau `Europe/Paris`, 24 h, textes en français.
- Pas de commit sans demande de l'utilisateur.
- Binaires de l'horloge : statiques (`aarch64-linux-gnu-gcc -static`), comme le reste du
  projet.

## Review Focus

1. Le téléphone se connecte sans lecteur AVRCP (pas de `player0`) : `bt-media` doit écrire
   `state=idle`, et les commandes doivent passer par `MediaControl1`.
2. Le titre ou l'artiste contient `"`, `&`, `/` ou des accents : la recherche de pochette
   doit encoder l'URL avec `@uri`, et le fichier media rester sur une ligne par clé.
3. Pas de réseau au démarrage (heure en 2009) : `weather-poll` réessaie, et le cadran cache
   une météo vieille de plus de 15 minutes.
4. Une pochette en JPEG progressif (TJpgDec ne la décode pas) : le cadran revient au fond
   neutre, sans planter.
5. Un bloc A/B de `misc` absent ou au CRC faux : `abmark` ne doit rien écrire.

---

### Task 1: Démarrer sur le slot A

**Files:**
- Modify: `initramfs/init` (slot), `tools/mkinitramfs.sh` (fichier `/etc/clock-slot`),
  `tools/mkrootfs.sh` (`CLOCK_SLOT`, `VENDOR`, clé SSH et squeezelite optionnelles, `wifi.conf`,
  polices, nom de sortie `system_${CLOCK_SLOT}-alpine.img`)
- Create: `userspace/abmark.c`, `tests/test-abmark.sh`

**Interfaces:**
- Produces: `abmark [-n] [-s a|b] [misc-device]` ; code de sortie 0 = marqué (ou déjà marqué),
  1 = refusé (signature, CRC ou slot inconnu). `-n` : essai à blanc.

- [ ] Test `tests/test-abmark.sh` : un faux `misc` (1 Mio) avec un bloc A=14/réussi,
  B=15/réussi. `abmark -s a` doit laisser A réussi et un CRC valide, et
  `tools/ab_control.py decode` doit l'accepter. Un bloc au CRC faux doit sortir en 1, octets
  inchangés (`cmp`).
- [ ] Implémenter `abmark.c` (compilé pour l'hôte dans le test, pour l'horloge dans
  mkrootfs).
- [ ] `init` : `SLOT=$(cat /etc/clock-slot)`, puis `clock.slot=` sur la ligne de commande
  l'emporte. `ROOTPART=system_$SLOT`, `DIAGPART=boot_$SLOT`. L'étiquette est lue par
  `dd bs=1 skip=1144 count=9`, et doit valoir `clockroot`.
- [ ] Vérifier : `sh -n initramfs/init` passe, et `tests/test-abmark.sh` affiche `PASS`.

### Task 2: Météo Open-Meteo

**Files:** Create `rootfs-overlay/usr/local/bin/weather-poll`,
`rootfs-overlay/etc/clock/weather.conf`, `tests/test-weather.sh`,
`tests/fixtures/open-meteo.json`

**Interfaces:**
- Produces: `weather-poll --convert FILE.json` (écrit `weather` puis `forecast` sur stdout,
  séparés par une ligne `--`), et le démon sans argument.

- [ ] Test : à partir de la fixture (code 3, 6,4 °C, is_day 1), attendre `cloudy`,
  `6°  Couvert`, et 5 lignes de prévisions dont la première commence par `…|Auj.|`. Avec le
  code 2 et is_day 0, attendre `partlycloudy-night`.
- [ ] Implémenter : table WMO → condition + libellé français, en jq.
- [ ] Vérifier : `sh tests/test-weather.sh` affiche `PASS`.

### Task 3: Musique Bluetooth

**Files:** Create `rootfs-overlay/usr/local/bin/bt-media`, `tests/test-bt-media.sh`,
`tests/fixtures/mediaplayer-getall.txt`. Modify `rootfs-overlay/etc/inittab`,
`rootfs-overlay/etc/clock/keys.conf`, `rootfs-overlay/usr/local/bin/clock-alarm`.

**Interfaces:**
- Produces: `bt-media --parse FILE` (sortie de `dbus-send GetAll` → lignes `clé=valeur`),
  `bt-media --cover-query "ARTISTE" "TITRE"` (affiche l'URL encodée), le démon sans
  argument, et `bt-media play_pause|play|pause|next|previous`.

- [ ] Test : la fixture donne `state=playing`, `title=…` avec des guillemets conservés,
  `duration=213`, `position=61` et `source=Deezer`. `--cover-query` encode `&` en `%26`.
- [ ] Implémenter le parseur awk, la boucle d'une seconde, les commandes (MediaPlayer1, puis
  MediaControl1 en secours), la pochette en ligne (Deezer, puis iTunes ; pas de BIP).
- [ ] Vérifier : `sh tests/test-bt-media.sh` affiche `PASS`.

### Task 4: Cadran Liquid Glass + simulateur

**Files:** Modify `userspace/clockface/main.c`, `userspace/clockface/Makefile`,
`userspace/clockface/lv_conf.h`. Create `userspace/clockface/gfx.c`/`gfx.h` (fonds,
pochette, fond d'écran), `userspace/clockface/icons.c`/`icons.h` (icônes au trait),
`userspace/clockface/fonts/` (OTF statiques Inter du paquet Ubuntu `fonts-inter` +
`OFL.txt`), `tools/clocksim.sh`.

**Interfaces:**
- Consumes: les fichiers de `/run/clock` (tasks 2 et 3), `MEDIA_CTL=/usr/local/bin/bt-media`.
- Produces: `make SIM=1 OUT=…` → `clockface-sim`. Variables d'environnement `SIM_VIEW`
  (`home|music|forecast|alarms|editor|ringing|volume`), `SIM_TIME` (epoch), `SIM_OUT`
  (fichier PPM) et `SIM_RUN` (dossier qui remplace `/run/clock`).

- [ ] `tools/clocksim.sh` prépare les fichiers de chaque vue et convertit en PNG dans
  `$BUILD/sim/`.
- [ ] Restyler chaque vue selon la maquette.
- [ ] Vérifier : les 7 PNG s'affichent, sans texte coupé ni chevauchement (contrôle visuel),
  et `make` (cross) compile sans avertissement nouveau.

### Task 5: Images

- [ ] Noyau : `smartclock.config` avec `CONFIG_INITRAMFS_SOURCE` absolu, busybox arm64
  statique, `CLOCK_SLOT=a` → `Image.gz`. `boot_linux.img` est repaqué depuis `boot_b.bin` et
  doit faire moins de 16 Mio.
- [ ] Rootfs : `sudo BUILD=… CLOCK_SLOT=a VENDOR=…/vendor_b.bin TZ_NAME=Europe/Paris sh tools/mkrootfs.sh`
  → `build/system_a-alpine.img`.
- [ ] Vérifier : `debugfs -R 'cat /etc/clock-slot'` n'est pas applicable (c'est dans
  l'initramfs). Vérifier plutôt l'étiquette `clockroot`, la présence de
  `/usr/local/bin/{clockface,bt-media,weather-poll}` et `/usr/local/sbin/abmark`, et un
  `localtime` en Europe/Paris.

### Task 6: Installation et guide

**Files:** Create `tools/install-slot-a.sh`, `docs/11-gen1-slot-a.md` (en français).

- [ ] Le script refuse si `getvar product` ≠ `mt8167s`. Il demande une confirmation
  avant chaque écriture et n'écrit jamais `*_b`. Étapes : `flash system_a`, puis `boot`
  pour un test en RAM, puis (sur `--commit`) `flash boot_a` et `set_active a`.
- [ ] Vérifier : `sh -n` passe, et `--dry-run` affiche les commandes sans appareil branché.
