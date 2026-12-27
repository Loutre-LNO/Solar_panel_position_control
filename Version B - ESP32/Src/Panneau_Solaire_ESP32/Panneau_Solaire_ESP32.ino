// ************************************************************************
// ************************************************************************
// Asservissement position panneau solaire - Version B (ESP32)
//
// Programme Principal
//
// Auteur: Noël UTTER
// Date de la version: 07/12/2026
//
// Principe: identique à la version A (Arduino)
// - Un moteur sur chaque axe avec des fins de course début et fin directement sur le moteur (non gérés dans le programme)
// - Un encodeur sur chaque axe pour mesurer la position relative en degrés par rapport à la position initiale
// - Les mesures sont comparées à un tableau de consigne variable selon le mois et l'heure
// - En élévation, si la mesure est différente de la consigne, le moteur est activé dans un sens ou dans l'autre
// - En azimut, si la mesure est inférieure de la consigne, le moteur est activé dans le sens horaire
// - Initialisation de la position quotidiennement à heure fixe
// - Surveillance du vent avec un anémomètre à impulsions et mise en position sécurisée du panneau solaire pendant une heure si la vitesse dépasse un seuil pendant une durée déterminée
//
// Apports de la version B:
// - Carte Espressif ESP32-DevKitC-32UE (38 broches, antenne externe) sur la carte "Panneau_Solaire_ESP32" (dossier KiCad)
// - Supervision et commande uniquement par la page web (plus d'afficheur LCD ni de commandes série)
// - Point d'accès WiFi de secours "panneau-solaire" quand le réseau de la maison est absent
// - Réseau WiFi de la maison réglable depuis la page web (mémorisé dans l'ESP32)
// - Toutes les heures en UTC (pas de changement d'heure); mise à l'heure par NTP ou depuis la page web (le DS3231 garde l'heure sans WiFi)
// - Mise à jour du programme par WiFi (OTA) depuis l'IDE Arduino
// - Initialisation sans redémarrage, sans bloquer le programme; interrompue par la mise en sécurité vent et reprise ensuite
// - Codeurs lus dans une tâche dédiée (pas de pas perdu si la boucle principale est occupée)
// - Arrêt d'un moteur qui tourne sans recevoir d'impulsion de son codeur
// - Bouton "Arrêt des moteurs" sur la page web: aucun mouvement (même la sécurité vent) jusqu'à sa levée, mémorisé en cas de redémarrage.
//   Ce n'est pas un arrêt d'urgence: il dépend du WiFi et du programme (prévoir un coup-de-poing sur l'alimentation 12 V des moteurs)
// - Moteurs arrêtés si l'heure lue sur le DS3231 est incohérente ou non réglée
// - Journal des derniers événements sur la page web, traces détaillées sur le port série
//
// Cible IDE Arduino: carte "ESP32 Dev Module" (paquet esp32 d'Espressif, version 3.x)
// Bibliothèque: RTClib (Adafruit)
//
// ************************************************************************
// ************************************************************************

#include <WiFi.h>
#include <Preferences.h>               // Mémorisation du WiFi de la maison (flash de l'ESP32)
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Wire.h>
#include <time.h>
#include <esp_sntp.h>
#include <esp_task_wdt.h>                  // Watchdog
#include "RTClib.h"
#include "page_web.h"

#if __has_include("secrets.h")
  #include "secrets.h"                     // Vos identifiants (non versionnés)
#else
  #include "secrets_exemple.h"             // Modèle vide: copier en "secrets.h" et renseigner
#endif


// Entrées (GPIO de l'ESP32 - voir le schéma KiCad)
#define IN_AZIMUT_A         36       // Encodeur Azimut A       (VP, entrée seule)
#define IN_AZIMUT_B         39       // Encodeur Azimut B       (VN, entrée seule)
#define IN_ELEVATION_A      34       // Encodeur Elévation A    (entrée seule)
#define IN_ELEVATION_B      35       // Encodeur Elévation B    (entrée seule)
#define IN_ANEMOMETRE       32       // Signal impulsions anémomètre

// Sorties (vers les entrées de l'ULN2003A, qui commande les relais 12 V des moteurs)
#define OUT_A_M             25       // Relais 12 V moteur azimut moins (J7-2)
#define OUT_A_P             26       // Relais 12 V moteur azimut plus (J7-3)
#define OUT_E_M             27       // Relais 12 V moteur elevation moins (J7-4)
#define OUT_E_P             13       // Relais 12 V moteur elevation plus (J7-5)
#define OUT_LED_VENT        4        // Led vent au delà du seuil
#define OUT_LED_ETAT        2        // LED d'état D6 sur la carte: fixe = WiFi connecté, clignotement lent = point d'accès de secours, rapide = alarme

// Bus I2C (horloge DS3231)
#define I2C_SDA             21
#define I2C_SCL             22

// Niveaux logiques des sorties (ULN2003A: niveau haut = sortie à la masse = relais 12 V collé)
#define RELAIS_ON           HIGH
#define RELAIS_OFF          LOW
#define LED_ON              HIGH
#define LED_OFF             LOW

// Paramétrage des valeurs physiques du système
#define DEGRES_PAR_PAS      36        // Nombre de degres par impulsion d'encodeur (*10)
#define MIN_AZIMUT          800       // Valeur de l'azimut en butée minimum (*10)
#define MAX_AZIMUT          2744      // Valeur de l'azimut la plus proche de la butée max au modulo des degres par pas (*10)
#define MIN_ELEVATION       200       // Valeur de l'elevation en butée minimum (*10)
#define MAX_ELEVATION       560       // Valeur de l'elevation la plus proche de la butee max au modulo des degres par pas (*10)

// Valeurs pour la séquence d'initialisation
#define HEURE_INIT          4        // Heure quotidienne d'initialisation (UTC: 4h UTC = 6h en France l'été, 5h l'hiver)
#define DELAI_INIT          120000   // Nombre de milisecondes en déplacement - lors de l'initialisation (au moins égal à la durée nécessaire pour aller d'une extrémité à l'autre)
#define PAUSE_FIN_INIT      4000     // Nombre de millisecondes d'arrêt à la fin de l'initialisation

// Valeurs pour l'anémomètre
#define SEUIL_SECURITE      150      // Nb de changements d'état par seconde au delà duquel le panneau doit se mettre en sécurité (comme la version A: fronts montants + descendants)
#define DUREE_DEPASSE_MIN   2        // Nombre de secondes pendant lesquels le seuil doit être dépassé pour activer la mise en sécurité
#define DELAI_SECURITE_INI  3600     // Nombre de secondes après mise en sécurité et avant rétablissement
#define ANTI_REBOND_ANEMO   1000     // Nombre de microsecondes minimum entre deux changements d'état de l'anémomètre (filtre les rebonds du contact)

// Codeurs
#define FILTRE_CODEUR       5        // Nombre de lectures identiques consécutives (une par milliseconde) pour valider un changement d'état
#define DELAI_SANS_IMPULSION 30000   // Nb de millisecondes de marche d'un moteur sans impulsion de son codeur avant arrêt et alarme (à ajuster selon la vitesse réelle des moteurs)

// Heure
// Toutes les heures du système sont en UTC: DS3231, NTP, tableaux de consigne, initialisation, journal, page web.
// Pas de changement d'heure été/hiver, aucun décalage à régler.
#define HEURE_PREMIERE_CONSIGNE 5    // Heure UTC de la première colonne des tableaux de consigne
#define SERVEUR_NTP_1       "fr.pool.ntp.org"
#define SERVEUR_NTP_2       "pool.ntp.org"
#define ANNEE_MIN_VALIDE    2024     // Une date antérieure signifie que l'horloge n'a pas été réglée (pile vide)
#define DELAI_HORLOGE_KO    5000     // Nb de millisecondes sans lecture valide du DS3231 avant de déclarer l'horloge en défaut

// Réseau
#define NOM_RESEAU          "panneau-solaire"   // Nom sur le réseau (http://panneau-solaire.local) et du point d'accès de secours
#define DELAI_AP_SECOURS    60000    // Nb de millisecondes sans connexion au WiFi avant d'ouvrir le point d'accès de secours
#define PERIODE_ESSAI_WIFI  300000   // En point d'accès de secours, nouvel essai du WiFi toutes les 5 minutes (si personne n'est connecté au point d'accès)

