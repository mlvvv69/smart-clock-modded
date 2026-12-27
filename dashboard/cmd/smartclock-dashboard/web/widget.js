// Widget NAS + Smart Clock, pour l'app Scriptable (iPhone).
//
// Grand widget : le NAS et l'horloge. Widget moyen : les sites. L'un sous l'autre, ils
// remplissent une page de l'écran d'accueil.
//
// Le tableau de bord remplit ces deux lignes (Réglages, Widget iPhone). Vides, le widget
// montre des données d'exemple.
const ADRESSES = [];
const CLE = "";

// ---- mesures ----------------------------------------------------------------------------------

// Par hauteur d'écran : taille des widgets et leur place sur la page, en points. Le fond de
// verre est découpé dans le fond d'écran à ces places-là.
const IPHONES = {
  852: { l: 338, moyen: 158, grand: 354, x: 27.33, haut: 90, bas: 482 },
  844: { l: 338, moyen: 158, grand: 354, x: 26, haut: 77, bas: 469 },
  932: { l: 364, moyen: 170, grand: 382, x: 33, haut: 94, bas: 518 },
  926: { l: 364, moyen: 170, grand: 382, x: 32, haut: 82, bas: 506 },
};
const ecran = Device.screenSize();
const HAUTEUR = Math.max(ecran.width, ecran.height);
const TEL = IPHONES[Math.round(HAUTEUR)] || IPHONES[852];
const MARGE = 5, ECART = 8, RAYON = 25;

// Les tuiles de chaque widget : { x, y, l, h }
function tuiles(sorte) {
  const L = TEL.l - 2 * MARGE;
  if (sorte === "grand") {
    const H = TEL.grand - 2 * MARGE, bas = 60, milieu = 118, haut = H - bas - milieu - 2 * ECART;
    const demi = (L - ECART) / 2, y2 = MARGE + haut + ECART, y3 = y2 + milieu + ECART;
    return [
      { x: MARGE, y: MARGE, l: L, h: haut },
      { x: MARGE, y: y2, l: demi, h: milieu },
      { x: MARGE + demi + ECART, y: y2, l: demi, h: milieu },
      { x: MARGE, y: y3, l: L, h: bas },
    ];
  }
  const H = TEL.moyen - 2 * MARGE, demi = (L - ECART) / 2, ligne = (H - ECART) / 2;
  if (sorte === "sites1") return [{ x: MARGE, y: MARGE, l: L, h: H }];
  if (sorte === "sites2") return [0, 1].map((i) => ({ x: MARGE + i * (demi + ECART), y: MARGE, l: demi, h: H }));
  return [0, 1, 2, 3].map((i) => ({
    x: MARGE + (i % 2) * (demi + ECART), y: MARGE + Math.floor(i / 2) * (ligne + ECART), l: demi, h: ligne,
  }));
}
const SORTES = ["grand", "sites1", "sites2", "sites4"];

// ---- fichiers gardés sur l'iPhone -------------------------------------------------------------

const fm = FileManager.local();
const DOSSIER = fm.joinPath(fm.documentsDirectory(), "widget-nas");
if (!fm.fileExists(DOSSIER)) fm.createDirectory(DOSSIER, true);
const fichier = (nom) => fm.joinPath(DOSSIER, nom);
function lire(nom) {
  try { return fm.fileExists(fichier(nom)) ? JSON.parse(fm.readString(fichier(nom))) : null; }
  catch (e) { return null; }
}

// ---- les infos --------------------------------------------------------------------------------

function exemple() {
  const heures = (trous) => Array.from({ length: 24 }, (_, i) => (trous.includes(i) ? 2 : 1));
  return {
    at: Date.now() / 1000,
    nas: { disk_total: 4e12, disk_free: 1.52e12, mem_total: 16e9, mem_used: 6.6e9, cpu: 7, temp: 38, uptime_s: 1064000 },
    clock: {
      name: "Chambre", online: true, alarm_next: "Sat 07:15", alarm_state: "", alarms_on: 2, brightness: "auto", backlight: 140,
      volume: 40, temp_c: 41, wifi_signal: -54, update: "", media: { state: "playing", title: "Titre du morceau", artist: "Artiste" },
    },
    sites: [
      { name: "Mon site", port: 8100, up: true, ms: 42, hours: heures([]) },
      { name: "Mon bot", port: 8791, up: true, ms: 18, hours: heures([9, 10]) },
    ],
  };
}

