// ************************************************************************
// Identifiants réseau - MODÈLE
//
// Copier ce fichier sous le nom "secrets.h" (dans le même dossier) puis
// renseigner vos valeurs. "secrets.h" est ignoré par git : vos mots de passe
// ne partent pas sur GitHub.
// Tant que "secrets.h" n'existe pas, ce modèle est utilisé : seulement le
// point d'accès "panneau-solaire", page en lecture seule (donc WiFi non
// réglable depuis la page) et mise à jour par WiFi désactivée.
// ************************************************************************

#define WIFI_SSID           ""                  // Nom du réseau WiFi de la maison, facultatif: il peut aussi être réglé depuis la page web (prioritaire)
#define WIFI_MOT_DE_PASSE   ""                  // Mot de passe du réseau WiFi

#define AP_MOT_DE_PASSE     ""                  // Mot de passe du point d'accès de secours "panneau-solaire" (8 caractères minimum, sinon réseau ouvert)

#define OTA_MOT_DE_PASSE    ""                  // Mot de passe demandé par l'IDE Arduino pour une mise à jour par WiFi (vide = mise à jour par WiFi désactivée)

#define WEB_UTILISATEUR     "admin"             // Identifiant de la page web
#define WEB_MOT_DE_PASSE    ""                  // Mot de passe de la page web (vide = page consultable par tous, commandes désactivées)
