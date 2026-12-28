# 👆 CONTRÔLE TON HORLOGE À DISTANCE, DEPUIS LE SITE

# 📱 Son écran en direct : clique, glisse, reste appuyé, comme si tu étais devant

# 🎙️ Écoute son micro, seulement si tu l'autorises

# 🟠 « Micro écouté » reste affiché sur l'horloge tant que quelqu'un écoute

![L'onglet À distance, pendant l'écoute du micro](../../docs/images/tableau-a-distance.jpg)

---

Sur le site, ouvre une horloge, onglet **À distance** (ou **Contrôler**, dans *Général*).

- **L'écran** suit l'horloge, avec ses touches **+** et **−** dessous. Sur un téléphone : **Agrandir**, puis
  tourne-le. Un point bleu s'affiche sur l'horloge pendant ce temps.
- **Le micro** est coupé au départ. Coche **Écouter le micro**, puis **Écouter** : la pièce s'entend avec
  environ une demi-seconde de retard. Rien n'est enregistré. L'interrupteur à l'arrière de l'horloge
  coupe tout. Dans la même pièce, mets un casque : sinon ça siffle.
- **Chaque horloge a ses autorisations**, sur le site ou sur elle (Réglages › Appareil).

**Préviens les gens chez toi :** écouter quelqu'un à son insu est interdit par la loi.

Cette mise à jour contient aussi tout ce qu'il y a dans [radios-coupees](../radios-coupees/) et
[qr-code-wifi-fichiers-usb](../qr-code-wifi-fichiers-usb/).

Testée sur ordinateur et dans le simulateur, pas encore sur une vraie horloge : le retard, la portée des
micros et la musique pendant l'écoute restent à vérifier.

## ⚠️ Hors de chez toi : par Tailscale, jamais en ouvrant le site sur Internet

Ce que le site et l'horloge se disent n'est pas chiffré.

## ⚠️ Port USB en Chargeur : jamais d'ordinateur dessus, même éteint

Ça pourrait abîmer le port de l'ordinateur. Le port reste sur **PC** tant que tu ne changes rien.

## Installer : il faut le site et l'horloge

Pour une horloge **déjà sous ce Linux**. Sinon, commence par le
[guide d'installation](../../docs/11-gen1-slot-a.md).

1. **Le site** : onglet **Site**, dépose `smartclock-site-controle-a-distance-et-micro.tar.gz`. Pas encore
   d'onglet **Site** ? Remplace-le par celui du dossier `tableau-de-bord` (serveur `amd64` ou `arm64`) :
   [comment faire](../../dashboard/LISEZMOI.md).
2. **L'horloge** : page **Mises à jour**, envoie `smartclock-update-controle-a-distance-et-micro.tar.gz`,
   sans le décompresser, puis **Tout mettre à jour**. Il faut Internet.

**« paquets Alpine [umtprd] … 1 error » ?** Relance l'installation une fois : c'est l'ancienne
version de l'horloge qui installe la nouvelle, et l'erreur est corrigée ensuite.