// { infos, base, perime } : la première adresse qui répond (la maison, puis Tailscale), sinon
// les dernières infos connues
async function charger() {
  if (!CLE || !ADRESSES.length) return { infos: exemple(), base: null, perime: false };
  // plusieurs horloges : écris le nom de la tienne dans « Parameter », en modifiant le widget
  const nom = args.widgetParameter ? "?clock=" + encodeURIComponent(args.widgetParameter) : "";
  for (const base of ADRESSES) {
    try {
      const r = new Request(base + "/api/widget" + nom);
      if (base.startsWith("http:")) r.allowInsecureRequest = true;   // le réseau de la maison
      r.headers = { Authorization: "Bearer " + CLE };
      r.timeoutInterval = 6;
      const infos = await r.loadJSON();
      if (r.response.statusCode !== 200) continue;
      fm.writeString(fichier("infos.json"), JSON.stringify(infos));
      return { infos, base, perime: false };
    } catch (e) { /* pas joignable par là : l'adresse suivante */ }
  }
  return { infos: lire("infos.json"), base: ADRESSES[0], perime: true };
}

// ---- écrire -----------------------------------------------------------------------------------

const JOURS = { Mon: "lundi", Tue: "mardi", Wed: "mercredi", Thu: "jeudi", Fri: "vendredi", Sat: "samedi", Sun: "dimanche" };
const ORDRE = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
function jourReveil(j, heure) {
  const d = new Date(), [h, m] = heure.split(":").map(Number);
  const passe = h * 60 + m <= d.getHours() * 60 + d.getMinutes();
  if (ORDRE[d.getDay()] === j && !passe) return "Aujourd'hui";
  if (ORDRE[(d.getDay() + 1) % 7] === j) return "Demain";
  const nom = JOURS[j] || j;
  return nom[0].toUpperCase() + nom.slice(1);
}
const virgule = (n, d) => n.toFixed(d).replace(".", ",").replace(/,0$/, "");
const octets = (n) => (n >= 1e12 ? virgule(n / 1e12, 1) + " To" : Math.round(n / 1e9) + " Go");
const duree = (s) => (s < 3600 ? Math.round(s / 60) + " min" : s < 86400 ? Math.floor(s / 3600) + " h" : Math.floor(s / 86400) + " j");
const heure = (s) => { const d = new Date(s * 1000), z = (n) => String(n).padStart(2, "0"); return z(d.getHours()) + ":" + z(d.getMinutes()); };

// ---- dessiner ---------------------------------------------------------------------------------

const THEME = (lire("theme.json") || {}).clair
  ? { encre: new Color("#101418"), doux: new Color("#101418", 0.62), rail: new Color("#101418", 0.14), plein: new Color("#101418", 0.85), ombre: null }
  : { encre: Color.white(), doux: new Color("#ffffff", 0.72), rail: new Color("#ffffff", 0.2), plein: new Color("#ffffff", 0.94), ombre: new Color("#000000", 0.28) };
const VERT = new Color("#34d977"), ORANGE = new Color("#ffb340"), ROUGE = new Color("#ff5a52");
const BLEU = new Color("#5ac8fa"), VIOLET = new Color("#c79bff");
const niveau = (pct, couleur) => (pct >= 90 ? ROUGE : pct >= 75 ? ORANGE : couleur);

