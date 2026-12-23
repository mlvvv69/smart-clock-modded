# Smart Clock Gen 1 : interface « Liquid Glass » et musique du téléphone

Date : 13 décembre 2026.

## Intention

Faire tourner l'Alpine Linux du projet sur **cette** horloge (Gen 1, CD-24501F) avec une
interface nettement plus élégante, moderne et simple, inspirée du « Liquid Glass » d'iOS :
plaques de verre translucides aux coins très arrondis, liseré clair en haut, texte blanc,
au plus trois éléments par écran.

La musique vient **du téléphone, en Bluetooth**. Le téléphone s'appaire avec l'horloge comme
avec une enceinte : le son sort de l'horloge, qui affiche la pochette, le titre, l'artiste,
la progression et des boutons pause / précédent / suivant. Le fond de l'écran musique est la
pochette floutée et assombrie, et sa couleur teinte la barre et la pastille de source. Il
s'inspire de github.com/CrabbieMike/lenovo-smart-clock-now-playing, mais sans son code : ce
dépôt n'a pas de licence.

## Objectifs

- Accueil : en fond, l'image choisie par l'utilisateur (néons violets) ; en option, un
  dégradé selon l'heure (aube, jour, soir, nuit). Très grande heure fine, date en français,
  une pastille de verre dépoli avec la météo et le prochain réveil. Quand de la musique joue
  en fond, une seconde pastille montre le morceau.
- Musique : pochette à gauche avec un bord de verre, fond tiré de la pochette, colonne de
  droite (heure, source, titre, artiste, barre, temps, capsule de commandes).
- Prévisions (un toucher) : 5 tuiles de verre. Réveils (appui long) : cartes de verre avec
  interrupteurs et roues. Réveil qui sonne : deux grands boutons, « Répéter » et
  « Arrêter ». Volume : capsule de verre en haut.
- Tout en français, en 24 h.
- Pas de Home Assistant ni de PC requis. La météo vient d'Open-Meteo (gratuit, sans compte).
- Installation sur le **slot A** uniquement. Le slot B (l'Android le plus récent, build
  7795499) n'est jamais écrit.

## Non-objectifs

- Avancer dans le morceau en touchant la barre : AVRCP n'a pas de commande pour aller à une
  position.
- Verre animé ou réfraction en continu : l'horloge n'a pas de GPU sous Linux et un seul cœur
  actif.
- Les appels mains libres (ils ne marchent pas dans le projet, docs/10).

## Anti-objectifs

- Toucher au slot B, ou monter `system_b` en écriture.
- Manipuler le mot de passe Wi-Fi de l'utilisateur : c'est lui qui le saisit.
- Une interface qui saccade : aucun flou recalculé en continu. Le flou du verre n'est refait
  que quand l'objet est redessiné (changement de contenu), jamais à chaque image.

## Contraintes

- MT8167S, 1 cœur actif, pas de GPU sous Linux, environ 683 Mo de RAM. Écran 800×480 (panneau
  480×800 tourné). LVGL 9.6 en rendu logiciel, TinyTTF pour les polices.
- Pas d'horloge temps réel : l'heure vient du NTP, donc il faut le Wi-Fi.
- Le lk ajoute `skip_initramfs` et ignore son ramdisk : l'initramfs est intégré au noyau
  (docs/04).
- `fastboot flash system_a` met la priorité du slot A à 0, et rien sur Alpine ne dit au lk
  que le démarrage a réussi.

## Approches considérées (musique)

1. **Passerelle PC (MPRIS → HTTP)**, comme le projet de référence. Refusée par
   l'utilisateur : « je veux juste qu'il se connecte à mon tel ».
2. **Bluetooth A2DP + AVRCP (retenue).** L'enceinte Bluetooth marche déjà dans le projet
   (btrelay + BlueZ + bluez-alsa). Il reste à lire AVRCP (`org.bluez.MediaPlayer1`) pour les
   infos et les commandes. Pour la pochette : une recherche en ligne par titre et artiste
   (Deezer, puis iTunes). La pochette d'AVRCP 1.6 (BIP, via obexd) n'est pas utilisée :
   peu de téléphones l'envoient, et obexd ajoutait une pièce de plus.
3. **Home Assistant + Music Assistant** (ce que fait le projet) : écarté, pas de Home Assistant.

## Conception

### Démarrage sur le slot A

- `initramfs/init` lit le slot dans `/etc/clock-slot`, écrit à la construction (variable
  `CLOCK_SLOT`, `b` par défaut comme en amont), ou dans `clock.slot=` sur la ligne de
  commande. Il monte `system_<slot>` et écrit son journal de diagnostic dans le trou de
  `boot_<slot>`.
- **Garde-fou** : il ne monte la partition que si son étiquette ext4 vaut `clockroot` (lue
  directement dans le superbloc). Un Android n'est donc jamais monté.
- `abmark` (petit programme C statique) marque le slot courant « réussi » dans le bloc A/B
  de `misc`, à condition que la signature et le CRC soient bons. Il tourne une fois, 60 s
  après le démarrage du cadran : c'est l'équivalent du « boot réussi » d'Android.
