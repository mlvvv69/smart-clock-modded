# Tableau de bord Smart Clock

Une page web, sur le serveur de la maison (ZimaOS), pour gérer **toutes** tes Smart Clock
sous Linux :

- la liste des horloges, chacune avec son **numéro de série** (`SC1-XXXX-XXXX`, calculé à
  partir de la puce de stockage : il ne change jamais, même après une réinstallation), son
  nom, sa pièce, sa version, en ligne ou non, et une capture de son écran ;
- **l'association** d'une nouvelle horloge, avec un code à 6 chiffres affiché sur l'horloge ;
- pour chaque horloge : l'écran en direct, un message à afficher, « faire sonner pour la
  trouver », les 3 réveils, la sonnerie, le simulateur d'aube, la durée de « Répéter », tester le réveil, la luminosité,
  le volume (le même pour la musique et les réveils), le Bluetooth visible ou caché, tes photos en fond d'écran (jour et nuit, n'importe
  quelle image : recadrée en 800 × 480 ; celle du jour s'affiche aussitôt), les sonneries (WAV ou MP3), le nom, redémarrer le cadran ou
  l'horloge, les journaux, l'historique, la dissociation ;
- **le contrôle à distance** (onglet *À distance*) : son écran en direct, à toucher comme si tu
  étais devant, ses touches + et −, et, si tu l'autorises, ce qu'entendent ses micros (voir plus bas) ;
- **le cadran** (onglet *Cadran*) : les 12 cadrans et leur couleur, les 18 fonds d'écran, le
  verre, les icônes, l'annonce de la pluie, le fond animé des prévisions, le bilan du matin,
  les heures de l'écran de nuit et son ciel étoilé. L'horloge change en moins d'une seconde, et ce qu'on règle sur
  l'horloge se voit aussi sur la page ;