function texte(p, s, taille, o = {}) {
  const t = p.addText(String(s));
  t.font = (o.police || Font.mediumSystemFont)(taille);
  t.textColor = o.couleur || THEME.encre;
  t.lineLimit = 1;
  t.minimumScaleFactor = o.mini || 0.7;
  if (THEME.ombre) { t.shadowColor = THEME.ombre; t.shadowRadius = 2; t.shadowOffset = new Point(0, 0.5); }
  return t;
}
function icone(p, nom, taille, couleur) {
  const s = SFSymbol.named(nom);
  if (!s) return;
  s.applyFont(Font.semiboldSystemFont(taille));
  const i = p.addImage(s.image);
  i.imageSize = new Size(taille + 4, taille + 4);
  i.applyFittingContentMode();
  i.tintColor = couleur || THEME.encre;
}
function image(p, img, l, h) {
  const i = p.addImage(img);
  i.imageSize = new Size(l, h);
}
function toile(l, h) {
  const c = new DrawContext();
  c.size = new Size(l, h);
  c.opaque = false;
  c.respectScreenScale = true;
  return c;
}
function capsule(c, x, y, l, h, couleur) {
  const r = Math.min(l, h) / 2, p = new Path();
  p.addRoundedRect(new Rect(x, y, l, h), r, r);
  c.addPath(p);
  c.setFillColor(couleur);
  c.fillPath();
}
function point(p, couleur) {
  const c = toile(8, 8);
  c.setFillColor(couleur);
  c.fillEllipse(new Rect(0.5, 0.5, 7, 7));
  image(p, c.getImage(), 8, 8);
}
function anneau(pct, couleur, taille) {
  const c = toile(taille, taille), e = 7, r = (taille - e) / 2, m = taille / 2;
  c.setLineWidth(e);
  c.setStrokeColor(THEME.rail);
  c.strokeEllipse(new Rect(e / 2, e / 2, 2 * r, 2 * r));
  const fin = Math.max(0.01, Math.min(1, pct / 100)) * 2 * Math.PI, pas = Math.max(2, Math.ceil(fin * 24));
  const sur = (a) => new Point(m + r * Math.sin(a), m - r * Math.cos(a));
  const p = new Path();
  p.move(sur(0));
  for (let i = 1; i <= pas; i++) p.addLine(sur((fin * i) / pas));
  c.addPath(p);
  c.setStrokeColor(couleur);
  c.strokePath();
  c.setFillColor(couleur);
  for (const a of [0, fin]) { const q = sur(a); c.fillEllipse(new Rect(q.x - e / 2, q.y - e / 2, e, e)); }
  return c.getImage();
}
function curseur(pct, l, h) {
  const c = toile(l, h);
  capsule(c, 0, 0, l, h, THEME.rail);
  capsule(c, 0, 0, Math.max(h, (l * Math.min(100, Math.max(0, pct))) / 100), h, THEME.plein);
  return c.getImage();
}
// les 24 dernières heures d'un site : une barre par heure
function barres(heures, l, h) {
  const c = toile(l, h), n = 24, trou = 2, b = (l - trou * (n - 1)) / n;
  for (let i = 0; i < n; i++) {
    const v = heures[heures.length - n + i] || 0;
    capsule(c, i * (b + trou), 0, b, h, v === 1 ? VERT : v === 2 ? ORANGE : v === 3 ? ROUGE : THEME.rail);
  }
  return c.getImage();
}

// Une pile de taille fixe : tout est posé au point près, et chaque ligne finit par un espace qui
// pousse, pour que rien ne se recentre tout seul.
function pile(p, l, h, vertical) {
  const s = p.addStack();
  s.size = new Size(l, h);
  s.setPadding(0, 0, 0, 0);
  s.spacing = 0;
  if (vertical) s.layoutVertically(); else { s.layoutHorizontally(); s.centerAlignContent(); }
  return s;
}
function tuile(p, t, lien, avecFond) {
  const s = pile(p, t.l, t.h, true);
  if (!avecFond) {
    s.cornerRadius = RAYON;
    s.borderWidth = 0.8;
    s.borderColor = new Color("#ffffff", 0.35);
    const g = new LinearGradient();
    g.colors = [new Color("#ffffff", 0.26), new Color("#ffffff", 0.1)];
    g.locations = [0, 1];
    s.backgroundGradient = g;
  }
  if (lien) s.url = lien;
  return s;
}

// ---- le grand widget : NAS et horloge ---------------------------------------------------------

function tuileNas(s, t, n, etat) {
  const L = t.l - 32;
  s.setPadding(13, 16, 11, 16);
  const tete = pile(s, L, 20);
  icone(tete, "internaldrive.fill", 13);
  tete.addSpacer(6);
  texte(tete, "NAS", 15, { police: Font.boldSystemFont });
  tete.addSpacer();
  if (n.temp > 0) {
    icone(tete, "thermometer.medium", 11, n.temp >= 75 ? ROUGE : THEME.doux);
    tete.addSpacer(1);
    texte(tete, Math.round(n.temp) + "°", 12, { couleur: THEME.doux });
    tete.addSpacer(10);
  }
  point(tete, etat.perime ? ROUGE : VERT);
  tete.addSpacer(5);
  texte(tete, etat.perime ? "Vu à " + heure(etat.infos.at) : "En ligne", 12, { couleur: THEME.doux });
  s.addSpacer();

  const D = 56, disque = 100 * (1 - n.disk_free / n.disk_total), memoire = (100 * n.mem_used) / n.mem_total;
  const rang = pile(s, L, D + 18), large = 74;
  const rond = (pct, couleur, nom) => {
    const c = pile(rang, large, D + 18, true);
    const haut = pile(c, large, D);
    haut.addSpacer();
    const a = pile(haut, D, D);
    a.backgroundImage = anneau(pct, niveau(pct, couleur), D);
    a.addSpacer();
    texte(a, Math.round(pct) + "%", 14.5, { police: Font.semiboldRoundedSystemFont });
    a.addSpacer();
    haut.addSpacer();
    c.addSpacer(3);
    const bas = pile(c, large, 15);
    bas.addSpacer();
    texte(bas, nom, 11.5);
    bas.addSpacer();
  };
  rang.addSpacer();
  rond(disque, BLEU, "Disque");
  rang.addSpacer();
  rond(memoire, VIOLET, "Mémoire");
  rang.addSpacer();
  rond(n.cpu, VERT, "Processeur");
  rang.addSpacer();
  s.addSpacer();

  const pied = pile(s, L, 15);
  texte(pied, `${octets(n.disk_free)} libres sur ${octets(n.disk_total)}`, 11.5, { couleur: THEME.doux });
  pied.addSpacer();
  texte(pied, "Allumé depuis " + duree(n.uptime_s), 11.5, { couleur: THEME.doux });
}