// Autres valeurs
#define DELAI_MVTA          4000     // Nombre de milisecondes de pause à respecter entre deux déplacements en Azimut
#define DELAI_MVTE          1000     // Nombre de milisecondes de pause à respecter entre deux déplacement en Elevation
#define MOTEUR_STOP         0        // Valeur pour indiquer qu'un moteur est à l'arrêt
#define MOTEUR_PLUS         255      // Valeur pour indiquer qu'un moteur tourne dans le sens +
#define MOTEUR_MOINS        128      // Valeur pour indiquer qu'un moteur tourne dans le sens -
#define DELAI_WATCHDOG      8000     // Nb de millisecondes sans passage dans la boucle avant redémarrage automatique
#define TAILLE_JOURNAL      60       // Nombre d'événements conservés pour la page web
#define LONGUEUR_EVENEMENT  96       // Longueur maximale d'un événement (caractères)

// Etats du système
#define ETAT_NORMAL         0        // Suivi des consignes
#define ETAT_INIT_RETOUR    1        // Initialisation: moteurs en sens moins jusqu'aux butées
#define ETAT_INIT_PAUSE     2        // Initialisation: arrêt avant reprise du suivi
#define ETAT_SECU_MONTEE    3        // Vent pendant l'initialisation: élévation en sens plus jusqu'à la butée haute (position des codeurs inconnue)
#define ETAT_SECU_ATTENTE   4        // Elévation en butée haute: attente de la fin de la mise en sécurité, puis nouvelle initialisation

// Variables
bool doInit;                         // Flag pour indiquer si on doit faire une initialisation
byte etat;                           // Etat du système (ETAT_xxx)
unsigned long debutEtat;             // Moment d'entrée dans l'état courant
int jourDerniereInit;                // Jour de la dernière initialisation quotidienne (évite de la refaire deux fois)

byte moteurAzimut;                   // Etat du moteur azimut
byte moteurElevation;                // Etat du moteur elevation
int consigneAzimut;                  // Consigne Azimut
int consigneElevation;               // Consigne Elevation
unsigned long lastMvtA;              // Horodatage dernier mouvement en azimut
unsigned long lastMvtE;              // Horodatage dernier mouvement en élévation
unsigned long dernierTick;           // Horodatage du dernier traitement "chaque seconde"
unsigned int nbImpulsionsAnemometreAff; // Nb Impulsions envoyées par l'anémomètre pour affichage
unsigned int dureeDepassement;       // Nb de secondes depuis lesquelles le vent a dépassé le seuil
// Nb de secondes pendant lesquelles le panneau doit encore rester en sécurité.
// En mémoire RTC non effacée au démarrage: la mise en sécurité survit à un redémarrage
// logiciel (bouton de la page, watchdog, plantage), mais pas à une coupure de courant.
RTC_NOINIT_ATTR unsigned long delaiSecurite;
RTC_NOINIT_ATTR uint32_t cleSecuriteRtc;  // Vaut CLE_SECURITE_RTC si delaiSecurite a été écrit depuis la mise sous tension
#define CLE_SECURITE_RTC    0x5EC0A1E5
bool redemarrageDemande;             // Redémarrage demandé depuis la page web (fait un peu plus tard, après la réponse)
unsigned long momentRedemarrage;
bool defautAzimut;                   // Moteur azimut arrêté: aucune impulsion du codeur (levé par une initialisation)
bool defautElevation;                // Moteur élévation arrêté: aucune impulsion du codeur (levé par une initialisation)
bool arretManuel;                    // Arrêt des moteurs demandé depuis la page web: aucun moteur ne peut démarrer (mémorisé en flash)
int azimutTrace;                     // Dernière position azimut envoyée sur le port série
int elevationTrace;                  // Dernière position élévation envoyée sur le port série

// Horloge
DateTime t;                          // Date et heure courante (dernière lecture valide)
bool horlogeValide;                  // Vrai si la dernière lecture du DS3231 est cohérente
unsigned long lastLectureRTC;        // Horodatage de la dernière lecture de l'horloge
unsigned long derniereLectureValide; // Horodatage de la dernière lecture cohérente
uint32_t candidat;                   // Lecture (unixtime) qui saute par rapport à la précédente: à confirmer par la lecture suivante
bool candidatPresent;
RTC_DS3231 rtc;                      // Horloge DS3231 sur I2C

// Codeurs: lus toutes les millisecondes par une tâche dédiée, indépendante de la boucle principale
struct Codeur {
  uint8_t brocheA, brocheB;
  int mini, maxi;
  uint8_t integA, integB;            // Intégrateurs anti-parasites (0..FILTRE_CODEUR)
  bool etatA, etatB;                 // Etats filtrés des voies A et B
  volatile int position;             // Position en degrés (*10)
  volatile unsigned long dernierPas; // Horodatage (millis) du dernier pas compté
};
Codeur codeurAzimut   = { IN_AZIMUT_A,    IN_AZIMUT_B,    MIN_AZIMUT,    MAX_AZIMUT,    0, 0, false, false, MIN_AZIMUT,    0 };
Codeur codeurElevation = { IN_ELEVATION_A, IN_ELEVATION_B, MIN_ELEVATION, MAX_ELEVATION, 0, 0, false, false, MIN_ELEVATION, 0 };
volatile bool codeursActifs = false; // Faux pendant l'initialisation: la position est remise à zéro à la fin

// Comptage de l'anémomètre par interruption
volatile unsigned long nbImpulsionsAnemometre = 0; // Nb de changements d'état depuis le dernier traitement
volatile unsigned long dernierFrontAnemometre = 0; // Moment (µs) du dernier changement d'état retenu
portMUX_TYPE muxAnemometre = portMUX_INITIALIZER_UNLOCKED;
void isrAnemometre();                // Déclaration explicite: l'IDE Arduino ne la génère pas pour les fonctions IRAM_ATTR

// Réseau
bool wifiConnecte;                   // Connecté au WiFi de la maison
bool apActif;                        // Point d'accès de secours ouvert
unsigned long debutSansWifi;         // Moment de la perte (ou de l'absence) de connexion
unsigned long dernierEssaiWifi;      // Dernier essai de connexion en mode point d'accès
String wifiSsid;                     // Réseau WiFi de la maison utilisé (réglé depuis la page web, sinon secrets.h)
String wifiMdp;                      // Mot de passe correspondant
bool wifiDepuisPage;                 // true: réseau réglé depuis la page web (mémorisé en flash)
bool changementWifi;                 // Nouveau réseau à appliquer (après l'envoi de la réponse à la page)
unsigned long momentChangementWifi;
Preferences memoire;
volatile bool heureNtpRecue;         // Positionné par le client NTP quand l'heure vient d'être reçue
String derniereSynchro;              // Date, heure et origine de la dernière mise à l'heure (texte)
WebServer serveur(80);               // Page web de supervision

// Journal des événements (tampon circulaire)
char journal[TAILLE_JOURNAL][LONGUEUR_EVENEMENT];
byte indexJournal = 0;
byte nbJournal = 0;


// ------------------------------------------------------------
// Tableaux de consignes: 16 valeurs par mois, en heures UTC
// 5h,6h,7h,8h,9h,10h,11h,12h,13h,14h,15h,16h,17h,18h,19h,20h (UTC)
// Valeurs reprises de la version A, où elles étaient données de 7h à 22h à
// l'heure fixe UTC+2 (voir "Calculs tableaux de consigne.xlsx"): les valeurs
// sont identiques, seule l'étiquette des heures est décalée de 2 h.

// Consignes en azimut
const int tabAzimut[192] = {
800,800,800,1304,1412,1556,1700,1844,1988,2132,2276,2384,2492,2636,2744,2744,
800,800,1124,1232,1376,1520,1664,1844,2024,2168,2312,2420,2564,2672,2744,2744,
800,944,1052,1196,1340,1484,1664,1880,2060,2240,2384,2528,2636,2744,2744,2744,
800,872,980,1124,1268,1448,1700,1916,2168,2348,2492,2600,2744,2744,2744,2744,
800,836,944,1052,1196,1412,1664,1952,2240,2420,2564,2672,2744,2744,2744,2744,
800,800,908,1016,1160,1376,1628,1952,2240,2420,2564,2708,2744,2744,2744,2744,
800,800,908,1052,1196,1376,1628,1916,2204,2384,2528,2672,2744,2744,2744,2744,
800,836,980,1124,1268,1448,1664,1916,2132,2312,2492,2600,2708,2744,2744,2744,
800,980,1088,1196,1376,1520,1736,1916,2132,2276,2420,2564,2672,2744,2744,2744,
800,1052,1160,1304,1448,1592,1772,1916,2096,2240,2384,2492,2600,2744,2744,2744,
800,800,1232,1340,1484,1628,1772,1916,2060,2204,2312,2456,2564,2672,2744,2744,
800,800,800,1340,1448,1592,1736,1880,2024,2168,2276,2384,2528,2636,2744,2744
};

