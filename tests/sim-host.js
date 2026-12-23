// The simulator without a browser, for tests/test-sim.sh: the dashboard's own sim.js, in node or in
// macOS's jsc, on the files of a package.
//   ... sim-host.js PROJECT WASM PART [OUT]     (jsc: after --)
// Gives a global `host`: read(path) -> bytes, say(text), and the names above.
"use strict";

var host = (() => {
  const node = typeof process !== "undefined" && process.versions && process.versions.node;
  const args = node ? process.argv.slice(2) : arguments_();
  function arguments_() { return [...globalThis.arguments]; }
  if (!node) {			// what a browser has and jsc doesn't
    const utf8 = (s) => unescape(encodeURIComponent(s));
    globalThis.TextEncoder = class { encode(s) { return Uint8Array.from(utf8(s), (c) => c.charCodeAt(0)); } };
    globalThis.TextDecoder = class {
      decode(b) {
        let s = "";
        for (let i = 0; i < b.length; i += 4096) s += String.fromCharCode(...b.subarray(i, i + 4096));
        try { return decodeURIComponent(escape(s)); } catch { return s; }
      }
    };
    globalThis.performance = { now: () => preciseTime() * 1000 };
  }
  const fs = node ? require("fs") : null;
  const read = (p) => node ? new Uint8Array(fs.readFileSync(p)) : readFile(p, "binary");
  const say = (s) => node ? console.log(s) : print(s);
  const [project, wasm, part, out] = args;
  const web = project + "/dashboard/cmd/smartclock-dashboard/web/";
  if (node) globalThis.eval(fs.readFileSync(web + "sim.js", "utf8") + "\nglobalThis.ClockSim = ClockSim;");
  else load(web + "sim.js");
  return { read, say, project, wasm, part, out, node, fs };
})();
