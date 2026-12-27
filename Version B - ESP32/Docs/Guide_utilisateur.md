# Panneau solaire orientable – Guide d'utilisation

Le panneau suit le soleil tout seul. Il se règle et se surveille depuis une page web.

## 1. Ouvrir la page

- **À la maison** : ouvrir `http://panneau-solaire.local` dans le navigateur d'un téléphone ou d'un PC connecté au WiFi de la maison.
- **Sans WiFi de la maison** : au bout d'une minute, le panneau ouvre son propre réseau WiFi, **`panneau-solaire`**. Connectez-y le téléphone, puis ouvrez `http://192.168.4.1`.

La page demande un nom d'utilisateur et un mot de passe. Elle se met à jour toute seule toutes les 2 secondes.

> **Toutes les heures sont en temps universel (UTC)** : en France, ajoutez 1 h en hiver et 2 h en été.

## 2. Lire la page

| Zone | Contenu |
|---|---|
| Azimut, Élévation | Position actuelle, position visée (consigne), mouvement du moteur |
| Vent | Vent mesuré et seuil de mise en sécurité |
| Système | État : *Suivi du soleil*, *Initialisation*, *Sécurité vent* ou *Arrêt des moteurs* ; WiFi ; dernière mise à l'heure |
| Journal | Les 60 derniers événements, du plus récent au plus ancien |

**Bandeaux en haut de la page :**
- **rouge « Arrêt des moteurs actif »** : les moteurs sont arrêtés à la demande (voir § 4) ;
- **rouge, autre texte** : une alarme (voir § 6) ;
- **orange** : mise en sécurité vent, avec le temps restant.

## 3. Fonctionnement automatique

- **Suivi** : de jour, le panneau se règle chaque heure sur la position du soleil. La nuit, il ne bouge pas.
- **Initialisation quotidienne** à 4 h UTC (6 h en été, 5 h en hiver) : le panneau part en butée basse pendant environ 2 minutes pour recaler sa position, puis reprend le suivi.
- **Mise en sécurité vent** : si le vent dépasse le seuil plus de 2 secondes, le panneau monte en position haute et y reste une heure. Ce délai repart à chaque nouvelle rafale. Ensuite, le suivi reprend tout seul. Si le vent arrive pendant une initialisation, celle-ci est interrompue, puis refaite à la fin de la mise en sécurité.

## 4. Boutons

| Bouton | Effet |
|---|---|
| **Arrêt des moteurs** (rouge) | Arrête aussitôt les deux moteurs. **Plus rien ne bouge, même s'il y a du vent**, y compris après une coupure de courant. |
| **Lever l'arrêt** | Après confirmation, le panneau reprend là où il en était : suivi, initialisation ou mise en sécurité vent. |
| Réinitialiser la position | Lance une initialisation (environ 2 min). Pendant une mise en sécurité vent, elle est reportée à la fin de celle-ci. |
| Mettre en sécurité | Met le panneau en position haute pour une heure, par exemple avant un orage annoncé. |
| Lever la sécurité | Reprend le suivi sans attendre la fin de l'heure. |
| Mettre à l'heure Internet | Remet l'horloge à l'heure par Internet. Cela se fait aussi tout seul, toutes les heures. |
| Mettre à l'heure appareil | Règle l'horloge sur l'heure du téléphone ou du PC. Utile sans Internet. |
| Redémarrer le système | Après confirmation, redémarre la carte : le panneau refait son initialisation (environ 2 min) et le journal est effacé. Un arrêt des moteurs ou une mise en sécurité vent en cours restent actifs. La page se reconnecte d'elle-même. |

> ⚠️ **« Arrêt des moteurs » n'est pas un arrêt d'urgence.** Il dépend du WiFi et de l'électronique. Avant toute intervention sur la structure, **coupez l'alimentation 12 V des moteurs**.

## 5. Changer de réseau WiFi

Dans « WiFi de la maison » :
1. **Rechercher les réseaux**, puis choisir le réseau dans la liste.
2. Saisir le mot de passe.
3. **Enregistrer et se connecter**.

Si la connexion échoue (mauvais mot de passe, par exemple), le réseau `panneau-solaire` rouvre au bout d'une minute : recommencez depuis `http://192.168.4.1`.

## 6. En cas de problème

| Constat | Que faire |
|---|---|
| Alarme « Heure non réglée ou horloge illisible » | Les moteurs sont arrêtés, sauf pour la sécurité vent. Cliquez sur **Mettre à l'heure Internet**, ou sur **Mettre à l'heure appareil** sans Internet. Si l'alarme revient après une coupure de courant, changez la pile de l'horloge. |
| Alarme « Azimut (ou Élévation) arrêté : pas d'impulsion du codeur » | Le moteur a tourné sans bouger le panneau. Vérifiez le moteur, la mécanique et le câble du codeur, puis cliquez sur **Réinitialiser la position**. Sinon, l'initialisation quotidienne relancera le moteur. |
| Le panneau ne bouge plus et l'état est « Arrêt des moteurs » | L'arrêt est actif : cliquez sur **Lever l'arrêt**. |
| La page ne répond pas | Essayez le réseau `panneau-solaire` et `http://192.168.4.1`. Regardez la LED orange de la carte (ci-dessous). |
| Position affichée fausse | Cliquez sur **Réinitialiser la position**. |

**LED de la carte électronique :**
- **LED orange D6** :
  - allumée fixe : connectée au WiFi de la maison ;
  - clignotement lent : réseau de secours `panneau-solaire` ouvert ;
  - clignotement rapide : alarme ou arrêt des moteurs ; voir la page.
- **LED vent D4** : allumée tant que le vent dépasse le seuil.