function tuileReveil(s, t, c) {
  const L = t.l - 28, sonne = c.alarm_state === "ringing";
  s.setPadding(12, 14, 12, 14);
  const tete = pile(s, L, 18);
  icone(tete, "alarm.fill", 12, ORANGE);
  tete.addSpacer(5);
  texte(tete, sonne ? "Ça sonne" : "Réveil", 13, { police: Font.semiboldSystemFont });
  tete.addSpacer();
  s.addSpacer();
  const [jour, h] = (c.alarm_next || "").split(" ");
  const gros = pile(s, L, 46);
  texte(gros, h || "Aucun", h ? 38 : 26, { police: Font.lightRoundedSystemFont });
  gros.addSpacer();
  const pied = pile(s, L, 16);
  texte(pied, h ? jourReveil(jour, h) : "Pas de réveil prévu", 12, { couleur: THEME.doux });
  pied.addSpacer();
  if (c.alarms_on > 1) texte(pied, c.alarms_on + " actifs", 12, { couleur: THEME.doux });
}

function tuileHorloge(s, t, c) {
  const L = t.l - 28;
  s.setPadding(12, 14, 12, 14);
  const tete = pile(s, L, 18);
  texte(tete, c.name || "Horloge", 13, { police: Font.semiboldSystemFont });
  tete.addSpacer();
  point(tete, c.online ? VERT : ROUGE);
  s.addSpacer();
  if (!c.online) {
    const gros = pile(s, L, 26);
    texte(gros, "Hors ligne", 20, { police: Font.semiboldSystemFont });
    gros.addSpacer();
    s.addSpacer(4);
    const vue = pile(s, L, 16);
    texte(vue, c.last_seen ? "Vue à " + heure(c.last_seen) : "Pas encore vue", 12, { couleur: THEME.doux });
    vue.addSpacer();
    return;
  }
  const auto = !c.brightness || c.brightness === "auto";
  const reglage = (nom, pct, mot) => {
    const r = pile(s, L, 22);
    icone(r, nom, 12);
    r.addSpacer(6);
    image(r, curseur(pct, L - 58, 9), L - 58, 9);
    r.addSpacer();
    texte(r, mot, 11, { couleur: THEME.doux });
  };
  reglage("sun.max.fill", auto ? (100 * (c.backlight || 0)) / 255 : Number(c.brightness), auto ? "Auto" : String(c.brightness));
  s.addSpacer(3);
  reglage("speaker.wave.2.fill", c.volume, String(c.volume));
  s.addSpacer();
  const pied = pile(s, L, 16);
  if (c.update) {
    icone(pied, "arrow.down.circle.fill", 11, BLEU);
    pied.addSpacer(4);
    texte(pied, "Mise à jour prête", 12);
  } else {
    icone(pied, "wifi", 10, THEME.doux);
    pied.addSpacer(4);
    texte(pied, c.wifi_signal >= -60 ? "Très bon" : c.wifi_signal >= -72 ? "Bon" : "Faible", 12, { couleur: THEME.doux });
  }
  pied.addSpacer();
  if (c.temp_c > 0) texte(pied, Math.round(c.temp_c) + "°", 12, { couleur: THEME.doux });
}

function tuileMusique(s, t, c, etat) {
  const L = t.l - 28, m = c.media || {}, joue = m.state === "playing", titre = m.title && m.state !== "stopped";
  s.setPadding(10, 14, 10, 14);
  const r = pile(s, L, t.h - 20);
  const rond = r.addStack();
  rond.size = new Size(38, 38);
  rond.cornerRadius = 19;
  rond.backgroundColor = THEME.rail;
  rond.centerAlignContent();
  rond.addSpacer();
  icone(rond, "music.note", 15);
  rond.addSpacer();
  r.addSpacer(10);
  const mots = pile(r, L - 38 - 10 - 46, 36, true);
  mots.addSpacer();
  texte(mots, titre ? m.title : "Rien en lecture", 14, { police: Font.semiboldSystemFont, mini: 0.8 });
  texte(mots, titre ? m.artist || "Smart Clock" : "Smart Clock", 12, { couleur: THEME.doux, mini: 0.8 });
  mots.addSpacer();
  r.addSpacer();
  if (titre) icone(r, joue ? "pause.fill" : "play.fill", 16);
  else texte(r, heure(etat.infos.at), 11, { couleur: THEME.doux });
}

