#!/bin/sh
# The dashboard's simulator, without a browser: the clock face of a package, run by the dashboard's
# own sim.js in node or in macOS's jsc (the virtual machine that builds it has neither: this one
# runs beside it, on the module it made). Its parts run at the same time.
#   sh tests/test-sim.sh PATH/clockface.wasm [FOLDER]     (FOLDER: keeps the pictures, as PPM)
set -eu
PROJ=$(cd "$(dirname "$0")/.." && pwd)
WASM=${1:?the clockface.wasm to try (make -C userspace/clockface WEB=1 web)}
OUT=${2:-}
JSC=/System/Library/Frameworks/JavaScriptCore.framework/Versions/Current/Helpers/jsc
[ -z "$OUT" ] || mkdir -p "$OUT"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

part() {
	if command -v node > /dev/null; then
		cat "$PROJ/tests/sim-host.js" "$PROJ/tests/sim-test.js" > "$T/$1.js"
		node "$T/$1.js" "$PROJ" "$WASM" "$1" "$OUT"
	elif [ -x "$JSC" ]; then
		"$JSC" "$PROJ/tests/sim-host.js" "$PROJ/tests/sim-test.js" -- "$PROJ" "$WASM" "$1" "$OUT"
	else
		echo "FAIL: neither node nor jsc here"
	fi
}
PARTS="finger tabs radios faces orders night stars morning volume settings wifi afar heard broken rain snow sunny storm"
for p in $PARTS; do part "$p" > "$T/$p.log" 2>&1 & done
wait
bad=0
for p in $PARTS; do
	sed "s/^/$p: /" "$T/$p.log" | grep -v ': PASS$' || true
	grep -qx PASS "$T/$p.log" || bad=1
done
[ $bad = 0 ] && echo "PASS" || { echo "FAIL"; exit 1; }