// Consignes en élévation
const int tabElevation[192] = {
200,200,200,200,200,200,200,200,200,200,200,200,200,200,200,200,
200,200,200,200,200,272,308,308,272,236,200,200,200,200,200,200,
200,200,200,236,308,380,416,416,380,344,236,200,200,200,200,200,
200,200,236,344,416,488,524,524,488,416,344,236,200,200,200,200,
200,200,308,416,488,560,560,560,560,488,380,308,200,200,200,200,
200,236,308,416,524,560,560,560,560,524,416,308,236,200,200,200,
200,200,272,380,488,560,560,560,560,488,416,308,200,200,200,200,
200,200,236,344,416,488,524,524,488,416,344,236,200,200,200,200,
200,200,200,272,344,380,416,416,380,308,236,200,200,200,200,200,
200,200,200,200,236,272,308,308,272,200,200,200,200,200,200,200,
200,200,200,200,200,200,200,200,200,200,200,200,200,200,200,200,
200,200,200,200,200,200,200,200,200,200,200,200,200,200,200,200
};


// ------------------------------------------------------------


// --------------
// Initialisation
// --------------
void setup()
{
  // Initialisation des sorties (relais retombés avant de passer les broches en sortie)
  digitalWrite(OUT_A_M, RELAIS_OFF);
  digitalWrite(OUT_A_P, RELAIS_OFF);
  digitalWrite(OUT_E_M, RELAIS_OFF);
  digitalWrite(OUT_E_P, RELAIS_OFF);
  digitalWrite(OUT_LED_VENT, LED_OFF);
  digitalWrite(OUT_LED_ETAT, LED_OFF);
  pinMode(OUT_A_M, OUTPUT);
  pinMode(OUT_A_P, OUTPUT);
  pinMode(OUT_E_M, OUTPUT);
  pinMode(OUT_E_P, OUTPUT);
  pinMode(OUT_LED_VENT, OUTPUT);
  pinMode(OUT_LED_ETAT, OUTPUT);
  // Initialisation entrées (les résistances de rappel sont sur la carte: GPIO 34 à 39 n'en ont pas en interne)
  pinMode(IN_AZIMUT_A, INPUT);
  pinMode(IN_AZIMUT_B, INPUT);
  pinMode(IN_ELEVATION_A, INPUT);
  pinMode(IN_ELEVATION_B, INPUT);
  pinMode(IN_ANEMOMETRE, INPUT);
  // Initialisation valeurs
  consigneAzimut = MIN_AZIMUT;
  consigneElevation = MIN_ELEVATION;
  moteurAzimut = MOTEUR_STOP;
  moteurElevation = MOTEUR_STOP;
  doInit = false;
  jourDerniereInit = -1;
  dureeDepassement = 0;
  delaiSecurite = securiteConservee();
  redemarrageDemande = false;
  defautAzimut = false;
  defautElevation = false;
  azimutTrace = MIN_AZIMUT;
  elevationTrace = MIN_ELEVATION;
  horlogeValide = false;
  candidatPresent = false;
  wifiConnecte = false;
  apActif = false;
  changementWifi = false;
  heureNtpRecue = false;
  derniereSynchro = "";
  // Port série: traces uniquement (plus de commandes)
  Serial.begin(115200);
  // Initialisation I2C et horloge
  Wire.begin(I2C_SDA, I2C_SCL);
  bool rtcPresente = rtc.begin();
  lastLectureRTC = millis() - 1000;  // Force une lecture immédiate
  lit_heure();
  evenement("Démarrage (" + String(causeRedemarrage()) + ")");
  if (!rtcPresente)
    evenement(F("Horloge DS3231 introuvable sur le bus I2C"));
  else if (rtc.lostPower())
    evenement(F("Horloge DS3231 arrêtée (pile vide ou retirée): heure à régler par NTP ou depuis la page web"));
  // Arrêt des moteurs mémorisé avant le redémarrage: il reste actif (l'initialisation attendra sa levée)
  memoire.begin("arret", true);
  arretManuel = memoire.getBool("actif", false);
  memoire.end();
  if (arretManuel)
    evenement(F("Arrêt des moteurs toujours actif: à lever depuis la page web"));
  if (delaiSecurite > 0)
    evenement("Mise en sécurité vent conservée après le redémarrage (" + String((delaiSecurite + 59) / 60) + " min restantes)");
  // Lecture des codeurs dans une tâche dédiée, plus prioritaire que loop()
  xTaskCreatePinnedToCore(tacheCodeurs, "codeurs", 2048, NULL, 2, NULL, ARDUINO_RUNNING_CORE);
  // Comptage de l'anémomètre par interruption sur chaque changement d'état
  attachInterrupt(digitalPinToInterrupt(IN_ANEMOMETRE), isrAnemometre, CHANGE);
  // Réseau: WiFi (connexion en tâche de fond), mise à l'heure, OTA, page web
  demarreReseau();
  // Activation du watchdog
  demarreWatchdog();
  // Initialisation de la position
  dernierTick = millis();
  lanceInit();
  if (delaiSecurite > 0)
    abandonneInit();           // Sécurité vent en cours avant le redémarrage: pas de retour en butée basse, élévation en butée haute
}

// ----------------
// Boucle programme
// ----------------
void loop()
{
  lit_heure();                 // Lecture de l'horloge (toutes les 100 ms)
  if (etat != ETAT_NORMAL)
    gereInit();                // Séquence d'initialisation
  if (millis() - dernierTick >= 1000)
    traitementSeconde();       // Vent, sécurité, consignes, mouvements
  traceCodeurs();              // Positions sur le port série
  gereReseau();                // WiFi, page web, mise à jour OTA, mise à l'heure NTP
  gereLedEtat();
  esp_task_wdt_reset();        // Reset du watchdog
}

