// ************************************************************************
// Page web de supervision (seule interface du système)
//
// La page est servie sur "/" ; elle interroge "/etat" toutes les 2 secondes
// (réponse JSON) et "/journal" toutes les 10 secondes (texte), envoie les
// commandes en POST sur "/commande", la mise à l'heure sur "/heure" et le
// réglage du WiFi de la maison sur "/wifi" ("/reseaux" liste les réseaux).
// ************************************************************************

#pragma once

const char PAGE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Panneau solaire</title>
<style>
  :root { --fond:#f4f5f7; --carte:#fff; --texte:#1d2330; --discret:#6b7280; --accent:#d97706; --ok:#15803d; --alerte:#b91c1c; --attention:#b45309; }
  @media (prefers-color-scheme: dark) {
    :root { --fond:#111318; --carte:#1b1e25; --texte:#e7e9ee; --discret:#9aa1ad; --accent:#f59e0b; --ok:#4ade80; --alerte:#f87171; --attention:#fbbf24; }
  }
  * { box-sizing:border-box; }
  [hidden] { display:none !important; }
  body { margin:0; font-family:system-ui,-apple-system,"Segoe UI",sans-serif; background:var(--fond); color:var(--texte); }
  header { padding:16px 20px; display:flex; justify-content:space-between; align-items:baseline; flex-wrap:wrap; gap:8px; }
  h1 { font-size:1.25rem; margin:0; }
  #horloge { font-variant-numeric:tabular-nums; color:var(--discret); }
  main { display:grid; grid-template-columns:repeat(auto-fit,minmax(260px,1fr)); gap:14px; padding:0 20px 20px; }
  section { background:var(--carte); border-radius:10px; padding:16px; box-shadow:0 1px 2px rgba(0,0,0,.08); }
  section.large { grid-column:1 / -1; }
  h2 { font-size:.8rem; text-transform:uppercase; letter-spacing:.05em; color:var(--discret); margin:0 0 10px; }
  .ligne { display:flex; justify-content:space-between; gap:12px; padding:4px 0; font-variant-numeric:tabular-nums; }
  .ligne span:last-child { text-align:right; }
  .grand { font-size:1.6rem; font-weight:600; }
  .discret { color:var(--discret); }
  .bandeau { display:none; margin:0 20px 14px; padding:12px 16px; border-radius:10px; color:#fff; font-weight:600; }
  #bandeauAlarme { background:var(--alerte); }
  #bandeauSecu { background:var(--attention); }
  #bandeauArret { background:var(--alerte); }
  button.arret { background:var(--alerte); border-color:var(--alerte); color:#fff; font-weight:600; }
  button.arret:hover:not(:disabled) { border-color:var(--texte); color:#fff; }
  button { font:inherit; display:block; width:100%; padding:10px 14px; margin:8px 0 0; border-radius:8px; border:1px solid var(--discret); background:transparent; color:var(--texte); cursor:pointer; }
  button:hover:not(:disabled) { border-color:var(--accent); color:var(--accent); }
  button:disabled { opacity:.45; cursor:not-allowed; }
  #message { min-height:1.2em; color:var(--discret); font-size:.9rem; margin-top:6px; }
  label { display:block; font-size:.85rem; color:var(--discret); margin:8px 0 4px; }
  input { font:inherit; width:100%; padding:9px 10px; border-radius:8px; border:1px solid var(--discret); background:transparent; color:var(--texte); }
  select { font:inherit; width:100%; padding:9px 10px; border-radius:8px; border:1px solid var(--discret); background:var(--carte); color:var(--texte); }
  input:disabled, select:disabled { opacity:.45; }
  .options { display:flex; align-items:center; gap:6px; font-size:.85rem; color:var(--discret); margin-top:6px; }
  .options input { width:auto; }
  #journal { margin:0; max-height:320px; overflow:auto; font:.85rem/1.5 ui-monospace,SFMono-Regular,Consolas,monospace; white-space:pre-wrap; }
</style>
</head>
<body>
<header>
  <h1>Panneau solaire</h1>
  <span id="horloge">--/--/---- --:--:--</span>
</header>
<div class="bandeau" id="bandeauArret">Arrêt des moteurs actif : aucun mouvement, même en cas de vent, jusqu'à « Lever l'arrêt »</div>
<div class="bandeau" id="bandeauAlarme"></div>
<div class="bandeau" id="bandeauSecu">Mise en sécurité vent : <span id="secu"></span></div>
<main>
  <section>
    <h2>Azimut</h2>
    <div class="ligne"><span>Position</span><span class="grand" id="va">--</span></div>
    <div class="ligne"><span class="discret">Consigne</span><span id="ca">--</span></div>
    <div class="ligne"><span class="discret">Moteur</span><span id="ma">--</span></div>
  </section>
  <section>
    <h2>Élévation</h2>
    <div class="ligne"><span>Position</span><span class="grand" id="ve">--</span></div>
    <div class="ligne"><span class="discret">Consigne</span><span id="ce">--</span></div>
    <div class="ligne"><span class="discret">Moteur</span><span id="me">--</span></div>
  </section>
  <section>
    <h2>Vent</h2>
    <div class="ligne"><span>Impulsions / s</span><span class="grand" id="vent">--</span></div>
    <div class="ligne"><span class="discret">Seuil de sécurité</span><span id="seuil">--</span></div>
  </section>
  <section>
    <h2>Système</h2>
    <div class="ligne"><span class="discret">État</span><span id="etat">--</span></div>
    <div class="ligne"><span class="discret">WiFi</span><span id="wifi">--</span></div>
    <div class="ligne"><span class="discret">Dernière mise à l'heure</span><span id="synchro">--</span></div>
    <div class="ligne"><span class="discret">En marche depuis</span><span id="uptime">--</span></div>
  </section>
  <section>
    <h2>Commandes</h2>
    <button class="cmd arret" id="btnArret" onclick="commande('ARRET')">Arrêt des moteurs</button>
    <button class="cmd" id="btnFinArret" hidden onclick="leveArret()">Lever l'arrêt</button>
    <button class="cmd" onclick="commande('INIT')">Réinitialiser la position</button>
    <button class="cmd" onclick="commande('SECU')">Mettre en sécurité</button>
    <button class="cmd" onclick="commande('FINSECU')">Lever la sécurité</button>
    <button class="cmd" onclick="commande('NTP')">Mettre à l'heure Internet</button>
    <button class="cmd" onclick="regleHeure()">Mettre à l'heure appareil</button>
    <button class="cmd" onclick="redemarre()">Redémarrer le système</button>
    <div id="message"></div>
  </section>
  <section>
    <h2>WiFi de la maison</h2>
    <div class="ligne"><span class="discret">Réseau enregistré</span><span id="reseau">--</span></div>
    <label for="listeReseaux" id="labelListe" hidden>Réseaux trouvés</label>
    <select class="cmd" id="listeReseaux" hidden onchange="if (this.value) $('ssid').value = this.value"></select>
    <label for="ssid">Nom du réseau</label>
    <input class="cmd" id="ssid" maxlength="32" autocomplete="off" autocapitalize="off" spellcheck="false">
    <label for="mdp">Mot de passe</label>
    <input class="cmd" id="mdp" type="password" maxlength="63" autocomplete="new-password">
    <div class="options"><input type="checkbox" id="voir" onchange="$('mdp').type = this.checked ? 'text' : 'password'"><label for="voir" style="margin:0">Afficher le mot de passe</label></div>
    <button class="cmd" id="btnRecherche" onclick="rechercheReseaux()">Rechercher les réseaux</button>
    <button class="cmd" onclick="enregistreWifi()">Enregistrer et se connecter</button>
    <button class="cmd" id="btnOublier" onclick="oublieWifi()">Revenir à secrets.h</button>
    <div id="messageWifi" class="discret" style="font-size:.9rem;margin-top:6px;min-height:1.2em"></div>
  </section>
  <section class="large">
    <h2>Journal (heures UTC)</h2>
    <pre id="journal">…</pre>
  </section>
</main>
<script>
const $ = id => document.getElementById(id);
const deg = v => (v / 10).toFixed(1) + " °";
const sens = m => m === "+" ? "▶ plus" : (m === "-" ? "◀ moins" : "arrêt");

function duree(s) {
  const j = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  return (j ? j + " j " : "") + h + " h " + String(m).padStart(2, "0") + " min";
}
async function rafraichir() {
  try {
    const r = await fetch("/etat", { cache: "no-store" });
    const e = await r.json();
    $("horloge").textContent = e.heureValide ? e.date + " " + e.heure + " UTC" : "heure non réglée";
    $("va").textContent = deg(e.azimut);
    $("ca").textContent = deg(e.consigneAzimut);
    $("ma").textContent = sens(e.moteurAzimut);
    $("ve").textContent = deg(e.elevation);
    $("ce").textContent = deg(e.consigneElevation);
    $("me").textContent = sens(e.moteurElevation);
    $("vent").textContent = e.vent;
    $("seuil").textContent = e.seuilVent;
    $("etat").textContent = e.etat;
    $("wifi").textContent = e.wifi;
    $("reseau").textContent = e.reseau ? e.reseau + (e.reseauPage ? " (page web)" : " (secrets.h)") : "aucun";
    $("btnOublier").hidden = !e.reseauPage;
    $("synchro").textContent = e.synchro || "jamais";
    $("uptime").textContent = duree(e.uptime);
    $("bandeauAlarme").style.display = e.alarmes ? "block" : "none";
    $("bandeauAlarme").textContent = e.alarmes;
    $("bandeauArret").style.display = e.arret ? "block" : "none";
    $("btnArret").hidden = e.arret;
    $("btnFinArret").hidden = !e.arret;
    $("bandeauSecu").style.display = e.securite > 0 ? "block" : "none";
    $("secu").textContent = duree(e.securite).replace(/^0 h /, "") + " restantes";
    document.querySelectorAll(".cmd").forEach(b => b.disabled = !e.commandes);
    if (!e.commandes) $("message").textContent = "Commandes désactivées : renseigner WEB_MOT_DE_PASSE dans secrets.h";
  } catch (err) {
    $("horloge").textContent = "connexion perdue";
  }
}
async function rafraichirJournal() {
  try {
    const r = await fetch("/journal", { cache: "no-store" });
    $("journal").textContent = (await r.text()) || "(vide)";
  } catch (err) { }
}
async function envoyer(url, donnees, zone = "message") {
  $(zone).textContent = "Envoi…";
  try {
    const r = await fetch(url, { method: "POST", body: new URLSearchParams(donnees) });
    $(zone).textContent = await r.text();
  } catch (err) {
    $(zone).textContent = "Échec de l'envoi";
  }
  rafraichir();
  rafraichirJournal();
}
function commande(c) { envoyer("/commande", { c }); }
function leveArret() {
  if (confirm("Lever l'arrêt des moteurs ?\n\nLe panneau reprendra aussitôt ses mouvements (suivi, initialisation ou mise en sécurité vent)."))
    commande("FINARRET");
}
function regleHeure() {
  const utc = Math.floor(Date.now() / 1000);
  const affiche = new Date(utc * 1000).toISOString().slice(0, 19).replace("T", " ");
  if (confirm("Régler l'horloge du panneau sur " + affiche + " UTC ?"))
    envoyer("/heure", { utc });
}
function redemarre() {
  if (confirm("Redémarrer le système ?\n\nLes moteurs s'arrêtent, puis le panneau refait son initialisation (retour en butée, environ 2 min). Le journal est effacé. Un arrêt des moteurs ou une mise en sécurité vent en cours restent actifs.\n\nLa page se reconnecte d'elle-même. Sur le point d'accès de secours, il peut mettre jusqu'à 1 min à rouvrir."))
    commande("REDEMARRER");
}
async function rechercheReseaux() {
  $("btnRecherche").disabled = true;
  $("messageWifi").textContent = "Recherche des réseaux…";
  try {
    for (let essai = 0; essai < 20; essai++) {
      const r = await fetch("/reseaux", { cache: "no-store" });
      if (!r.ok) { $("messageWifi").textContent = await r.text(); break; }
      const l = await r.json();
      if (!l.enCours) {
        const liste = $("listeReseaux");
        liste.replaceChildren(new Option("— choisir un réseau —", ""));
        l.reseaux.sort((a, b) => b.rssi - a.rssi).forEach(x => {
          liste.appendChild(new Option(x.ssid + " — " + x.rssi + " dBm" + (x.protege ? "" : ", ouvert"), x.ssid));
        });
        liste.hidden = $("labelListe").hidden = l.reseaux.length === 0;
        $("messageWifi").textContent = l.reseaux.length + " réseau(x) trouvé(s)" + (l.reseaux.length ? " : choisir dans « Réseaux trouvés »" : "");
        break;
      }
      await new Promise(f => setTimeout(f, 1000));
    }
  } catch (err) {
    $("messageWifi").textContent = "Échec de la recherche";
  }
  $("btnRecherche").disabled = false;
}
function enregistreWifi() {
  const ssid = $("ssid").value, mdp = $("mdp").value;
  if (!ssid) { $("messageWifi").textContent = "Indiquer le nom du réseau"; return; }
  if (mdp && mdp.length < 8) { $("messageWifi").textContent = "Mot de passe WiFi : 8 caractères minimum (ou vide pour un réseau ouvert)"; return; }
  if (confirm("Connecter le panneau au réseau « " + ssid + " » ?\n\nSi vous êtes sur le point d'accès de secours, il se fermera dès la connexion réussie : la page sera alors sur http://panneau-solaire.local (ou l'adresse donnée par votre box)."))
    envoyer("/wifi", { ssid, mdp }, "messageWifi").then(() => $("mdp").value = "");
}
function oublieWifi() {
  if (confirm("Effacer le réseau réglé depuis la page et revenir à celui de secrets.h ?"))
    envoyer("/wifi", { ssid: "", mdp: "" }, "messageWifi");
}
rafraichir();
rafraichirJournal();
setInterval(rafraichir, 2000);
setInterval(rafraichirJournal, 10000);
</script>
</body>
</html>
)rawliteral";
