// The finger and the sound of the dashboard's À distance page (web/remote.js), without a browser: what's
// sent to a clock, with a network that takes its time or fails, and when what it hears is played. Run by tests/test-remote.sh.
"use strict";

(async () => {
  const say = typeof print === "function" ? print : console.log;
  let bad = 0;
  const same = (name, got, want) => {
    const good = JSON.stringify(got) === JSON.stringify(want);
    say(`${good ? "ok  " : "FAIL"} ${name}${good ? "" : `: ${JSON.stringify(got)}, not ${JSON.stringify(want)}`}`);
    if (!good) bad++;
  };
  // the network: what it was given, and arrived() or failed() when the test says so
  const open = () => {
    const n = { sent: [], flying: 0, most: 0, lost: [], time: 0 };
    let end;
    n.finger = new RemoteFinger((points) => {
      n.sent.push(points);
      n.most = Math.max(n.most, ++n.flying);
      return new Promise((ok, no) => (end = { ok, no })).finally(() => n.flying--);
    }, (e) => n.lost.push(e.message), () => n.time);
    const after = async () => { for (let i = 0; i < 8; i++) await null; };
    n.arrived = () => { end.ok(); return after(); };
    n.failed = () => { end.no(new Error("coupé")); return after(); };
    return n;
  };

  let n = open();
  n.finger.at(400, 300, true);
  same("a press goes at once", n.sent, [[[400, 300, 1]]]);
  n.finger.at(400, 300, false);
  same("one request at a time", n.sent.length, 1);
  await n.arrived();
  same("then the lift", n.sent[1], [[400, 300, 0]]);
  await n.arrived();
  same("and nothing more", n.sent.length, 2);

  // a slide while the network is busy: a place every 30 ms, in order, the last one always there
  n = open();
  n.finger.at(100, 200, true);
  for (let i = 1; i <= 12; i++) { n.time += 10; n.finger.at(100 + i * 10, 200, true); }
  n.finger.at(225, 200, false);
  await n.arrived();
  const slide = n.sent[1];
  same("a slide's places are few", slide.length <= 6, true);
  same("in order", slide.every((p, i) => !i || p[0] >= slide[i - 1][0]), true);
  same("its last place, then the lift", slide.slice(-2), [[220, 200, 1], [225, 200, 0]]);
  same("never two requests at once", n.most, 1);

  // two quick taps while it's busy: both are there
  n = open();
  n.finger.at(1, 1, true);
  n.finger.at(1, 1, false);
  n.finger.at(2, 2, true);
  n.finger.at(3, 3, true);
  n.finger.at(3, 3, false);
  await n.arrived();
  same("no press or lift is skipped", n.sent[1], [[1, 1, 0], [2, 2, 1], [3, 3, 1], [3, 3, 0]]);

  // a finger that stays: the clock lets go of one it hears nothing of
  n = open();
  n.finger.hold();
  same("nothing to hold", n.sent.length, 0);
  n.finger.at(50, 60, true);
  n.finger.hold();
  same("still on its way: no need to say it again", n.sent.length, 1);
  await n.arrived();
  n.finger.hold();
  same("it's still there", n.sent[1], [[50, 60, 1]]);
  n.finger.at(50, 60, false);
  await n.arrived();
  await n.arrived();
  n.finger.hold();
  same("lifted: nothing to hold", n.sent.length, 3);

  // the network fails: said once, the rest of that touch is forgotten, the next one goes
  n = open();
  n.finger.at(10, 10, true);
  n.time += 100;
  n.finger.at(20, 10, true);
  await n.failed();
  same("said", n.lost, ["coupé"]);
  n.finger.at(30, 10, true);
  n.finger.hold();
  n.finger.at(30, 10, false);
  same("the rest of that touch is forgotten", n.sent.length, 1);
  n.finger.at(40, 10, true);
  same("the next one goes", n.sent[1], [[40, 10, 1]]);

  // beside the picture, between two dots, and a page that has fallen far behind
  n = open();
  n.finger.at(-5.2, 900, true);
  same("always on the screen", n.sent[0], [[0, 479, 1]]);
  for (let i = 0; i < 200; i++) { n.time += 40; n.finger.at(i + 0.6, 100, true); }
  n.finger.at(300, 100, false);
  await n.arrived();
  same("no more than the clock takes at once", n.sent[1].length <= 64, true);
  await n.arrived();
  same("and the lift still comes last", (n.sent[2] || n.sent[1]).slice(-1), [[300, 100, 0]]);

  // the microphones' sound: pieces of a tenth of a second, played one after the other
  let line = new SoundLine(), at = [];
  const close = (name, got, want) => same(name, got.map((v) => v === null ? v : Math.round(v * 1000) / 1000), want);
  close("a little late, on purpose", [line.place(10, 0.1)], [10.25]);
  close("then without a gap", [line.place(10.1, 0.1), line.place(10.23, 0.1), line.place(10.28, 0.1)], [10.35, 10.45, 10.55]);
  close("after a silence of the network, a little late again", [line.place(12, 0.1), line.place(12.1, 0.1)], [12.25, 12.35]);
  line = new SoundLine();
  for (let i = 0; i < 12; i++) at.push(line.place(20, 0.1)); // all that waited comes at once
  same("what makes it lag is skipped", [at.filter((v) => v !== null).length < 8, at[at.length - 1]], [true, null]);
  close("and it goes on where it was", [line.place(20.5, 0.1)], [Math.round((at.filter((v) => v !== null).pop() + 0.1) * 1000) / 1000]);

  say(bad ? "FAIL" : "PASS");
})().catch((e) => (typeof print === "function" ? print : console.log)("FAIL " + e + "\n" + e.stack));