// ---------------------------------------------------------------
// Traitement exécuté chaque seconde (cadencé par millis(), donc
// indépendant de l'horloge: la sécurité vent marche même sans heure)
// ---------------------------------------------------------------
void traitementSeconde()
{
  byte m, h;
  unsigned long ecoule = millis() - dernierTick;
  dernierTick = millis();
  traiteAnemometre(ecoule);
  if (delaiSecurite > 0)
  {
    delaiSecurite--;
    if (delaiSecurite == 0)
      evenement(F("Fin de la mise en sécurité vent"));
  }
  surveilleCodeurs();
  // Vent pendant le retour en butée de l'initialisation: on l'abandonne pour mettre le panneau en sécurité
  // (pendant la pause de fin d'initialisation, on la laisse finir: la position des codeurs sera connue 4 s plus tard)
  if ((etat == ETAT_INIT_RETOUR) && (delaiSecurite > 0))
    abandonneInit();

  // Initialisation quotidienne à heure fixe
  if (horlogeValide && (t.hour() == HEURE_INIT) && (t.minute() == 0) && (t.day() != jourDerniereInit))
  {
    doInit = true;          // On est à l'heure programmée de l'initialisation -> On lève le flag d'initialisation
    jourDerniereInit = t.day();
  }
  if (etat != ETAT_NORMAL)
    return;
  if ((doInit) && (delaiSecurite == 0)) // On doit faire une initalisation et on n'est pas en mise en sécurité
  {
    // Initialisation physique tous les jours à heure fixe (sans redémarrage, contrairement à la version A)
    evenement(F("Initialisation quotidienne"));
    lanceInit();
    return;
  }

  if (horlogeValide)
  {
    // Recherche de la consigne de position dans le tableau
    if (t.day() > 6)
      m = t.month();           // Entre le 6 et la fin du mois, on prend la valeur du mois courant (cause: table faite au 21 de chaque mois)
    else
    {                      // Avant le 7, on prend le mois précédent
      if (t.month() > 1)
        m = t.month() - 1;     // A partir de fevrier, on prend le mois précédent
      else
        m = 12;            // Si on est en janvier, on prend décembre
    }
    if (t.minute() < 30)
      h = t.hour();          // Avant la demie, on prend l'heure courante
    else
    {
      if (t.hour() < 23)
        h = t.hour() + 1;   // A partir de la demie, on prend l'heure suivante
      else
        h = 0;            // A 23h, on prend 0h
    }
    if ((h >= HEURE_PREMIERE_CONSIGNE) && (h < HEURE_PREMIERE_CONSIGNE + 16))
    {
      // Entre 5h et 20h UTC: Consigne dans le tableau
      // L'indice du tableau commence à 0 -> m-1 / on a 16h pour chaque mois -> *16 / la 1ère valeur est pour 5h UTC
      consigneAzimut = tabAzimut[(m - 1) * 16 + h - HEURE_PREMIERE_CONSIGNE];
      consigneElevation = tabElevation[(m - 1) * 16 + h - HEURE_PREMIERE_CONSIGNE];
    }
    else
    {
      // De 21h à 4h UTC: On ne change pas la consigne
    }
  }
  if (delaiSecurite > 0)
    consigneElevation = MAX_ELEVATION;   // On est en situation de mise en sécurité

  int valAzimut = codeurAzimut.position;
  int valElevation = codeurElevation.position;

  // Mouvement en azimut: seulement avec une heure fiable et un codeur qui répond
  if (!horlogeValide || defautAzimut)
  {
    if (moteurAzimut != MOTEUR_STOP)
      moteurAzimutStop();
  }
  else if ((valAzimut < consigneAzimut) && (moteurAzimut != MOTEUR_PLUS))     // S'il faut se déplacer en A+ et si le moteur n'est pas déjà en train de tourner dans ce sens
    moteurAzimutPlus();
  else if ((valAzimut >= consigneAzimut)  && (moteurAzimut != MOTEUR_STOP))   // Si la valeur est supérieure ou égale la consigne et si le moteur n'est pas déjà à l'arrêt
    moteurAzimutStop();

  // Mouvement en elevation: sans heure fiable, seule la mise en sécurité vent est assurée
  if ((!horlogeValide && delaiSecurite == 0) || defautElevation)
  {
    if (moteurElevation != MOTEUR_STOP)
      moteurElevationStop();
  }
  else if ((valElevation < consigneElevation) && (moteurElevation != MOTEUR_PLUS))          // S'il faut se déplacer en E+ et si le moteur n'est pas déjà en train de tourner dans ce sens
    moteurElevationPlus();
  else if ((valElevation > consigneElevation) && (moteurElevation != MOTEUR_MOINS))    // S'il faut se déplacer en E- et si le moteur n'est pas déjà en train de tourner dans ce sens
    moteurElevationMoins();
  else if ((valElevation == consigneElevation) && (moteurElevation != MOTEUR_STOP))    // Si la valeur égale la consigne et si le moteur n'est pas déjà à l'arrêt
    moteurElevationStop();
}

// ------------------------------------------------------------------
// Lecture de l'horloge, avec contrôle de cohérence: une lecture I2C
// ratée ne doit jamais produire une consigne fausse
// ------------------------------------------------------------------
bool dateValide(const DateTime &d)
{
  return (d.year() >= ANNEE_MIN_VALIDE) && (d.year() <= 2099) && (d.month() >= 1) && (d.month() <= 12)
      && (d.day() >= 1) && (d.day() <= 31) && (d.hour() < 24) && (d.minute() < 60) && (d.second() < 60);
}

void lit_heure()
{
  // Toutes les 100 ms; toutes les secondes quand l'horloge ne répond pas (chaque échec coûte un délai d'attente I2C)
  if (millis() - lastLectureRTC < (horlogeValide ? 100UL : 1000UL))
    return;
  lastLectureRTC = millis();
  DateTime lu = rtc.now();
  if (dateValide(lu))
  {
    long ecart = (long)(lu.unixtime() - t.unixtime());
    bool accepte = true;
    if (horlogeValide && ((ecart < 0) || (ecart > 2)))
    {
      // Saut d'heure (mise à l'heure, ou lecture corrompue mais vraisemblable): on attend la confirmation de la lecture suivante
      if (candidatPresent && (labs((long)(lu.unixtime() - candidat)) <= 1))
        trace("Saut d'horloge confirmé: " + String(ecart) + " s");
      else
      {
        candidat = lu.unixtime();
        candidatPresent = true;
        accepte = false;
      }
    }
    if (accepte)
    {
      t = lu;
      candidatPresent = false;
      derniereLectureValide = millis();
      if (!horlogeValide)
      {
        horlogeValide = true;
        evenement(F("Heure valide: suivi du soleil possible"));
      }
      return;
    }
  }
  // Lecture incohérente ou en attente de confirmation
  if (horlogeValide && (millis() - derniereLectureValide > DELAI_HORLOGE_KO))
  {
    horlogeValide = false;
    evenement(F("Horloge DS3231 illisible ou incohérente: moteurs arrêtés (sauf sécurité vent)"));
  }
}

// ---------------------------------------------------------------------
// Tâche de lecture des codeurs: une lecture par milliseconde, un état
// n'est retenu qu'après FILTRE_CODEUR lectures identiques consécutives.
// Comme dans la version A, un changement d'état de la voie A compte un
// pas, dans le sens + si la voie B est au même niveau que A.
// ---------------------------------------------------------------------
bool filtreEntree(uint8_t broche, uint8_t &integ, bool &etatFiltre)
{
  if (digitalRead(broche))
  {
    if (integ < FILTRE_CODEUR)
      integ++;
  }
  else if (integ > 0)
    integ--;
  if ((integ == FILTRE_CODEUR) && !etatFiltre)
  {
    etatFiltre = true;
    return true;
  }
  if ((integ == 0) && etatFiltre)
  {
    etatFiltre = false;
    return true;
  }
  return false;
}

void scruteCodeur(Codeur &c)
{
  filtreEntree(c.brocheB, c.integB, c.etatB);
  if (filtreEntree(c.brocheA, c.integA, c.etatA) && codeursActifs)
  {
    if (c.etatB == c.etatA)
    {
      if (c.position + DEGRES_PAR_PAS <= c.maxi)      // Contrôle qu'on ne dépasse pas la position max
        c.position = c.position + DEGRES_PAR_PAS;
    }
    else
    {
      if (c.position - DEGRES_PAR_PAS >= c.mini)      // Contrôle qu'on ne dépasse pas la position min
        c.position = c.position - DEGRES_PAR_PAS;
    }
    c.dernierPas = millis();
  }
}

void tacheCodeurs(void *parametre)
{
  for (;;)
  {
    scruteCodeur(codeurAzimut);
    scruteCodeur(codeurElevation);
    vTaskDelay(1);             // 1 tick = 1 ms
  }
}

// Positions envoyées sur le port série quand elles changent
void traceCodeurs()
{
  int a = codeurAzimut.position;
  int e = codeurElevation.position;
  if (a != azimutTrace)
  {
    azimutTrace = a;
    trace("Valeur Azimut " + String(a));
  }
  if (e != elevationTrace)
  {
    elevationTrace = e;
    trace("Valeur Elevation " + String(e));
  }
}

// -----------------------------------------------------------------
// Arrêt d'un moteur qui tourne sans recevoir d'impulsion du codeur
// (codeur débranché, moteur bloqué ou arrivé en fin de course):
// le relais ne reste pas collé toute la journée. Hors initialisation,
// où les moteurs poussent volontairement contre les butées.
// -----------------------------------------------------------------
void surveilleCodeurs()
{
  if (etat != ETAT_NORMAL)
    return;
  unsigned long maintenant = millis();
  if ((moteurAzimut != MOTEUR_STOP) && !defautAzimut
      && (maintenant - lastMvtA > DELAI_SANS_IMPULSION) && (maintenant - codeurAzimut.dernierPas > DELAI_SANS_IMPULSION))
  {
    moteurAzimutStop();
    defautAzimut = true;
    evenement("ALARME azimut: aucune impulsion du codeur depuis " + String(DELAI_SANS_IMPULSION / 1000) + " s, moteur arrêté jusqu'à la prochaine initialisation");
  }
  if ((moteurElevation != MOTEUR_STOP) && !defautElevation
      && (maintenant - lastMvtE > DELAI_SANS_IMPULSION) && (maintenant - codeurElevation.dernierPas > DELAI_SANS_IMPULSION))
  {
    moteurElevationStop();
    defautElevation = true;
    evenement("ALARME élévation: aucune impulsion du codeur depuis " + String(DELAI_SANS_IMPULSION / 1000) + " s, moteur arrêté jusqu'à la prochaine initialisation");
  }
}

