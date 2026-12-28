// Smart Clock dashboard page: plain JavaScript, no build step. Every text from a clock or the
// server goes through esc() before it reaches the page.
"use strict";

const $ = (s, el = document) => el.querySelector(s);
const $$ = (s, el = document) => [...el.querySelectorAll(s)];
const app = $("#app");
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const DAYS = { Every_day: "Tous les jours", Weekdays: "En semaine", Weekends: "Le week-end", Once: "Une fois" };
let timers = [];
function every(ms, fn) { timers.push(setInterval(fn, ms)); }
let leaving = new AbortController(); // what the page is waiting for is dropped as it's left
function clearTimers() { timers.forEach(clearInterval); timers = []; leaving.abort(); leaving = new AbortController(); }

function toast(msg, bad = false) {
  const t = $("#toast");
  t.textContent = msg;
  t.className = bad ? "bad" : "";
  t.hidden = false;
  clearTimeout(toast.t);
  toast.t = setTimeout(() => (t.hidden = true), bad ? 5000 : 2500);
}

async function api(method, path, body, raw = false) {
  const opt = { method, headers: {} };
  if (body instanceof Blob || body instanceof ArrayBuffer) opt.body = body;
  else if (body !== undefined) { opt.body = JSON.stringify(body); opt.headers["Content-Type"] = "application/json"; }
  const r = await fetch(path, opt);
  if (r.status === 401 && !path.startsWith("/api/login") && !path.startsWith("/api/password")) { location.hash = "#/login"; throw new Error("connexion nécessaire"); }
  if (!r.ok) {
    let msg = r.statusText;
    try { msg = (await r.json()).error || msg; } catch { }
    throw new Error(msg);
  }
  if (raw) return r;
  const ct = r.headers.get("Content-Type") || "";
  return ct.includes("json") ? r.json() : r.text();
}
const agent = (serial, method, path, body) => api(method, `/api/clocks/${encodeURIComponent(serial)}/agent${path}`, body);
async function act(fn, ok) {
  try { const r = await fn(); if (ok) toast(ok); return r; }
  catch (e) { toast(e.message, true); throw e; }
}