function grand(w, etat, fond) {
  const T = tuiles("grand"), { nas, clock } = etat.infos, corps = pile(w, TEL.l - 2 * MARGE, TEL.grand - 2 * MARGE, true);
  tuileNas(tuile(corps, T[0], etat.base && etat.base.replace(/:\d+$/, ""), fond), T[0], nas, etat);
  corps.addSpacer(ECART);
  const milieu = pile(corps, TEL.l - 2 * MARGE, T[1].h), c = clock || { name: "Aucune horloge", online: false, volume: 0 };
  tuileReveil(tuile(milieu, T[1], etat.base, fond), T[1], c);
  milieu.addSpacer(ECART);
  tuileHorloge(tuile(milieu, T[2], etat.base, fond), T[2], c);
  corps.addSpacer(ECART);
  tuileMusique(tuile(corps, T[3], etat.base, fond), T[3], c, etat);
}

// ---- le widget moyen : les sites --------------------------------------------------------------

function lienSite(etat, site) {
  return etat.base ? etat.base.replace(/:\d+$/, "") + ":" + site.port : null;
}
function pastille(p, site, d) {
  const teintes = ["#5e7bff", "#ff7a59", "#22b8a6", "#c86bff", "#ff5c8a", "#3fa9f5"];
  let n = 0;
  for (const x of site.name) n = (n * 31 + x.codePointAt(0)) >>> 0;
  const s = p.addStack();
  s.size = new Size(d, d);
  s.cornerRadius = d * 0.3;
  const base = new Color(teintes[n % teintes.length]), g = new LinearGradient();
  g.colors = [base, new Color(teintes[n % teintes.length], 0.7)];
  g.locations = [0, 1];
  s.backgroundGradient = g;
  s.centerAlignContent();
  s.addSpacer();
  const t = s.addText(site.name[0].toUpperCase());
  t.font = Font.boldRoundedSystemFont(d * 0.52);
  t.textColor = Color.white();
  s.addSpacer();
}
const etatSite = (x) => (x.up ? "En ligne" : "Ne répond pas");

function siteHaut(s, t, site, etat) {
  const L = t.l - 28;
  s.setPadding(13, 14, 13, 14);
  const tete = pile(s, L, 32);
  pastille(tete, site, 32);
  tete.addSpacer();
  texte(tete, site.up ? site.ms + " ms" : "", 12, { couleur: THEME.doux });
  s.addSpacer();
  const nom = pile(s, L, 21);
  texte(nom, site.name, 16, { police: Font.boldSystemFont });
  nom.addSpacer();
  const e = pile(s, L, 17);
  point(e, etat.perime ? THEME.doux : site.up ? VERT : ROUGE);
  e.addSpacer(5);
  texte(e, etatSite(site), 12, { couleur: THEME.doux });
  e.addSpacer();
  s.addSpacer(8);
  image(s, barres(site.hours || [], L, 14), L, 14);
  s.addSpacer(3);
  const pied = pile(s, L, 11);
  texte(pied, "24 dernières heures", 9, { couleur: THEME.doux });
  pied.addSpacer();
}
function siteCourt(s, t, site, etat) {
  const L = t.l - 24, r0 = 30;
  s.setPadding(0, 12, 0, 12);
  const r = pile(s, L, t.h);
  pastille(r, site, r0);
  r.addSpacer(9);
  const mots = pile(r, L - r0 - 9, 36, true);
  mots.addSpacer();
  texte(mots, site.name, 13.5, { police: Font.semiboldSystemFont });
  const e = pile(mots, L - r0 - 9, 16);
  point(e, etat.perime ? THEME.doux : site.up ? VERT : ROUGE);
  e.addSpacer(4);
  texte(e, site.up ? "En ligne · " + site.ms + " ms" : etatSite(site), 11, { couleur: THEME.doux });
  e.addSpacer();
  mots.addSpacer();
}
const sorteSites = (n) => (n <= 1 ? "sites1" : n === 2 ? "sites2" : "sites4");