// ------------------------------------------------------
// Interruption anémomètre: compte les changements d'état
// ------------------------------------------------------
void IRAM_ATTR isrAnemometre()
{
  unsigned long maintenant = micros();
  portENTER_CRITICAL_ISR(&muxAnemometre);
  if (maintenant - dernierFrontAnemometre >= ANTI_REBOND_ANEMO)   // On ignore les rebonds du contact
  {
    nbImpulsionsAnemometre = nbImpulsionsAnemometre + 1;
    dernierFrontAnemometre = maintenant;
  }
  portEXIT_CRITICAL_ISR(&muxAnemometre);
}

// ------------------------------------------------------------------
// Commandes des moteurs. Arrêt manuel actif: les fonctions de mise en
// marche ne font rien, quel que soit l'appelant (suivi, initialisation,
// sécurité vent). L'appelant voit le moteur toujours à l'arrêt et
// réessaie: le mouvement reprend tout seul à la levée de l'arrêt.
// Même chose entre la demande de redémarrage et le redémarrage.
// ------------------------------------------------------------------

// -------------------------------
// Rotation du moteur Azimut Moins
// -------------------------------
void moteurAzimutMoins()
{
  if (arretManuel || redemarrageDemande)
    return;
  if ((millis() - lastMvtA) >= DELAI_MVTA)
  {
    trace(F("MVT A -"));
    moteurAzimut = MOTEUR_MOINS;
    lastMvtA = millis();
    digitalWrite(OUT_A_P, RELAIS_OFF);    // On coupe toujours le sens opposé avant d'activer le sens demandé
    digitalWrite(OUT_A_M, RELAIS_ON);
  }
}

// -------------------------------
// Rotation du moteur Azimut Plus
// -------------------------------
void moteurAzimutPlus()
{
  if (arretManuel || redemarrageDemande)
    return;
  if ((millis() - lastMvtA) >= DELAI_MVTA)
  {
    trace(F("MVT A +"));
    moteurAzimut = MOTEUR_PLUS;
    lastMvtA = millis();
    digitalWrite(OUT_A_M, RELAIS_OFF);
    digitalWrite(OUT_A_P, RELAIS_ON);
  }
}

// -------------------------------
// Arret rotation du moteur Azimut
// -------------------------------
void moteurAzimutStop()
{
  trace(F("MVT A STOP"));
  moteurAzimut = MOTEUR_STOP;
  lastMvtA = millis();
  digitalWrite(OUT_A_M, RELAIS_OFF);
  digitalWrite(OUT_A_P, RELAIS_OFF);
}

// ----------------------------------
// Rotation du moteur Elevation Moins
// ----------------------------------
void moteurElevationMoins()
{
  if (arretManuel || redemarrageDemande)
    return;
  if ((millis() - lastMvtE) >= DELAI_MVTE)
  {
    trace(F("MVT E -"));
    moteurElevation = MOTEUR_MOINS;
    lastMvtE = millis();
    digitalWrite(OUT_E_P, RELAIS_OFF);
    digitalWrite(OUT_E_M, RELAIS_ON);
  }
}

// ---------------------------------
// Rotation du moteur Elevation Plus
// ---------------------------------
void moteurElevationPlus()
{
  if (arretManuel || redemarrageDemande)
    return;
  if ((millis() - lastMvtE) >= DELAI_MVTE)
  {
    trace(F("MVT E +"));
    moteurElevation = MOTEUR_PLUS;
    lastMvtE = millis();
    digitalWrite(OUT_E_M, RELAIS_OFF);
    digitalWrite(OUT_E_P, RELAIS_ON);
  }
}

// ----------------------------------
// Arret rotation du moteur Elevation
// ----------------------------------
void moteurElevationStop()
{
  trace(F("MVT E STOP"));
  moteurElevation = MOTEUR_STOP;
  lastMvtE = millis();
  digitalWrite(OUT_E_M, RELAIS_OFF);
  digitalWrite(OUT_E_P, RELAIS_OFF);
}

// ----------------------------------------------------------------
// Lancement de l'initialisation de la position (sans bloquer)
// La suite est déroulée par gereInit() à chaque passage dans loop()
// ----------------------------------------------------------------
void lanceInit()
{
  evenement(F("Initialisation de la position (retour en butée)"));
  doInit = false;
  codeursActifs = false;
  // Une initialisation donne une nouvelle chance aux moteurs arrêtés en défaut
  defautAzimut = false;
  defautElevation = false;
  // Réinitialistion des consignes
  consigneAzimut = MIN_AZIMUT;
  consigneElevation = MIN_ELEVATION;
  // Arrêt des moteurs
  moteurAzimutStop();
  moteurElevationStop();
  trace("-- RETOUR " + String(DELAI_INIT) + "ms --");
  etat = ETAT_INIT_RETOUR;
  debutEtat = millis();
}

// ------------------------------------------
// Déroulement de la séquence d'initialisation
// ------------------------------------------
void gereInit()
{
  if (etat == ETAT_INIT_RETOUR)
  {
    // Démarrage des moteurs en sens moins dès que le délai entre deux mouvements le permet.
    // La durée DELAI_INIT est comptée à partir du démarrage du dernier moteur.
    if (moteurAzimut != MOTEUR_MOINS)
    {
      moteurAzimutMoins();
      if (moteurAzimut == MOTEUR_MOINS)
        debutEtat = millis();
    }
    if (moteurElevation != MOTEUR_MOINS)
    {
      moteurElevationMoins();
      if (moteurElevation == MOTEUR_MOINS)
        debutEtat = millis();
    }
    if ((moteurAzimut == MOTEUR_MOINS) && (moteurElevation == MOTEUR_MOINS) && (millis() - debutEtat >= DELAI_INIT))
    {
      // Arrêt des moteurs: les deux axes sont en butée minimum
      moteurAzimutStop();
      moteurElevationStop();
      etat = ETAT_INIT_PAUSE;
      debutEtat = millis();
    }
  }
  else if (etat == ETAT_INIT_PAUSE)
  {
    if (millis() - debutEtat >= PAUSE_FIN_INIT)
    {
      codeurAzimut.position = MIN_AZIMUT;
      codeurElevation.position = MIN_ELEVATION;
      codeursActifs = true;
      etat = ETAT_NORMAL;
      evenement(F("Fin de l'initialisation"));
    }
  }
  else if ((etat == ETAT_SECU_MONTEE) || (etat == ETAT_SECU_ATTENTE))
  {
    if (delaiSecurite == 0)
    {
      // Fin de la mise en sécurité (délai écoulé ou levée depuis la page): la position est inconnue -> nouvelle initialisation
      lanceInit();
      return;
    }
    if (etat == ETAT_SECU_MONTEE)
    {
      // Elévation en sens plus sans codeur: le fin de course haut du moteur l'arrête.
      // Le relais est retombé après DELAI_INIT, compté à partir du démarrage du moteur.
      if (moteurElevation != MOTEUR_PLUS)
      {
        moteurElevationPlus();
        if (moteurElevation == MOTEUR_PLUS)
          debutEtat = millis();
      }
      else if (millis() - debutEtat >= DELAI_INIT)
      {
        moteurElevationStop();
        etat = ETAT_SECU_ATTENTE;
        trace(F("Elévation en butée haute"));
      }
    }
  }
}

// ---------------------------------------------------------------------
// Vent pendant le retour en butée: l'initialisation est abandonnée, le
// panneau monte en butée haute et une nouvelle initialisation sera faite
// à la fin de la mise en sécurité
// ---------------------------------------------------------------------
void abandonneInit()
{
  evenement(F("Initialisation interrompue par le vent: élévation en butée haute"));   // Texte court: LONGUEUR_EVENEMENT
  doInit = true;
  moteurAzimutStop();
  moteurElevationStop();          // Arrêt avant l'inversion de sens (DELAI_MVTE respecté par moteurElevationPlus)
  etat = ETAT_SECU_MONTEE;
  debutEtat = millis();
}

