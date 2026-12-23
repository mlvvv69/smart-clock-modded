# Bascule Smart Clock

Choisit sur quel système l'horloge démarre : **Linux** (slot A, le cadran Liquid Glass) ou
**Android** (slot B, le système d'origine de Lenovo). Les deux restent installés côte à
côte ; le programme ne fait que dire au démarreur lequel lancer (`fastboot set_active`), il
n'efface rien.

- **Windows** : double-clic sur `Bascule-SmartClock.exe`.
- **Linux** : `./bascule-smartclock` dans un terminal (ou double-clic → « Exécuter dans un
  terminal »).

Un menu propose : passer sous Linux, passer sous Android, ou voir sur lequel elle démarre.
Il explique ensuite comment mettre l'horloge en mode fastboot et attend qu'elle apparaisse :

1. Relie-la au PC avec le câble USB-A ↔ USB-A (port à l'arrière).
2. Débranche son alimentation.
3. Maintiens **volume +** et rebranche l'alimentation.
4. Garde le bouton appuyé 20 à 30 s : l'écran reste noir.

Il vérifie que c'est bien une Smart Clock Gen 1 avant de toucher à quoi que ce soit, puis la
redémarre sur le système choisi, qui reste le système de démarrage jusqu'au prochain
changement.

On peut aussi le lancer sans menu : `bascule-smartclock linux`, `android` ou `etat`.

## Ce qu'il faut à côté

Le programme utilise **fastboot** (les « SDK Platform-Tools » de Google).

- **Linux** : `sudo apt install fastboot`. Si l'horloge est vue mais « sans permission » :
  `sudo apt install android-sdk-platform-tools-common`, puis rebrancher le câble.
- **Windows** :
  1. Télécharge les [SDK Platform-Tools pour Windows](https://developer.android.com/tools/releases/platform-tools)
     et décompresse le dossier `platform-tools` **à côté** de `Bascule-SmartClock.exe`.
  2. Il faut un pilote USB pour l'horloge en mode fastboot. Si Windows ne la reconnaît pas
     (le programme attend sans la trouver), installe le
     [Google USB Driver](https://developer.android.com/studio/run/win-usb) : dans le
     Gestionnaire de périphériques, l'appareil « Android » inconnu → Mettre à jour le pilote →
     le dossier du pilote décompressé. C'est le même pilote que pour le déverrouillage de
     l'horloge, déjà installé si ce PC a servi à ça.

## Reconstruire

Depuis Linux, avec Go installé (`sudo apt install golang-go`) : `sh bascule/build.sh`.
Le code est dans `main.go`.