function moyen(w, etat, fond) {
  const sites = etat.infos.sites.slice(0, 4), T = tuiles(sorteSites(sites.length)), L = TEL.l - 2 * MARGE;
  const corps = pile(w, L, TEL.moyen - 2 * MARGE, true);
  if (!sites.length) {
    const s = tuile(corps, T[0], etat.base, fond);
    s.setPadding(16, 16, 16, 16);
    texte(s, "Aucun site", 16, { police: Font.boldSystemFont });
    texte(s, "Ajoute-les dans les Réglages du tableau de bord", 12, { couleur: THEME.doux });
    s.addSpacer();
    return;
  }
  for (let i = 0; i < T.length; i += 2) {
    if (i) corps.addSpacer(ECART);
    const rang = pile(corps, L, T[0].h);
    for (let j = i; j < Math.min(i + 2, T.length); j++) {
      if (j > i) rang.addSpacer(ECART);
      const s = tuile(rang, T[j], sites[j] && lienSite(etat, sites[j]), fond);
      if (sites[j]) (T.length > 2 ? siteCourt : siteHaut)(s, T[j], sites[j], etat);
      else s.addSpacer();
    }
  }
}

// ---- le verre ---------------------------------------------------------------------------------

// Tourne dans une page invisible (WebView), une seule fois, quand on règle le fond : le widget
// n'a plus qu'à poser l'image. Le bord de chaque tuile courbe ce qu'il y a derrière, comme une
// lentille ; l'intérieur est flou.
function verre(source, morceaux, ech, rayon) {
  const img = new Image();
  img.onload = () => {
    const W0 = img.width, H0 = img.height, sorties = {};
    let clarte = 0;
    for (const m of morceaux) {
      const W = Math.round(m.l * ech), H = Math.round(m.h * ech), k = W0 / (m.ecran * ech);
      const net = document.createElement("canvas");
      net.width = W; net.height = H;
      const g = net.getContext("2d", { willReadFrequently: true });
      g.drawImage(img, m.x * ech * k, m.y * ech * k, W * k, H * k, 0, 0, W, H);
      // flou : réduit, lissé, agrandi
      const w = Math.round(W / 14), h = Math.round(H / 14), petit = document.createElement("canvas");
      petit.width = w; petit.height = h;
      const pg = petit.getContext("2d", { willReadFrequently: true });
      pg.imageSmoothingQuality = "high";
      pg.drawImage(net, 0, 0, w, h);
      const d = pg.getImageData(0, 0, w, h), F = new Float32Array(w * h * 3);
      for (let i = 0; i < w * h; i++) for (let c = 0; c < 3; c++) F[i * 3 + c] = d.data[i * 4 + c];
      for (let tour = 0; tour < 2; tour++) for (const [dx, dy] of [[1, 0], [0, 1]]) {
        const G = F.slice();
        for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) for (let c = 0; c < 3; c++) {
          let s = 0;
          for (let o = -1; o <= 1; o++) {
            const X = Math.min(w - 1, Math.max(0, x + o * dx)), Y = Math.min(h - 1, Math.max(0, y + o * dy));
            s += G[(Y * w + X) * 3 + c];
          }
          F[(y * w + x) * 3 + c] = s / 3;
        }
      }
      let somme = 0;
      for (let i = 0; i < w * h; i++) somme += 0.2126 * F[i * 3] + 0.7152 * F[i * 3 + 1] + 0.0722 * F[i * 3 + 2];
      const moyenne = somme / (w * h) / 255;
      if (m.nom === "grand") clarte = moyenne;
      const clair = moyenne > 0.62;
      const flou = (x, y, c) => {
        const u = Math.min(w - 1.001, Math.max(0, x / 14 - 0.5)), v = Math.min(h - 1.001, Math.max(0, y / 14 - 0.5));
        const a = Math.floor(u), b = Math.floor(v), p = u - a, q = v - b, A = Math.min(a + 1, w - 1), B = Math.min(b + 1, h - 1);
        return (F[(b * w + a) * 3 + c] * (1 - p) + F[(b * w + A) * 3 + c] * p) * (1 - q)
          + (F[(B * w + a) * 3 + c] * (1 - p) + F[(B * w + A) * 3 + c] * p) * q;
      };
      const avant = g.getImageData(0, 0, W, H), apres = g.getImageData(0, 0, W, H), S = avant.data, D = apres.data;
      const bord = 15 * ech, portee = 30 * ech, ombre = 5 * ech; // la marge : au-delà, coupée net
      for (const t of m.tuiles) {
        const X0 = t.x * ech, Y0 = t.y * ech, tw = t.l * ech, th = t.h * ech, r = Math.min(rayon * ech, th / 2, tw / 2);
        const cx = X0 + tw / 2, cy = Y0 + th / 2;
        const x1 = Math.max(0, Math.floor(X0 - ombre)), x2 = Math.min(W, Math.ceil(X0 + tw + ombre));
        const y1 = Math.max(0, Math.floor(Y0 - ombre)), y2 = Math.min(H, Math.ceil(Y0 + th + ombre));
        for (let y = y1; y < y2; y++) for (let x = x1; x < x2; x++) {
          const px = x + 0.5 - cx, py = y + 0.5 - cy;
          const qx = Math.abs(px) - tw / 2 + r, qy = Math.abs(py) - th / 2 + r;
          const ax = Math.max(qx, 0), ay = Math.max(qy, 0), len = Math.hypot(ax, ay);
          const dist = len + Math.min(Math.max(qx, qy), 0) - r;   // négatif dedans
          const i = (y * W + x) * 4;
          if (dist >= 0.5) {
            // une ombre très douce, dehors, seulement là où il n'y a pas d'autre tuile
            const f = 1 - 0.14 * Math.pow(Math.max(0, 1 - dist / ombre), 2);
            for (let c = 0; c < 3; c++) D[i + c] = Math.min(D[i + c], S[i + c] * f);
            continue;
          }
          // la normale, vers le dehors
          let nx, ny;
          if (len > 0.001) { nx = (ax / len) * Math.sign(px); ny = (ay / len) * Math.sign(py); }
          else if (qx > qy) { nx = Math.sign(px); ny = 0; } else { nx = 0; ny = Math.sign(py); }
          const fond = -dist, e = Math.max(0, 1 - fond / bord), lentille = e * e * e * portee;
          const sx = x - nx * lentille, sy = y - ny * lentille;
          const lum = 0.5 + 0.5 * (-nx * 0.6 - ny * 0.8);         // la lumière vient d'en haut à gauche
          const trait = Math.max(0, 1 - Math.abs(fond - 0.9 * ech) / (0.9 * ech));
          const reflet = trait * (0.16 + 0.6 * Math.pow(Math.abs(2 * lum - 1), 1.5)) + e * e * e * 0.1 * lum;
          const nx1 = Math.min(W - 1, Math.max(0, Math.round(sx))), ny1 = Math.min(H - 1, Math.max(0, Math.round(sy)));
          const nette = Math.min(0.55, e * e * 0.9), j = (ny1 * W + nx1) * 4;
          const v = [0, 0, 0];
          for (let c = 0; c < 3; c++) v[c] = flou(sx, sy, c) * (1 - nette) + S[j + c] * nette;
          const gris = 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2], a = Math.min(1, 0.5 - dist);
          for (let c = 0; c < 3; c++) {
            let z = gris + (v[c] - gris) * 1.35;                  // plus vif, comme à travers du verre
            z = clair ? z * 0.6 + 255 * 0.4 : z * 0.74 + 255 * 0.075;
            z += (255 - z) * Math.min(1, reflet);
            D[i + c] = D[i + c] * (1 - a) + Math.max(0, Math.min(255, z)) * a;
          }
        }
      }
      g.putImageData(apres, 0, 0);
      sorties[m.nom] = net.toDataURL("image/jpeg", 0.93).split(",")[1];
    }
    completion({ sorties, clair: clarte > 0.62 });
  };
  img.onerror = () => completion({ erreur: "image illisible" });
  img.src = source;
}