function ago(t) {
  if (!t || t.startsWith("0001")) return "jamais";
  const s = (Date.now() - new Date(t)) / 1000;
  if (s < 60) return "à l'instant";
  if (s < 3600) return `il y a ${Math.round(s / 60)} min`;
  if (s < 86400) return `il y a ${Math.round(s / 3600)} h`;
  return new Date(t).toLocaleString("fr-FR", { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" });
}
const dur = (s) => s < 3600 ? `${Math.round(s / 60)} min` : s < 86400 ? `${Math.floor(s / 3600)} h ${Math.round(s % 3600 / 60)} min` : `${Math.floor(s / 86400)} j ${Math.round(s % 86400 / 3600)} h`;
const size = (n) => n > 1e6 ? `${(n / 1e6).toFixed(1)} Mo` : `${Math.round(n / 1e3)} ko`;
const plural = (n, one, many) => `${n} ${n > 1 ? many : one}`;

// A file field as a wide zone. The field itself covers all of it, unseen: dropping a file on
// the zone, clicking it and reaching it with the keyboard are the browser's own doing.
const dropZone = (attrs) => `<label class="drop"><input type="file" ${attrs}><b>Dépose ton fichier ici</b><span class="muted small">ou clique pour le choisir</span></label>`;
const zoneOf = (e) => e.target instanceof Element ? e.target.closest(".drop") : null;
function zoneSays(z, bold, text) { $("b", z).textContent = bold; $("span", z).textContent = text; }
function zoneFile(z) {
  const f = $("input", z).files[0];
  z.classList.toggle("full", !!f);
  if (f) zoneSays(z, f.name, `${size(f.size)}, clique ou dépose pour en changer`);
  else zoneSays(z, "Dépose ton fichier ici", "ou clique pour le choisir");
}
document.addEventListener("change", (e) => { const z = zoneOf(e); if (z) zoneFile(z); }, true);

// Sends the file of a field, its zone filling up as it goes (which fetch can't tell), then
// saying what the server does with it. Gives the server's answer.
function upload(path, field, then = "Vérification…") {
  const z = field.closest(".drop"), f = field.files[0], x = new XMLHttpRequest();
  const sent = (n) => {
    const p = Math.min(1, n / f.size || 0);
    z.style.setProperty("--sent", p);
    zoneSays(z, `${Math.floor(p * 100)} %`, `${size(n)} sur ${size(f.size)}`);
  };
  z.classList.add("sending");
  field.disabled = true;
  sent(0);
  return new Promise((done, failed) => {
    x.open("POST", path);
    x.upload.onprogress = (e) => sent(Math.min(e.loaded, f.size));
    x.upload.onload = () => { sent(f.size); z.classList.add("wait"); zoneSays(z, then, "Le fichier est arrivé."); };
    x.onerror = () => failed(new Error("connexion coupée pendant l'envoi"));
    x.onload = () => {
      let r = {};
      try { r = JSON.parse(x.responseText); } catch { }
      if (x.status === 401) location.hash = "#/login";
      if (x.status === 200) done(r);
      else failed(new Error(r.error || x.statusText || "erreur du serveur"));
    };
    x.send(f);
  }).finally(() => {
    z.classList.remove("sending", "wait");
    z.style.removeProperty("--sent");
    field.disabled = false;
    zoneFile(z);
  });
}
for (const t of ["dragenter", "dragover", "dragleave", "drop"]) document.addEventListener(t, (e) => {
  const z = zoneOf(e);
  if (z) return z.classList.toggle("over", t === "dragenter" || t === "dragover");
  // just beside a zone, the browser would leave the page to open the file
  if (!e.dataTransfer || !e.dataTransfer.types.includes("Files")) return;
  e.preventDefault();
  e.dataTransfer.dropEffect = "none";
});

// ---- routing --------------------------------------------------------------------------------
const routes = [
  [/^#\/login$/, pageLogin],
  [/^#\/setup$/, pageSetup],
  [/^#\/pair$/, pagePair],
  [/^#\/updates$/, pageUpdates],
  [/^#\/simulator(?:\/([^/]+))?$/, pageSim],
  [/^#\/site$/, pageSite],
  [/^#\/settings$/, pageSettings],
  [/^#\/clock\/([^/]+)(?:\/(\w+))?$/, pageClock],
  [/^#?\/?$/, pageClocks],
];
async function route() {
  clearTimers();
  const h = location.hash || "#/";
  // the server decides: no password yet -> setup; not logged in -> login; logged in -> never
  // those two (an old bookmark of #/login must not hide the setup page)
  const me = await api("GET", "/api/me").catch(() => ({}));
  const want = me.setup_needed ? "#/setup" : !me.logged_in ? "#/login" : null;
  if (want && h !== want) { location.hash = want; return; }
  if (!want && (h === "#/login" || h === "#/setup")) { location.hash = "#/"; return; }
  $("#top").hidden = h === "#/login" || h === "#/setup";
  const nav = h.startsWith("#/pair") ? "pair" : h.startsWith("#/updates") ? "updates" : h.startsWith("#/simulator") ? "simulator" : h.startsWith("#/site") ? "site" : h.startsWith("#/settings") ? "settings" : "clocks";
  $$("header nav a").forEach((a) => a.classList.toggle("on", a.dataset.nav === nav));
  for (const [re, fn] of routes) {
    const m = h.match(re);
    if (m) { try { await fn(...m.slice(1)); } catch (e) { if (e.message !== "connexion nécessaire") app.innerHTML = `<div class="panel">${esc(e.message)}</div>`; } return; }
  }
  location.hash = "#/";
}
window.addEventListener("hashchange", route);
route();
setInterval(pendingBadge, 4000);
async function pendingBadge() {
  if ($("#top").hidden) return;
  try {
    const p = await api("GET", "/api/pending");
    const b = $("#pending-badge");
    b.hidden = !p.length;
    b.textContent = p.length;
  } catch { }
}

// ---- login --------------------------------------------------------------------------------
function pageSetup() {
  app.innerHTML = `<div class="panel login">
    <h1>Smart Clock</h1>
    <p class="muted">Choisis le mot de passe du tableau de bord.</p>
    <label class="field">Mot de passe<input type="password" id="p1" autocomplete="new-password"></label>
    <label class="field">Confirmation<input type="password" id="p2" autocomplete="new-password"></label>
    <button class="primary" id="go">Enregistrer</button></div>`;
  $("#go").onclick = () => {
    if ($("#p1").value !== $("#p2").value) return toast("Les deux mots de passe diffèrent", true);
    act(() => api("POST", "/api/setup", { password: $("#p1").value })).then(() => (location.hash = "#/"));
  };
}
function pageLogin() {
  app.innerHTML = `<div class="panel login">
    <h1>Smart Clock</h1>
    <label class="field">Mot de passe<input type="password" id="pw" autocomplete="current-password"></label>
    <button class="primary" id="go">Se connecter</button></div>`;
  const go = () => act(() => api("POST", "/api/login", { password: $("#pw").value })).then(() => (location.hash = "#/"));
  $("#go").onclick = go;
  // braces matter: an on* handler that returns false cancels the key, so nothing gets typed
  $("#pw").onkeydown = (e) => { if (e.key === "Enter") go(); };
  $("#pw").focus();
}

// ---- clocks ----------------------------------------------------------------------------------
async function pageClocks() {
  const clocks = await api("GET", "/api/clocks");
  pendingBadge();
  if (!clocks.length) {
    app.innerHTML = `<h1>Horloges</h1>
      <div class="panel"><p>Aucune horloge associée.</p>
      <p class="muted">Sur l'horloge : toucher l'écran, puis Réglages, Appareil, Associer. Puis <a href="#/pair">saisir le code ici</a>.</p></div>`;
    return;
  }
  app.innerHTML = `<div class="row between"><h1>Horloges</h1>
      <div class="row"><button id="all-msg">Message à toutes</button><a href="#/pair"><button>Associer une horloge</button></a></div></div>
    <div class="panel list"><table>
      <thead><tr><th class="hide-narrow"></th><th>Nom</th><th>N° de série</th><th>État</th><th>Version</th></tr></thead>
      <tbody>${clocks.map((c) => `
      <tr class="link" data-serial="${esc(c.serial)}">
        <td class="hide-narrow"><img class="thumb" alt="" data-shot="${esc(c.serial)}"></td>
        <td>${esc(c.name || "—")}${c.room ? `<div class="muted small">${esc(c.room)}</div>` : ""}</td>
        <td class="mono">${esc(c.serial)}</td>
        <td data-line="${esc(c.serial)}">${c.paired ? `<span class="dot"></span>…` : `<span class="warn">dissociée</span>`}</td>
        <td><span class="mono">${esc(c.version || "?")}</span>${c.update ? `<div class="new small">${esc(c.update)} disponible</div>` : ""}</td>
      </tr>`).join("")}</tbody></table></div>`;
  $$("tr.link").forEach((el) => (el.onclick = () => (location.hash = `#/clock/${encodeURIComponent(el.dataset.serial)}`)));
  $("#all-msg").onclick = () => messageAll(clocks);
  for (const c of clocks) if (c.paired) probe(c);
}
async function probe(c) {
  const line = $(`[data-line="${CSS.escape(c.serial)}"]`);
  try {
    const s = await agent(c.serial, "GET", "/status");
    line.innerHTML = `<span class="dot on"></span>En ligne<div class="muted small">${s.alarm_next ? "Réveil " + esc(nextAlarm(s.alarm_next)) : "Aucun réveil"}</div>`;
    const r = await api("GET", `/api/clocks/${encodeURIComponent(c.serial)}/agent/screenshot`, undefined, true);
    const img = $(`[data-shot="${CSS.escape(c.serial)}"]`);
    if (img) img.src = URL.createObjectURL(await r.blob());
  } catch { if (line) line.innerHTML = `<span class="dot off"></span>Hors ligne<div class="muted small">vue ${esc(ago(c.last_seen))}</div>`; }
}
function nextAlarm(n) {
  const [d, t] = n.split(" ");
  const days = { Mon: "lun.", Tue: "mar.", Wed: "mer.", Thu: "jeu.", Fri: "ven.", Sat: "sam.", Sun: "dim." };
  return `${days[d] || d} ${t}`;
}
async function messageAll(clocks) {
  const text = prompt("Message à afficher sur toutes les horloges (10 minutes) :");
  if (!text) return;
  let n = 0;
  await Promise.all(clocks.filter((c) => c.paired).map((c) => agent(c.serial, "POST", "/notice", { text, seconds: 600 }).then(() => n++).catch(() => { })));
  toast(`Message affiché sur ${plural(n, "horloge", "horloges")}`);
}

// ---- pairing ----------------------------------------------------------------------------------
async function pagePair() {
  app.innerHTML = `<h1>Associer une horloge</h1>
    <div class="panel"><ol>
      <li>Sur l'horloge, toucher l'écran : les onglets arrivent en bas.</li>
      <li>Toucher Réglages, puis Appareil.</li>
      <li>En face de « Tableau de bord », toucher Associer.</li>
      <li>Saisir ci-dessous le code à 6 chiffres affiché.</li></ol></div>
    <div id="pending"></div>`;
  // Every 2 s: new requests are added and gone ones removed, but a request already shown is
  // never redrawn, so what's being typed in it stays put.
  const draw = async () => {
    const list = await api("GET", "/api/pending");
    const box = $("#pending");
    if (!box) return;
    const ids = new Set(list.map((p) => p.id));
    $$("[data-id]", box).forEach((el) => { if (!ids.has(el.dataset.id)) el.remove(); });
    for (const p of list) {
      if ($$("[data-id]", box).some((el) => el.dataset.id === p.id)) continue;
      const el = document.createElement("div");
      el.className = "panel";
      el.dataset.id = p.id;
      el.innerHTML = `<h2>Demande de <span class="mono">${esc(p.serial)}</span> <span class="muted small">${esc(p.ip)}, version ${esc(p.version)}</span></h2>
        ${p.known ? `<p class="muted">Déjà connue sous le nom « ${esc(p.name)} ».</p>` : ""}
        <div class="row" style="align-items:end">
          <label class="field">Code<input class="code-input" maxlength="7" inputmode="numeric" autocomplete="one-time-code"></label>
          <label class="field">Nom<input class="name" value="${esc(p.name || "")}"></label>
          <label class="field">Pièce<input class="room"></label>
          <button class="primary accept">Associer</button><button class="refuse">Refuser</button>
        </div>`;
      const id = p.id;
      $(".accept", el).onclick = () => act(() => api("POST", `/api/pending/${id}/accept`, { code: $(".code-input", el).value.replace(/\D/g, ""), name: $(".name", el).value, room: $(".room", el).value }), "Horloge associée").then((c) => (location.hash = `#/clock/${encodeURIComponent(c.serial)}`));
      $(".refuse", el).onclick = () => act(() => api("POST", `/api/pending/${id}/refuse`), "Demande refusée").then(draw);
      $(".code-input", el).onkeydown = (e) => { if (e.key === "Enter") $(".accept", el).click(); };
      box.append(el);
    }
    let empty = $(".empty", box);
    if (!list.length && !empty) { empty = document.createElement("p"); empty.className = "muted empty"; empty.textContent = "Aucune demande en attente."; box.append(empty); }
    if (list.length && empty) empty.remove();
  };
  await draw();
  every(2000, draw);
}

// ---- one clock ------------------------------------------------------------------------------
const TABS = [["overview", "Général"], ["remote", "À distance"], ["look", "Cadran"], ["alarms", "Réveils"], ["screen", "Écran et son"], ["custom", "Fonds et sonneries"], ["updates", "Mises à jour"], ["system", "Système"]];
async function pageClock(serial, tab = "overview") {
  serial = decodeURIComponent(serial);
  const clocks = await api("GET", "/api/clocks");
  const c = clocks.find((x) => x.serial === serial);
  if (!c) { app.innerHTML = `<div class="panel">Horloge inconnue.</div>`; return; }
  const base = `#/clock/${encodeURIComponent(serial)}`;
  app.innerHTML = `<div><a href="#/" class="small">Toutes les horloges</a>
      <div class="row between" style="margin-top:4px"><h1>${esc(c.name || c.serial)}</h1>
      <span class="muted"><span class="mono">${esc(c.serial)}</span>${c.room ? ` · ${esc(c.room)}` : ""} · <span id="online"><span class="dot"></span>…</span></span></div></div>
    <nav class="tabs">${TABS.map(([k, l]) => `<a href="${base}/${k}" class="${k === tab ? "on" : ""}">${l}</a>`).join("")}</nav>
    <div id="tab" style="display:grid;gap:16px"></div>`;
  if (!c.paired) { $("#tab").innerHTML = `<div class="panel">Horloge dissociée. Pour la reprendre, sur l'horloge : Réglages, Appareil, Associer.</div>`; $("#online").textContent = "dissociée"; return; }
  let s;
  try {
    s = await agent(serial, "GET", "/status");
    $("#online").innerHTML = `<span class="dot on"></span>en ligne`;
  } catch (e) {
    $("#online").innerHTML = `<span class="dot off"></span>hors ligne`;
    $("#tab").innerHTML = `<div class="panel">Injoignable. Vue ${esc(ago(c.last_seen))}, adresse ${esc(c.ip)}.</div>`;
    if (tab === "system") tabSystem(c, null);
    return;
  }
  ({ overview: tabOverview, remote: tabRemote, look: tabLook, alarms: tabAlarms, screen: tabScreen, custom: tabCustom, updates: tabUpdates, system: tabSystem }[tab] || tabOverview)(c, s);
}

async function shot(serial, img) {
  try {
    const r = await api("GET", `/api/clocks/${encodeURIComponent(serial)}/agent/screenshot`, undefined, true);
    const old = img.src;
    img.src = URL.createObjectURL(await r.blob());
    if (old.startsWith("blob:")) URL.revokeObjectURL(old);
  } catch { }
}
// The clock's screen, live, on a canvas: each picture is asked for once the one before is drawn, and
// the clock only answers when its screen has changed. says("") when it's fine, else what's wrong.
async function liveScreen(serial, canvas, says) {
  const ctx = canvas.getContext("2d"), signal = leaving.signal;
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  let last = "";
  while (canvas.isConnected && !signal.aborted) {
    if (document.hidden) { await wait(500); continue; } // nobody looks: the clock has nothing to do
    try {
      const r = await fetch(`/api/clocks/${encodeURIComponent(serial)}/agent/live?last=${last}`, { signal });
      if (r.status === 401) return void (location.hash = "#/login");
      if (!r.ok) throw new Error((await r.json().catch(() => ({}))).error || r.statusText);
      const pic = await r.blob();
      if (pic.size) {
        const bmp = await createImageBitmap(pic);
        ctx.drawImage(bmp, 0, 0, canvas.width, canvas.height);
        bmp.close();
      }
      last = r.headers.get("X-Picture") || "";
      says("");
    } catch (e) {
      if (signal.aborted) return;
      last = "";
      says(e instanceof TypeError ? "Le site ne répond pas." : e.message);
      await wait(2000);
    }
  }
}
// What the clock's microphones hear, played piece after piece until the function it gives is called,
// or the page left: the clock closes them by itself when nobody asks for more. To be called from a
// click (browsers want one before any sound). level(0 to 1); says(what's wrong, or ""); over(why):
// the clock doesn't want to, or can't.
function listenTo(serial, { level, says, over }) {
  const RATE = 16000, Ctx = window.AudioContext || window.webkitAudioContext;
  if (navigator.audioSession) navigator.audioSession.type = "playback"; // an iPhone set to silent plays it too
  let ctx;
  try { ctx = new Ctx({ sampleRate: RATE }); } catch { ctx = new Ctx(); }
  ctx.resume();
  const stop = new AbortController(), signal = stop.signal, line = new SoundLine();
  const end = () => { if (!signal.aborted) { stop.abort(); ctx.close(); } };
  leaving.signal.addEventListener("abort", end);
  (async () => {
    for (let from = ""; !signal.aborted;) {
      try {
        const r = await fetch(`/api/clocks/${encodeURIComponent(serial)}/agent/mic?from=${from}`, { signal });
        if (r.status === 401) { end(); return void (location.hash = "#/login"); }
        if (!r.ok) {
          const why = (await r.json().catch(() => ({}))).error || r.statusText;
          if (r.status !== 400) throw new Error(why);
          end();
          return void over(why);
        }
        const pcm = new Int16Array(await r.arrayBuffer());
        from = r.headers.get("X-Sound") || "";
        if (signal.aborted || !pcm.length) continue;
        const piece = ctx.createBuffer(1, pcm.length, RATE), out = piece.getChannelData(0);
        let power = 0;
        for (let i = 0; i < pcm.length; i++) { out[i] = pcm[i] / 32768; power += out[i] * out[i]; }
        level(Math.max(0, Math.min(1, 1 + Math.log10(power / pcm.length + 1e-9) / 5))); // -50 dB to 0
        const at = line.place(ctx.currentTime, piece.duration);
        if (at !== null) {
          const s = ctx.createBufferSource();
          s.buffer = piece;
          s.connect(ctx.destination);
          s.start(at);
        }
        says("");
      } catch (e) {
        if (signal.aborted) return;
        from = "";
        level(0);
        says(e instanceof TypeError ? "Le site ne répond pas : nouvel essai…" : `${e.message} : nouvel essai…`);
        await new Promise((r) => setTimeout(r, 1000));
      }
    }
  })();
  return end;
}
const kv = (pairs) => `<dl class="kv">${pairs.map(([k, v]) => `<dt>${esc(k)}</dt><dd>${esc(v ?? "—")}</dd>`).join("")}</dl>`;
function btText(b) {
  if (!b) return "—";
  if (b.startsWith("connected:")) return "connecté à " + b.slice(10);
  return { visible: "visible", on: "masqué", off: "éteint" }[b] || b;
}

function rescuePanel(c, s) {
  if (!s.rescue) return "";
  return `<div class="panel warnbox"><h2>Mode secours</h2>
    <p>${esc(s.rescue)}. Le cadran est arrêté ; l'écran affiche le numéro de série et l'adresse.</p>
    <div class="row"><button class="primary" id="r-face">Relancer le cadran</button>${s.has_rollback ? `<button id="r-back">Revenir à ${esc(s.rollback_version)}</button>` : ""}<a href="#/clock/${encodeURIComponent(c.serial)}/system" class="small">Journaux</a></div></div>`;
}
function bindRescue(c) {
  if ($("#r-face")) $("#r-face").onclick = () => act(() => agent(c.serial, "POST", "/restart-face"), "Cadran relancé").then(() => setTimeout(() => pageClock(c.serial), 4000));
  if ($("#r-back")) $("#r-back").onclick = () => confirm("Revenir à la version précédente ?") && act(() => agent(c.serial, "POST", "/update", { action: "rollback" }), "Version précédente demandée");
}

function tabOverview(c, s) {
  const m = s.media || {};
  $("#tab").innerHTML = `${rescuePanel(c, s)}<div class="cols">
    <div class="panel"><h2>Écran</h2>
      <img class="screen" id="shot" alt="Écran de l'horloge">
      <div class="row between"><div class="row">${canRemote(s) ? `<button class="primary" id="control">Contrôler</button>` : ""}<button id="refresh">Actualiser</button><button id="find">Faire sonner</button></div>
      <label class="check muted"><input type="checkbox" id="live"> Actualiser toutes les 3 s</label></div></div>
    <div class="panel"><h2>Message</h2>
      <textarea id="msg" maxlength="140"></textarea>
      <div class="row"><select id="msg-time"><option value="60">1 minute</option><option value="600" selected>10 minutes</option><option value="3600">1 heure</option><option value="28800">8 heures</option></select>
      <button class="primary" id="send">Afficher</button><button id="clear">Effacer</button></div>
      <p class="muted small">Affiché en haut de l'écran ; disparaît au toucher.</p></div>
  </div>
  <div class="panel"><h2>État</h2>${kv([
    ["Version", s.version], ["Adresse IP", s.ip],
    ["Wi-Fi", s.wifi_ssid ? `${s.wifi_ssid} (${s.wifi_signal} dBm)` : "—"], ["Allumée depuis", dur(s.uptime_s)],
    ["Température", s.temp_c ? s.temp_c.toFixed(1) + " °C" : "—"], ["Espace libre", s.disk_free >= 0 ? size(s.disk_free) : "—"],
    ["Prochain réveil", s.alarm_next ? nextAlarm(s.alarm_next) : "aucun"], ["Réveil", { ringing: "sonne", snoozed: "en rappel" }[s.alarm_state] || "—"],
    ["Bluetooth", btText(s.bluetooth)], ["Lecture", m.state === "playing" ? `${m.title} — ${m.artist}` : "—"],
    ["Luminosité", s.brightness === "auto" || !s.brightness ? `auto (${s.backlight}/255)` : s.brightness + " %"], ["Volume", s.volume],
  ])}</div>`;
  bindRescue(c);
  const img = $("#shot");
  shot(c.serial, img);
  $("#refresh").onclick = () => shot(c.serial, img);
  $("#live").onchange = (e) => { clearTimers(); if (e.target.checked) every(3000, () => shot(c.serial, img)); };
  if ($("#control")) $("#control").onclick = () => (location.hash = `#/clock/${encodeURIComponent(c.serial)}/remote`);
  $("#find").onclick = () => act(() => agent(c.serial, "POST", "/find"), "L'horloge sonne");
  $("#send").onclick = () => act(() => agent(c.serial, "POST", "/notice", { text: $("#msg").value, seconds: +$("#msg-time").value }), "Message affiché").then(() => setTimeout(() => shot(c.serial, img), 1500));
  $("#clear").onclick = () => act(() => agent(c.serial, "POST", "/notice", { text: "" }), "Message effacé");
}

// ---- used from afar --------------------------------------------------------------------------------
// Its screen, live; the mouse, or a finger, on it does what a finger does on the clock (RemoteFinger, in
// remote.js), and its two buttons. The clock can forbid it, here or in its own Réglages: then it can
// still be watched.
const canRemote = (s) => !!s.look && s.look.remote !== undefined;
function tabRemote(c, s) {
  if (!canRemote(s)) {
    $("#tab").innerHTML = `${rescuePanel(c, s)}<div class="panel"><p>Cette horloge ne peut pas encore se contrôler d'ici.</p>
      <p class="muted">Installe d'abord sa dernière <a href="#/clock/${encodeURIComponent(c.serial)}/updates">mise à jour</a>.</p></div>`;
    bindRescue(c);
    return;
  }
  const hasMic = s.look.mic !== undefined;
  $("#tab").innerHTML = `${rescuePanel(c, s)}<div class="sim afar">
    <div class="panel"><div class="stage"><div class="device"><div class="bezel"><canvas class="face-live" id="live" width="800" height="480" aria-label="Écran de l'horloge"></canvas><div class="live-msg" id="live-msg">Connexion…</div></div></div>
        <div class="keys"><button data-key="down" aria-label="Volume moins">−</button><button data-key="up" aria-label="Volume plus">+</button><button id="shrink">Fermer</button></div></div>
      <div class="row between"><p class="muted small" id="live-hint"></p><button class="small" id="grow">Agrandir</button></div></div>
    <div class="panel">${hasMic ? `<h2>Micro</h2>
      <div class="row nowrap"><button id="hear"></button><div class="level" aria-hidden="true"><i></i></div></div>
      <p class="muted small" id="hear-hint"></p>` : ""}
      <h2>Autorisations</h2>
      <label class="check"><input type="checkbox" id="allow"> Contrôler l'écran</label>
      ${hasMic ? `<label class="check"><input type="checkbox" id="allow-mic"> Écouter le micro</label>` : ""}
      <p class="muted small">Propres à « ${esc(c.name)} ». Se changent aussi sur l'horloge : Réglages, Appareil.</p>
      <p class="muted small">L'horloge l'affiche en haut de son écran : un point bleu quand tu la contrôles${hasMic ? ", « Micro écouté » et un point orange tant que tu écoutes" : ""}.</p></div></div>`;
  bindRescue(c);
  const canvas = $("#live"), msg = $("#live-msg"), allow = $("#allow"), stage = $(".stage"), keys = $$("[data-key]");
  let allowed = s.look.remote, micAllowed = s.look.mic, quiet = null; // quiet(): stops listening
  const hear = $("#hear"), allowMic = $("#allow-mic");
  const showMic = (says) => {
    if (!hasMic) return;
    allowMic.checked = micAllowed;
    hear.disabled = !micAllowed;
    hear.textContent = quiet ? "Arrêter" : "Écouter";
    hear.className = quiet ? "" : "primary";
    if (!quiet) $(".level i").style.transform = "";
    $("#hear-hint").textContent = says || (!micAllowed ? "Coche « Écouter le micro » plus bas pour entendre la pièce." : quiet
      ? "Dans la même pièce que l'horloge, mets un casque : sinon ça siffle." : "Fait entendre la pièce où est l'horloge.");
  };
  showMic();
  const show = () => {
    allow.checked = allowed;
    canvas.classList.toggle("off", !allowed);
    keys.forEach((b) => (b.disabled = !allowed));
    $("#live-hint").textContent = allowed ? "Comme si tu étais devant : touche, glisse, reste appuyé." : "Contrôle interdit sur cette horloge : tu peux seulement regarder.";
  };
  show();
  // what the clock says, after a refusal: it may have been forbidden there meanwhile
  const again = async () => {
    const l = await agent(c.serial, "GET", "/look").catch(() => null);
    if (l && canvas.isConnected) { allowed = l.remote; micAllowed = l.mic; show(); }
    return l;
  };
  const lost = (e) => { toast(e.message, true); again(); };
  allow.onchange = async () => {
    allowed = allow.checked;
    show();
    try { await act(() => agent(c.serial, "POST", "/look", { remote: allowed }), allowed ? "Contrôle autorisé" : "Contrôle interdit"); }
    catch { allowed = !allowed; show(); }
  };
  if (hasMic) {
    hear.onclick = () => {
      if (quiet) { quiet(); quiet = null; return showMic(); }
      quiet = listenTo(c.serial, {
        level: (v) => ($(".level i").style.transform = `scaleX(${v})`),
        says: showMic,
        over: async (why) => { quiet = null; await again(); if (canvas.isConnected) showMic(why[0].toUpperCase() + why.slice(1) + "."); },
      });
      showMic("Connexion…");
    };
    allowMic.onchange = async () => {
      micAllowed = allowMic.checked;
      if (!micAllowed && quiet) { quiet(); quiet = null; }
      showMic();
      try { await act(() => agent(c.serial, "POST", "/look", { mic: micAllowed }), micAllowed ? "Écoute autorisée" : "Écoute interdite"); }
      catch { micAllowed = !micAllowed; showMic(); }
    };
  }

  const finger = new RemoteFinger((points) => agent(c.serial, "POST", "/touch", { points }), lost);
  const touch = (e, down) => {
    const r = canvas.getBoundingClientRect();
    finger.at((e.clientX - r.left) * 800 / r.width, (e.clientY - r.top) * 480 / r.height, down);
  };
  let on = null;
  canvas.onpointerdown = (e) => { if (on !== null || e.button || !allowed) return; on = e.pointerId; canvas.setPointerCapture(on); touch(e, true); };
  canvas.onpointermove = (e) => { if (e.pointerId === on) touch(e, true); };
  canvas.onpointerup = canvas.onpointercancel = (e) => { if (e.pointerId === on) { on = null; touch(e, false); } };
  canvas.oncontextmenu = (e) => e.preventDefault(); // a finger that stays, on a phone
  every(400, () => finger.hold());

  // + and -: held, they go on, each press once the one before is done
  keys.forEach((b) => {
    let n = 0, press = 0; // the press on now, each with its number; 0: none
    b.onpointerdown = async (e) => {
      if (e.button || b.disabled) return;
      const mine = (press = ++n);
      b.setPointerCapture(e.pointerId);
      try {
        for (let first = true; press === mine && canvas.isConnected; first = false) {
          await agent(c.serial, "POST", "/button", { button: b.dataset.key });
          await new Promise((r) => setTimeout(r, first ? 450 : 120));
        }
      } catch (e) { press = 0; lost(e); }
    };
    b.onpointerup = b.onpointercancel = () => (press = 0);
    b.onclick = (e) => { if (e.detail === 0) agent(c.serial, "POST", "/button", { button: b.dataset.key }).catch(lost); }; // the keyboard
    b.oncontextmenu = (e) => e.preventDefault();
  });

  const big = (yes) => { stage.classList.toggle("big", yes); document.body.classList.toggle("still", yes); };
  $("#grow").onclick = () => big(true);
  $("#shrink").onclick = () => big(false);
  leaving.signal.addEventListener("abort", () => document.body.classList.remove("still"));
  liveScreen(c.serial, canvas, (what) => { if (canvas.isConnected) { msg.textContent = what; msg.hidden = !what; } });
}

// the clock's own Réglages, from here: it applies them at once, and they show on both sides
const BACKS = { wallpaper: "Ma photo", auto: "Selon l'heure" };	// the others go by the clock's names
const COLOUR_NAMES = { ffffff: "Blanc", ff453a: "Rouge", ff9f0a: "Orange", ffd60a: "Jaune", "30d158": "Vert", "64d2ff": "Bleu ciel", "3d9bff": "Bleu", bf5af2: "Violet", ff6f91: "Rose" };
function tabLook(c, s) {
  let l = s.look;
  if (!l) {
    $("#tab").innerHTML = `${rescuePanel(c, s)}<div class="panel"><p>Cette horloge ne peut pas encore se régler d'ici.</p>
      <p class="muted">Installe d'abord sa dernière <a href="#/clock/${encodeURIComponent(c.serial)}/updates">mise à jour</a>.</p></div>`;
    bindRescue(c);
    return;
  }
  const opts = (all, cur) => Object.entries(all).map(([k, v]) => `<option value="${k}" ${k === cur ? "selected" : ""}>${esc(v)}</option>`).join("");
  $("#tab").innerHTML = `${rescuePanel(c, s)}<div class="panel"><h2>Cadran</h2>
      <div class="faces">${l.faces.map((f) => `<button class="face" data-face="${esc(f.key)}"><img src="faces/${encodeURIComponent(f.key)}.jpg" alt=""><span>${esc(f.name)}</span></button>`).join("")}</div>
      <div class="row" id="colours"><span class="muted">Couleur</span>
        <button class="swatch own" data-colour="" title="D'origine" aria-label="D'origine"></button>${l.colours.map((k) => `<button class="swatch" data-colour="${esc(k)}" title="${esc(COLOUR_NAMES[k] || "#" + k)}" aria-label="${esc(COLOUR_NAMES[k] || "#" + k)}" style="background:#${esc(k)}"></button>`).join("")}
        <span class="muted small" id="no-colour">Ce cadran garde ses couleurs.</span></div></div>
    <div class="panel"><h2>Fond d'écran</h2>
      <div class="faces backs">${l.backgrounds.map((b) => `<button class="face" data-back="${esc(b.key)}">${b.key === "wallpaper" ? '<span class="photo"></span>' : `<img src="backs/${encodeURIComponent(b.key)}.jpg" alt="">`}<span>${esc(BACKS[b.key] || b.name)}</span></button>`).join("")}</div>
      <p class="muted small" id="no-back">Caché : ce cadran a son propre fond.</p>
      <p class="muted small" id="no-picture">Pour une photo : <a href="#/clock/${encodeURIComponent(c.serial)}/custom">Fonds et sonneries</a>.</p></div>
    <div class="cols">
      <div class="panel"><h2>Écran</h2><img class="screen" id="shot" alt="Écran de l'horloge">
        <div class="row"><button id="refresh">Actualiser</button></div></div>
      <div class="panel"><h2>Affichage</h2><div class="form">
        <label class="label" for="glass">Verre</label><div><select id="glass" data-key="glass">${opts({ liquid: "Liquide", frosted: "Dépoli" }, l.glass)}</select></div>
        <label class="label" for="icons">Icônes météo</label><div><select id="icons" data-key="icons">${opts({ line: "Lignes", ha: "Couleur" }, l.icons)}</select></div>
        <span class="label">Météo</span><div class="checks">
          <label class="check"><input type="checkbox" data-key="rain"> Annoncer la pluie</label>
          <label class="check"><input type="checkbox" data-key="sky"> Fond animé des prévisions</label></div>
        <span class="label">Matin</span><div><label class="check"><input type="checkbox" data-key="summary"> Bilan après le réveil</label></div>
        <span class="label">Écran de nuit</span><div class="row"><label class="check"><input type="checkbox" id="night"> De</label>
          <input type="time" id="night-from" aria-label="Début de la nuit"><span>à</span><input type="time" id="night-to" aria-label="Fin de la nuit"></div>
        ${l.stars === undefined ? "" : `<span class="label">Ciel étoilé</span><div class="row"><label class="check"><input type="checkbox" data-key="stars"> À la place du noir</label>
          <select data-key="starlight" aria-label="Lumière du ciel">${opts({ low: "Lumière faible", medium: "Lumière moyenne", high: "Lumière forte" }, l.starlight)}</select></div>`}
      </div></div></div>`;
  bindRescue(c);
  const img = $("#shot"), from = $("#night-from"), to = $("#night-to");
  const show = () => {
    const f = l.faces.find((x) => x.key === l.face) || {};
    $$("[data-face]").forEach((b) => b.setAttribute("aria-pressed", b.dataset.face === l.face));
    $$("[data-colour]").forEach((b) => { b.setAttribute("aria-pressed", b.dataset.colour === l.colour); b.disabled = !f.colour; });
    $("#no-colour").hidden = !!f.colour;
    $("#no-back").hidden = !!f.back;
    $("#no-picture").hidden = l.picture;
    // without a picture, the clock's background follows the time of day
    const back = l.background === "wallpaper" && !l.picture ? "auto" : l.background;
    $$("[data-back]").forEach((b) => { b.setAttribute("aria-pressed", b.dataset.back === back); b.disabled = b.dataset.back === "wallpaper" && !l.picture; });
    $$("select[data-key]").forEach((e) => { if (e !== document.activeElement) e.value = l[e.dataset.key]; });
    $$("input[data-key]").forEach((e) => (e.checked = l[e.dataset.key]));
    const on = l.night !== "off";
    $("#night").checked = on;
    from.disabled = to.disabled = !on;
    $$('[data-key="stars"]').forEach((e) => (e.disabled = !on));
    $$('[data-key="starlight"]').forEach((e) => (e.disabled = !on || !l.stars));
    if (![from, to].includes(document.activeElement)) [from.value, to.value] = on ? l.night.split("-") : [from.value || "22:00", to.value || "07:00"];
  };
  // what the clock says, unless a choice made here is still on its way
  let sending = 0;
  const reload = async () => {
    if (sending) return;
    const now = await agent(c.serial, "GET", "/look").catch(() => null);
    if (!now || sending || !document.contains(img)) return;
    const changed = JSON.stringify(now) !== JSON.stringify(l);
    l = now;
    show();
    if (changed) shot(c.serial, img);
  };
  const set = async (what) => {
    sending++;
    const before = l;
    l = { ...l, ...what };
    show();
    try { await act(() => agent(c.serial, "POST", "/look", what)); }
    catch { l = before; show(); return; }
    finally { setTimeout(() => sending--, 1200); }	// the clock looks twice a second
    for (const ms of [1300, 4000]) setTimeout(() => document.contains(img) && shot(c.serial, img), ms);	// and once a background has faded in
  };
  $$("[data-face]").forEach((b) => (b.onclick = () => set({ face: b.dataset.face })));
  $$("[data-colour]").forEach((b) => (b.onclick = () => set({ colour: b.dataset.colour })));
  $$("[data-back]").forEach((b) => (b.onclick = () => set({ background: b.dataset.back })));
  $$("select[data-key]").forEach((e) => (e.onchange = () => { set({ [e.dataset.key]: e.value }); e.blur(); }));
  $$("input[data-key]").forEach((e) => (e.onchange = () => set({ [e.dataset.key]: e.checked })));
  const night = () => {
    if ($("#night").checked && (!from.value || !to.value)) return;
    if (from.value === to.value) return toast("Le début et la fin sont à la même heure", true);
    set({ night: $("#night").checked ? `${from.value}-${to.value}` : "off" });
  };
  $("#night").onchange = night;
  from.onchange = to.onchange = night;
  $("#refresh").onclick = () => shot(c.serial, img);
  show();
  shot(c.serial, img);
  every(5000, reload);
}

function tabAlarms(c, s) {
  // each alarm's sound: the wake sounds (and Deezer), then the radios by category
  const groups = [["Sonneries", [["all", "Toutes, à la suite"], ...s.wake_sounds.map((n) => [n, n.replace(/^\d+-/, "")]), ...(s.has_music ? [["music", "Deezer (Home Assistant)"]] : [])]]];
  for (const r of s.radios || []) {
    // "Sonneries": France Inter's news (a podcast), with the wake sounds
    const gname = r.category === "Sonneries" ? "Sonneries" : "Radios · " + r.category;
    let g = groups.find(([name]) => name === gname);
    if (!g) groups.push((g = [gname, []]));
    g[1].push(["radio:" + r.id, r.name]);
  }
  const soundSelect = (cur) => `<select class="sound">${groups.map(([name, opts]) => `<optgroup label="${esc(name)}">${opts.map(([k, l]) => `<option value="${esc(k)}" ${k === (cur || "all") ? "selected" : ""}>${esc(l)}</option>`).join("")}</optgroup>`).join("")}</select>`;
  $("#tab").innerHTML = `<div class="panel list"><table>
    <thead><tr><th>Réveil</th><th>Actif</th><th>Heure</th><th>Jours</th><th>Son</th><th></th></tr></thead>
    <tbody>${s.alarms.map((a) => `<tr data-n="${a.n}">
      <td>${a.n}</td>
      <td><input type="checkbox" class="on" ${a.on ? "checked" : ""}></td>
      <td><input type="time" class="time" value="${esc(a.time)}"></td>
      <td><select class="days">${Object.entries(DAYS).map(([k, l]) => `<option value="${k}" ${k === a.days ? "selected" : ""}>${l}</option>`).join("")}</select></td>
      <td>${soundSelect(a.sound)}</td>
      <td class="right"><button class="save small">Enregistrer</button> <button class="try small">Tester</button></td></tr>`).join("")}</tbody></table>
    <p class="muted small" style="padding: 0 20px 14px">Sans Internet${groups.length > 1 ? ", ou si la radio ne répond pas" : ""}, les sonneries prennent le relais : le réveil sonne toujours.</p></div>
  <div class="panel"><div class="form">
    <span class="label">Simulateur d'aube</span><div><select id="dawn">${[[0, "Désactivé"], [15, "15 minutes avant"], [30, "30 minutes avant"], [45, "45 minutes avant"]].map(([k, l]) => `<option value="${k}" ${k === s.dawn ? "selected" : ""}>${l}</option>`).join("")}</select></div>
    ${s.snooze ? `<span class="label">« Répéter »</span><div><select id="snooze">${[...new Set([5, 9, 10, 15, 20, 30, 45, 60, s.snooze])].sort((a, b) => a - b).map((m) => `<option value="${m}" ${m === s.snooze ? "selected" : ""}>Sonne de nouveau après ${m} min</option>`).join("")}</select></div>` : ""}
    <span class="label">Sonnerie en cours</span><div class="row"><button id="stop">Arrêter</button></div>
  </div></div>`;
  $$("tr[data-n]").forEach((row) => {
    const save = () => act(() => agent(c.serial, "POST", "/alarm", { n: +row.dataset.n, on: $(".on", row).checked, time: $(".time", row).value, days: $(".days", row).value, sound: $(".sound", row).value }), `Réveil ${row.dataset.n} enregistré`);
    $(".save", row).onclick = save;
    $(".on", row).onchange = save;
    $(".sound", row).onchange = save;
    // the sound as saved: save first, then ring with this alarm's sound
    $(".try", row).onclick = () => save().then(() => act(() => agent(c.serial, "POST", `/alarm/ring?n=${row.dataset.n}`), "L'horloge sonne")).catch(() => { });
  });
  $("#dawn").onchange = (e) => act(() => agent(c.serial, "POST", "/alarm/setting", { key: "dawn", value: e.target.value }), "Aube enregistrée");
  if (s.snooze) $("#snooze").onchange = (e) => act(() => agent(c.serial, "POST", "/alarm/setting", { key: "snooze", value: e.target.value }), "« Répéter » enregistré");
  $("#stop").onclick = () => act(() => agent(c.serial, "POST", "/alarm/stop"), "Arrêtée");
}

function tabScreen(c, s) {
  const auto = !s.brightness || s.brightness === "auto";
  $("#tab").innerHTML = `<div class="panel"><div class="form">
    <span class="label">Luminosité</span>
    <div class="row"><input type="range" id="bright" min="1" max="100" value="${auto ? 50 : +s.brightness}" ${auto ? "disabled" : ""}><span id="bv" class="mono">${auto ? "" : s.brightness + " %"}</span>
      <label class="check"><input type="checkbox" id="auto" ${auto ? "checked" : ""}> Automatique</label></div>
    <span class="label">Volume</span>
    <div class="row"><input type="range" id="vol" min="0" max="100" value="${s.volume}"><span id="vv" class="mono">${s.volume}</span><span class="muted">Musique et réveils</span></div>
    <span class="label">Bluetooth</span>
    <div class="row"><label class="check"><input type="checkbox" id="bt" ${s.bluetooth_visible ? "checked" : ""}> Visible par les téléphones</label><span class="muted">(${esc(btText(s.bluetooth))})</span></div>
  </div></div>`;
  const bright = $("#bright");
  bright.oninput = () => ($("#bv").textContent = bright.value + " %");
  bright.onchange = () => act(() => agent(c.serial, "POST", "/brightness", { value: bright.value }));
  $("#auto").onchange = (e) => {
    bright.disabled = e.target.checked;
    $("#bv").textContent = e.target.checked ? "" : bright.value + " %";
    act(() => agent(c.serial, "POST", "/brightness", { value: e.target.checked ? "auto" : bright.value }));
  };
  const vol = $("#vol");
  vol.oninput = () => ($("#vv").textContent = vol.value);
  vol.onchange = () => act(() => agent(c.serial, "POST", "/volume", { value: +vol.value }));
  $("#bt").onchange = (e) => act(() => agent(c.serial, "POST", "/bluetooth", { visible: e.target.checked }), e.target.checked ? "Bluetooth visible" : "Bluetooth masqué");
}

function tabCustom(c, s) {
  const hides = s.look && s.look.faces.find((f) => f.key === s.look.face && !f.back);
  $("#tab").innerHTML = `<div class="cols">
    ${["day", "night"].map((w) => `<div class="panel"><h2>${w === "day" ? "Fond d'écran" : "Fond de nuit"}</h2>
      ${dropZone(`accept="image/*" data-wall="${w}"`)}<img class="preview" data-prev="${w}" hidden alt="">
      <div class="row"><button class="primary" data-send="${w}" disabled>Envoyer</button><span class="muted small">Recadrée en 800 × 480.</span></div>
      ${w === "day" && hides ? `<p class="muted small">Le cadran ${esc(hides.name)} a son propre fond : la photo se verra sur <a href="#/clock/${encodeURIComponent(c.serial)}/look">un autre cadran</a>.</p>` : ""}</div>`).join("")}
  </div>
  <div class="panel"><h2>Sonneries</h2>
    <table><tbody>${s.wake_sounds.map((n) => `<tr><td>${esc(n.replace(/^\d+-/, ""))}</td><td class="muted mono">${esc(n)}.wav</td><td class="right"><button class="small danger" data-del="${esc(n)}">Supprimer</button></td></tr>`).join("") || `<tr><td class="muted">Aucune : carillon par défaut.</td></tr>`}</tbody></table>
    ${dropZone('id="snd-file" accept=".wav,.mp3,audio/wav,audio/mpeg"')}
    <div class="row"><input id="snd-name" placeholder="Nom (facultatif)" style="flex:1;min-width:180px"><button id="snd-up">Ajouter</button></div>
    <p class="muted small">WAV ou MP3, 4 minutes et 4 sonneries au plus.</p></div>`;
  for (const w of ["day", "night"]) {
    const input = $(`[data-wall="${w}"]`), prev = $(`[data-prev="${w}"]`), send = $(`[data-send="${w}"]`);
    input.onchange = () => { const f = input.files[0]; if (!f) return; prev.src = URL.createObjectURL(f); prev.hidden = false; send.disabled = false; };
    send.onclick = async () => {
      send.disabled = true;
      await act(() => upload(`/api/clocks/${encodeURIComponent(c.serial)}/wallpaper?which=${w}`, input, "L'horloge le reçoit…"), "Fond envoyé").catch(() => { });
      send.disabled = false;
    };
  }
  $$("[data-del]").forEach((b) => (b.onclick = () => confirm(`Supprimer « ${b.dataset.del.replace(/^\d+-/, "")} » ?`) &&
    act(() => agent(c.serial, "DELETE", `/sounds?name=${encodeURIComponent(b.dataset.del)}`), "Sonnerie supprimée").then(() => pageClock(c.serial, "custom"))));
  $("#snd-up").onclick = async () => {
    const field = $("#snd-file"), up = $("#snd-up"), f = field.files[0], name = $("#snd-name").value.trim() || (f && f.name.replace(/\.[^.]+$/, ""));
    if (!f) return toast("Choisis un fichier", true);
    up.disabled = true;
    await act(() => upload(`/api/clocks/${encodeURIComponent(c.serial)}/sound?name=${encodeURIComponent(name)}`, field, "L'horloge la reçoit…"), "Sonnerie ajoutée").then(() => up.isConnected && pageClock(c.serial, "custom")).catch(() => { });
    up.disabled = false;
  };
}

const UPDATE_STATE = { checking: "Recherche en cours", none: "À jour", available: "Mise à jour disponible", downloading: "Téléchargement", installing: "Installation", done: "Installée", error: "Erreur", rolledback: "Version précédente remise", rebooting: "Redémarrage pour vérifier", "checking-boot": "Vérification du démarrage" };
const BUSY = ["checking", "downloading", "installing", "rebooting", "checking-boot"];
function tabUpdates(c, s) {
  const draw = (s) => {
    const u = s.update || {};
    const busy = BUSY.includes(u.state);
    $("#tab").innerHTML = `<div class="panel">${kv([
      ["Version installée", s.version], ["Disponible", c.update || "—"],
      ["Sur l'horloge", (UPDATE_STATE[u.state] || "—") + (u.version && u.state !== "none" ? ` (${u.version})` : "") + (busy ? "…" : "")],
      ["Détail", u.message || u.notes || "—"],
    ])}
      <div class="row"><button id="u-check" ${busy ? "disabled" : ""}>Rechercher</button><button class="primary" id="u-install" ${busy ? "disabled" : ""}>Installer</button>
      ${s.has_rollback ? `<button id="u-back" class="danger">Revenir à ${esc(s.rollback_version)}</button>` : ""}</div></div>
    <div class="panel list"><table><thead><tr><th>Date</th><th>Événement</th><th>Version</th></tr></thead><tbody>${(c.events || []).map((e) => `<tr><td class="muted">${esc(ago(e.time))}</td><td>${esc(eventText(e))}</td><td class="mono">${esc(e.version || "")}</td></tr>`).join("") || `<tr><td class="muted" colspan="3">Aucun événement.</td></tr>`}</tbody></table></div>`;
    $("#u-check").onclick = () => act(() => agent(c.serial, "POST", "/update", { action: "check" })).then(poll);
    $("#u-install").onclick = () => confirm("Installer la dernière version sur cette horloge ? Le cadran redémarre.") &&
      act(() => agent(c.serial, "POST", "/update", { action: "install" })).then(poll);
    if ($("#u-back")) $("#u-back").onclick = () => confirm("Revenir à la version précédente ?") && act(() => agent(c.serial, "POST", "/update", { action: "rollback" })).then(poll);
  };
  const poll = () => { clearTimers(); every(1500, async () => { try { const n = await agent(c.serial, "GET", "/status"); draw(n); if (!BUSY.includes((n.update || {}).state)) setTimeout(clearTimers, 4000); } catch { } }); };
  draw(s);
}
function eventText(e) {
  const t = { paired: "Associée", check: "Recherche de mise à jour", installed: "Mise à jour installée", failed: "Échec de la mise à jour", rolledback: "Version précédente remise", version: "Démarrée sur une nouvelle version", unpaired: "Dissociée", confirmed: "Démarrage vérifié", rescue: "Mode secours", wifi: "Wi-Fi changé" }[e.kind] || e.kind;
  return t + (e.message && !["check", "paired"].includes(e.kind) ? ` : ${e.message}` : "");
}

function tabSystem(c, s) {
  $("#tab").innerHTML = `<div class="panel"><div class="form">
      <span class="label">Nom</span><div><input id="name" value="${esc(c.name)}"></div>
      <span class="label">Pièce</span><div><input id="room" value="${esc(c.room || "")}"></div>
      <span></span><div><button class="primary" id="save">Enregistrer</button></div>
    </div></div>
  <div class="panel" id="wifi"><h2>Wi-Fi</h2><p class="muted">${s ? "Chargement…" : "Horloge injoignable."}</p></div>
  ${s && s.usb ? `<div class="panel" id="usb"></div>` : ""}
  <div class="panel"><h2>Redémarrage</h2>
    <div class="row"><button id="face" ${s ? "" : "disabled"}>Redémarrer le cadran</button><button id="reboot" ${s ? "" : "disabled"}>Redémarrer l'horloge</button></div>
    ${s && s.slot && s.slot !== "_a" ? `<p class="warn">Linux n'est pas le système de démarrage : un redémarrage relance Android.</p>` : ""}</div>
  <div class="panel"><div class="row between"><h2 style="margin:0">Journaux</h2><button id="logs" ${s ? "" : "disabled"}>Afficher</button></div><pre class="log" id="log" hidden></pre></div>
  <div class="panel"><h2>Dissocier</h2><p class="muted">Retire l'horloge et efface sa clé des deux côtés.</p>
    <button class="danger" id="forget">Dissocier</button></div>`;
  $("#save").onclick = () => act(() => api("PATCH", `/api/clocks/${encodeURIComponent(c.serial)}`, { name: $("#name").value, room: $("#room").value }), "Enregistré").then(() => pageClock(c.serial, "system"));
  $("#face").onclick = () => act(() => agent(c.serial, "POST", "/restart-face"), "Cadran redémarré");
  $("#reboot").onclick = () => confirm("Redémarrer l'horloge ?") && act(() => agent(c.serial, "POST", "/reboot"), "Redémarrage");
  $("#logs").onclick = async () => {
    const l = await act(() => agent(c.serial, "GET", "/logs"));
    $("#log").hidden = false;
    $("#log").textContent = l.agent + (l.kernel ? "\n\n--- noyau ---\n" + l.kernel : "");
    $("#log").scrollTop = 1e9;
  };
  $("#forget").onclick = () => confirm(`Dissocier « ${c.name} » ?`) && act(() => api("DELETE", `/api/clocks/${encodeURIComponent(c.serial)}`), "Dissociée").then(() => (location.hash = "#/"));
  if (s) wifiPanel(c);
  if (s && s.usb) usbPanel(c, s.usb);
}

const USB_STATE = {
  pc: "Le port relie l'horloge à un ordinateur.",
  charger: "Le port donne du courant. N'y branche jamais un ordinateur.",
  unsure: "Le port devrait donner du courant, mais l'horloge ne peut pas le vérifier. N'y branche jamais un ordinateur.",
  starting: "L'horloge vérifie qu'aucun ordinateur n'est branché…",
  wait: "Un ordinateur est ou était branché : débranche-le, puis redémarre l'horloge.",
  failed: "Le mode chargeur n'a pas marché : le port est revenu au mode PC.",
  files: "Un PC branché à l'horloge voit ses fichiers, comme ceux d'un téléphone. Tenir + et − pendant 2 secondes sur l'horloge fait pareil.",
  nofiles: "L'envoi de fichiers n'a pas marché : le port est revenu au mode PC.",
};
function usbPanel(c, u) {
  const box = $("#usb");
  if (!box) return; // another page meanwhile
  // each clock has its own choice, kept by the clock itself; files last until it restarts
  const kept = u.mode === "files" ? `Au prochain démarrage, « ${c.name} » reviendra au mode PC.`
    : `Ce choix est propre à « ${c.name} », qui le garde même après un redémarrage.`;
  box.innerHTML = `<h2>Port USB de « ${esc(c.name)} »</h2>
    <div class="row"><select id="usb-mode"><option value="pc">PC : relier un ordinateur</option>${u.files ? `<option value="files" ${u.mode === "files" ? "selected" : ""}>Fichiers : en échanger avec un PC</option>` : ""}<option value="charger" ${u.mode === "charger" ? "selected" : ""}>Chargeur : recharger un téléphone</option></select></div>
    <p class="${["wait", "failed", "nofiles", "unsure"].includes(u.state) ? "warn" : "muted"}">${esc(u.state === "starting" && u.mode === "files" ? "L'horloge prépare les fichiers…" : USB_STATE[u.state] || u.state)}</p>
    <p class="muted small">${esc(kept)}</p>`;
  $("#usb-mode").onchange = async (e) => {
    const mode = e.target.value;
    if (mode === "charger" && !confirm("Passer le port USB en chargeur ?\n\nNe branche jamais un ordinateur dessus, même éteint : ça pourrait abîmer son port.")) return usbPanel(c, u);
    try {
      usbPanel(c, (await act(() => agent(c.serial, "POST", "/usb", { mode }))) || u);
    } catch { return usbPanel(c, u); }
  };
  if (u.state === "starting") setTimeout(async () => {
    try { const n = await agent(c.serial, "GET", "/status"); if (box.isConnected && n.usb) usbPanel(c, n.usb); } catch { }
  }, 5000);
}

const WIFI_CHANGE = { trying: "Essai en cours…", ok: "Connectée", failed: "Échec" };
async function wifiPanel(c) {
  const box = $("#wifi");
  let w;
  try { w = await agent(c.serial, "GET", "/wifi"); } catch (e) { box.innerHTML = `<h2>Wi-Fi</h2><p class="muted">${esc(e.message)}</p>`; return; }
  const ch = w.change || {};
  box.innerHTML = `<h2>Wi-Fi</h2>${kv([
      ["Réseau", w.ssid ? `${w.ssid}${w.signal ? ` (${w.signal} dBm)` : ""}` : "non connecté"], ["Adresse", w.ip || "—"],
      ...(ch.state ? [["Dernier changement", `${ch.ssid} : ${WIFI_CHANGE[ch.state] || ch.state}${ch.message ? ` (${ch.message})` : ""}`]] : []),
    ])}
    <table style="margin:8px 0 14px"><thead><tr><th>Réseaux enregistrés</th><th></th></tr></thead><tbody>${w.saved.map((n) => `
      <tr><td>${esc(n.ssid)}${n.current ? ` <span class="muted small">utilisé</span>` : ""}</td><td class="right">${n.current || w.saved.length < 2 ? "" : `<button class="small danger" data-id="${n.id}">Oublier</button>`}</td></tr>`).join("") || `<tr><td class="muted" colspan="2">Aucun.</td></tr>`}</tbody></table>
    <div class="form">
      <span class="label">Nouveau réseau</span><div class="row"><select id="w-net"><option value="">Autre (taper le nom)…</option></select><button id="w-scan">Chercher</button></div>
      <span class="label">Nom</span><div><input id="w-ssid" maxlength="32" autocomplete="off"></div>
      <span class="label">Mot de passe</span><div><input id="w-pass" type="password" maxlength="63" autocomplete="new-password"></div>
      <span></span><div><button class="primary" id="w-go" ${ch.state === "trying" ? "disabled" : ""}>Connecter</button></div>
    </div>
    <p class="muted small">L'horloge essaie le réseau et ne le garde que s'il marche ; sinon elle revient au réseau actuel. Les réseaux enregistrés restent en secours. Sur un autre réseau que celui du tableau de bord, elle n'apparaîtra plus ici.</p>`;
  $$("button[data-id]", box).forEach((b) => (b.onclick = () => confirm("Oublier ce réseau ?") && act(() => agent(c.serial, "DELETE", "/wifi", { id: +b.dataset.id }), "Réseau oublié").then(() => wifiPanel(c))));
  const sel = $("#w-net"), name = $("#w-ssid");
  sel.onchange = () => { name.value = sel.value; };
  $("#w-scan").onclick = async () => {
    $("#w-scan").disabled = true; $("#w-scan").textContent = "Recherche…";
    try {
      const list = await agent(c.serial, "GET", "/wifi/scan");
      sel.innerHTML = `<option value="">Autre (taper le nom)…</option>` + list.map((n) => `<option value="${esc(n.ssid)}">${esc(n.ssid)} · ${esc(n.band)} · ${n.signal} dBm${n.secure ? "" : " · ouvert"}</option>`).join("");
    } catch (e) { toast(e.message, true); }
    $("#w-scan").disabled = false; $("#w-scan").textContent = "Chercher";
  };
  $("#w-go").onclick = async () => {
    const ssid = name.value.trim();
    if (!ssid) return toast("Choisis ou tape un réseau", true);
    if (!confirm(`Connecter l'horloge à « ${ssid} » ?`)) return;
    await act(() => agent(c.serial, "POST", "/wifi", { ssid, password: $("#w-pass").value }), "Essai en cours (jusqu'à une minute)");
    $("#w-pass").value = "";
    const t0 = Date.now();
    clearTimers();
    every(3000, async () => {
      try {
        const n = await agent(c.serial, "GET", "/wifi");
        const st = (n.change || {}).state;
        if (st !== "trying") { clearTimers(); toast(st === "ok" ? `Connectée à « ${ssid} »` : `Échec : ${(n.change || {}).message || ""}`, st !== "ok"); wifiPanel(c); }
      } catch { if (Date.now() - t0 > 120000) { clearTimers(); toast("L'horloge ne répond plus : elle est peut-être sur un autre réseau", true); } }
    });
  };
}

// ---- updates -------------------------------------------------------------------------------------
async function pageUpdates() {
  const [pkgs, clocks] = await Promise.all([api("GET", "/api/packages"), api("GET", "/api/clocks")]);
  clearTimers();
  app.innerHTML = `<div class="row between"><h1>Mises à jour</h1>
      <div class="row"><button id="all-check">Rechercher des mises à jour</button><button class="primary" id="all-install" disabled>Tout mettre à jour</button></div></div>
    <div class="panel list"><table><thead><tr><th>Horloge</th><th>Version installée</th><th class="hide-narrow">Disponible</th><th>État</th></tr></thead><tbody id="fleet"></tbody></table></div>
    <div class="panel"><h2>Nouvelle version</h2>
      ${dropZone('id="pkg" accept=".gz,.tgz,application/gzip"')}
      <div class="row"><input id="notes" placeholder="Notes (facultatif)" style="flex:1;min-width:220px"><button class="primary" id="up">Envoyer</button></div>
      <p class="muted small">Fichier <span class="mono">smartclock-update-VERSION.tar.gz</span> produit par <span class="mono">tools/mkupdate.sh</span>. Les horloges l'installent à la demande ; elle s'essaie d'abord dans le <a href="#/simulator">simulateur</a>.</p></div>
    <div class="panel list"><table><thead><tr><th>Version</th><th>Notes</th><th>Destinée à</th><th></th></tr></thead><tbody>${pkgs.map((p) => `
      <tr data-v="${esc(p.version)}" style="vertical-align:top"><td><span class="mono">${esc(p.version)}</span><div class="muted small">${esc(size(p.size))}, ${plural(p.files, "fichier", "fichiers")}, ${esc(ago(p.uploaded))}</div></td>
      <td>${esc(p.notes || "—")}</td>
      <td><select class="target"><option value="all" ${p.target === "all" ? "selected" : ""}>Toutes les horloges</option><option value="some" ${p.target === "some" ? "selected" : ""}>Certaines</option><option value="none" ${p.target === "none" ? "selected" : ""}>Aucune</option></select>
        <div class="serials" style="margin-top:6px;display:grid;gap:4px" ${p.target === "some" ? "" : "hidden"}>${clocks.map((c) => `<label class="check"><input type="checkbox" value="${esc(c.serial)}" ${(p.serials || []).includes(c.serial) ? "checked" : ""}> ${esc(c.name || c.serial)}</label>`).join("")}</div></td>
      <td class="right"><button class="small danger del">Supprimer</button></td></tr>`).join("") || `<tr><td class="muted" colspan="4">Aucune version.</td></tr>`}</tbody></table></div>`;
  fleetUpdates(clocks);
  $("#up").onclick = async () => {
    const field = $("#pkg"), up = $("#up");
    if (!field.files[0]) return toast("Choisis un fichier", true);
    up.disabled = true;
    // (a long one may end on another page, which must stay)
    await act(() => upload(`/api/packages?notes=${encodeURIComponent($("#notes").value)}`, field), "Version ajoutée").then(() => up.isConnected && pageUpdates()).catch(() => { });
    up.disabled = false;
  };
  $$("tr[data-v]").forEach((tr) => {
    const v = tr.dataset.v, sel = $(".target", tr), box = $(".serials", tr);
    const save = () => act(() => api("PATCH", `/api/packages/${encodeURIComponent(v)}`, { target: sel.value, serials: $$("input:checked", box).map((i) => i.value) }), "Enregistré");
    sel.onchange = () => { box.hidden = sel.value !== "some"; save(); };
    $$("input", box).forEach((i) => (i.onchange = save));
    $(".del", tr).onclick = () => confirm(`Supprimer la version ${v} ?`) && act(() => api("DELETE", `/api/packages/${encodeURIComponent(v)}`), "Supprimée").then(pageUpdates);
  });
}

// Every clock's update at once: what each has and is doing, "Rechercher" and "Tout mettre à
// jour". Each clock downloads and installs by itself: closing the page stops nothing, and
// opening it again shows where they are.
function fleetUpdates(clocks) {
  const LOST_MS = 5 * 60 * 1000; // a restart takes about a minute
  const st = new Map(clocks.map((c) => [c.serial, { c, u: {}, online: null, job: null, since: 0, seen: 0, moved: false }]));
  const all = () => [...st.values()];
  const busy = (x) => !!x.job || BUSY.includes(x.u.state);
  const ready = () => all().filter((x) => x.c.paired && x.c.update && x.online && !busy(x));
  let watching = false;

  const stateText = (x) => {
    if (!x.c.paired) return `<span class="warn">Dissociée</span>`;
    if (x.online === null) return `<span class="muted">…</span>`;
    if (!x.online) return x.job === "install" ? "Redémarrage…" : `<span class="dot off"></span>Hors ligne`;
    const n = x.u.state;
    if (BUSY.includes(n)) return `${esc(UPDATE_STATE[n])}…${["downloading", "installing"].includes(n) && x.u.progress ? ` ${esc(x.u.progress)} %` : ""}`;
    if (x.job) return x.job === "check" ? "Recherche en cours…" : "Démarrage de l'installation…";
    if (n === "error") return `<span class="warn">Erreur : ${esc(x.u.message || "")}</span>`;
    if (n === "rolledback") return `<span class="warn">${esc(UPDATE_STATE[n])}</span>`;
    return x.c.update ? "Mise à jour disponible" : "À jour";
  };
  const draw = () => {
    const box = $("#fleet");
    if (!box) return;
    box.innerHTML = all().map((x) => `<tr data-clock="${esc(x.c.serial)}"><td><a href="#/clock/${encodeURIComponent(x.c.serial)}/updates">${esc(x.c.name || x.c.serial)}</a></td>
      <td class="mono">${esc(x.c.version || "?")}</td><td class="hide-narrow">${x.c.update ? `<span class="mono new">${esc(x.c.update)}</span>` : `<span class="muted">—</span>`}</td><td>${stateText(x)}</td></tr>`).join("") || `<tr><td class="muted" colspan="4">Aucune horloge.</td></tr>`;
    const n = ready().length;
    $("#all-install").disabled = !n;
    $("#all-install").textContent = n ? `Tout mettre à jour (${n})` : "Tout mettre à jour";
    $("#all-check").disabled = !all().some((x) => x.c.paired && !busy(x));
  };
  const look = async (x) => {
    if (!x.c.paired) { x.online = false; return; }
    try {
      const s = await agent(x.c.serial, "GET", "/status");
      x.online = true; x.seen = Date.now(); x.u = s.update || {};
      if (s.version) x.c.version = s.version;
    } catch { x.online = false; }
    if (!x.job) return;
    if (x.online && BUSY.includes(x.u.state)) x.moved = true;
    // over: a final state, once it's this job's and not what the clock last said before it
    const over = x.online && !BUSY.includes(x.u.state) && (x.moved || Date.now() - x.since > 6000);
    if (over || (!x.online && Date.now() - Math.max(x.seen, x.since) > LOST_MS)) x.job = null;
  };
  const refresh = async () => { // the server's view: versions, and what's available
    try { for (const c of await api("GET", "/api/clocks")) if (st.has(c.serial)) st.get(c.serial).c = c; } catch { }
  };
  // follow the clocks until none is busy, then say how it went
  const watch = (done) => {
    if (watching) return;
    watching = true;
    let running = false;
    every(1500, async () => {
      if (running) return;
      running = true;
      await Promise.all(all().filter(busy).map(look));
      const over = !all().some(busy);
      if (over) { clearTimers(); watching = false; await refresh(); }
      running = false;
      draw();
      if (over && done && $("#fleet")) done();
    });
  };
  const start = async (list, job, done) => {
    for (const x of list) Object.assign(x, { job, since: Date.now(), moved: false });
    draw();
    await Promise.all(list.map((x) => agent(x.c.serial, "POST", "/update", { action: job })
      .catch((e) => { x.job = null; x.u = { state: "error", message: e.message }; })));
    draw();
    watch(done);
  };

  $("#all-check").onclick = async () => {
    $("#all-check").disabled = true;
    await Promise.all(all().filter((x) => !busy(x)).map(look)); // one offline before may be back
    const list = all().filter((x) => x.online && !busy(x));
    start(list, "check", () => {
      const n = all().filter((x) => x.c.paired && x.c.update).length;
      const off = all().filter((x) => x.c.paired && !x.online).length;
      toast((n ? `Mise à jour disponible pour ${plural(n, "horloge", "horloges")}` : "Aucune nouvelle mise à jour") + (off ? ` (${off} hors ligne)` : ""));
    });
  };
  $("#all-install").onclick = () => {
    const list = ready();
    const names = list.map((x) => `${x.c.name || x.c.serial} : ${x.c.update}`).join("\n");
    if (!list.length || !confirm(`Mettre à jour ${plural(list.length, "horloge", "horloges")} ?\n\n${names}\n\nElles peuvent redémarrer.`)) return;
    start(list, "install", () => {
      const good = list.filter((x) => x.online && !["error", "rolledback"].includes(x.u.state) && !x.c.update).length;
      toast(good === list.length ? `${plural(good, "horloge mise", "horloges mises")} à jour` : `${good} sur ${list.length} à jour : voir la colonne État`, good !== list.length);
    });
  };
  draw();
  Promise.all(all().map(look)).then(() => { draw(); if (all().some(busy)) watch(); });
}

// ---- simulator -----------------------------------------------------------------------------------
// The clock face of a package, run here (sim.js). Nothing goes to the clocks.
const SIM_WEATHER = [["partly", "Éclaircies"], ["sunny", "Soleil"], ["cloudy", "Couvert"], ["rain-soon", "Pluie dans 20 min"], ["rain", "Pluie"], ["storm", "Orage"], ["snow", "Neige"], ["fog", "Brouillard"], ["windy", "Vent"]];
const SIM_TIMES = [["07:30", "Matin"], ["13:00", "Midi"], ["19:00", "Soir"], ["23:30", "Nuit"]];
async function pageSim(version) {
  const pkgs = await api("GET", "/api/packages");
  const p = version ? pkgs.find((x) => x.version === decodeURIComponent(version)) : pkgs.find((x) => x.sim === SIM_API);
  if (!p) {
    app.innerHTML = `<h1>Simulateur</h1><div class="panel"><p>${version ? "Cette version n'est plus là." : "Aucune version à essayer."}</p>
      <p class="muted">Envoie un paquet dans <a href="#/updates">Mises à jour</a>, puis reviens ici.${pkgs.length ? " Les plus anciens n'ont pas de simulateur." : ""}</p></div>`;
    return;
  }
  app.innerHTML = `<div class="row between"><h1>Simulateur</h1>
      <div class="row"><select id="sim-v" aria-label="Version">${pkgs.map((x) => `<option value="${esc(x.version)}" ${x === p ? "selected" : ""} ${x.sim ? "" : "disabled"}>${esc(x.version)}${x.sim ? "" : " (sans simulateur)"}</option>`).join("")}</select>
      <button id="sim-again">Redémarrer</button></div></div>
    <div class="sim">
      <div class="panel"><div class="device"><div class="bezel"><canvas id="sim" width="${SIM_W}" height="${SIM_H}" aria-label="Écran de l'horloge"></canvas><div id="sim-msg">Démarrage…</div></div></div>
        ${p.notes ? `<p>${esc(p.notes)}</p>` : ""}
        <p class="muted small">La souris remplace le doigt : clique, glisse. Rien n'est envoyé aux horloges.</p></div>
      <div class="panel" id="sim-side">
        <h2>Heure</h2>
        <div class="row"><input type="time" id="sim-time" aria-label="Heure"><button id="sim-now">Maintenant</button></div>
        <div class="row">${SIM_TIMES.map(([t, n]) => `<button class="small" data-time="${t}">${n}</button>`).join("")}</div>
        <label class="check"><input type="checkbox" id="sim-fast"> Une minute par seconde</label>
        <h2>Météo</h2>
        <div class="row">${SIM_WEATHER.map(([k, n], i) => `<button class="small" data-weather="${k}" aria-pressed="${i === 0}">${n}</button>`).join("")}</div>
        <h2>Réveil</h2>
        <div class="row"><button class="small" data-order="ring">Faire sonner</button><button class="small" id="sim-dawn">Lever du jour en 30 s</button></div>
        <h2>Ciel étoilé</h2>
        <div class="row"><button class="small" data-sky="stars">Cette nuit</button><button class="small" data-sky="station">Passage de la station</button></div>
        <h2>Musique</h2>
        <div class="row"><button class="small" data-order="music on">Lancer</button><button class="small" data-order="music off">Arrêter</button></div>
        <h2>Wi-Fi</h2>
        <div class="row"><button class="small" data-order="wifi off">Perdu</button><button class="small" data-order="wifi on">Retrouvé</button></div>
        <h2>Touches de l'horloge</h2>
        <div class="row"><button class="small" data-order="buttons">Tenir + et −</button></div>
        <h2>Contrôle à distance</h2>
        <div class="row"><button class="small" data-order="remote">Montrer le signe</button></div>
        <h2>Micro</h2>
        <div class="row"><button class="small" data-order="mic on">Écouté</button><button class="small" data-order="mic off">Plus écouté</button></div>
      </div></div>
    <p class="muted small">C'est le vrai écran de cette version, avec une météo, une musique, des réveils et des passages de la station inventés. Ne se voient que sur l'horloge : le son, le Bluetooth, la luminosité automatique, la fluidité et l'installation elle-même.</p>`;
  const canvas = $("#sim"), msg = $("#sim-msg"), time = $("#sim-time"), fast = $("#sim-fast");
  const here = () => canvas.isConnected;
  let sim = null, dawn = false;
  const stop = (text) => {
    sim = null;
    if (!here()) return;
    msg.textContent = text;
    msg.hidden = false;
    $$("#sim-side button, #sim-side input").forEach((b) => (b.disabled = true));
  };
  const crashed = (e) => { console.error(e); stop("Le cadran a planté : à vérifier avant d'installer cette version."); };
  const use = (fn) => { if (sim) try { return fn(sim); } catch (e) { crashed(e); } };
  $("#sim-v").onchange = () => (location.hash = `#/simulator/${encodeURIComponent($("#sim-v").value)}`);
  $("#sim-again").onclick = () => { sim = null; clearTimers(); pageSim(version).catch((e) => toast(e.message, true)); };

  // the finger
  const touch = (e, down) => use((s) => {
    const r = canvas.getBoundingClientRect();
    s.touch((e.clientX - r.left) * SIM_W / r.width, (e.clientY - r.top) * SIM_H / r.height, down);
  });
  let finger = null;
  canvas.onpointerdown = (e) => { if (finger !== null || e.button) return; finger = e.pointerId; canvas.setPointerCapture(finger); touch(e, true); };
  canvas.onpointermove = (e) => { if (e.pointerId === finger) touch(e, true); };
  canvas.onpointerup = canvas.onpointercancel = (e) => { if (e.pointerId === finger) { finger = null; touch(e, false); } };

  // the time, the weather and the rest
  const speed = (on) => use((s) => { fast.checked = on; s.setNow(s.now(), on ? 60 : 1); });
  const at = (hhmm) => use((s) => {
    const d = new Date(s.now()), [h, m] = hhmm.split(":");
    d.setHours(+h, +m, 0, 0);
    dawn = false;
    s.setNow(d);
  });
  const order = (text) => use((s) => s.order(text) || toast("Cette version ne sait pas faire ça", true));
  time.onchange = () => time.value && at(time.value);
  fast.onchange = () => { dawn = false; speed(fast.checked); };
  $("#sim-now").onclick = () => use((s) => { dawn = false; s.setNow(new Date()); speed(false); });
  $$("[data-time]").forEach((b) => (b.onclick = () => { at(b.dataset.time); if (b.dataset.time === "23:30") order("untouched"); }));
  $$("[data-order]").forEach((b) => (b.onclick = () => order(b.dataset.order)));
  // the night screen has hours; and the station shines while the Sun, down here, is still up there:
  // before dawn (and before the 07:00 alarm's own, at 06:30), or after dusk in summer
  const skyTime = (what, month) => what === "stars" ? "23:30" : month >= 4 && month <= 7 ? "22:30" : [2, 3, 8].includes(month) ? "06:00" : "06:15";
  $$("[data-sky]").forEach((b) => (b.onclick = () => { at(skyTime(b.dataset.sky, use((s) => new Date(s.now()).getMonth()))); order(b.dataset.sky); }));
  $$("[data-weather]").forEach((b) => (b.onclick = () => { order("weather " + b.dataset.weather); $$("[data-weather]").forEach((x) => x.setAttribute("aria-pressed", x === b)); }));
  // half an hour before an alarm, a minute a second, then the clock's pace again when it rings
  $("#sim-dawn").onclick = () => { order("dawn 07:00"); at("06:30"); order("untouched"); speed(true); dawn = true; };

  let s;
  try {
    const files = untar(await (await api("GET", `/api/packages/${encodeURIComponent(p.version)}/sim`, undefined, true)).arrayBuffer());
    files.set("root/etc/clock/version", new TextEncoder().encode(p.version + "\n"));
    s = await ClockSim.load(files, (l) => console.log("cadran:", l));
  } catch (e) { return stop(e.message); }
  if (!here()) return;
  try { s.start(); } catch (e) { return crashed(e); }
  sim = s;
  msg.hidden = true;
  const ctx = canvas.getContext("2d");
  const step = () => {
    if (!here() || !sim) return;	// another page, or stopped
    requestAnimationFrame(step);
    use((s) => {
      if (s.frame()) ctx.putImageData(new ImageData(s.pixels(), SIM_W, SIM_H), 0, 0);
      canvas.style.opacity = s.light() / 255;
    });
  };
  step();
  const tell = () => use((s) => {
    const d = new Date(s.now()), t = [d.getHours(), d.getMinutes()].map((n) => String(n).padStart(2, "0")).join(":");
    if (document.activeElement !== time) time.value = t;
    if (dawn && /^state=ringing$/m.test(s.read("/run/clock/alarm") || "")) { dawn = false; speed(false); }
  });
  tell();
  every(500, tell);
}

// ---- settings -------------------------------------------------------------------------------------
// The site itself: the file dropped is sent, tried and installed at once; then the site starts
// again as the new version, and the page with it.
async function pageSite() {
  const s = await api("GET", "/api/site");
  app.innerHTML = `<h1>Site</h1>
    <div class="panel"><h2>Mettre à jour le site</h2>
      ${dropZone('id="site"')}
      <p class="muted small">Fichier <span class="mono">smartclock-site-….tar.gz</span>. Le site l'essaie d'abord, s'installe, puis redémarre tout seul. Si le fichier n'est pas bon, rien ne change. Les horloges, les réveils et le mot de passe restent.</p></div>
    <div class="panel"><h2>Version installée</h2><p class="mono" id="site-version">${esc(s.version)}</p></div>
    <p class="muted small">Pour mettre à jour les horloges, c'est dans <a href="#/updates">Mises à jour</a>.</p>`;
  const field = $("#site"), z = field.closest(".drop");
  field.onchange = async () => {
    if (!field.files[0]) return;
    try {
      const { boot } = await api("GET", "/api/me");
      const { version } = await act(() => upload("/api/site", field, "Essai de la nouvelle version…"));
      field.disabled = true;
      z.classList.add("sending", "wait");
      z.style.setProperty("--sent", 1);
      zoneSays(z, "Le site redémarre…", "La page revient toute seule.");
      await siteBack(boot);
      sessionStorage.setItem("site-updated", version);
      location.reload();
    } catch (e) {
      field.disabled = false;
      z.classList.remove("sending", "wait");
      z.style.removeProperty("--sent");
      field.value = ""; // the same file can be dropped again
      zoneFile(z);
      if (e.message !== "connexion nécessaire") toast(e.message, true);
    }
  };
}
// once the site has started again: its boot isn't the one of before
async function siteBack(boot) {
  for (const end = Date.now() + 60000; Date.now() < end; await new Promise((r) => setTimeout(r, 400))) {
    const me = await fetch("/api/me", { signal: AbortSignal.timeout(3000) }).then((r) => r.json()).catch(() => null);
    if (me && me.boot !== boot) return;
  }
  throw new Error("Le site n'est pas encore revenu. Recharge la page dans une minute ; sinon, redémarre l'appli dans ZimaOS.");
}
if (sessionStorage.getItem("site-updated")) {
  toast(`Site mis à jour : version ${sessionStorage.getItem("site-updated")}`);
  sessionStorage.removeItem("site-updated");
}

// The iPhone widget: the sites it shows, and its script, ready to paste in Scriptable. The key is
// only ever shown there, once.
async function widgetPanel() {
  const el = $("#widget"), conf = await api("GET", "/api/widget/conf");
  let sites = conf.sites;
  const here = location.hostname === "localhost" || location.hostname === "127.0.0.1" ? [] : [location.origin];
  const addresses = [...new Set([...conf.addresses, ...here])];
  el.innerHTML = `<h2>Widget iPhone</h2>
    <p class="muted">Le NAS, l'horloge et tes sites sur l'écran d'accueil, avec l'app gratuite Scriptable.</p>
    <div class="form">
      <span class="label">Sites à suivre</span><div><div id="w-sites"></div>
        <div class="row"><button class="small" id="w-add">Ajouter</button><button class="small" id="w-scan">Chercher</button><button class="small primary" id="w-save">Enregistrer</button></div></div>
      <label class="label" for="w-addr">Adresses du NAS</label><div><textarea id="w-addr" class="mono" spellcheck="false">${esc(addresses.join("\n"))}</textarea>
        <div class="muted small">Une par ligne, essayées dans l'ordre. Pour hors de chez toi, ajoute celle de Tailscale (100.…) si elle manque.</div></div>
      <span class="label">Script</span><div><div class="row"><button id="w-make">${conf.has_key ? "Refaire le script" : "Créer le script"}</button>${conf.has_key ? `<button class="danger" id="w-cut">Couper l'accès</button>` : ""}</div>
        <div class="muted small">${conf.has_key ? "Un widget est déjà relié. Refaire le script le coupe : il faudra coller le nouveau." : "Il contient une clé qui permet seulement de lire ces infos."}</div></div>
    </div><div id="w-out" hidden><textarea id="w-code" class="mono" readonly rows="6" aria-label="Script du widget"></textarea>
      <div class="row"><button class="primary" id="w-copy">Copier</button><span class="muted small">Dans Scriptable : +, colle, puis ▶. Ne montre ce script à personne.</span></div></div>`;
  const draw = () => {
    $("#w-sites").innerHTML = sites.map((s, i) => `<div class="row w-site"><input type="text" maxlength="40" aria-label="Nom du site" placeholder="Nom" value="${esc(s.name)}" data-i="${i}" data-k="name"><input type="number" min="1" max="65535" aria-label="Port du site" placeholder="Port" value="${esc(s.port || "")}" data-i="${i}" data-k="port"><button class="small danger" data-drop="${i}">Retirer</button></div>`).join("") || `<p class="muted">Aucun site pour l'instant.</p>`;
    $$("#w-sites input").forEach((e) => (e.oninput = () => (sites[e.dataset.i][e.dataset.k] = e.dataset.k === "port" ? +e.value : e.value)));
    $$("#w-sites [data-drop]").forEach((b) => (b.onclick = () => { sites = sites.filter((_, i) => i !== +b.dataset.drop); draw(); }));
    $("#w-add").disabled = sites.length >= conf.max;
  };
  draw();
  $("#w-add").onclick = () => { sites.push({ name: "", port: 0 }); draw(); };
  $("#w-scan").onclick = async (e) => {
    e.target.disabled = true;
    try {
      const found = (await act(() => api("GET", "/api/widget/scan"))).filter((f) => !sites.some((s) => s.port === f.port));
      const room = found.slice(0, conf.max - sites.length);
      sites = [...sites, ...room];
      draw();
      toast(room.length ? `${plural(room.length, "site trouvé", "sites trouvés")} : vérifie les noms, puis Enregistrer` : found.length ? `${conf.max} sites au plus` : "Aucun autre site trouvé entre les ports 8100 et 8199");
    } finally { e.target.disabled = false; }
  };
  $("#w-save").onclick = () => act(() => api("PUT", "/api/widget/sites", sites), "Sites enregistrés");
  $("#w-make").onclick = async () => {
    const list = $("#w-addr").value.split(/\s+/).filter(Boolean).map((a) => a.replace(/\/+$/, ""));
    if (!list.length || list.some((a) => !/^https?:\/\/[\w.-]+(:\d+)?$/.test(a))) return toast("Vérifie les adresses : http://…:8780, une par ligne", true);
    if (conf.has_key && !confirm("Le widget déjà relié ne marchera plus tant que tu n'auras pas collé le nouveau script. Continuer ?")) return;
    const code = await act(() => api("GET", "/widget.js"));
    const { key } = await act(() => api("POST", "/api/widget/key"));
    conf.has_key = true;
    $("#w-code").value = code.replace("const ADRESSES = [];", () => `const ADRESSES = ${JSON.stringify(list)};`).replace('const CLE = "";', () => `const CLE = ${JSON.stringify(key)};`);
    $("#w-out").hidden = false;
    $("#w-copy").focus();
  };
  // the page is plain http at home, where browsers don't give navigator.clipboard
  $("#w-copy").onclick = async () => {
    const t = $("#w-code");
    t.focus(); t.setSelectionRange(0, t.value.length);
    let ok = false;
    try { if (navigator.clipboard) { await navigator.clipboard.writeText(t.value); ok = true; } else ok = document.execCommand("copy"); } catch { }
    toast(ok ? "Script copié" : "Copie refusée : le texte est sélectionné, copie-le à la main", !ok);
  };
  if ($("#w-cut")) $("#w-cut").onclick = async () => {
    if (!confirm("Couper l'accès du widget ? Il n'aura plus d'infos nouvelles.")) return;
    await act(() => api("DELETE", "/api/widget/key"), "Accès coupé");
    widgetPanel();
  };
}
async function pageSettings() {
  const clocks = await api("GET", "/api/clocks");
  app.innerHTML = `<h1>Réglages</h1>
    <div class="panel"><h2>Toutes les horloges</h2>
      <div class="row"><button id="msg">Envoyer un message</button><button id="check">Rechercher les mises à jour</button><span class="muted">${plural(clocks.length, "horloge associée", "horloges associées")}</span></div></div>
    <div class="panel"><h2>Mot de passe</h2><div class="form">
      <span class="label">Actuel</span><div><input type="password" id="old" autocomplete="current-password"></div>
      <span class="label">Nouveau</span><div><input type="password" id="new" autocomplete="new-password"></div>
      <span></span><div><button id="pw">Modifier</button></div></div></div>
    <div class="panel" id="widget"></div>
    <div class="panel"><h2>Sauvegarde</h2><p class="muted">Horloges, clés et versions dans un fichier JSON. Il donne accès aux horloges : à conserver en lieu sûr.</p>
      <a href="/api/backup"><button>Télécharger</button></a></div>
    <div class="panel"><button id="out">Se déconnecter</button></div>`;
  widgetPanel();
  $("#msg").onclick = () => messageAll(clocks);
  $("#check").onclick = async () => {
    let n = 0;
    await Promise.all(clocks.filter((c) => c.paired).map((c) => agent(c.serial, "POST", "/update", { action: "check" }).then(() => n++).catch(() => { })));
    toast(`Demandé à ${plural(n, "horloge", "horloges")}`);
  };
  $("#pw").onclick = () => act(() => api("POST", "/api/password", { old: $("#old").value, new: $("#new").value }), "Mot de passe modifié");
  $("#out").onclick = () => api("POST", "/api/logout").then(() => (location.hash = "#/login"));
}
