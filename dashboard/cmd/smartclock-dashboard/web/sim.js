// A clock in the page: runs the clock face of an update package (sim/clockface.wasm, made from
// userspace/clockface/web/web.c, where what the two say to each other is written down). This is
// the machine around it, without the page: a small file system in memory, the time, and WASI,
// the few calls its C library needs. It reaches nothing else: no network, no page, no clock.
"use strict";

const SIM_API = 1;
const SIM_W = 800, SIM_H = 480;

// The files of a tar (what /api/packages/VERSION/sim sends): name -> bytes
function untar(buf) {
  const b = new Uint8Array(buf), files = new Map(), text = new TextDecoder();
  const field = (o, n) => text.decode(b.subarray(o, o + n)).replace(/\0.*$/s, "");
  for (let o = 0; o + 512 <= b.length && b[o];) {
    const size = parseInt(field(o + 124, 12), 8) || 0, kind = b[o + 156];
    if (kind === 0 || kind === 48) files.set(field(o, 100).replace(/^\.\//, ""), b.slice(o + 512, o + 512 + size));
    o += 512 + Math.ceil(size / 512) * 512;
  }
  return files;
}

class ClockSim {
  // files: untar's. log: what the face prints
  static async load(files, log = () => { }) {
    const code = files.get("sim/clockface.wasm");
    if (!code) throw new Error("Ce paquet n'a pas de simulateur");
    const s = new ClockSim(log);
    for (const [name, data] of files) if (name.startsWith("root/")) s.put(name.slice(4), data);
    const { instance } = await WebAssembly.instantiate(code, { wasi_snapshot_preview1: s.wasi(), sim: { utc_offset: (t) => -60 * new Date(t * 1000).getTimezoneOffset() } });
    s.x = instance.exports;
    if (!s.x.sim_api || s.x.sim_api() !== SIM_API) throw new Error("Simulateur d'une autre version : mets le tableau de bord à jour");
    return s;
  }

  constructor(log) {
    this.log = log;
    this.base = this.from = Date.now();	// the clock's time is base, when this computer's is from,
    this.speed = 1;			// and goes this fast
    this.files = new Map();	// path -> { data, size, mtime }
    this.dirs = new Set(["/"]);
    this.fds = new Map([[3, { dir: "/", root: true }]]);
    this.stamp = 0n;
    this.line = "";
    ["/run/clock", "/var/lib/clock", "/etc/clock", "/usr/local/share/clock/wake"].forEach((d) => this.mkdir(d));
  }

  // ---- the clock, for the page
  start() {
    this.x._initialize();
    if (this.x.sim_start()) throw new Error("Le cadran n'a pas démarré");
  }
  now() { return this.base + (Date.now() - this.from) * this.speed; }
  setNow(date, speed = this.speed) { this.base = +date; this.from = Date.now(); this.speed = speed; }
  frame() { return this.x.sim_frame() !== 0; }
  touch(x, y, down) { this.x.sim_touch(Math.round(x), Math.round(y), down ? 1 : 0); }
  light() { return this.x.sim_light(); }
  pixels() { return new Uint8ClampedArray(this.x.memory.buffer, this.x.sim_pixels(), SIM_W * SIM_H * 4); }
  order(text) {			// false: a face that doesn't know it
    const p = this.x.sim_buf(), t = new TextEncoder().encode(text).subarray(0, 4000);
    const m = new Uint8Array(this.x.memory.buffer);
    m.set(t, p);
    m[p + t.length] = 0;
    return this.x.sim_do() === 1;
  }

  // ---- files
  mkdir(d) { for (let p = d; p && p !== "/"; p = p.slice(0, p.lastIndexOf("/"))) this.dirs.add(p); }
  put(path, data) {
    this.mkdir(path.slice(0, path.lastIndexOf("/")));
    this.files.set(path, { data, size: data.length, mtime: this.time() });
  }
  read(path) {
    const f = this.files.get(path);
    return f ? new TextDecoder().decode(f.data.subarray(0, f.size)) : null;
  }
  time() {			// ns; never the same twice: the face looks for a new time to read a file again
    this.stamp = (this.stamp + 1n) % 1000n;
    return BigInt(Math.floor(this.now() * 1000)) * 1000n + this.stamp;
  }

  // ---- WASI (preview 1), what a C library without a system needs
  wasi() {
    const OK = 0, BADF = 8, EXIST = 20, INVAL = 28, ISDIR = 31, NOENT = 44, NOTDIR = 54;
    const text = new TextDecoder(), bytes = new TextEncoder();
    const mem = () => new DataView(this.x.memory.buffer);
    const u8 = (p, n) => new Uint8Array(this.x.memory.buffer, p, n);
    const path = (fd, p, n) => {
      const base = (this.fds.get(fd) || {}).dir, out = [];
      if (base === undefined) return null;
      for (const part of (base + "/" + text.decode(u8(p, n))).split("/")) {
        if (part === "..") out.pop();
        else if (part && part !== ".") out.push(part);
      }
      return "/" + out.join("/");
    };
    const stat = (p, st) => {
      const f = this.files.get(p), dir = this.dirs.has(p), m = mem();
      if (!f && !dir) return NOENT;
      u8(st, 64).fill(0);
      m.setUint8(st + 16, dir ? 3 : 4);
      m.setBigUint64(st + 24, 1n, true);
      if (f) {
        m.setBigUint64(st + 32, BigInt(f.size), true);
        for (const o of [40, 48, 56]) m.setBigUint64(st + o, f.mtime, true);
      }
      return OK;
    };
    const vecs = (p, n) => Array.from({ length: n }, (_, i) => [mem().getUint32(p + 8 * i, true), mem().getUint32(p + 8 * i + 4, true)]);
    const print = (s) => {
      const lines = (this.line + s).split("\n");
      this.line = lines.pop();
      lines.forEach((l) => this.log(l));
    };
    return {
      environ_sizes_get: (n, size) => { mem().setUint32(n, 0, true); mem().setUint32(size, 0, true); return OK; },
      environ_get: () => OK,
      clock_time_get: (id, _precision, p) => {
        mem().setBigUint64(p, id === 0 ? BigInt(Math.floor(this.now() * 1000)) * 1000n : BigInt(Math.floor(performance.now() * 1000)) * 1000n, true);
        return OK;
      },
      proc_exit: (code) => { throw new Error(`Le cadran s'est arrêté (${code})`); },
      fd_prestat_get: (fd, p) => {
        if (!(this.fds.get(fd) || {}).root) return BADF;
        mem().setUint32(p, 0, true);
        mem().setUint32(p + 4, 1, true);
        return OK;
      },
      fd_prestat_dir_name: (_fd, p) => { u8(p, 1)[0] = 47; return OK; },
      fd_fdstat_get: (fd, p) => {
        const f = this.fds.get(fd);
        if (!f && fd > 2) return BADF;
        u8(p, 24).fill(0);
        mem().setUint8(p, !f ? 2 : f.dir !== undefined ? 3 : 4);
        mem().setUint16(p + 2, f && f.append ? 1 : 0, true);
        mem().setBigUint64(p + 8, 0x1fffffffn, true);
        mem().setBigUint64(p + 16, 0x1fffffffn, true);
        return OK;
      },
      fd_fdstat_set_flags: () => OK,
      path_open: (dir, _dirflags, p, n, how, _rights, _inherit, flags, out) => {
        const name = path(dir, p, n), CREAT = 1, DIRECTORY = 2, EXCL = 4, TRUNC = 8;
        if (name === null) return BADF;
        let f = this.files.get(name), fd = 4;
        while (this.fds.has(fd)) fd++;
        if (this.dirs.has(name)) {
          if (how & CREAT) return ISDIR;
          this.fds.set(fd, { dir: name });
        } else {
          if (how & DIRECTORY) return f ? NOTDIR : NOENT;
          if (!f && !(how & CREAT)) return NOENT;
          if (f && how & CREAT && how & EXCL) return EXIST;
          if (!f) {
            if (!this.dirs.has(name.slice(0, name.lastIndexOf("/")) || "/")) return NOENT;
            this.files.set(name, f = { data: new Uint8Array(256), size: 0, mtime: this.time() });
          } else if (how & TRUNC) {
            f.data = new Uint8Array(256);
            f.size = 0;
            f.mtime = this.time();
          }
          this.fds.set(fd, { file: f, pos: 0, append: (flags & 1) !== 0 });
        }
        mem().setUint32(out, fd, true);
        return OK;
      },
      fd_close: (fd) => this.fds.delete(fd) ? OK : BADF,
      fd_read: (fd, p, n, out) => {
        const o = this.fds.get(fd);
        let got = 0;
        if (!o || !o.file) return fd === 0 ? (mem().setUint32(out, 0, true), OK) : BADF;
        for (const [at, len] of vecs(p, n)) {
          const part = o.file.data.subarray(o.pos, Math.min(o.pos + len, o.file.size));
          u8(at, part.length).set(part);
          o.pos += part.length;
          got += part.length;
          if (part.length < len) break;
        }
        mem().setUint32(out, got, true);
        return OK;
      },
      fd_write: (fd, p, n, out) => {
        const o = this.fds.get(fd);
        let put = 0;
        if (!o && (fd < 1 || fd > 2)) return BADF;
        if (o && !o.file) return BADF;
        for (const [at, len] of vecs(p, n)) {
          const part = u8(at, len);
          put += len;
          if (!o) { print(text.decode(part)); continue; }
          const f = o.file;
          if (o.append) o.pos = f.size;
          if (o.pos + len > f.data.length) {
            const more = new Uint8Array(Math.max(f.data.length * 2, o.pos + len));
            more.set(f.data.subarray(0, f.size));
            f.data = more;
          }
          f.data.set(part, o.pos);
          o.pos += len;
          f.size = Math.max(f.size, o.pos);
          f.mtime = this.time();
        }
        mem().setUint32(out, put, true);
        return OK;
      },
      fd_seek: (fd, by, whence, out) => {
        const o = this.fds.get(fd);
        if (!o || !o.file) return BADF;
        const to = Number(by) + (whence === 1 ? o.pos : whence === 2 ? o.file.size : 0);
        if (to < 0) return INVAL;
        o.pos = to;
        mem().setBigUint64(out, BigInt(to), true);
        return OK;
      },
      fd_readdir: (fd, p, len, from, out) => {
        const d = (this.fds.get(fd) || {}).dir;
        if (d === undefined) return BADF;
        const under = d === "/" ? "/" : d + "/";
        const inside = (n) => n.startsWith(under) && n !== "/" && !n.slice(under.length).includes("/");
        const all = [[".", 3], ["..", 3], ...[...this.dirs].filter(inside).map((n) => [n.slice(under.length), 3]), ...[...this.files.keys()].filter(inside).map((n) => [n.slice(under.length), 4])];
        let used = 0;
        for (let i = Number(from); i < all.length && used < len; i++) {
          const name = bytes.encode(all[i][0]), e = new Uint8Array(24 + name.length), v = new DataView(e.buffer);
          v.setBigUint64(0, BigInt(i + 1), true);
          v.setBigUint64(8, BigInt(i + 1), true);
          v.setUint32(16, name.length, true);
          v.setUint8(20, all[i][1]);
          e.set(name, 24);
          const part = e.subarray(0, len - used);	// cut short: it asks again from there
          u8(p + used, part.length).set(part);
          used += part.length;
        }
        mem().setUint32(out, used, true);
        return OK;
      },
      path_filestat_get: (dir, _flags, p, n, st) => {
        const name = path(dir, p, n);
        return name === null ? BADF : stat(name, st);
      },
      path_rename: (from, p, n, to, p2, n2) => {
        const a = path(from, p, n), b = path(to, p2, n2), f = a && this.files.get(a);
        if (!f || !b) return NOENT;
        this.files.delete(a);
        this.files.set(b, f);
        return OK;
      },
      path_unlink_file: (dir, p, n) => {
        const name = path(dir, p, n);
        return name && this.files.delete(name) ? OK : NOENT;
      },
    };
  }
}