// ---------------------------------------------------------------
// Commandes de la page web
// Retourne le message de compte rendu, ou "" si commande inconnue
// ---------------------------------------------------------------
String executeCommande(const String &c)
{
  if (c == "INIT")
  {
    if (delaiSecurite > 0)
    {
      // Le retour en butée basse annulerait la mise en sécurité
      doInit = true;
      evenement(F("Initialisation (page web) reportée à la fin de la sécurité vent"));
      return F("Initialisation reportée à la fin de la mise en sécurité");
    }
    lanceInit();
    if (arretManuel)
      return F("Initialisation lancée: elle démarrera à la levée de l'arrêt des moteurs");
    return F("Initialisation lancée");
  }
  else if (c == "ARRET")
  {
    // Relais retombés tout de suite, sans attendre le traitement suivant
    moteurAzimutStop();
    moteurElevationStop();
    if (arretManuel)
      return F("Arrêt des moteurs déjà actif");
    memoriseArret(true);
    evenement(F("ARRÊT DES MOTEURS depuis la page web"));
    return F("Moteurs arrêtés: aucun mouvement jusqu'à la levée de l'arrêt");
  }
  else if (c == "FINARRET")
  {
    if (!arretManuel)
      return F("Aucun arrêt des moteurs en cours");
    memoriseArret(false);
    evenement(F("Arrêt des moteurs levé depuis la page web"));
    return F("Arrêt levé: reprise du fonctionnement");
  }
  else if (c == "SECU")
  {
    delaiSecurite = DELAI_SECURITE_INI;
    evenement(F("Mise en sécurité forcée depuis la page web"));
    return F("Mise en sécurité pour une heure");
  }
  else if (c == "FINSECU")
  {
    delaiSecurite = 0;
    dureeDepassement = 0;
    evenement(F("Mise en sécurité levée depuis la page web"));
    return F("Mise en sécurité levée");
  }
  else if (c == "NTP")
  {
    if (!wifiConnecte)
      return F("Pas de connexion Internet: utiliser « Mettre à l'heure appareil »");
    sntp_restart();
    return F("Mise à l'heure demandée");
  }
  else if (c == "REDEMARRER")
  {
    // Moteurs arrêtés tout de suite; le redémarrage est fait par gereReseau(), une fois la réponse partie
    moteurAzimutStop();
    moteurElevationStop();
    redemarrageDemande = true;
    momentRedemarrage = millis();
    evenement(F("Redémarrage demandé depuis la page web"));
    return F("Redémarrage en cours: la page se reconnectera d'elle-même");
  }
  return "";
}

// ------------------------------------------------------------------
// Arrêt des moteurs: mémorisé dans la flash de l'ESP32, pour qu'un
// redémarrage (coupure de courant, watchdog) ne remette pas les
// moteurs en marche
// ------------------------------------------------------------------
void memoriseArret(bool actif)
{
  arretManuel = actif;
  memoire.begin("arret", false);
  memoire.putBool("actif", actif);
  memoire.end();
}

// ----------------------------------------
// Traitement de la lecture de l'anémomètre
// ----------------------------------------
void traiteAnemometre(unsigned long ecouleMs)
{
  unsigned long nbImpulsions;
  portENTER_CRITICAL(&muxAnemometre);
  nbImpulsions = nbImpulsionsAnemometre;
  nbImpulsionsAnemometre = 0;    // Réinitialisation du nombre d'impulsions lues
  portEXIT_CRITICAL(&muxAnemometre);
  if (ecouleMs > 1000)
    nbImpulsions = nbImpulsions * 1000 / ecouleMs;   // Ramené à une seconde si la boucle a pris du retard

  if (nbImpulsions > SEUIL_SECURITE)
  {
    // Vitesse du vent supérieure au seuil de sécurité
    digitalWrite(OUT_LED_VENT, LED_ON);
    dureeDepassement++;
    if (dureeDepassement > DUREE_DEPASSE_MIN)
    {
      // le vent a dépassé le seuil pendant la durée mini -> Mise en sécurité
      if (delaiSecurite == 0)
        evenement("Mise en sécurité vent (" + String(nbImpulsions) + " impulsions/s)");
      delaiSecurite = DELAI_SECURITE_INI;
    }
  }
  else
  {
    // Vitesse du vent inférieure au seuil de sécurité
    digitalWrite(OUT_LED_VENT, LED_OFF);
    dureeDepassement = 0;
  }
  if (nbImpulsions > 0)
    trace("Nb Imp Anémo: " + nbEnChaine(nbImpulsions,4,0));
  nbImpulsionsAnemometreAff = nbImpulsions;
}


// ------------------------------------------------------------
// Réseau
// ------------------------------------------------------------

// ---------------------------------------------------------------
// Démarrage du réseau: WiFi de la maison (ou point d'accès si non
// configuré), puis services: nom réseau, NTP, OTA, page web
// ---------------------------------------------------------------
void demarreReseau()
{
  debutSansWifi = millis();
  litConfigWifi();
  WiFi.setHostname(NOM_RESEAU);
  if (wifiSsid.length() == 0)
  {
    evenement(F("WiFi de la maison non configuré: point d'accès permanent, réglage depuis la page web"));
    demarreAP();
  }
  else
  {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(wifiSsid.c_str(), wifiMdp.c_str());
  }
  // Mise à l'heure par Internet: le DS3231 sera recalé à chaque réception (dès la connexion puis toutes les heures)
  sntp_set_time_sync_notification_cb(rappelHeureNtp);
  configTzTime("UTC0", SERVEUR_NTP_1, SERVEUR_NTP_2);   // Heure système en UTC
  // Mise à jour par WiFi (démarre aussi le nom réseau mDNS)
  if (strlen(OTA_MOT_DE_PASSE))
    demarreOTA();
  else
  {
    evenement(F("Mise à jour par WiFi désactivée: OTA_MOT_DE_PASSE vide dans secrets.h"));
    MDNS.begin(NOM_RESEAU);
  }
  MDNS.addService("http", "tcp", 80);
  demarrePageWeb();
}

// --------------------------------------------------------------------
// Point d'accès de secours: réseau "panneau-solaire", page sur
// http://192.168.4.1. Mot de passe AP_MOT_DE_PASSE (8 caractères mini),
// sinon réseau ouvert (les commandes restent protégées par le mot de
// passe de la page web).
// --------------------------------------------------------------------
void demarreAP()
{
  WiFi.setAutoReconnect(false);       // Les essais de connexion perturbent le point d'accès: ils sont espacés
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);             // Partie "station" conservée: recherche des réseaux et essais de connexion
  bool protege = strlen(AP_MOT_DE_PASSE) >= 8;
  WiFi.softAP(NOM_RESEAU, protege ? AP_MOT_DE_PASSE : NULL);
  apActif = true;
  dernierEssaiWifi = millis();
  evenement("Point d'accès de secours \"" + String(NOM_RESEAU) + "\" ouvert" + (protege ? "" : " (sans mot de passe)") + ": http://" + WiFi.softAPIP().toString());
}

void arreteAP()
{
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  apActif = false;
  evenement(F("Point d'accès de secours fermé"));
}

// -------------------------------------------------------------------
// Appelé à chaque tour de boucle: suivi de la connexion, point d'accès
// de secours, page web, OTA et mise à l'heure
// -------------------------------------------------------------------
void gereReseau()
{
  bool connecte = (WiFi.status() == WL_CONNECTED);
  if (connecte && !wifiConnecte)
  {
    wifiConnecte = true;
    evenement("WiFi connecté à " + WiFi.SSID() + ", adresse " + WiFi.localIP().toString());
    if (apActif)
      arreteAP();
  }
  else if (!connecte && wifiConnecte)
  {
    wifiConnecte = false;
    debutSansWifi = millis();
    evenement(F("WiFi perdu"));
  }
  if (changementWifi && (millis() - momentChangementWifi > 500))
    appliqueWifi();
  if (redemarrageDemande && (millis() - momentRedemarrage > 1000))
    ESP.restart();
  if (wifiSsid.length() && !connecte)
  {
    if (!apActif && (millis() - debutSansWifi > DELAI_AP_SECOURS))
      demarreAP();
    else if (apActif && (WiFi.softAPgetStationNum() == 0) && (millis() - dernierEssaiWifi > PERIODE_ESSAI_WIFI))
    {
      // Personne sur le point d'accès: nouvel essai du WiFi de la maison
      dernierEssaiWifi = millis();
      WiFi.begin(wifiSsid.c_str(), wifiMdp.c_str());
    }
  }
  if (strlen(OTA_MOT_DE_PASSE))
    ArduinoOTA.handle();
  serveur.handleClient();
  if (heureNtpRecue)
  {
    heureNtpRecue = false;
    recaleHorloge();
  }
}

