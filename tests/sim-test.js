// The simulated clock used as in the page (tests/test-sim.sh runs it, after sim-host.js): touched,
// its time and weather changed, its alarm rung; what it then says in its files, and its pictures.
"use strict";

(async () => {
  const { read, say, project: P, out } = host;
  let bad = 0;
  const ok = (name, good, more = "") => { say(`${good ? "ok  " : "FAIL"} ${name}${good ? "" : " " + more}`); if (!good) bad++; };
  const quiet = [];
  const files = new Map([["sim/clockface.wasm", read(host.wasm)]]);
  for (const f of ["Inter-Regular.otf", "Inter-SemiBold.otf", "InterDisplay-ExtraLight.otf"]) files.set("root/usr/share/fonts/clock/" + f, read(`${P}/userspace/clockface/fonts/${f}`));
  for (const f of ["clockface.conf", "radios.conf"]) files.set("root/etc/clock/" + f, read(`${P}/rootfs-overlay/etc/clock/${f}`));
  files.set("root/etc/clock/version", new TextEncoder().encode("2026.12.22-TEST\n"));

  const open = async (when) => {
    const s = await ClockSim.load(files, (l) => quiet.push(l));
    s.setNow(new Date(when));
    s.start();
    return s;
  };
  // let it run: ms of the real clock, as long as the animations take
  const run = (s, ms) => { let n = 0, worst = 0; for (const t = performance.now(); performance.now() - t < ms;) { const a = performance.now(); if (s.frame()) { n++; worst = Math.max(worst, performance.now() - a); } } return { n, worst }; };
  const tap = (s, x, y, wait = 600) => { s.touch(x, y, true); run(s, 60); s.touch(x, y, false); return run(s, wait); };
  const swipe = (s, x1, y1, x2, y2) => {
    s.touch(x1, y1, true);
    for (let k = 1; k <= 8; k++) { run(s, 25); s.touch(x1 + (x2 - x1) * k / 8, y1 + (y2 - y1) * k / 8, true); }
    run(s, 25);
    s.touch(x2, y2, false);
    return run(s, 700);
  };
  const shot = (s, name) => {
    const px = s.pixels(), h = "P6\n800 480\n255\n", b = new Uint8Array(h.length + 800 * 480 * 3);
    let o = 0, sum = 0;
    for (const c of h) b[o++] = c.charCodeAt(0);
    for (let i = 0; i < px.length; i += 4) for (let c = 0; c < 3; c++) { b[o++] = px[i + c]; sum += px[i + c]; }
    if (out) host.node ? host.fs.writeFileSync(`${out}/${name}.ppm`, b) : writeFile(`${out}/${name}.ppm`, b);
    return { b, mean: sum / (800 * 480 * 3) };
  };
  const differ = (a, b) => { let n = 0; for (let i = 0; i < a.b.length; i++) if (Math.abs(a.b[i] - b.b[i]) > 8) n++; return n / a.b.length; };
  const has = (s, file, re) => re.test(s.read(file) || "");

  // The parts: tests/test-sim.sh runs them all at once
  const face = (s, f) => { s.put("/var/lib/clock/face", new TextEncoder().encode(f + "\n")); run(s, 900); };
  const sky = async (k) => {
    const s = await open("2026-12-16T11:00:00");
    s.order("weather " + k);
    run(s, 5300);				// the face reads it every 5 s
    if (k === "rain") shot(s, "pluie-accueil");
    swipe(s, 700, 200, 150, 200);
    const r = run(s, 1500);
    ok(`the sky moves: ${k} (${r.n} pictures in 1.5 s, ${r.worst.toFixed(0)} ms at worst)`, r.n > 5);
    shot(s, "ciel-" + k);
  };
  const parts = {
    async finger() {			// a Wednesday morning in winter
      const s = await open("2026-12-16T10:08:30");
      run(s, 300);
      const home = shot(s, "accueil");
      ok("starts and draws", home.mean > 20);
      ok("stands still: nothing drawn", run(s, 1200).n <= 2);
      ok("publishes its look", has(s, "/run/clock/look", /^face=liquide$/m), s.read("/run/clock/look"));
      ok("the next alarm", has(s, "/run/clock/alarm-next", /^Thu 07:00$/m), s.read("/run/clock/alarm-next"));
      swipe(s, 700, 200, 150, 200);
      ok("swipe left: the forecast", differ(home, shot(s, "previsions")) > 0.2);
      swipe(s, 150, 200, 700, 200);
      ok("swipe right: the clock again", differ(home, shot(s, "retour")) < 0.05);
      swipe(s, 400, 20, 400, 300);
      ok("swipe down: the control centre", differ(home, shot(s, "centre")) > 0.2);
      swipe(s, 400, 380, 400, 100);
      ok("swipe up: it's gone", differ(home, shot(s, "centre-parti")) < 0.05);
    },
    async tabs() {			// the bar, its six buttons, and what opens over a page
      const s = await open("2026-12-16T10:08:30");
      run(s, 300);
      const seen = [shot(s, "accueil-2")];
      tap(s, 400, 60);
      const bar = shot(s, "onglets");
      ok("a tap: the bar", differ(seen[0], bar) > 0.05 && differ(seen[0], bar) < 0.6);
      for (const [name, x] of [["reveils", 82], ["meteo", 336], ["musique-vide", 463], ["minuteur-page", 590], ["reglages", 717]]) {
        const r = tap(s, x, 434, 900), p = shot(s, name);
        ok(`the tab ${name} (${r.n} pictures, ${r.worst.toFixed(0)} ms at worst)`, seen.every((q) => differ(p, q) > 0.03));
        seen.push(p);
      }
      const root = seen[seen.length - 1];
      tap(s, 336, 434, 900);
      run(s, 1500);
      const fair = shot(s, "meteo-avant");
      tap(s, 717, 434, 900);
      tap(s, 336, 434, 450);		// just arrived: what changes then isn't missed
      s.order("weather rain");
      run(s, 1600);
      ok("the weather page follows the weather while it's open", differ(fair, shot(s, "meteo-pluie")) > 0.3);
      tap(s, 717, 434, 900);
      tap(s, 303, 295, 900);
      const sec = shot(s, "matin");
      ok("a section opens", differ(root, sec) > 0.3);
      tap(s, 62, 44, 900);
      ok("its arrow comes back", differ(root, shot(s, "reglages-retour")) < 0.05);
      tap(s, 209, 434, 900);
      ok("the clock's tab: the clock, without the bar", differ(seen[0], shot(s, "horloge")) < 0.05);
    },
    async radios() {			// off for now: an alarm still set to one
      const s = await open("2026-12-16T10:08:30"), F = "/var/lib/clock/alarms";
      run(s, 300);
      tap(s, 400, 60);
      tap(s, 82, 434, 900);
      s.put(F, new TextEncoder().encode(s.read(F).replace(/^wake1=.*$/m, "wake1=radio:skyrock")));
      run(s, 1600);
      shot(s, "reveils-sans-radio");
      const on = /^alarm1=on/m.test(s.read(F));
      tap(s, 725, 75, 900);
      ok("its switch works", /^alarm1=on/m.test(s.read(F)) !== on, s.read(F));
      ok("and it's saved with the wake sounds", has(s, F, /^wake1=all$/m), s.read(F));
      tap(s, 300, 75, 900);
      tap(s, 600, 400, 900);
      shot(s, "sons-sans-radio");
    },
    async faces() {			// chosen as the agent does it
      const s = await open("2026-12-16T10:08:30");
      face(s, "face=titan\ncolour=ff9f0a\nbackground=boreal");
      ok("a choice made elsewhere", has(s, "/run/clock/look", /^face=titan$/m) && has(s, "/run/clock/look", /^background=boreal$/m), s.read("/run/clock/look"));
      shot(s, "titan");
      for (const f of ["monde", "solaire", "modulaire", "anneaux"]) { face(s, "face=" + f); shot(s, f); }
      const e = await open("2026-07-14T15:00:00");	// summer time, but not in Sydney
      face(e, "face=monde");
      shot(e, "monde-ete");
    },
    async orders() {
      const s = await open("2026-12-16T11:00:00");
      for (const [k, re] of [["sunny", /21°/], ["cloudy", /Couvert/], ["rain-soon", /Couvert/], ["rain", /Pluie/], ["storm", /Orage/], ["snow", /−1°  Neige/], ["fog", /Brouillard/], ["windy", /Vent/], ["partly", /Éclaircies/]]) {
        ok(`weather ${k}`, s.order("weather " + k) && has(s, "/run/clock/weather", re), s.read("/run/clock/weather"));
      }
      ok("an unknown order is refused", !s.order("weather plague") && !s.order("dance"));
      ok("music on", s.order("music on") && has(s, "/run/clock/media", /^state=playing$/m));
      run(s, 900);
      shot(s, "musique");
      ok("music off", s.order("music off") && has(s, "/run/clock/media", /^state=idle$/m));
      s.order("timer 2");
      run(s, 3500);
      ok("the timer rings", has(s, "/run/clock/timer", /^state=ringing$/m), s.read("/run/clock/timer"));
      shot(s, "minuteur");
    },
    async wifi() {			// lost: the clock's own, by a QR code
      const s = await open("2026-12-16T10:08:30"), own = () => s.read("/run/clock/wifi-ap");
      run(s, 300);
      ok("lost: the clock's own opens", s.order("wifi off") && /^ssid=SmartClock-/m.test(own()) && has(s, "/run/clock/notice", /^text=Wi-Fi perdu : touche ici/m), own());
      run(s, 1300);
      const lost = shot(s, "wifi-perdu");
      tap(s, 400, 50, 1500);
      const qr = shot(s, "wifi-qr");
      ok("the banner: the code", differ(lost, qr) > 0.3 && s.read("/run/clock/notice") === null, differ(lost, qr).toFixed(2));
      s.order("untouched 110");		// Réglages go back to the clock after 120
      run(s, 12000);
      ok("it stays while the phone is used", differ(qr, shot(s, "wifi-qr-reste")) < 0.02);
      tap(s, 690, 418, 900);
      shot(s, "wifi-ok");
      ok("OK keeps it open", own() !== null);
      s.order("untouched 110");
      run(s, 12000);
      ok("put away, Réglages go back as ever", differ(lost, shot(s, "wifi-heure")) < 0.3);
      ok("(there again)", s.order("wifi off"));
      run(s, 1300);
      tap(s, 400, 50, 1500);
      tap(s, 690, 418, 900);
      tap(s, 692, 132, 1500);
      ok("QR code: again", differ(qr, shot(s, "wifi-qr-2")) < 0.02);
      ok("found again", s.order("wifi on") && own() === null);
      run(s, 1300);
      ok("the code goes", differ(qr, shot(s, "wifi-retrouve")) > 0.3);
    },
    async night() {			// untouched, then a touch
      const s = await open("2026-12-16T23:10:00");
      s.order("untouched");
      run(s, 2500);
      const n = shot(s, "nuit");
      ok("the night screen: nearly black", n.mean < 12 && s.read("/run/clock/nightscreen") !== null, `mean ${n.mean.toFixed(1)}`);
      tap(s, 400, 240);
      ok("a touch brings the clock back", s.read("/run/clock/nightscreen") === null && shot(s, "nuit-touche").mean > 20);
    },
    async stars() {			// the night screen with the sky, then the space station over it
      const s = await open("2026-12-16T23:10:00");
      s.put("/var/lib/clock/face", new TextEncoder().encode("face=titan\nstars=0\n"));
      ok("the sky, chosen", s.order("stars") && has(s, "/var/lib/clock/face", /^stars=1$/m) && !has(s, "/var/lib/clock/face", /^stars=0$/m)
        && has(s, "/var/lib/clock/face", /^face=titan$/m), s.read("/var/lib/clock/face"));
      run(s, 2500);
      const n = shot(s, "ciel-nuit");
      ok("the night screen with the stars", has(s, "/run/clock/nightscreen", /^2$/m) && n.mean > 1 && n.mean < 14, `mean ${n.mean.toFixed(1)}`);
      const still = run(s, 1500);
      ok(`it hardly moves (${still.n} pictures in 1.5 s)`, still.n <= 3);
      const turned = swipe(s, 300, 200, 650, 220);
      const e = shot(s, "ciel-ailleurs");
      ok(`a slide looks elsewhere (${turned.worst.toFixed(0)} ms at worst)`, s.read("/run/clock/nightscreen") !== null && differ(n, e) > 0.02, differ(n, e).toFixed(3));
      tap(s, 400, 240);
      ok("a touch brings the clock back", s.read("/run/clock/nightscreen") === null && shot(s, "ciel-touche").mean > 20);
      const t = await open("2026-12-16T23:10:00");
      ok("the station", t.order("station") && has(t, "/var/lib/clock/iss.tle", /^1 25544U.{61}\n2 25544 .{61}$/m), t.read("/var/lib/clock/iss.tle"));
      run(t, 1500);
      const a = shot(t, "station-1");
      t.setNow(new Date("2026-12-16T23:14:00"));
      run(t, 6500);				// it's followed
      ok("it comes over", differ(a, shot(t, "station-2")) > 0.02);
      t.setNow(new Date("2026-12-16T23:40:00"));
      run(t, 6500);
      const u = await open("2026-12-16T23:40:00");
      u.order("stars");
      run(u, 2500);
      const d = differ(shot(u, "ciel-23h40"), shot(t, "station-3"));
      // the same stars in the same places; some names stay on the side they had
      ok("then the south again", d < 0.045 && differ(shot(t, "station-3"), a) > 0.1, d.toFixed(3));
    },
    async morning() {			// the dawn, the alarm, and the summary once it's stopped
      const s = await open("2026-12-17T06:45:00");
      s.order("dawn 07:00");
      run(s, 3000);
      shot(s, "aube");
      ok("the dawn", s.read("/run/clock/dawn") !== null);
      s.setNow(new Date("2026-12-17T06:59:58"));
      run(s, 3500);
      ok("the alarm rings at its time", has(s, "/run/clock/alarm", /^state=ringing$/m), s.read("/run/clock/alarm"));
      shot(s, "sonne");
      tap(s, 250, 400);
      ok("Répéter", has(s, "/run/clock/alarm", /^state=snoozed$/m), s.read("/run/clock/alarm"));
      s.order("ring");
      run(s, 1200);
      tap(s, 600, 400, 1500);
      ok("Arrêter", has(s, "/run/clock/alarm", /^state=idle$/m), s.read("/run/clock/alarm"));
      shot(s, "bilan");
      s.setNow(new Date("2026-12-17T06:40:00"), 120);	// the page's fast clock, twice as fast
      run(s, 11500);
      ok("a fast clock doesn't miss the alarm", has(s, "/run/clock/alarm", /^state=ringing$/m), s.read("/run/clock/alarm") + new Date(s.now()));
    },
    async volume() {			// one volume: it rises with the alarm, until it's changed
      const s = await open("2026-12-17T06:45:00"), vol = () => +(s.read("/run/clock/volume") || "-1");
      run(s, 300);
      ok("the volume at the start", vol() === 60, vol());
      s.order("ring");
      run(s, 400);
      const low = vol();
      ok("the alarm starts lower", low < 55 && low >= 0, low);
      run(s, 5000);
      ok("it rises", vol() > low, `${low} then ${vol()}`);
      tap(s, 600, 400, 1500);
      ok("Arrêter: the volume is back", vol() === 60, vol());
      tap(s, 710, 50, 900);		// the summary's OK
      s.order("ring");
      run(s, 1200);
      swipe(s, 560, 272, 243, 272);
      const mine = vol();
      ok("lowered while it rings", mine > 20 && mine < 30 && has(s, "/run/clock/alarm", /^state=ringing$/m), mine);
      shot(s, "sonne-plus-bas");
      run(s, 4000);
      ok("it stays so", vol() === mine, vol());
      tap(s, 250, 400);
      ok("and after Répéter", vol() === mine && has(s, "/run/clock/alarm", /^state=snoozed$/m), vol());
    },
    async settings() {			// Répéter's length, and the USB port
      const s = await open("2026-12-16T10:08:30"), usb = () => (s.read("/run/clock/usb") || "").trim().split("\n").join(" ");
      run(s, 300);
      ok("9 minutes at the start", has(s, "/var/lib/clock/alarms", /^snooze=9$/m), s.read("/var/lib/clock/alarms"));
      tap(s, 400, 60);
      tap(s, 717, 434, 900);
      tap(s, 303, 295, 900);
      tap(s, 722, 413, 300);
      tap(s, 722, 413, 1200);
      ok("Répéter: 12 minutes", has(s, "/var/lib/clock/alarms", /^snooze=12$/m), s.read("/var/lib/clock/alarms"));
      shot(s, "repeter");
      tap(s, 62, 44, 900);
      s.order("ring");
      run(s, 1200);
      shot(s, "sonne-12-min");
      const at = s.now() / 1000;
      tap(s, 250, 400);
      const left = +(/^snooze_until=(\d+)$/m.exec(s.read("/run/clock/alarm")) || [0, 0])[1] - at;
      ok("it rings again after them", left > 715 && left < 725, left);
      s.order("ring");
      run(s, 1200);
      tap(s, 600, 400, 1500);
      tap(s, 710, 50, 900);		// the summary's OK
      ok("the USB port: a computer's at the start", usb() === "mode=pc state=pc", usb());
      tap(s, 400, 60);
      tap(s, 717, 434, 900);
      tap(s, 690, 295, 900);
      const before = shot(s, "appareil");
      tap(s, 700, 412, 900);
      ok("Chargeur: asked first", usb() === "mode=pc state=pc" && differ(before, shot(s, "usb-question")) > 0.2, usb());
      tap(s, 230, 332, 900);
      ok("Annuler", usb() === "mode=pc state=pc" && differ(before, shot(s, "usb-annule")) < 0.02, usb());
      tap(s, 700, 412, 900);
      tap(s, 538, 332, 1500);
      ok("a charger", usb() === "mode=charger state=charger", usb());
      shot(s, "usb-chargeur");
      tap(s, 592, 412, 1500);
      ok("the files", usb() === "mode=files state=files", usb());
      shot(s, "usb-fichiers");
      tap(s, 484, 412, 1500);
      ok("a computer's again", usb() === "mode=pc state=pc", usb());
      tap(s, 62, 44, 900);
      tap(s, 62, 44, 900);
      ok("+ and - held: the files", s.order("buttons") && usb() === "mode=files state=files" && has(s, "/run/clock/notice", /^text=.*Branche le PC/m), s.read("/run/clock/notice"));
      run(s, 1200);
      shot(s, "touches");
      ok("+ and - held again: a computer's", s.order("buttons") && usb() === "mode=pc state=pc" && has(s, "/run/clock/notice", /^text=.*terminé/m), s.read("/run/clock/notice"));
    },
    async afar() {			// the sign of a clock used from the dashboard, and the setting that forbids it
      const s = await open("2026-12-16T11:00:00");
      run(s, 400);
      const home = shot(s, "distance-avant");
      ok("used from the dashboard", s.order("remote"));
      run(s, 700);
      const words = differ(home, shot(s, "distance-signe"));
      ok("its sign", words > 0.005 && words < 0.05, words);
      run(s, 3600);
      const dot = differ(home, shot(s, "distance-point"));
      ok("only a dot, after a moment", dot > 0.0002 && dot < 0.002, dot);
      run(s, 5000);
      const left = differ(home, shot(s, "distance-apres"));
      ok("then nothing", left < 0.0002, left);
      tap(s, 400, 60);
      tap(s, 717, 434, 900);
      tap(s, 690, 295, 900);
      swipe(s, 300, 420, 300, 110);
      swipe(s, 300, 420, 300, 110);
      const page = shot(s, "distance-reglage");
      tap(s, 714, 212, 900);
      ok("forbidden in Appareil", has(s, "/var/lib/clock/face", /^remote=0$/m) && has(s, "/run/clock/look", /^remote=0$/m), s.read("/var/lib/clock/face"));
      const off = shot(s, "distance-interdit");
      s.order("remote");
      run(s, 700);
      ok("then no sign", differ(off, shot(s, "distance-interdit-signe")) < 0.0002);
      tap(s, 714, 212, 900);
      ok("allowed again", has(s, "/var/lib/clock/face", /^remote=1$/m) && differ(page, shot(s, "distance-permis")) < 0.002, s.read("/var/lib/clock/face"));
    },
    async heard() {			// the sign of a clock whose microphones are listened to, and the setting
      const s = await open("2026-12-16T11:00:00");
      run(s, 400);
      const home = shot(s, "micro-avant");
      ok("listened to", s.order("mic on"));
      run(s, 6000);
      const words = differ(home, shot(s, "micro-signe"));
      ok("said, for as long as it lasts", words > 0.005 && words < 0.05, words);
      s.order("mic off");
      run(s, 3400);
      ok("then nothing", differ(home, shot(s, "micro-apres")) < 0.0002);
      ok("never by default", has(s, "/run/clock/look", /^mic=0$/m));
      tap(s, 400, 60);
      tap(s, 717, 434, 900);
      tap(s, 690, 295, 900);
      swipe(s, 300, 420, 300, 110);
      swipe(s, 300, 420, 300, 110);
      shot(s, "micro-reglage");
      tap(s, 714, 322, 900);
      ok("allowed in Appareil", has(s, "/var/lib/clock/face", /^mic=1$/m) && has(s, "/run/clock/look", /^mic=1$/m), s.read("/var/lib/clock/face"));
    },
    async broken() {			// what the page can say of a package it can't run
      const no = async (name, change, re) => {
        const f = new Map(files);
        change(f);
        let e = null;
        try { (await ClockSim.load(f)).start(); } catch (x) { e = x; }
        ok(name, e !== null && re.test(e.message), String(e));
      };
      await no("no simulator in the package", (f) => f.delete("sim/clockface.wasm"), /pas de simulateur/);
      await no("a face that stops at once", (f) => f.delete("root/usr/share/fonts/clock/Inter-Regular.otf"), /arrêté \(1\)/);
      const s = await open("2026-12-16T11:00:00");
      s.x = { ...s.x, sim_do: () => 0 };
      ok("an order of a newer page", !s.order("sparkle"));
    },
    rain: () => sky("rain"), snow: () => sky("snow"), sunny: () => sky("sunny"), storm: () => sky("storm"),
  };
  await parts[host.part]();

  if (quiet.length) say("the face said:\n  " + [...new Set(quiet)].join("\n  "));
  say(bad ? `FAIL: ${bad}` : "PASS");
  if (bad) host.node ? (process.exitCode = 1) : quit(1);
})().catch((e) => { host.say(`FAIL ${e}\n${e.stack}`); host.node ? (process.exitCode = 1) : quit(1); });
if (!host.node) drainMicrotasks();
