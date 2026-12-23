#!/bin/sh
# The clock face's Liquid Glass (userspace/clockface/glass.c), on this PC: its middle shows the
# picture behind unchanged, and redrawing the screen piece by piece gives the same as whole.
#   BUILD=/path/to/build sh tests/test-glass.sh       (LVGL in $BUILD/lvgl, as tools/clocksim.sh)
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:?set BUILD to the build directory holding lvgl/}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

make -s -C "$PROJ/userspace/clockface" SIM=1 LVGL="$BUILD/lvgl" OUT="$BUILD/clockface-sim" -j"$(nproc)"

# a dark picture with bright, colourful lines
python3 -I - "$T/wallpaper.ppm" <<'PY'
import sys
px = bytearray()
for y in range(480):
    for x in range(800):
        px += bytes((255, 60, 190) if (x + 2 * y) % 170 < 8 else (40, 16 + y // 16, 90 + x // 16))
open(sys.argv[1], "wb").write(b"P6\n800 480\n255\n" + bytes(px))
PY
printf 'BACKGROUND=wallpaper\nGLASS=liquid\n' > "$T/clockface.conf"
printf 'cloudy\n6°  Couvert\n' > "$T/weather"
printf 'Mon 07:00\n' > "$T/alarm-next"
printf 'alarm1=on 07:00 Weekdays\nalarm2=off 09:30 Weekends\nalarm3=off 06:45 Once\n' > "$T/alarms"
printf 'state=idle\nalarm=\nsnooze_until=\n' > "$T/alarm"
NOW=$(TZ=Europe/Paris date -d '2026-12-13 18:40' +%s)
touch -d "@$NOW" "$T/weather"

# each view, all at the same time
pieces() {
	out=$(TZ=Europe/Paris SIM_PIECES=1 SIM_RUN=$T SIM_FONTS=$PROJ/userspace/clockface/fonts \
		SIM_TIME=$NOW SIM_VIEW=$1 SIM_OUT=$T/$1.ppm "$BUILD/clockface-sim/clockface" | grep '^pieces')
	[ "$out" = "pieces: 0 values differ, by 0 at most" ] || fail "$1, redrawn in pieces: $out"
	echo "ok: $1, redrawn in pieces: the same"
}
for view in home home-bar alarms alarms-swipe editor sound timer nap cc volume summary settings settings-3; do
	pieces "$view" &
	jobs="${jobs:-} $!"
done
for j in $jobs; do
	wait "$j" || exit 1
done

# the alarms' rows (20, 16, 760 x 116, every 126): their middle, away from the rim and the texts
python3 -I - "$T/wallpaper.ppm" "$T/alarms.ppm" <<'PY' || fail "the glass changes the picture behind it"
import sys
a, b = (open(f, "rb").read()[-800 * 480 * 3:] for f in sys.argv[1:])
n = 0
for row in range(3):
    for y in range(16 + 126 * row + 30, 16 + 126 * row + 86):
        i = (y * 800 + 520) * 3
        n += a[i:i + 80 * 3] != b[i:i + 80 * 3]
sys.exit(n > 0)
PY
echo "ok: the glass shows what's behind it unchanged"
echo "PASS test-glass"
