# 📻 LES RADIOS SONT COUPÉES POUR LE MOMENT : TROP INSTABLES LE MATIN

# ⏰ Un réveil réglé sur une radio joue toutes les sonneries

# 🗞️ Le Journal de 9h de France Inter reste

# 👆 Des boutons plus grands pour choisir le son

![Choisir le son du réveil](../../docs/images/cadran-son.png)

---

Il n'y a rien à changer dans tes réveils. Si tu veux un autre son : onglet **Réveils**, touche le
réveil, puis **Son**.

Cette mise à jour contient aussi tout ce qu'il y a dans
[qr-code-wifi-fichiers-usb](../qr-code-wifi-fichiers-usb/) : QR code Wi-Fi, port USB, envoi de fichiers.

Testée sur ordinateur et dans le simulateur, pas encore sur une vraie horloge.

## ⚠️ Port USB en Chargeur : jamais d'ordinateur dessus, même éteint

Ça pourrait abîmer le port de l'ordinateur. Le port reste sur **PC** tant que tu ne changes rien.

## Installer

Pour une horloge **déjà sous ce Linux**. Sinon, commence par le
[guide d'installation](../../docs/11-gen1-slot-a.md).

1. Page **Mises à jour** : envoie `smartclock-update-radios-coupees.tar.gz`, sans le décompresser,
   puis **Tout mettre à jour**. Il faut Internet.
2. Le tableau de bord, s'il n'a pas encore la version avec le QR code et le port USB : onglet
   **Site**, dépose `smartclock-site-radios-coupees.tar.gz`. Pas encore d'onglet **Site** ?
   Remplace-le par celui du dossier `tableau-de-bord` (serveur `amd64` ou `arm64`) :
   [comment faire](../../dashboard/LISEZMOI.md).

**« paquets Alpine [umtprd] … 1 error » ?** Relance l'installation une fois : c'est l'ancienne
version de l'horloge qui installe la nouvelle, et l'erreur est corrigée ensuite.

## Remettre une radio

Dans [radios.conf](../../rootfs-overlay/etc/clock/radios.conf), enlève le `#` devant sa ligne.
