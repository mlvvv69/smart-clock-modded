#!/bin/sh
# autobright on this PC, with the light sensor read from a file: which brightness wins.
# The dawn first, then the clock face's night screen (over the slider too), then the slider,
# then the sensor; a stale night screen file is ignored, and a tap doesn't light the night.
# Its parts wait for real fades, so they run at the same time, each with its own autobright.
#   sh tests/test-autobright.sh
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
ALL=$(mktemp -d)
trap 'rm -rf "$ALL"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
ok() { echo "ok: $*"; }

# part NAME: that function, with a clock of its own in $T
part() {
	T=$ALL/$1 PID= KEEP=
	trap '[ -z "$KEEP" ] || kill $KEEP 2>/dev/null || :; [ -z "$PID" ] || kill $PID 2>/dev/null || :' EXIT
	mkdir -p "$T/sys/class/leds/lcd-backlight" "$T/etc/clock" "$T/var/lib/clock" "$T/run/clock"
	gcc -O2 -Wall -Werror -DAUTOBRIGHT_TEST -DROOT="\"$T\"" -o "$T/autobright" \
		"$PROJ/userspace/autobright.c" -lm || fail "build"
	cp "$PROJ/rootfs-overlay/etc/clock/autobright.conf" "$T/etc/clock/"
	LED=$T/sys/class/leds/lcd-backlight/brightness
	"$1"
}
# start: SENSOR-READING
start() {
	echo 120 > "$LED"
	echo "$1" > "$T/als"
	"$T/autobright" & PID=$!
}
# the backlight once settled: EXPECTED [what]
settles() {
	sleep 7	# the longest fade, 1 to 100, takes just under 5
	got=$(cat "$LED")
	[ "$got" = "$1" ] || fail "$2: backlight $got, expected $1"
	ok "$2: $got"
}
night() { echo 1 > "$T/run/clock/nightscreen"; }	# as the face does, every second
keep_night() { while :; do night; sleep 1; done & KEEP=$!; }

slider() {
	start 1
	settles 6 "dark room, by day"
	keep_night
	settles 1 "dark room, night screen"
	echo 80 > "$T/var/lib/clock/brightness"
	settles 1 "night screen over the slider at 80"
	kill $KEEP
	rm "$T/run/clock/nightscreen"
	settles 163 "night screen gone: the slider again"
}
dawn() {
	start 1
	keep_night
	echo 80 > "$T/var/lib/clock/brightness"
	echo 100 > "$T/run/clock/dawn"
	settles 100 "the dawn over the night screen"
	rm "$T/run/clock/dawn"
	settles 1 "the dawn over: night again"
	kill -USR1 $PID
	sleep 1
	[ "$(cat "$LED")" -le 2 ] || fail "a tap lit the night screen: $(cat "$LED")"
	ok "a tap doesn't light the night screen"
}
sensor() {
	echo 80 > "$T/var/lib/clock/brightness"
	start 1
	settles 163 "the slider, over the sensor"
	rm "$T/var/lib/clock/brightness"
	settles 6 "and the sensor"
	# a stale file (the face stopped) is ignored
	night
	touch -d '-30 seconds' "$T/run/clock/nightscreen"
	settles 6 "a stale night screen file is ignored"
}
# a lamp on: a little higher, still very low
lamp() {
	start 50
	settles 100 "lamplight, by day"
	keep_night
	settles 2 "lamplight, night screen"
	echo 1 > "$T/als"
	sleep 3	# the sensor's readings are smoothed
	settles 1 "the lamp off: all the way down"
}
daylight() {
	start 3000
	keep_night
	settles 12 "daylight, night screen (its highest)"
}
# the night screen with the stars asks for a few times that light
stars() {
	start 1
	while :; do echo 5 > "$T/run/clock/nightscreen"; sleep 1; done & KEEP=$!
	settles 5 "dark room, five times the night's light"
	echo 100 > "$T/run/clock/dawn"
	settles 100 "the dawn over it"
	rm "$T/run/clock/dawn"
	kill $KEEP
	while :; do echo nonsense > "$T/run/clock/nightscreen"; sleep 1; done & KEEP=$!
	settles 1 "an unreadable number: once"
}

jobs= bad=
for p in slider dawn sensor lamp daylight stars; do
	( part "$p" ) &
	jobs="$jobs $!"
done
for j in $jobs; do
	wait "$j" || bad=1
done
[ -z "$bad" ] || exit 1
echo "PASS test-autobright"