- **les mises à jour** : tu envoies un paquet, tu choisis à quelles horloges il est destiné
  (toutes, certaines, aucune pour l'instant), et **c'est l'horloge qui va le chercher quand on
  le lui demande** : *Rechercher* puis *Installer* sur l'horloge (voir plus bas), ou depuis le
  tableau de bord. Elle ne vérifie jamais toute seule en tâche de fond. Si le cadran ne
  redémarre pas après une mise à jour, l'horloge remet l'ancienne version d'elle-même ; on peut
  aussi revenir en arrière à la main ;
- **sa propre mise à jour** (page *Site*) : tu déposes le fichier, il s'installe et redémarre tout
  seul (voir plus bas) ;
- **le simulateur** (page *Simulateur*) : une horloge virtuelle qui fait tourner le vrai écran
  d'un paquet envoyé dans *Mises à jour*, pour l'essayer avant de l'installer (voir plus bas) ;
- **le widget iPhone** (page *Réglages*) : le serveur, l'horloge et tes sites sur l'écran d'accueil
  du téléphone (voir plus bas) ;
- un message ou une recherche de mise à jour envoyés à toutes les horloges d'un coup, le
  changement du mot de passe, une sauvegarde ;
- **le Wi-Fi** de chaque horloge (onglet *Système*) : le réseau utilisé, les réseaux
  enregistrés, et un nouveau réseau à essayer (voir *Changer de Wi-Fi*) ;
- **le port USB** (onglet *Système*) : relier un ordinateur, échanger des fichiers avec
  lui, ou recharger un téléphone. En chargeur, n'y branche jamais un ordinateur ;
- le **mode secours**, quand le cadran plante : un bandeau sur la page *Général*, avec
  *Relancer le cadran* et *Revenir à la version précédente*.

Seul le **noyau** (et la toute première installation de Linux) demande encore le câble : tout
le reste — le cadran, son interface, les scripts, les réglages, le son, le Wi-Fi — passe par
le tableau de bord ou par l'horloge elle-même.

## Sur l'horloge

Touche l'écran, puis l'onglet **Réglages** en bas à droite, puis **Appareil** :

- le Wi-Fi (réseau et adresse) et **Changer**, ou **Connecter** s'il est perdu : un QR code
  à scanner avec le téléphone, voir plus bas ;
- **Associer** : l'horloge trouve le tableau de bord sur le réseau toute seule et affiche un
  code ; tape-le sur la page *Associer* du tableau de bord ;
- **Rechercher** / **Installer** : les mises à jour ;
- **Contrôle à distance** : à couper si tu ne veux pas que l'écran se touche depuis le tableau
  de bord ; **Écoute du micro** : coupée tant que tu ne l'as pas permise ;
- en bas, la version et le numéro de série.

Un message envoyé depuis le tableau de bord s'affiche en haut de l'écran ; un toucher le fait
disparaître.

## Changer de Wi-Fi

**Depuis le tableau de bord** (l'horloge est encore connectée) : onglet *Système*, partie
*Wi-Fi*. *Chercher* liste les réseaux autour ; choisis-en un (ou tape son nom), son mot de
passe, *Connecter*. L'horloge l'essaie pendant une minute au plus :

- si ça marche (connectée, avec une adresse), elle le garde, en plus des anciens ;
- sinon (mot de passe refusé, réseau introuvable, pas d'adresse), elle l'oublie et revient
  au réseau d'avant. Le résultat s'affiche sur la page et en haut de l'écran de l'horloge.

Les réseaux enregistrés restent en secours : l'horloge prend celui qui est là. Pratique pour
enregistrer d'avance le partage de connexion de ton téléphone. *Oublier* en retire un (pas
celui utilisé, ni le dernier). Si le nouveau réseau n'est pas celui du serveur, l'horloge
disparaît de la page : c'est normal.

**Sans tableau de bord** (nouvelle box, déménagement) : l'horloge ouvre **son propre Wi-Fi**,
`SmartClock-XXXX`, après 5 minutes sans réseau connu, ou tout de suite avec **Changer** (ou
**Connecter**) dans Réglages › Appareil. Un QR code s'y affiche, avec à côté le mot de passe
(8 chiffres, nouveau à chaque fois). Quand le Wi-Fi est perdu, touche le bandeau
« Wi-Fi perdu » en haut de l'écran de l'horloge : il y mène directement.

1. Scanne le QR code avec l'appareil photo du téléphone et accepte de rejoindre
   `SmartClock-XXXX` (ou rejoins-le à la main, avec le mot de passe).
2. La page de l'horloge s'ouvre d'elle-même (sinon, ouvre `http://192.168.4.1`).
3. Choisis le réseau, tape son mot de passe, *Connecter l'horloge*.
4. Une fois l'horloge connectée, son Wi-Fi s'éteint : reconnecte le téléphone à ton réseau.

Ouvert à la main, il se ferme après une connexion réussie, avec *Fermer ce Wi-Fi* sur la page,
avec **Arrêter** à côté du QR code, ou au bout de 20 minutes. Le mot de passe Wi-Fi tapé n'est
jamais écrit tel quel sur l'horloge : elle enregistre la clé qui en est tirée (comme
`wpa_passphrase`).

## Mode secours

Si le cadran plante en boucle (5 démarrages en 3 minutes) ou ne démarre pas du tout,
l'horloge l'arrête et affiche un écran simple : *Mode secours*, la raison, le numéro de série,
l'adresse IP, le Wi-Fi, la version (et son propre Wi-Fi s'il est ouvert). Le reste continue de
tourner : réveils, Bluetooth, tableau de bord.

- **Toucher l'écran** (ou appuyer sur un bouton) relance le cadran ;
- le tableau de bord montre un bandeau *Mode secours* avec **Relancer le cadran** et
  **Revenir à la version précédente** ; une mise à jour corrigée s'installe aussi normalement.

## Vérification après redémarrage

