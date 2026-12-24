#!/bin/sh
# clock-usb: what the port at the back does, a computer's link or a charger, against a made-up
# /sys. A charger only when no computer has shown up; after a start that went wrong, the computer's
# link again.
#   sh tests/test-usb.sh
set -u

PROJ=$(cd "$(dirname "$0")/.." && pwd)
CTL=$PROJ/rootfs-overlay/usr/local/bin/clock-usb
T=$(mktemp -d)
trap 'rm -r "$T"' EXIT
fail() { echo "FAIL: $1" >&2; exit 1; }
export CLOCK_USB_WAIT_S=45 CLOCK_USB_TRY_S=1 CLOCK_USB_STEP_S=0.1

SW=sys/devices/platform/soc/mt_usb/swmode
UDC=sys/class/udc/musb-hdrc
n=0
# a clock that has just started, up for $1 seconds
clock() {
	n=$((n + 1))
	R=$T/$n
	mkdir -p $R/${SW%/*} $R/$UDC $R/run/clock $R/var/lib/clock $R/proc
	: > $R/$SW
	echo "not attached" > $R/$UDC/state
	echo UNKNOWN > $R/$UDC/current_speed
	echo "${1:-300}.00 1.00" > $R/proc/uptime
}
usb() { CLOCK_USB_ROOT=$R sh "$CTL" "$@" 2>> $T/log; }
is() {	# mode, state, what was last written to the switch, when
	got="$(sed -n 's/^mode=//p' $R/run/clock/usb) $(sed -n 's/^state=//p' $R/run/clock/usb) $(cat $R/$SW 2>/dev/null)"
	[ "$got" = "$1 $2 $3" ] || fail "$4: \"$got\", not \"$1 $2 $3\""
}

# nothing chosen: a computer's link, and the switch isn't touched
clock; usb boot; is pc pc "" "nothing chosen"
[ "$(usb status)" = "$(printf 'mode=pc\nstate=pc')" ] || fail "status: $(usb status)"
echo "ok: a computer's link until asked"

# chosen by hand
clock; usb boot; usb charger; is charger charger host "charger"
[ "$(cat $R/var/lib/clock/usb)" = charger ] || fail "charger isn't kept"
usb pc; is pc pc device "back to pc"
[ "$(cat $R/var/lib/clock/usb)" = pc ] || fail "pc isn't kept"
echo "ok: charger, then a computer's link"

# a computer: seen now, or since the start (4.4 leaves the state as it was once it's unplugged)
for s in configured addressed powered default suspended; do
	clock; echo $s > $R/$UDC/state
	usb charger; is charger wait "" "a computer ($s)"
done
clock; echo high-speed > $R/$UDC/current_speed
usb charger; is charger wait "" "a computer (its speed)"
usb pc; is pc pc "" "pc, from waiting: the computer isn't cut"
echo "ok: never with a computer"

# no port to be seen: nothing is tried
clock; mv $R/$UDC $R/away
usb charger; is pc failed "" "no gadget"
clock; mv $R/$SW $R/away
usb charger; is pc failed "" "no switch"
echo "ok: nothing without the port's files"

# at the start: a computer has 45 seconds to show up
clock 10; echo charger > $R/var/lib/clock/usb
usb boot & b=$!
sleep 0.5; is charger starting "" "just started"
echo "46.00 1.00" > $R/proc/uptime
wait $b; is charger charger host "after 45 seconds"
usb boot; is charger charger host "asked again"
clock 10; echo charger > $R/var/lib/clock/usb
usb boot & b=$!
sleep 0.3; echo configured > $R/$UDC/state; sleep 0.5
is charger wait "" "a computer shows up"
wait $b
# changed its mind meanwhile
clock 10; echo charger > $R/var/lib/clock/usb
usb boot & b=$!
sleep 0.3; usb pc; echo "46.00 1.00" > $R/proc/uptime
wait $b; is pc pc "" "pc chosen while it waits"
# chosen during these seconds: it waits too
clock 10; usb boot; usb charger & b=$!
sleep 0.5; is charger starting "" "chosen just after the start"
echo "46.00 1.00" > $R/proc/uptime
wait $b; is charger charger host "chosen just after the start, later"
# the agent restarted while it waited: carries on
clock 300; echo charger > $R/var/lib/clock/usb
printf 'mode=charger\nstate=starting\n' > $R/run/clock/usb
usb boot; is charger charger host "taken up again"
echo "ok: at the start"

# the clock went down as it switched: a computer's link again, and it says so
clock; echo charger > $R/var/lib/clock/usb; echo 1 > $R/var/lib/clock/usb.trying
usb boot; is pc failed "" "after a crash"
[ "$(cat $R/var/lib/clock/usb)" = pc ] || fail "after a crash: still charger"
[ ! -e $R/var/lib/clock/usb.trying ] || fail "after a crash: never forgotten"
usb charger; is charger charger host "asked again after a crash"
[ -e $R/var/lib/clock/usb.trying ] || fail "nothing says it's being tried"
sleep 2
[ ! -e $R/var/lib/clock/usb.trying ] || fail "it worked, and that isn't noted"
echo "ok: a start that went wrong"

# made-up values
clock; echo '$(reboot)' > $R/var/lib/clock/usb; usb boot; is pc pc "" "a made-up setting"
usb nonsense && fail "a made-up command is accepted"
usb && fail "no command is accepted"
echo "ok: made-up values"
echo PASS