// ------------------------------------------------------------------
// Réseau WiFi de la maison: celui réglé depuis la page web (mémorisé
// dans la flash de l'ESP32), sinon celui de secrets.h
// ------------------------------------------------------------------
void litConfigWifi()
{
  memoire.begin("wifi", false);       // Lecture-écriture: crée l'espace au premier démarrage
  wifiDepuisPage = memoire.isKey("ssid");
  wifiSsid = wifiDepuisPage ? memoire.getString("ssid", "") : String(WIFI_SSID);
  wifiMdp = wifiDepuisPage ? memoire.getString("mdp", "") : String(WIFI_MOT_DE_PASSE);
  memoire.end();
}

// ------------------------------------------------------------------
// Réglage du WiFi depuis la page web. SSID vide: on oublie le réglage
// de la page et on revient à secrets.h. Le changement est appliqué un
// peu plus tard (appliqueWifi), pour que la réponse parte d'abord.
// Retourne un texte vide si les valeurs sont refusées.
// ------------------------------------------------------------------
String regleWifi(const String &ssid, const String &mdp)
{
  if (ssid.length() > 32 || (mdp.length() > 0 && mdp.length() < 8) || mdp.length() > 63)
    return "";
  memoire.begin("wifi", false);
  if (ssid.length())
  {
    memoire.putString("ssid", ssid);
    memoire.putString("mdp", mdp);
  }
  else
    memoire.clear();
  memoire.end();
  litConfigWifi();
  changementWifi = true;
  momentChangementWifi = millis();
  String texte;
  if (wifiDepuisPage)
    texte = "WiFi de la maison réglé depuis la page web: " + wifiSsid;
  else if (wifiSsid.length())
    texte = "Réglage WiFi de la page effacé: retour au réseau de secrets.h (" + wifiSsid + ")";
  else
    texte = "Réglage WiFi de la page effacé: point d'accès permanent";
  evenement(texte);
  if (wifiSsid.length() == 0)
    return texte;
  return "Connexion à " + wifiSsid + " en cours. En cas d'échec, le point d'accès de secours rouvrira dans 1 minute.";
}

void appliqueWifi()
{
  changementWifi = false;
  WiFi.disconnect();
  debutSansWifi = millis();
  dernierEssaiWifi = millis();
  if (wifiSsid.length() == 0)
  {
    if (!apActif)
      demarreAP();
    return;
  }
  if (!apActif)
  {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
  }
  // Point d'accès ouvert: il reste en place pendant l'essai, et se ferme dès la connexion réussie
  WiFi.begin(wifiSsid.c_str(), wifiMdp.c_str());
}

// ------------------------------------------------------------------
// Liste des réseaux WiFi visibles (recherche en tâche de fond: la page
// interroge jusqu'à obtenir la liste)
// ------------------------------------------------------------------
String listeReseaux()
{
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED)
    WiFi.scanNetworks(true);
  if (n < 0)
    return "{\"enCours\":true}";
  String r = "{\"enCours\":false,\"reseaux\":[";
  int nb = 0;
  for (int i = 0; i < n; i++)
  {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    bool doublon = false;                        // Même réseau vu sur plusieurs bornes: on garde la première
    for (int j = 0; j < i; j++)
      if (WiFi.SSID(j) == s) { doublon = true; break; }
    if (doublon) continue;
    if (nb++) r += ',';
    r += "{\"ssid\":\"" + jsonTexte(s) + "\",\"rssi\":" + String(WiFi.RSSI(i)) +
         ",\"protege\":" + (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true") + "}";
  }
  r += "]}";
  WiFi.scanDelete();                             // La prochaine demande relancera une recherche
  return r;
}

// -------------------------------------------------------------
// Rappel du client NTP (appelé dans une autre tâche: on se
// contente de lever un flag, le traitement est fait dans loop())
// -------------------------------------------------------------
void rappelHeureNtp(struct timeval *tv)
{
  heureNtpRecue = true;
}

// ----------------------------------------------
// Recalage du DS3231 sur l'heure reçue par NTP
// ----------------------------------------------
void recaleHorloge()
{
  struct tm h;
  if (!getLocalTime(&h, 0))
    return;
  DateTime ntp(h.tm_year + 1900, h.tm_mon + 1, h.tm_mday, h.tm_hour, h.tm_min, h.tm_sec);
  long ecart = (long)(ntp.unixtime() - t.unixtime());
  rtc.adjust(ntp);
  derniereSynchro = texteDate(ntp) + " (NTP)";
  if (!horlogeValide || labs(ecart) > 2)
    evenement("Heure reçue par Internet, écart corrigé: " + String(ecart) + " s");
  else
    trace("Heure NTP reçue, écart: " + String(ecart) + " s");
}

// --------------------------------------------------------------
// Mise à l'heure depuis la page web (heure de l'appareil qui
// affiche la page, en secondes UTC), pour une installation sans
// Internet. Le DS3231 est en UTC: aucune conversion.
// --------------------------------------------------------------
String regleHeure(const String &secondesUtc)
{
  DateTime utc((uint32_t)strtoul(secondesUtc.c_str(), NULL, 10));
  if (!dateValide(utc))
    return "";
  rtc.adjust(utc);
  derniereSynchro = texteDate(utc) + " (page web)";
  evenement("Heure réglée depuis la page web: " + texteDate(utc) + " UTC");
  return "Heure réglée: " + texteDate(utc) + " UTC";
}

// --------------------------------------------
// Mise à jour du programme par WiFi (OTA)
// --------------------------------------------
void demarreOTA()
{
  ArduinoOTA.setHostname(NOM_RESEAU);
  ArduinoOTA.setPassword(OTA_MOT_DE_PASSE);
  ArduinoOTA.onStart([]() {
    // Sécurité: on arrête les moteurs avant d'écrire le nouveau programme
    moteurAzimutStop();
    moteurElevationStop();
    evenement(F("Mise à jour du programme par WiFi"));
  });
  ArduinoOTA.onProgress([](unsigned int fait, unsigned int total) {
    esp_task_wdt_reset();      // Le transfert se fait dans ArduinoOTA.handle(): on évite le redémarrage par le watchdog
  });
  ArduinoOTA.onError([](ota_error_t erreur) {
    evenement("Echec de la mise à jour par WiFi, erreur " + String(erreur));
  });
  ArduinoOTA.begin();
}

// --------------------------------------------------------------------
// Page web de supervision.
// Mot de passe renseigné: toute la page est protégée.
// Mot de passe vide: page consultable, mais commandes refusées.
// --------------------------------------------------------------------
bool authentifie()
{
  if (strlen(WEB_MOT_DE_PASSE) == 0)
    return true;
  if (serveur.authenticate(WEB_UTILISATEUR, WEB_MOT_DE_PASSE))
    return true;
  serveur.requestAuthentication();
  return false;
}

bool commandesAutorisees()
{
  if (!authentifie())
    return false;
  if (strlen(WEB_MOT_DE_PASSE) == 0)
  {
    serveur.send(403, "text/plain; charset=utf-8", "Commandes désactivées: renseigner WEB_MOT_DE_PASSE dans secrets.h");
    return false;
  }
  return true;
}

void demarrePageWeb()
{
  serveur.on("/", HTTP_GET, []() {
    if (!authentifie()) return;
    serveur.send(200, "text/html; charset=utf-8", PAGE_HTML);
  });
  serveur.on("/etat", HTTP_GET, []() {
    if (!authentifie()) return;
    serveur.send(200, "application/json; charset=utf-8", etatJson());
  });
  serveur.on("/journal", HTTP_GET, []() {
    if (!authentifie()) return;
    serveur.send(200, "text/plain; charset=utf-8", texteJournal());
  });
  serveur.on("/commande", HTTP_POST, []() {
    if (!commandesAutorisees()) return;
    String c = serveur.arg("c");
    c.toUpperCase();
    String reponse = executeCommande(c);
    if (reponse.length())
      serveur.send(200, "text/plain; charset=utf-8", reponse);
    else
      serveur.send(400, "text/plain; charset=utf-8", "Commande inconnue");
  });
  serveur.on("/heure", HTTP_POST, []() {
    if (!commandesAutorisees()) return;
    String reponse = regleHeure(serveur.arg("utc"));
    if (reponse.length())
      serveur.send(200, "text/plain; charset=utf-8", reponse);
    else
      serveur.send(400, "text/plain; charset=utf-8", "Heure refusée");
  });
  serveur.on("/reseaux", HTTP_GET, []() {
    if (!commandesAutorisees()) return;
    serveur.send(200, "application/json; charset=utf-8", listeReseaux());
  });
  serveur.on("/wifi", HTTP_POST, []() {
    if (!commandesAutorisees()) return;
    String reponse = regleWifi(serveur.arg("ssid"), serveur.arg("mdp"));
    if (reponse.length())
      serveur.send(200, "text/plain; charset=utf-8", reponse);
    else
      serveur.send(400, "text/plain; charset=utf-8", "Refusé: nom de réseau de 32 caractères maximum, mot de passe vide ou de 8 à 63 caractères");
  });
  serveur.onNotFound([]() {
    serveur.send(404, "text/plain", "Introuvable");
  });
  serveur.begin();
}

