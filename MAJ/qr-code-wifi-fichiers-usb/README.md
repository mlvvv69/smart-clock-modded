# 📶 WI-FI PERDU ? SCANNE LE QR CODE AVEC TON TÉLÉPHONE

# 📲 La page s'ouvre toute seule : choisis ta box, c'est reconnecté

# 🔌 Le port USB se réveille à chaque démarrage

# 📁 Tiens + et − 2 secondes : l'horloge envoie ses fichiers à un PC

# 🖥️ Le port USB se règle pour chaque horloge depuis le tableau de bord

# 📱 Un widget iPhone pour le serveur, l'horloge et tes sites

![Le QR code qui reconnecte l'horloge](../../docs/images/cadran-wifi-qr.png)

---

## ⚠️ Port USB en Chargeur : jamais d'ordinateur dessus, même éteint

Ça pourrait abîmer le port de l'ordinateur. Le port reste sur **PC** tant que tu ne changes rien
(Réglages › Appareil).

Le port USB, l'envoi de fichiers et le QR code ont été testés sur ordinateur et dans le
simulateur, pas encore sur une vraie horloge.

## Installer

Pour une horloge **déjà sous ce Linux**. Sinon, commence par le
[guide d'installation](../../docs/11-gen1-slot-a.md).

1. Le tableau de bord d'abord : onglet **Site**, dépose
   `smartclock-site-qr-code-wifi-fichiers-usb.tar.gz`. Pas encore d'onglet **Site** ? Remplace-le par
   celui du dossier `tableau-de-bord` (serveur `amd64` ou `arm64`) :
   [comment faire](../../dashboard/LISEZMOI.md).
2. Page **Mises à jour** : envoie `smartclock-update-qr-code-wifi-fichiers-usb.tar.gz`, sans le
   décompresser.
3. Si tu veux, essaie-la d'abord : page **Simulateur**.
4. **Rechercher des mises à jour**, puis **Tout mettre à jour**. Il faut Internet : l'horloge
   télécharge un petit programme de plus (`umtprd`).

**« paquets Alpine [umtprd] … 1 error » ?** Relance l'installation une fois : elle devrait passer.
C'est corrigé dans le code, pour les mises à jour suivantes.

Ta ville, ton Wi-Fi, tes réveils et tes fonds d'écran ne changent pas. Si l'horloge ne redémarre
pas bien, l'ancienne version revient toute seule.
