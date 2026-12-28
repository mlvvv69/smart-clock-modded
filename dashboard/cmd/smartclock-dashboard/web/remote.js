// Two things of the À distance page (app.js) that don't need a browser: tests/test-remote.sh.
//
// A finger on a clock's live picture (the À distance page, in app.js), sent to that clock. One
// request at a time, so that what it does arrives in order: meanwhile its places wait, a move every
// 30 ms at most (the clock doesn't look more often), but every press and every lift.
"use strict";

class RemoteFinger {
  // send([[x, y, 1 or 0], ...]) gives a promise; lost(error) is told when it fails
  constructor(send, lost, now = () => performance.now()) {
    Object.assign(this, { send, lost, now, waiting: [], busy: false, down: false, last: null, dropped: false });
  }

  at(x, y, down) {
    const move = down && this.down;
    if (this.dropped && (move || !down)) { this.down = down; return; } // what's left of a touch that was lost
    if (!down && !this.down) return;
    this.dropped = false;
    this.down = down;
    const p = [Math.max(0, Math.min(799, Math.floor(x))), Math.max(0, Math.min(479, Math.floor(y))), down ? 1 : 0];
    const w = this.waiting, before = w[w.length - 1], t = this.now();
    this.last = p;
    if (move && before && before.move && t - before.t < 30) before.p = p;
    else w.push({ p, move, t });
    if (w.length > 40) { // far behind: it goes straighter
      const i = w.findIndex((a, k) => a.move && w[k + 1] && w[k + 1].move);
      if (i >= 0) w.splice(i, 1);
    }
    this.flush();
  }

  // a finger that stays, said again from time to time: the clock lets go of one it hears nothing of
  hold() {
    if (!this.down || this.busy || this.dropped || this.waiting.length) return;
    this.waiting.push({ p: this.last, move: true, t: this.now() });
    this.flush();
  }

  async flush() {
    if (this.busy) return;
    this.busy = true;
    try {
      while (this.waiting.length) await this.send(this.waiting.splice(0, 64).map((a) => a.p));
    } catch (e) {
      this.waiting = [];
      this.dropped = this.down;
      this.lost(e);
    }
    this.busy = false;
  }
}

// When each piece of what a clock's microphones hear is played: just after the one before, and always
// a little late, as the network doesn't bring them evenly
class SoundLine {
  constructor(late = 0.25) { Object.assign(this, { late, end: 0 }); }

  // a piece that lasts this long (seconds), here now: when to play it; null: skip it, the sound has
  // fallen behind what goes on there
  place(now, seconds) {
    if (this.end < now) this.end = now + this.late;
    if (this.end > now + this.late + 0.4) return null;
    const at = this.end;
    this.end += seconds;
    return at;
  }
}
