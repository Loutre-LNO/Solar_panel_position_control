# Version B - ESP32

Même principe que la [version A (Arduino)](../Version%20A%20-%20Arduino), sur une carte ESP32 avec sa propre carte électronique KiCad.

Contraintes de la carte : **2 couches au maximum, composants traversants uniquement**. Le module horloge DS3231 et l'ESP32 DevKit sont enfichés sur des barrettes.

## Ce qui change par rapport à la version A

| | Version A | Version B |
|---|---|---|
| Carte | Arduino + modules | Espressif ESP32-DevKitC-32UE (38 broches, antenne externe) enfiché sur une carte dédiée |
| Heure | DS3231 réglé à la main (`DATETIME`) | **Tout en UTC**. DS3231 recalé par Internet (NTP) toutes les heures, ou réglé depuis la page web ; il garde l'heure sans WiFi |
| Supervision | LCD 20×4 + commandes série | **Page web uniquement** (`http://panneau-solaire.local`), avec point d'accès WiFi de secours ; plus d'écran ni de commandes série |
| Mise à jour du programme | Câble USB | Câble USB ou **WiFi (OTA)** depuis l'IDE Arduino |
| Initialisation quotidienne | Redémarrage de l'Arduino, programme bloqué 2 min | Sans redémarrage ; le WiFi et la page web restent actifs |
| Codeurs | Lecture dans la boucle principale | Tâche dédiée, une lecture par milliseconde : aucun pas perdu si la page web occupe la boucle |
| Sécurités | — | Moteur arrêté s'il tourne 30 s sans impulsion de son codeur ; moteurs arrêtés si l'heure est incohérente ou non réglée ; bouton « Arrêt des moteurs » sur la page |
| Anémomètre | Lecture en boucle | Comptage par interruption, anti-rebond de 1 ms |
| Relais | Module relais 5 V, qui commande les relais 12 V de l'installation | Plus de relais 5 V : un ULN2003A sur la carte commande directement les bobines des relais 12 V (sortie à l'état haut = relais collé) |
| Port série | 19200 bauds, commandes | 115200 bauds, traces seulement (diagnostic par câble USB) |

Les tableaux de consignes, les seuils et la logique de suivi sont repris à l'identique.

## Arborescence

```
Version B - ESP32/
├── Src/Panneau_Solaire_ESP32/
│   ├── Panneau_Solaire_ESP32.ino   programme principal
│   ├── page_web.h                  page de supervision (HTML)
│   └── secrets_exemple.h           modèle des identifiants WiFi (à copier en secrets.h)
├── KiCad/                          projet KiCad 10 (schéma, PCB, bibliothèques du projet)
├── Fabrication/                    fichiers Gerber et de perçage pour JLCPCB (zip prêt à envoyer)
└── Docs/                           schéma PDF, nomenclature, guide d'utilisation
```

## Programme

### Préparer l'IDE Arduino
1. **Gestionnaire de cartes** : installer « esp32 » par Espressif (version 3.x).
2. **Gestionnaire de bibliothèques** : installer **RTClib** (Adafruit).
3. Carte : **ESP32 Dev Module**.

### Identifiants (`secrets.h`)
Copier `secrets_exemple.h` en `secrets.h` dans le même dossier et le remplir. `secrets.h` est ignoré par git.

| Paramètre | Rôle | Vide |
|---|---|---|
| `WIFI_SSID`, `WIFI_MOT_DE_PASSE` | WiFi de la maison par défaut (facultatif : il peut être réglé depuis la page) | Point d'accès seulement, tant que le WiFi n'est pas réglé depuis la page |
| `AP_MOT_DE_PASSE` | Point d'accès de secours (8 caractères minimum) | Point d'accès ouvert |
| `OTA_MOT_DE_PASSE` | Mise à jour par WiFi depuis l'IDE | Mise à jour par WiFi désactivée |
| `WEB_UTILISATEUR`, `WEB_MOT_DE_PASSE` | Accès à la page web | Page consultable par tous, **commandes désactivées** |