// Un fond de secours, dessiné : des lumières douces sur un bleu nuit
function decor() {
  const c = document.createElement("canvas");
  c.width = 1179; c.height = 2556;
  const g = c.getContext("2d");
  const fond = g.createLinearGradient(0, 0, 1179, 2556);
  fond.addColorStop(0, "#1a2a6c"); fond.addColorStop(0.5, "#3b1d6e"); fond.addColorStop(1, "#0d1b3e");
  g.fillStyle = fond; g.fillRect(0, 0, 1179, 2556);
  for (const [x, y, r, k] of [[150, 380, 760, "#2f7bff"], [1050, 700, 720, "#e2559f"], [260, 1240, 760, "#8a4dff"],
    [1040, 1500, 760, "#ff8a4c"], [240, 1850, 700, "#17b8c4"], [900, 2300, 760, "#4a5cff"]]) {
    const l = g.createRadialGradient(x, y, 0, x, y, r);
    l.addColorStop(0, k + "d0"); l.addColorStop(0.5, k + "55"); l.addColorStop(1, k + "00");
    g.fillStyle = l; g.fillRect(0, 0, 1179, 2556);
  }
  return c.toDataURL("image/jpeg", 0.95);
}

// photo : une capture de la page vide de l'écran d'accueil ; sans elle, le fond de secours
async function preparerFond(photo) {
  const page = new WebView();
  await page.loadHTML("<!doctype html><meta charset=utf-8>");
  const source = photo ? JSON.stringify("data:image/jpeg;base64," + Data.fromJPEG(photo).toBase64String()) : `(${decor.toString()})()`;
  const ou = (nom) => ({
    nom, x: TEL.x, y: nom === "grand" ? TEL.haut : TEL.bas, l: TEL.l, h: nom === "grand" ? TEL.grand : TEL.moyen,
    ecran: Math.min(ecran.width, ecran.height), tuiles: tuiles(nom),
  });
  const r = await page.evaluateJavaScript(`(${verre.toString()})(${source}, ${JSON.stringify(SORTES.map(ou))}, 3, ${RAYON})`, true);
  if (!r || r.erreur) throw new Error((r && r.erreur) || "le fond n'a pas pu être préparé");
  for (const nom of SORTES) fm.write(fichier(nom + ".jpg"), Data.fromBase64String(r.sorties[nom]));
  fm.writeString(fichier("theme.json"), JSON.stringify({ clair: r.clair }));
}