- Installation (`tools/install-slot-a.sh`) :
  1. vérifier qu'on parle bien à `mt8167s`, déverrouillé ;
  2. `fastboot flash boot_a` et `fastboot flash system_a` (jamais une partition `_b`) ;
  3. `fastboot boot` de la même image de démarrage, pour tester en RAM : le slot actif
     reste B, donc Android revient au redémarrage suivant ;
  4. avec `--commit` seulement, `fastboot set_active a`. Si Linux ne démarre pas, `abmark`
     ne marque pas le slot et le lk revient à Android après quelques essais.

  Retour à Android : `fastboot set_active b`.

### Données pour le cadran (même format qu'avant, dans `/run/clock`)

- `weather-poll` (Open-Meteo) écrit `weather` (condition au format Home Assistant, puis
  « 6°  Couvert ») et `forecast` (`condition|jour|max|min`, jours en français).
  Coordonnées dans `/etc/clock/weather.conf` (Paris par défaut). S'il existe un
  `/etc/clock/ha.conf`, il laisse la main à `ha-poll`.
- `bt-media` écrit `media` comme le faisait ha-media (`state`, `title`, `artist`, `album`,
  `duration`, `position`, `position_at`, `cover`, plus `source`), à partir de
  `org.bluez.MediaPlayer1` (lecture toutes les secondes avec `dbus-send`). Ses commandes :
  `play_pause`, `play`, `pause`, `next`, `previous`. Les pochettes sont gardées dans
  `/run/clock/covers`.
- `clock-alarm` fonctionne déjà sans Home Assistant (copie locale). Ajout : il met la
  musique Bluetooth en pause quand un réveil sonne.

### Cadran (userspace/clockface/main.c)

- Fonds pré-calculés en mémoire (`gfx.c`), recalculés seulement quand ça change :
  - le fond d'écran (`/etc/clock/wallpaper.ppm`, PPM ou JPEG simple, recadré au centre et
    mis à 800×480), lu une fois au démarrage ; c'est le fond par défaut
    (`BACKGROUND=wallpaper`) ;
  - sinon le dégradé de l'heure (aube, jour, soir, nuit), avec deux halos et un léger
    tramage (`BACKGROUND=auto`) ;
  - la pochette floutée : réduite sur une grille de 50×30, flou gaussien, saturation ×1,6,
    luminosité ×0,6, puis agrandie en bilinéaire.
- Le verre : un remplissage blanc translucide en dégradé vertical, un liseré blanc à 30 %
  dessiné en dernier, une ombre douce, et un rayon de 999 pour les pastilles. Il est
  **dépoli** : LVGL floute la zone (`blur_radius` 96) après avoir posé le fond translucide.
  Son flou « backdrop » n'est pas utilisé, car il ignore les coins arrondis (LVGL 9.6).
  Les commandes de l'écran musique n'ont pas ce flou : leur fond l'est déjà.
- Les images sont dessinées d'un seul bloc (tampon plein écran), sinon le flou ferait des
  coutures entre bandes.
- La teinte de la pochette : sa couleur moyenne, avec une saturation d'au plus 0,62 et une
  luminosité d'au moins 0,95.
- Polices : Inter Regular et SemiBold pour le texte, InterDisplay ExtraLight pour l'heure,
  en OTF statiques du paquet Ubuntu `fonts-inter` 4.0 (`userspace/clockface/fonts/`,
  licence OFL). fontTools n'a pas pu être utilisé pour en générer d'autres.
- Icônes au trait (météo, cloche, volume, note, commandes), dessinées en vectoriel une
  fois par taille (`icons.c`). Les icônes animées « meteocons » sont retirées ; les icônes
  de Home Assistant restent en option (`ICON_STYLE=ha`).
- Pas de décalage contre le marquage : l'écran est un LCD.
- Mode **simulateur** (`make SIM=1`) : la même source compilée pour le PC rend une vue et
  l'écrit en image, pour vérifier le rendu sans l'horloge.

## Décisions prises par Claude (à vérifier par l'utilisateur)

- Ville météo par défaut : Paris, à changer dans `/etc/clock/weather.conf`.
- Fond d'écran : l'image fournie par l'utilisateur, gardée dans le dossier de construction
  (`$BUILD/wallpaper.ppm`), hors du dépôt. `tools/mkrootfs.sh` l'installe.
- Pochette de secours : catalogue public de Deezer, puis d'iTunes. Le titre et l'artiste
  partent donc vers ces services.
- Interrupteurs des réveils en vert iOS (#34C759).
- Pas de clé SSH créée : la connexion SSH sera possible dès qu'une clé existe dans `~/.ssh`.
  En attendant, il y a la console série USB.
- Pas de commit Git sans demande explicite.

## Laissé au builder

- Le réglage fin des couleurs et des tailles une fois sur l'appareil.
- Le comportement exact d'AVRCP selon le téléphone (iPhone ou Android), à observer au
  premier appairage.