La page étant la seule interface de commande, renseignez au moins `WEB_MOT_DE_PASSE` : sans lui, ni les commandes ni le réglage du WiFi ne sont possibles.

### Premier téléversement puis mises à jour
- La première fois : par USB.
- Ensuite : dans l'IDE, menu *Outils > Port*, choisir le port réseau `panneau-solaire`. Les moteurs sont arrêtés pendant la mise à jour.

### Heure : tout en UTC
Toutes les heures du système sont en **UTC** : DS3231, mise à l'heure NTP ou par la page, tableaux de consigne, initialisation quotidienne, journal et page web. Il n'y a ni changement d'heure ni décalage à régler.

Les tableaux de consigne de la version A (voir `Calculs tableaux de consigne.xlsx`) donnent une valeur par heure de 7 h à 22 h, à l'heure fixe UTC+2. Les valeurs sont reprises telles quelles : seules les heures sont décalées de 2 h, la première colonne correspondant donc à 5 h UTC (`HEURE_PREMIERE_CONSIGNE`). L'initialisation quotidienne passe de 6 h (UTC+2) à 4 h UTC (`HEURE_INIT`). Le comportement est identique à celui de l'ancien réglage UTC+2, minute par minute.

**À vérifier** : cette correspondance suppose que le DS3231 de la version A était à UTC+2 (soleil plein sud vers 13 h 30 à l'heure de l'horloge). S'il était à UTC+1, mettre `HEURE_PREMIERE_CONSIGNE` à `6` et `HEURE_INIT` à `5`.

### Page web et réseau
Pour l'utilisateur, un guide concis est dans [Docs/Guide_utilisateur.md](Docs/Guide_utilisateur.md).

`http://panneau-solaire.local`, ou l'adresse IP indiquée dans le journal (port série au démarrage, ou box Internet). On y trouve :
- l'heure, la position et la consigne des deux axes, l'état des moteurs ;
- le vent mesuré et le seuil de mise en sécurité ;
- l'état du WiFi et la date de la dernière mise à l'heure ;
- un bandeau rouge en cas d'alarme (heure non réglée, moteur arrêté faute d'impulsions du codeur) ;
- les boutons : **« Arrêt des moteurs »** (en rouge, voir Sécurités) et « Lever l'arrêt », réinitialiser la position, forcer ou lever la mise en sécurité, « Mettre à l'heure Internet » (NTP), **« Mettre à l'heure appareil »** : heure du téléphone ou du PC qui affiche la page (utile sans Internet), « Redémarrer le système » (avec confirmation ; moteurs arrêtés, puis redémarrage de l'ESP32 et nouvelle initialisation) ;
- le **réglage du WiFi de la maison** : recherche des réseaux visibles, choix du réseau, mot de passe (voir plus bas) ;
- le **journal** des 60 derniers événements (démarrage et sa cause, initialisations, vent, alarmes, WiFi, mises à l'heure).

**Point d'accès de secours** : si le WiFi de la maison est absent depuis 1 minute, l'ESP32 ouvre son propre réseau `panneau-solaire`. Connectez-y un téléphone et ouvrez `http://192.168.4.1`. Toutes les 5 minutes, s'il n'y a personne sur le point d'accès, il réessaie le WiFi de la maison et referme le point d'accès dès qu'il y arrive. Sans réseau configuré (ni sur la page, ni dans `secrets.h`), le point d'accès est permanent.

**Réglage du WiFi depuis la page** : bouton « Rechercher les réseaux », choisir le réseau, saisir le mot de passe, puis « Enregistrer et se connecter ». Le réglage est mémorisé dans l'ESP32 : il survit aux coupures de courant et aux mises à jour du programme, et il est prioritaire sur `secrets.h`. Si le panneau est sur le point d'accès de secours, celui-ci reste ouvert pendant l'essai, puis se ferme dès la connexion réussie : la page est alors sur `http://panneau-solaire.local`. En cas d'échec (mauvais mot de passe), le point d'accès rouvre au bout d'1 minute. « Revenir à secrets.h » efface le réglage de la page. Le mot de passe WiFi n'est jamais renvoyé par la page. Sur le point d'accès sans mot de passe (`AP_MOT_DE_PASSE` vide), il circule en clair : préférez un `AP_MOT_DE_PASSE`.

**LED d'état orange D6** sur la carte (GPIO 2 ; le DevKitC n'a pas de LED utilisateur) : fixe = connecté au WiFi, clignotement lent = point d'accès de secours, clignotement rapide = alarme ou arrêt des moteurs (voir la page).