Une mise à jour qui touche au démarrage (`rcS`, `inittab`, `rc.shutdown`, `audio-init.sh`,
les registres de l'ampli `*.regs`) ne peut pas être testée en relançant un programme :
l'horloge **redémarre**, puis confirme qu'elle va bien (cadran lancé depuis une minute, pas en
mode secours, Wi-Fi avec une adresse). L'historique affiche alors *Démarrage vérifié*.

Sans confirmation au bout de 5 minutes, elle redémarre encore. Au **3e démarrage** sans
confirmation, l'initramfs (dans `boot_a`, que les mises à jour ne touchent jamais) remet
lui-même les fichiers de la version précédente. Si l'horloge reste figée, débrancher puis
rebrancher l'alimentation compte comme un démarrage. Une autre mise à jour attend la fin de
cette vérification.

Linux à l'essai (installé sans `--commit`) : un redémarrage ramènerait Android, donc
l'horloge ne redémarre pas. La vérification se fera au prochain démarrage sous Linux.

## Installer le tableau de bord sur ZimaOS

1. Sur le PC, construis les programmes (il faut Go : `sudo apt install golang-go`) :

   ```bash
   BUILD=$HOME/sc-build sh dashboard/build.sh
   ```

   Ça donne `~/sc-build/dashboard/smartclock-dashboard-amd64` et `-arm64` (et
   `smartclock-site-VERSION.tar.gz`, les deux ensemble, pour les mises à jour suivantes).

2. Dans ZimaOS, ouvre **Files**, va dans `AppData`, crée le dossier
   `smartclock-dashboard`, et dépose-y **les deux fichiers** (le bon est choisi tout seul).

3. Dans ZimaOS, **App Store → Custom Install** (le « + » en haut à droite → *Install a
   customized app*), passe en mode **Import / Docker Compose**, colle ceci, puis **Install** :

   ```yaml
   name: smartclock-dashboard
   services:
     smartclock-dashboard:
       image: alpine:3.21
       container_name: smartclock-dashboard
       network_mode: host
       restart: unless-stopped
       volumes:
         - /DATA/AppData/smartclock-dashboard:/data
       command: ["sh", "-c", "ls -l /data; cp /data/smartclock-dashboard-amd64 /data/smartclock-dashboard-arm64 /usr/local/bin/ && chmod 755 /usr/local/bin/smartclock-dashboard-amd64 /usr/local/bin/smartclock-dashboard-arm64 && (/usr/local/bin/smartclock-dashboard-amd64 -data /data || /usr/local/bin/smartclock-dashboard-arm64 -data /data)"]
   x-casaos:
     main: smartclock-dashboard
     port_map: "8780"
     scheme: http
     index: /
     icon: http://192.168.1.10:8780/logo.png
     title:
       en_us: Smart Clock
   ```

   L'icône est le logo du projet, servi par le tableau de bord lui-même
   (`http://192.168.1.10:8780/logo.png`, sans mot de passe) : remplace l'adresse si ton
   serveur en a une autre.

   Pas de `$` dans la commande : ZimaOS vide les variables, même écrites `$$`.

   `network_mode: host` est nécessaire : c'est ce qui laisse les horloges trouver le tableau de
   bord sur le réseau (UDP 8781).

4. Ouvre **http://192.168.1.10:8780** (l'adresse du serveur) : la première fois, la page
   demande de choisir le mot de passe du tableau de bord.

Tout ce qu'il garde (horloges, clés, versions) est dans ce même dossier : `state.json` et
`packages/`.

## Mettre à jour le tableau de bord

Page **Site** : dépose `smartclock-site-….tar.gz`, sans l'ouvrir. Le reste se fait tout seul :

1. le fichier part, la zone se remplit au fur et à mesure ;
2. le tableau de bord essaie la nouvelle version à côté de lui, sur une copie de ses données ;
3. si elle répond, il l'installe et redémarre avec, en quelques secondes ; la page revient d'elle-même,
   sans se reconnecter.

Si le fichier est abîmé, prévu pour une autre machine, trop ancien, ou si la nouvelle version ne
démarre pas, rien ne change et la page dit pourquoi. Pour revenir en arrière, dépose le fichier de la
version d'avant.

**La première fois**, si ton tableau de bord n'a pas encore l'onglet *Site* : remplace les deux
fichiers dans `AppData/smartclock-dashboard` (page **Files** de ZimaOS), puis redémarre l'app.

## Faire une mise à jour pour les horloges

1. Modifie le projet (le cadran, les scripts, `rootfs-overlay`…), puis reconstruis le système
   comme d'habitude (`tools/mkrootfs.sh`, voir `docs/11-gen1-slot-a.md`). Chaque construction
   reçoit une version : la date et l'heure, par exemple `2026.12.20-0930`.
2. Fais le paquet :

   ```bash
   sh tools/mkupdate.sh "Ce qui change"
   ```

   → `~/sc-build/smartclock-update-VERSION.tar.gz`.
3. Sur le tableau de bord, page **Mises à jour** : envoie le fichier, choisis pour quelles
   horloges (*Aucune* tant que tu ne fais que l'essayer).
4. Page **Simulateur** : essaie-la.
5. Sur l'horloge : Réglages → Appareil → **Rechercher** → **Installer** (ou depuis sa page sur le tableau de bord). Le cadran redémarre ; l'horloge garde la version d'avant pour revenir en
   arrière.

   Avec plusieurs horloges, page **Mises à jour** : **Rechercher des mises à jour** demande à
   toutes les horloges en ligne de regarder s'il y a une nouvelle version sur le tableau de
   bord, et **Tout mettre à jour** l'installe sur toutes celles qui en ont une, en même temps.
   La colonne *État* suit chaque horloge ; fermer la page n'arrête rien. Une horloge hors ligne
   est laissée de côté.

Un paquet ne contient que les fichiers du projet (`/usr/local`, `/etc/clock`, `/etc/inittab`,
`/etc/asound.conf`, les polices) : jamais `ha.conf` (le jeton Home Assistant), ni le Wi-Fi, ni
les fonds d'écran ou les sonneries de chaque horloge, qui se gèrent depuis le tableau de bord.
S'il faut un paquet Alpine en plus, l'horloge l'installe elle-même.

## Contrôler une horloge à distance

Onglet *À distance* de l'horloge (ou *Contrôler*, dans *Général*). L'image suit son écran, plusieurs
fois par seconde quand il bouge. Clique, glisse ou reste appuyé dessus : l'horloge fait comme avec un
doigt posé sur son écran. **+** et **−** font ce que font ses touches. Sur un téléphone, *Agrandir* et
tourne-le : l'écran de l'horloge le remplit.

- Pendant ce temps, l'horloge affiche « Contrôle à distance » en haut de son écran, puis seulement un
  point bleu ; il part 8 secondes après le dernier toucher.
- *Contrôler l'écran* (à droite, *Autorisations*) est propre à chaque horloge, et se change aussi sur
  elle (Réglages › Appareil). Interdit, l'écran se regarde encore, mais ne se touche plus.
- Rien n'est possible si l'horloge est éteinte ou sans Wi-Fi.
- L'horloge n'envoie des images que si la page est ouverte et que son écran change, et jamais plus d'un
  tiers d'un de ses quatre cœurs n'y passe.
- Si la page se ferme ou si le Wi-Fi coupe pendant que tu appuies, l'horloge lâche le doigt au bout
  d'une seconde et demie, sans que ça compte comme un appui.
- Hors de chez toi : par Tailscale, jamais en ouvrant le port sur Internet (voir *Sécurité*).

**Écouter le micro.** L'horloge a deux micros. *Écouter* fait entendre la pièce, avec environ une
demi-seconde de retard ; les sons faibles sont remontés.

- Coupé au départ : coche *Écouter le micro* dans *Autorisations*, horloge par horloge (ou *Écoute du
  micro* sur l'horloge, dans Réglages › Appareil).
- Tant que quelqu'un écoute, l'horloge affiche **« Micro écouté »** avec un point orange. Ça ne se
  désactive pas : si elle ne peut pas l'afficher, elle n'envoie aucun son. Préviens quand même les
  autres : écouter des gens à leur insu est interdit par la loi.
- L'interrupteur à l'arrière de l'horloge a le dernier mot : sur « coupé », rien ne s'entend.
- Rien n'est enregistré. Les micros se ferment 3 secondes après que tu as arrêté ou quitté la page.
- Dans la même pièce que l'horloge, mets un casque : sinon le son tourne en rond et ça siffle.

## Essayer une version dans le simulateur

La page *Simulateur* fait tourner dans le navigateur le même programme que l'horloge (le
cadran, construit une deuxième fois pour le navigateur et rangé dans le paquet). La souris
remplace le doigt : tout ce qui se touche sur l'horloge se touche ici, réglages compris. À
côté : l'heure (ou une minute par seconde), la météo, un réveil qui sonne, le lever du jour,
la musique, le Wi-Fi perdu puis retrouvé, les signes du contrôle à distance et du micro. *Redémarrer* repart de zéro. Si le cadran plante, la
page le dit.

Rien n'est envoyé aux horloges, et rien n'en vient : la météo, la musique, les réveils et le
Wi-Fi affichés sont inventés. Ce qu'il ne montre pas : le son, le Bluetooth, la luminosité
automatique, la fluidité (un ordinateur va bien plus vite que l'horloge), tes photos, et
l'installation elle-même, que l'horloge vérifie de son côté.

Il faut un navigateur de 2023 ou plus récent. Les paquets faits avant le simulateur n'en ont
pas. Pour qu'un nouveau paquet en ait un, `tools/mkupdate.sh` a besoin de ces outils (Ubuntu
26.04) ; sans eux il fait le paquet quand même, et le dit :

```bash
sudo apt install clang lld wasi-libc libc++-21-dev-wasm32 libc++abi-21-dev-wasm32 libclang-rt-21-dev-wasm32
```

## Le widget iPhone

Deux widgets de verre, qui remplissent à eux deux une page de l'écran d'accueil, avec l'app gratuite
[Scriptable](https://apps.apple.com/app/scriptable/id1405459188) :

- le **grand** : le disque, la mémoire, le processeur et la température du serveur ; le prochain
  réveil, la luminosité, le volume, le Wi-Fi et la musique de l'horloge ;
- le **moyen** : jusqu'à 4 sites qui tournent sur le serveur, s'ils répondent, en combien de temps, et
  leurs 24 dernières heures (elles repartent de zéro quand le tableau de bord redémarre).

1. Depuis l'iPhone, ouvre le tableau de bord, page **Réglages**, partie *Widget iPhone*.
2. *Sites à suivre* : **Chercher** trouve ceux des ports 8100 à 8199 (NAS Deploy) ; les autres
   s'ajoutent avec leur nom et leur port. **Enregistrer**.
3. **Créer le script**, puis **Copier**.
4. Dans Scriptable : **+**, colle, puis ▶, et autorise l'accès au réseau local.
5. *Choisir mon fond d'écran* : une capture d'une page vide de l'écran d'accueil. Le verre laisse voir
   ce qu'il y a derrière.
6. Sur l'écran d'accueil, ajoute un widget Scriptable **grand** et, dessous, un **moyen** ; appuie
   longuement sur chacun, *Modifier le widget*, et choisis le script. Avec plusieurs horloges, écris le
   nom de la tienne dans *Parameter*.

iOS décide du moment où un widget se met à jour : environ tous les quarts d'heure, pas en direct. Un
toucher ouvre le tableau de bord, ou le site touché. Hors de chez toi, il faut Tailscale, et l'adresse
en `100.` dans *Adresses du NAS*. Sans réponse, le widget garde les dernières infos, avec leur heure.

## Sécurité

- À l'association, l'horloge crée une **clé à elle**, que seul le tableau de bord reçoit, et
  le code affiché prouve que c'est bien elle. Ensuite chaque échange est **signé** avec cette
  clé, dans les deux sens : une autre machine du réseau ne peut ni piloter une horloge, ni lui
  faire installer un paquet (l'horloge vérifie l'empreinte du paquet et la signature du tableau
  de bord). Une horloge pas encore associée ne répond à rien.
- Les échanges ne sont pas chiffrés (réseau local, sans HTTPS) : **n'ouvre pas le port 8780
  sur Internet**.
- Le script du widget iPhone contient une **clé à lui**, qui permet seulement de lire ce qu'il affiche :
  ni piloter une horloge, ni ouvrir la page. Le tableau de bord n'en garde que l'empreinte. Téléphone
  perdu : *Réglages*, **Couper l'accès**.
- La sauvegarde (Réglages) contient les clés des horloges : garde-la pour toi.
- La page *Site* fait tourner sur ton serveur le programme qu'on y dépose : n'y mets qu'un fichier de
  ce projet, et garde un vrai mot de passe. Sans être connecté, personne ne peut s'en servir.
- Dissocier une horloge efface sa clé des deux côtés ; pour la reprendre, refais *Associer*.

## Si l'horloge ne trouve pas le tableau de bord

Elle le cherche par une diffusion sur le réseau local. Si le serveur est sur un autre réseau
(ou si la diffusion est bloquée), donne-lui l'adresse : crée `~/sc-build/dashboard.conf`
contenant

```
DASHBOARD_URL=http://192.168.1.10:8780
```

puis reconstruis et réinstalle (`tools/mkrootfs.sh` le copie dans `/etc/clock/`).

## Pour les curieux

- `cmd/smartclock-dashboard` : le serveur (Go, la page est dans `web/`, sans dépendance
  extérieure).
- `cmd/clock-agent` : le programme de l'horloge (`/usr/local/bin/clock-agent serve`, lancé par
  `inittab`). En ligne de commande : `clock-agent status`, `serial`, `pair`, `pair cancel`,
  `unpair`, `update check|install|rollback`, `hotspot on|off` (son propre Wi-Fi),
  `rescue on|off` (mode secours à la main). Le Wi-Fi passe par `wpa_cli` (`wifi.go`) ; son
  propre Wi-Fi par la commande `AP_START` du pilote, `hostapd`, et un petit DHCP et DNS
  intégrés (`hotspot.go`, page `wifi.html`) ; le mode secours dessine directement dans
  `/dev/fb0` (`rescue.go`) ; la vérification après redémarrage est dans `bootcheck.go` et
  `initramfs/init` (`boot_check`).
- Le simulateur : `web/sim.js` (la machine : fichiers en mémoire, heure, écran) et, côté cadran,
  `userspace/clockface/web/web.c`, qui joue les autres programmes de l'horloge (réveils, météo,
  musique) et décrit ce que les deux se disent. Le module n'a accès ni au réseau ni à la page.
- `internal/proto` : ce qu'ils partagent (ports 8780, 8781/UDP et 8790, signatures).
- Le contrôle à distance : `web/remote.js` (le doigt, envoyé par petits paquets, dans l'ordre), côté
  horloge `remote.go` (`GET /live`, `POST /touch`, `POST /button`), et le cadran, qui lit les touchers
  dans `/run/clock/touch` (`afar_read_cb` dans `main.c`). Le micro : `mic.go` (`GET /mic`, 16 kHz, par
  `arecord` sur `hw:0,1`), joué par `listenTo` dans `web/app.js`. Tests : `sh tests/test-remote.sh` (Node ou un
  Mac), `go test ./cmd/clock-agent`, `sh tests/test-dashboard.sh` et `sh tests/test-face.sh`.
- Le widget iPhone : `widget.go` (ce que lit le téléphone, `GET /api/widget`) et `web/widget.js` (le
  script pour Scriptable). Test : `go test ./cmd/smartclock-dashboard` dans `dashboard/`.
- La page *Site* : `site.go`. Le programme se remplace lui-même et devient le nouveau (`exec`), sans
  que ZimaOS ait à relancer l'app ; il range aussi les programmes dans `/data`, d'où la commande plus
  haut les reprend à chaque démarrage. Test : `sh tests/test-site.sh`.
- Tests sur le PC (après avoir récupéré le projet depuis GitHub, d'abord
  `chmod +x tests/fake-wpa_cli`) : `sh tests/test-dashboard.sh`, `sh tests/test-wifi.sh` (avec
  `tests/fake-wpa_cli` à la place de wpa_supplicant), et `go test ./cmd/clock-agent` dans
  `dashboard/` (Wi-Fi, DHCP, DNS, mode secours, vérification du démarrage, y compris le
  `boot_check` de l'initramfs lancé par `sh`). Le simulateur : `sh tests/test-sim.sh
  clockface.wasm`, avec Node ou sur un Mac.