// -----------------------------------------------
// Etat du système au format JSON pour la page web
// -----------------------------------------------
const char *texteMoteur(byte m)
{
  if (m == MOTEUR_PLUS) return "+";
  if (m == MOTEUR_MOINS) return "-";
  return "STOP";
}

// Echappement minimal d'un texte placé entre guillemets dans le JSON
String jsonTexte(const String &s)
{
  String r;
  for (unsigned int i = 0; i < s.length(); i++)
  {
    char c = s[i];
    if (c == '"' || c == '\\') r += '\\';
    if ((unsigned char)c >= 0x20) r += c;
  }
  return r;
}

String etatJson()
{
  String alarmes = "";
  if (!horlogeValide) alarmes += F("Heure non réglée ou horloge illisible: suivi arrêté. ");
  if (defautAzimut) alarmes += F("Azimut arrêté: pas d'impulsion du codeur. ");
  if (defautElevation) alarmes += F("Élévation arrêtée: pas d'impulsion du codeur. ");
  alarmes.trim();

  String wifi;
  if (wifiConnecte)
    wifi = WiFi.SSID() + ", " + String(WiFi.RSSI()) + " dBm, " + WiFi.localIP().toString();
  else if (apActif)
    wifi = "Point d'accès de secours (" + WiFi.softAPIP().toString() + ")";
  else
    wifi = "Connexion en cours";

  const char *texteEtat = arretManuel ? "Arrêt des moteurs" : (delaiSecurite > 0 ? "Sécurité vent" : (etat != ETAT_NORMAL ? "Initialisation" : "Suivi du soleil"));
  char json[256];
  snprintf(json, sizeof(json),
    "{\"heureValide\":%s,\"date\":\"%02d/%02d/%04d\",\"heure\":\"%02d:%02d:%02d\","
    "\"azimut\":%d,\"consigneAzimut\":%d,\"moteurAzimut\":\"%s\","
    "\"elevation\":%d,\"consigneElevation\":%d,\"moteurElevation\":\"%s\",",
    horlogeValide ? "true" : "false", t.day(), t.month(), t.year(), t.hour(), t.minute(), t.second(),
    (int)codeurAzimut.position, consigneAzimut, texteMoteur(moteurAzimut),
    (int)codeurElevation.position, consigneElevation, texteMoteur(moteurElevation));
  String r = json;
  snprintf(json, sizeof(json),
    "\"vent\":%u,\"seuilVent\":%d,\"securite\":%lu,\"etat\":\"%s\",\"uptime\":%lu,\"commandes\":%s,",
    nbImpulsionsAnemometreAff, SEUIL_SECURITE, delaiSecurite, texteEtat, millis() / 1000,
    strlen(WEB_MOT_DE_PASSE) ? "true" : "false");
  r += json;
  r += "\"arret\":" + String(arretManuel ? "true" : "false") + ",";
  r += "\"wifi\":\"" + jsonTexte(wifi) + "\",\"reseau\":\"" + jsonTexte(wifiSsid) + "\",\"reseauPage\":" + (wifiDepuisPage ? "true" : "false") + ",\"synchro\":\"" + jsonTexte(derniereSynchro) + "\",\"alarmes\":\"" + jsonTexte(alarmes) + "\"}";
  return r;
}


// ------------------------------------------------------------
// Utilitaires
// ------------------------------------------------------------

// ------------------------
// Activation du watchdog
// ------------------------
void demarreWatchdog()
{
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t config = { .timeout_ms = DELAI_WATCHDOG, .idle_core_mask = 0, .trigger_panic = true };
  if (esp_task_wdt_init(&config) == ESP_ERR_INVALID_STATE)   // Déjà démarré par le système: on le reconfigure
    esp_task_wdt_reconfigure(&config);
#else
  esp_task_wdt_init(DELAI_WATCHDOG / 1000, true);
#endif
  esp_task_wdt_add(NULL);       // Surveillance de la tâche loop()
}

// -------------------------------------------------------------
// LED d'état D6 (sur la carte): alarme ou arrêt des moteurs = clignotement rapide, WiFi
// connecté = fixe, point d'accès = clignotement lent, sinon éteinte
// -------------------------------------------------------------
void gereLedEtat()
{
  bool allumee;
  if (!horlogeValide || defautAzimut || defautElevation || arretManuel)
    allumee = (millis() / 150) % 2;
  else if (wifiConnecte)
    allumee = true;
  else if (apActif)
    allumee = (millis() / 1000) % 2;
  else
    allumee = false;
  digitalWrite(OUT_LED_ETAT, allumee ? LED_ON : LED_OFF);
}

// ----------------------------------------------------------------
// Mise en sécurité vent à reprendre au démarrage: seulement après un
// redémarrage logiciel (bouton de la page, watchdog, plantage), et si
// la mémoire RTC a bien été écrite par le programme depuis la mise
// sous tension (sinon son contenu est quelconque)
// ----------------------------------------------------------------
unsigned long securiteConservee()
{
  esp_reset_reason_t cause = esp_reset_reason();
  bool logiciel = (cause == ESP_RST_SW) || (cause == ESP_RST_PANIC) || (cause == ESP_RST_INT_WDT)
                  || (cause == ESP_RST_TASK_WDT) || (cause == ESP_RST_WDT);
  bool valide = logiciel && (cleSecuriteRtc == CLE_SECURITE_RTC) && (delaiSecurite <= DELAI_SECURITE_INI);
  cleSecuriteRtc = CLE_SECURITE_RTC;
  return valide ? delaiSecurite : 0;
}

// --------------------------------
// Cause du dernier redémarrage
// --------------------------------
const char *causeRedemarrage()
{
  switch (esp_reset_reason())
  {
    case ESP_RST_POWERON:  return "mise sous tension";
    case ESP_RST_EXT:      return "bouton reset";
    case ESP_RST_SW:       return "redémarrage logiciel";
    case ESP_RST_PANIC:    return "erreur du programme";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_BROWNOUT: return "baisse de tension";
    default:               return "cause inconnue";
  }
}

// --------------------------------------------------------------
// Mise en forme d'un nombre entier en chaine de longueur définie
// --------------------------------------------------------------
String nbEnChaine(unsigned int nb, byte ent, byte dec)
{
  String retour = String(nb, DEC);
  while (retour.length() < ent+dec)
    retour = "0" + retour;
  if (dec > 0)
   retour = retour.substring(0, ent) + "." + retour.substring(ent, ent+dec);
  return retour;
}

String texteDate(const DateTime &d)
{
  return nbEnChaine(d.day(), 2,0) + "/" + nbEnChaine(d.month(), 2,0) + "/" + nbEnChaine(d.year(), 4,0) + " "
       + nbEnChaine(d.hour(), 2,0) + ":" + nbEnChaine(d.minute(), 2,0) + ":" + nbEnChaine(d.second(),2,0);
}

// Horodatage des traces: date et heure si l'horloge est fiable, sinon temps depuis le démarrage
String horodatage()
{
  if (horlogeValide)
    return texteDate(t);
  return "démarrage + " + String(millis() / 1000) + " s";
}

// -------------------------------------------
// Trace détaillée sur le port série seulement
// -------------------------------------------
void trace(const String &s)
{
  Serial.println(horodatage() + "  " + s);
}

// --------------------------------------------------------
// Evénement: port série + journal affiché sur la page web
// --------------------------------------------------------
void evenement(const String &s)
{
  String ligne = horodatage() + "  " + s;
  Serial.println(ligne);
  strlcpy(journal[indexJournal], ligne.c_str(), LONGUEUR_EVENEMENT);
  indexJournal = (indexJournal + 1) % TAILLE_JOURNAL;
  if (nbJournal < TAILLE_JOURNAL)
    nbJournal++;
}

// Journal du plus récent au plus ancien
String texteJournal()
{
  String r;
  r.reserve(nbJournal * 60);
  for (byte i = 1; i <= nbJournal; i++)
  {
    r += journal[(indexJournal + TAILLE_JOURNAL - i) % TAILLE_JOURNAL];
    r += '\n';
  }
  return r;
}