**Port série** (115200 bauds) : traces détaillées (positions, mouvements, vent, événements). Il ne reçoit plus de commandes.

### Sécurités
- **Arrêt des moteurs** (bouton rouge de la page) : les relais retombent dès la réception de la commande et aucun moteur ne peut redémarrer, ni pour le suivi, ni pour une initialisation, ni pour la **mise en sécurité vent** (le vent reste mesuré et noté au journal). L'arrêt est mémorisé dans l'ESP32 : il reste actif après une coupure de courant ou un redémarrage. Seul « Lever l'arrêt » (avec confirmation) le supprime ; le fonctionnement reprend alors là où il en était : suivi (les codeurs ont continué à compter), initialisation recommencée depuis le début, ou montée en sécurité si le vent l'exige. Bandeau rouge sur la page, LED D6 en clignotement rapide.
  **Ce n'est pas un arrêt d'urgence** : il dépend du WiFi, de l'ESP32 et du programme, et ne protège pas contre un relais collé. Pour intervenir sur la structure, câblez un coup-de-poing d'arrêt d'urgence en série dans l'alimentation 12 V des moteurs.
- **Heure** : chaque lecture du DS3231 est contrôlée (date plausible, pas de saut non confirmé). Sans heure valide pendant 5 s, ou si l'heure n'a jamais été réglée (pile vide), les moteurs s'arrêtent ; seule la mise en sécurité vent reste active. Le suivi reprend dès que l'heure redevient valide (NTP ou bouton de la page).
- **Vent pendant l'initialisation** : si la mise en sécurité se déclenche pendant le retour en butée basse (au démarrage, à l'initialisation quotidienne ou après le bouton), l'initialisation est abandonnée : l'azimut s'arrête et l'élévation monte en sens plus jusqu'à son fin de course haut (pendant `DELAI_INIT`, sans codeur). Une nouvelle initialisation est lancée automatiquement à la fin de la mise en sécurité (délai écoulé ou bouton « Lever la sécurité »). Pendant une mise en sécurité, le bouton d'initialisation de la page ne descend plus le panneau : l'initialisation est reportée à la fin de la sécurité.
- **Sécurité vent et redémarrage** : la mise en sécurité en cours (temps restant) est gardée en mémoire RTC de l'ESP32. Après un redémarrage logiciel (bouton « Redémarrer le système », watchdog, plantage, fin de mise à jour par WiFi), elle reprend : pas de retour en butée basse, l'élévation remonte en butée haute et l'initialisation est faite à la fin de la sécurité. Après une coupure de courant, cette mémoire est perdue : le panneau fait son initialisation normale, et se remet en sécurité dès que le vent dépasse de nouveau le seuil.
- **Codeurs** : un moteur qui tourne 30 s (`DELAI_SANS_IMPULSION`) sans impulsion de son codeur est arrêté et une alarme s'affiche. Il reste arrêté jusqu'à la prochaine initialisation (quotidienne ou bouton). **Ajustez ce délai** à la vitesse réelle de vos moteurs : il doit dépasser nettement le temps d'un pas (3,6°).

### Seuil de vent
`SEUIL_SECURITE` (150) garde la même unité que la version A : des changements d'état par seconde. Le comptage par interruption est plus précis que la lecture en boucle de l'Arduino : **contrôler le seuil** par rapport à la vitesse réelle avant de s'y fier. La valeur mesurée s'affiche sur la page web.

