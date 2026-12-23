#!/bin/sh
# Make an update package for the dashboard from the last tools/mkrootfs.sh build, so clocks
# already on Linux get the new version without a cable (only the kernel still needs one):
#   sh tools/mkupdate.sh ["what changes"]
# writes $BUILD/smartclock-update-VERSION.tar.gz (VERSION from the build's
# /etc/clock/version): upload it on the dashboard's Mises à jour page.
#
# It holds the project's own files from $BUILD/alpine/rootfs (the clock face, the scripts in
# /usr/local, /etc/clock, /etc/inittab, /etc/asound.conf, the fonts), never the clock's own
# data: not ha.conf (a token), dashboard.conf, weather.conf (its town, which an update would
# put back to the builder's), the wallpapers or the wake sounds (those come from the
# dashboard), nor Wi-Fi. Alpine packages it needs are named in the manifest and
# installed by the clock when missing (from the internet).
#
# Beside them, sim/clockface.wasm: the same clock face made for a browser, which the dashboard's
# Simulateur page runs; the clocks leave it out. It takes clang and its WebAssembly libraries
# (userspace/clockface/Makefile says which); without them, the package has no simulator.
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:-$PROJ/build}
ROOT=$BUILD/alpine/rootfs
NOTES=${1:-}
[ -r "$ROOT/etc/clock/version" ] || { echo "mkupdate: no $ROOT/etc/clock/version: run tools/mkrootfs.sh first" >&2; exit 1; }
VERSION=$(cat "$ROOT/etc/clock/version")
OUT=$BUILD/smartclock-update-$VERSION.tar.gz
PACKAGES=$(sed -n 's/^PACKAGES="\(.*\)"$/\1/p' "$PROJ/tools/mkrootfs.sh")

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root"
LIST=$STAGE/files
: > "$LIST"
for d in etc/clock usr/local/bin usr/local/sbin usr/local/share/clock usr/share/fonts/clock; do
	[ -d "$ROOT/$d" ] && (cd "$ROOT" && find "$d" -type f) >> "$LIST"
done
for f in etc/inittab etc/asound.conf; do
	[ -f "$ROOT/$f" ] && echo "$f" >> "$LIST"
done
grep -v -E '^etc/clock/(ha\.conf|dashboard\.conf|weather\.conf|wallpaper.*\.ppm|version)$|^usr/local/share/clock/wake/' \
	"$LIST" | sort > "$LIST.keep"
# copied as the user running this (mkrootfs leaves root-owned files readable)
(cd "$ROOT" && tar -cf - -T "$LIST.keep") | (cd "$STAGE/root" && tar -xf - --no-same-owner)

# the simulator, from the same sources; its number is SIM_API's in userspace/clockface/web/web.c
SIM=0
LVGL=${LVGL:-$BUILD/lvgl}
if command -v clang > /dev/null && [ -d /usr/include/wasm32-wasi ] && [ -d "$LVGL/src" ]; then
	make -s -C "$PROJ/userspace/clockface" WEB=1 LVGL="$LVGL" OUT="$BUILD/clockface-web" \
		-j"$(nproc)" web
	SIM=$(sed -n 's/^#define SIM_API[[:space:]]*\([0-9]*\)$/\1/p' "$PROJ/userspace/clockface/web/web.c")
	mkdir "$STAGE/sim"
	install -m 644 "$BUILD/clockface-web/clockface.wasm" "$STAGE/sim/"
else
	echo "mkupdate: no clang for WebAssembly, or no LVGL in $LVGL: a package without a simulator" >&2
fi

python3 -I - "$STAGE/manifest.json" "$VERSION" "$NOTES" "$PACKAGES" "$LIST.keep" "$SIM" <<'PY'
import datetime, json, sys
out, version, notes, packages, files, sim = sys.argv[1:]
json.dump({
    "version": version,
    "notes": notes,
    "built": datetime.datetime.now().astimezone().isoformat(timespec="seconds"),
    "files": ["/" + l.strip() for l in open(files) if l.strip()],
    "packages": packages.split(),
    "sim": int(sim),
}, open(out, "w"), indent=2, ensure_ascii=False)
PY
[ "$SIM" = 0 ] && PARTS="manifest.json root" || PARTS="manifest.json root sim"
# shellcheck disable=SC2086
tar -C "$STAGE" --owner=0 --group=0 -czf "$OUT" $PARTS
echo "$OUT: version $VERSION, $(wc -l < "$LIST.keep") files, $(du -h "$OUT" | cut -f1)"