// ---- montage ----------------------------------------------------------------------------------

async function widget(famille) {
  const etat = await charger(), w = new ListWidget();
  w.setPadding(MARGE, MARGE, MARGE, MARGE);
  w.spacing = 0;
  w.refreshAfterDate = new Date(Date.now() + 15 * 60 * 1000);
  if (etat.base) w.url = etat.base;
  const nbSites = etat.infos ? Math.min(4, etat.infos.sites.length) : 1;
  const image_ = fichier((famille === "medium" ? sorteSites(nbSites) : "grand") + ".jpg");
  const fond = fm.fileExists(image_);
  if (fond && famille !== "small") w.backgroundImage = fm.readImage(image_);
  else {
    const g = new LinearGradient();
    g.colors = [new Color("#24439c"), new Color("#5a2c90"), new Color("#16264f")];
    g.locations = [0, 0.55, 1];
    w.backgroundGradient = g;
  }
  if (famille === "small") texte(w, "Choisis le widget grand ou moyen", 13, { mini: 0.5 }).lineLimit = 3;
  else if (!etat.infos) {
    texte(w, "NAS injoignable", 17, { police: Font.boldSystemFont });
    texte(w, "Hors de chez toi, active Tailscale.", 12, { couleur: THEME.doux });
  } else if (famille === "medium") moyen(w, etat, fond);
  else grand(w, etat, fond);
  return w;
}

async function menu() {
  if (!fm.fileExists(fichier("grand.jpg"))) await preparerFond(null);
  // demande ici, dans l'app : c'est là qu'iOS propose d'autoriser l'accès au réseau local
  const { base, perime } = await charger();
  const lien = !base ? "Données d'exemple : crée ton script dans les Réglages du tableau de bord."
    : perime ? "NAS injoignable. Vérifie que Scriptable a le droit d'accéder au réseau local, ou active Tailscale."
      : "Relié au NAS.";
  for (;;) {
    const a = new Alert();
    a.title = "Widget NAS";
    a.message = lien + "\n\nPour que le verre se fonde dans ton écran : fais une capture d'une page vide de l'écran d'accueil (reste appuyé, puis glisse jusqu'à la dernière page), et choisis-la ici.";
    a.addAction("Choisir mon fond d'écran");
    a.addAction("Voir le grand");
    a.addAction("Voir le moyen");
    a.addAction("Remettre le fond d'origine");
    a.addCancelAction("Fermer");
    const n = await a.presentSheet();
    if (n === -1) return;
    if (n === 0) {
      let photo = null;
      try { photo = await Photos.fromLibrary(); } catch (e) { /* choix annulé */ }
      if (photo) { await preparerFond(photo); return relancer(); }
    }
    if (n === 1) await (await widget("large")).presentLarge();
    if (n === 2) await (await widget("medium")).presentMedium();
    if (n === 3) { await preparerFond(null); return relancer(); }
  }
}
// les couleurs du texte suivent le fond : elles sont choisies au démarrage du script
async function relancer() {
  const a = new Alert();
  a.title = "C'est prêt";
  a.message = "Les widgets prendront ce fond à leur prochaine actualisation, d'ici un quart d'heure.";
  a.addAction("OK");
  await a.presentAlert();
}

if (config.runsInWidget) Script.setWidget(await widget(config.widgetFamily));
else await menu();
Script.complete();