## Carte électronique (KiCad 10)

Ouvrir `KiCad/Panneau_Solaire_ESP32.kicad_pro`. La version imprimable du schéma est dans [Docs/Schema_Panneau_Solaire_ESP32.pdf](Docs/Schema_Panneau_Solaire_ESP32.pdf), la liste des composants dans [Docs/Nomenclature.csv](Docs/Nomenclature.csv).

### Contenu
- **Alimentation** : entrée 12 V continu sur bornier à vis, polyfusible radial 1,1 A / 30 V au pas de 5,08 mm, pattes droites (Littelfuse RUEF110 ou RXEF110, Bourns MF-R110 ou équivalent ; bobines des relais 12 V comprises), diode TVS P6KE18A **facultative** contre les surtensions (câbles longs, bobines ; en cas d'inversion de polarité, elle conduit et fait déclencher le polyfusible). La carte fonctionne sans elle : son emplacement permet de la souder plus tard ; une SA15A convient aussi, diode Schottky contre l'inversion de polarité, régulateur à découpage RECOM R-78E5.0-1.0 (5 V, 1 A). Une diode (D3) empêche l'USB du DevKit d'alimenter le reste de la carte.
- **Espressif ESP32-DevKitC-32UE** (module ESP32-WROOM-32UE, 4 Mo, antenne externe sur connecteur u.FL/IPEX) sur deux barrettes femelles 1×19, rangées à 25,4 mm (plan Espressif). Carte d'origine Espressif, vendue par les grands distributeurs (Mouser, Farnell, DigiKey, TME…) : brochage et dimensions stables d'un lot à l'autre. Prévoir une **antenne WiFi 2,4 GHz** avec un câble u.FL vers SMA (ou RP-SMA) pour la traversée du boîtier. La version à antenne intégrée, ESP32-DevKitC-32E, a le même brochage et convient aussi.
  Le DevKit est alimenté par sa broche 5V (via D3). Espressif demande de n'utiliser qu'une source à la fois : pour téléverser par USB, débrancher le 12 V, ou passer par la mise à jour WiFi.
- **Entrées codeurs et anémomètre** : résistance de rappel à 3,3 V, filtre RC (1 kΩ / 10 nF) et diode Schottky BAT43 qui écrête à 3,3 V (une BAT85 en boîtier DO-35 la remplace directement). Les capteurs reçoivent 5 V ; ils peuvent avoir une sortie à collecteur ouvert, un contact sec ou une sortie 5 V.
- **Connecteurs JST-XH** (pas de 2,5 mm), comme sur le montage actuel :

  | Connecteur | Broche 1 | Broche 2 | Broche 3 | Broche 4 |
  |---|---|---|---|---|
  | J2 codeur azimut (XH4) | +5V | A | B | GND |
  | J3 codeur élévation (XH4) | +5V | A | B | GND |
  | J4 anémomètre (XH3) | +5V | signal | GND | |

  Codeurs utilisés : **RESW20D-50-201-1** : série REC/RES de Nidec Components, codeurs optiques, 50 impulsions par tour, voies A et B en quadrature, 5 V ± 5 %, 50 mA maximum, sortie 5 V avec rappel interne de 4,7 kΩ, 200 Hz maximum.
  - Fils du codeur vers le JST-XH4 : rouge sur 1 (+5V), blanc sur 2 (A), vert sur 3 (B), noir sur 4 (GND).
  - Le programme compte chaque front de la voie A, soit 100 pas par tour, donc 3,6° par pas (`DEGRES_PAR_PAS`) : le codeur doit tourner avec l'axe, un tour de codeur pour un tour d'axe.
  - Le codeur demande au moins 4,75 V (5 V − 5 %). Sur un long câble, le fil +5V doit être assez gros : par exemple, 10 m de fil AWG26 font perdre environ 0,13 V à 50 mA, ce qui laisse 4,87 V au codeur.

- **Module horloge DS3231** (type Gotronic GT584, pile CR2032 sur le module), enfiché sur une barrette femelle 1×6. Sur la carte, la barrette se lit **de haut en bas 32K, SQW, SCL, SDA, VCC, GND** (GND en bas, marqué sur la sérigraphie) : le module couché vers la gauche a ainsi sa pile sur le dessus, accessible pour la changer. Il est alimenté en **3,3 V** : ses rappels I2C restent ainsi à 3,3 V. R50/R51 (rappels I2C sur la carte) sont facultatives si le module a déjà les siennes. Si le module comporte le circuit de charge de pile de certains modèles, celui-ci est sans danger pour une CR2032 à cette tension.
- **Commande des relais 12 V** par un **ULN2003A** (DIP-16 **sur support**, pour le remplacer sans dessouder ; sorties à collecteur ouvert, diodes de roue libre intégrées, broche COM reliée au +12V), avec une LED témoin par sortie. Les relais 12 V de l'installation restent en place ; seuls les relais 5 V intermédiaires disparaissent. Bornier à vis 5 points J7 :

  | J7-1 | J7-2 | J7-3 | J7-4 | J7-5 |
  |---|---|---|---|---|
  | +12V (commun des bobines) | azimut − | azimut + | élévation − | élévation + |

  Chaque bobine se branche entre J7-1 et sa sortie. Un ULN2003A accepte 500 mA par sortie : largement de quoi alimenter des bobines de relais 12 V (en général 30 à 80 mA).
- LED vent D4 (sur la carte), connecteur d'extension J12 (3V3, GPIO 16, 17, 18, 19, 23, 33, GND).
- **Points de test** TP1 à TP4 (+12V, +5V, +3V3, GND) pour contrôler chaque carte à la mise sous tension.
- Pas d'afficheur ni de bouton : tout passe par la page web.

### Affectation des broches de l'ESP32
| GPIO | Fonction | GPIO | Fonction |
|---|---|---|---|
| 36 (VP) | Codeur azimut A | 25 | Relais 12 V azimut − |
| 39 (VN) | Codeur azimut B | 26 | Relais 12 V azimut + |
| 34 | Codeur élévation A | 27 | Relais 12 V élévation − |
| 35 | Codeur élévation B | 13 | Relais 12 V élévation + |
| 32 | Anémomètre | 4 | LED vent |
| 33 | Libre (extension J12) | 21 / 22 | I2C SDA / SCL |
| 2 | LED d'état D6 (sur la carte) | | |

### État
- **Schéma** : complet, contrôle électrique (ERC) sans erreur ni avertissement, uniquement des composants traversants.
- **PCB** : placé et routé (rév. B2 : LED vent déportée supprimée, LED en 5 mm, points de test sur le bord gauche), contrôle DRC sans erreur, sans piste manquante et conforme au schéma.
  - Carte 125 × 80 mm, 2 couches, épaisseur standard 1,6 mm.
  - 4 trous de fixation M3 à 4 mm des bords : **entraxe 117 × 72 mm**.
  - Plan de masse sur les deux faces.
  - Pistes 0,3 mm pour les signaux, 0,6 mm (classe *Puissance*) pour les alimentations et les sorties vers les relais.
  - Isolement 0,25 mm, vias 0,8/0,4 mm : dans les règles standard de JLCPCB, sans option payante.
  - Disposition :
    - alimentation à gauche (entrée 12 V par le bord gauche) ;
    - connecteurs des capteurs en haut ;
    - bornier des relais en bas à gauche, avec ses 4 LED en carré et les points de test au-dessus, sur le bord ;
    - DevKit sur le bord droit, prise USB vers le bas ;
    - module DS3231 couché au-dessus de la carte, dans le cadre sérigraphié, pile vers le haut.
  - Routage fait avec Freerouting, puis contrôlé dans KiCad. Pour le modifier, ouvrir `KiCad/Panneau_Solaire_ESP32.kicad_pcb`, puis relancer le remplissage des zones (touche B) et la DRC.

### À vérifier avant de commander la carte
1. **DevKit reçu** : vérifier qu'il s'agit bien d'un ESP32-DevKitC V4 (38 broches, 25,4 mm entre les rangées, 3V3 en haut à gauche, antenne en haut). Les clones « 38 broches » n'ont pas toujours le même brochage ni le même entraxe.
2. **Bobines des relais 12 V** : vérifier leur courant (inscrit sur le relais ou mesuré : 12 V / résistance de la bobine). Le polyfusible de 1,1 A couvre la carte et quatre bobines jusqu'à environ 100 mA chacune ; au-delà, prendre un calibre supérieur.
3. **Module DS3231** : vérifier sur la sérigraphie du module que l'ordre des broches est bien GND, VCC, SDA, SCL, SQW, 32K à partir de la broche 1, et que le module tient dans le cadre sérigraphié (environ 38 × 22 mm, couché vers la gauche de sa barrette, pile sur le dessus avec la barrette de la carte lue de haut en bas 32K … GND).
4. **Capteurs et alimentation** : tension maximale du 12 V. Les codeurs RESW20D sont donnés pour 0 à 50 °C, IP40 et un réglage manuel : derrière un panneau en plein soleil ou en hiver, ils sont hors de leur plage nominale ; les protéger (boîtier ventilé, à l'ombre). Si la TVS est montée, elle commence à conduire vers 17 V : le 12 V ne doit pas dépasser 15,3 V en fonctionnement normal (une batterie au plomb en charge reste en dessous).
5. **Câblage des moteurs** : il ne change pas, il reste sur les relais 12 V. Le programme ne colle jamais les deux relais d'un même axe en même temps ; si les relais 12 V sont câblés pour l'interdire aussi électriquement, garder ce câblage.

### Commande chez JLCPCB
1. Sur jlcpcb.com, « Order now », déposer `Fabrication/Panneau_Solaire_ESP32_JLCPCB.zip`. Les dimensions (125 × 80 mm) et le nombre de couches (2) sont lus automatiquement.
2. Garder les options par défaut : FR-4, 1,6 mm, cuivre 1 oz, finition HASL. La couleur est libre.
3. Vérifier l'aperçu Gerber du site : 4 trous dans les coins, sérigraphie lisible. Les petits points sur certaines pistes sont des vias (trous métallisés de 0,4 mm reliant les deux faces, couverts de vernis) : laisser l'option « Via Covering » sur « Tented ».
4. Composants : la nomenclature est dans `Docs/Nomenclature.csv`. Les supports conseillés sont :
   - un support DIP-16 pour le ULN2003A ;
   - deux barrettes femelles 1×19 au pas de 2,54 mm pour le DevKit ;
   - une barrette femelle 1×6 pour le module DS3231.
5. À acheter en plus, hors nomenclature :
   - le DevKitC-32UE ;
   - un câble u.FL (IPEX) vers SMA et une antenne WiFi 2,4 GHz SMA ;
   - le module DS3231 et sa pile CR2032 ;
   - des boîtiers JST XHP-4 (2) et XHP-3 (1), avec une quinzaine de contacts SXH-001T-P0.6 ;
   - 4 vis M3 et leurs entretoises.

Les fichiers de fabrication se régénèrent depuis KiCad (Fichier > Fabrication > Gerbers, couches cuivre, masque, sérigraphie et Edge.Cuts, plus le fichier de perçage Excellon), ou avec `kicad-cli pcb export gerbers` et `kicad-cli pcb export drill`.

### Contrôle d'une carte montée (avant d'enficher le DevKit et le module horloge)
1. Mettre le ULN2003A en place sur son support, puis alimenter en 12 V : la LED verte s'allume, TP1 ≈ 11,6 V (après la diode Schottky), TP2 = 5 V.
2. Couper, enficher le DevKit et le module horloge, réalimenter : TP3 = 3,3 V, la page web répond.
3. Depuis la page, lancer une initialisation : les LED jaunes des relais « − » s'allument.

