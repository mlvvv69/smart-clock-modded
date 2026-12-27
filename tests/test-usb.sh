#!/bin/sh
# clock-usb: what the port at the back does (a computer's link, a charger, sending files), against a
# made-up kernel: a /sys whose switch is read by kernel() below. As the real one does, it goes down
# when it's switched to charger while the port sleeps, and the port sleeps again each time its
# function changes. A charger only when no computer has shown up; after a start that went wrong, the
# computer's link again.
#   sh tests/test-usb.sh          CLOCK_SH="busybox sh" for the clock's own shell
set -u

PROJ=$(cd "$(dirname "$0")/.." && pwd)
CTL=$PROJ/rootfs-overlay/usr/local/bin/clock-usb
KEYS=$PROJ/rootfs-overlay/etc/clock/keys.conf
CONF=$PROJ/rootfs-overlay/etc/clock/usb-files.conf
PKGS=$PROJ/tools/mkrootfs.sh
SH=${CLOCK_SH:-sh}
T=$(mktemp -d)
# some busyboxes take their own mount before the PATH's: they're given the made-up ones by name
case "$SH" in *busybox*)
	sed "s#^\\(.*\\)\\(mount -t functionfs\\|umount \\|su -s\\|chown \\)#\\1$T/fake/\\2#" "$CTL" > $T/clock-usb
	[ "$(grep -c "$T/fake/" $T/clock-usb)" = 4 ] || { echo "FAIL: the made-up commands" >&2; exit 1; }
	CTL=$T/clock-usb ;;
esac
R=$T/0
KPID=
trap 'kill $KPID 2>/dev/null; sleep 0.3; rm -rf "${T:?}"' EXIT
fail() {
	echo "FAIL: $1" >&2
	echo "--- the switch" >&2; cat $R/log >&2
	echo "--- its log" >&2; cat $R/run/clock/usb.log >&2
	exit 1
}
export CLOCK_USB_WAIT_S=45 CLOCK_USB_TRY_S=1 CLOCK_USB_STEP_S=0.1 CLOCK_USB_LOOK_S=0.2

SW=sys/devices/platform/soc/mt_usb/swmode
UDC=sys/class/udc/musb-hdrc
FORCE=sys/module/musb_hdrc/parameters/musb_force_on
OTG=sys/class/switch/otg_state/state
DBG=sys/kernel/debug/gpio
G=sys/kernel/config/usb_gadget/clock

# umtprd, mount and the rest, made up: what they're asked is in $R/calls
F=$T/fake
mkdir -p $F
cat > $F/mount <<'E'
#!/bin/sh
echo "mount $*" >> $CLOCK_USB_ROOT/calls
[ ! -e $CLOCK_USB_ROOT/no-mount ] || exit 1
[ "$2" != functionfs ] || touch $CLOCK_USB_ROOT/dev/ffs-mtp/ep0
E
cat > $F/umount <<'E'
#!/bin/sh
echo "umount $*" >> $CLOCK_USB_ROOT/calls
for e in 0 1 2 3; do rm -f "${CLOCK_USB_ROOT:?}/dev/ffs-mtp/ep$e"; done
E
cat > $F/su <<'E'
#!/bin/sh
echo "su $*" >> $CLOCK_USB_ROOT/calls
while [ $# -gt 0 ]; do [ "$1" != -c ] || c=$2; shift; done
exec sh -c "$c"
E
cat > $F/umtprd <<'E'
#!/bin/sh
echo "umtprd $*" >> $CLOCK_USB_ROOT/calls
[ ! -e $CLOCK_USB_ROOT/umtprd-dies ] || exit 1
[ -e $CLOCK_USB_ROOT/dev/ffs-mtp/ep0 ] || exit 1
touch $CLOCK_USB_ROOT/dev/ffs-mtp/ep1 $CLOCK_USB_ROOT/dev/ffs-mtp/ep2 $CLOCK_USB_ROOT/dev/ffs-mtp/ep3
exec sleep 60
E
printf '#!/bin/sh\n:\n' > $F/chown; cp $F/chown $F/true
chmod 755 $F/*

# what's written to the switch, one line each, with what the port was then. Its power lasts as long as
# its function: $R/power is the function it was woken up with.
port() { echo "$(cat $R/$G/UDC | tr -d '\n') $(ls $R/$G/configs/c.1 | tr '\n' ' ')"; }
kernel() {
	exec 3<> $R/$SW
	while read -r m <&3; do
		p=$(port); otg=0; o=lo
		if [ $m = device ]; then
			[ ! -e $R/var/lib/clock/usb.waking ] || : > $R/noted
			[ "$(cat $R/$FORCE 2>/dev/null)" != 1 ] || echo "$p" > $R/power
		elif [ "$(cat $R/power)" != "$p" ]; then
			echo CRASH >> $R/log
			continue
		elif [ ! -e $R/no-switch ]; then
			otg=1
			[ -e $R/no-power ] || o=hi
		fi
		w=asleep
		[ "$(cat $R/power)" != "$p" ] || w=awake
		echo "$m $w $p" >> $R/log
		[ ! -e $R/$DBG ] || printf ' gpio-398 (                    |ocp-gpio            ) out %s    \n' $o > $R/$DBG
		echo $otg > $R/$OTG
	done
}
n=0
# a clock that has just started, up for $1 seconds
clock() {
	kill $KPID 2>/dev/null
	n=$((n + 1))
	R=$T/$n
	export CLOCK_USB_ROOT=$R
	mkdir -p $R/${SW%/*} $R/$UDC $R/${FORCE%/*} $R/${OTG%/*} $R/${DBG%/*} $R/run/clock $R/var/lib/clock \
		$R/proc $R/dev $R/$G/functions/acm.GS0 $R/$G/functions/ecm.usb0 $R/$G/configs/c.1
	ln -s $R/$G/functions/acm.GS0 $R/$G/functions/ecm.usb0 $R/$G/configs/c.1/
	echo musb-hdrc > $R/$G/UDC
	echo 0x0104 > $R/$G/idProduct
	mkfifo $R/$SW
	: > $R/log; : > $R/calls; : > $R/$DBG; : > $R/run/clock/usb.log
	echo 0 > $R/$FORCE; echo 0 > $R/$OTG; echo asleep > $R/power
	echo "not attached" > $R/$UDC/state
	echo UNKNOWN > $R/$UDC/current_speed
	echo "${1:-300}.00 1.00" > $R/proc/uptime
	kernel & KPID=$!
}
usb() { PATH=$F:$PATH $SH "$CTL" "$@" 2>> $T/err; }
switched() { cut -d' ' -f1 $R/log | uniq | tr '\n' ' ' | sed 's/ $//'; }
# mode, state, what the switch was told (in a row), when
is() {
	i=0
	while got="$(sed -n 's/^mode=//p' $R/run/clock/usb 2>/dev/null) $(sed -n 's/^state=//p' $R/run/clock/usb 2>/dev/null) $(switched)"
	      [ "$got" != "$1 $2 $3" ] && [ $i -lt 15 ]; do i=$((i + 1)); sleep 0.1; done
	[ "$got" = "$1 $2 $3" ] || fail "$4: \"$got\", not \"$1 $2 $3\""
	! grep -q CRASH $R/log || fail "$4: switched while the port slept"
}
# the port's function is a computer's link, or sending files
has() { sed -n '$p' $R/log | grep -q "awake musb-hdrc $1 *\$" || fail "$2: the port has $(tail -n 1 $R/log)"; }
LINK="acm.GS0 ecm.usb0"

# nothing chosen: a computer's link, and the port kept awake: a computer plugged in later is seen
clock; usb boot; is pc pc "device" "nothing chosen"
[ "$(cat $R/$FORCE)" = 1 ] && tail -n 1 $R/log | grep -q "^device awake" || fail "the port sleeps: a computer plugged in later isn't seen"
[ "$(usb status)" = "$(printf 'mode=pc\nstate=pc')" ] || fail "status: $(usb status)"
echo "ok: a computer's link until asked, and it's looked out for"

# chosen by hand
clock; usb boot; usb charger; is charger charger "device host" "charger"
[ "$(cat $R/var/lib/clock/usb)" = charger ] || fail "charger isn't kept"
usb charger; is charger charger "device host" "charger again: the phone isn't cut"
usb pc; is pc pc "device host device" "back to pc"
[ "$(cat $R/var/lib/clock/usb)" = pc ] || fail "pc isn't kept"
# without "boot" first (just updated): the port sleeps still
clock; usb charger; is charger charger "device host" "charger, on a port that slept"
echo "ok: charger, then a computer's link"

# did it really switch? And the pin that gives the power, when it reads "hi", is sure; "lo" may only
# mean that this chip doesn't read it, except once it has been "hi"
clock; : > $R/no-switch; usb charger; is pc failed "device host device" "the kernel didn't switch"
[ "$(cat $R/var/lib/clock/usb)" = pc ] || fail "it didn't switch: still charger"
clock; : > $R/no-power; usb charger; is charger unsure "device host" "the pin reads lo"
usb charger; is charger unsure "device host" "unsure, again: the phone isn't cut"
usb pc; is pc pc "device host device" "pc, from unsure"
clock; mv $R/$DBG $R/away; usb charger; is charger unsure "device host" "no pin to read"
clock; usb charger; is charger charger "device host" "on at first"
sed 's/ hi / lo /' $R/$DBG > $R/lo; cat $R/lo > $R/$DBG
sleep 1.5; is pc failed "device host device" "cut a little later"
# a kernel without the "stay awake" setting: as before
clock; mv $R/$FORCE $R/away; echo 1 > $R/away; usb boot; is pc pc "device" "no such setting"
echo "ok: it says charger only when the port has its power"

# a computer: seen now, or since the start (4.4 leaves the state as it was once it's unplugged)
for s in configured addressed powered default suspended; do
	clock; usb boot; echo $s > $R/$UDC/state
	usb charger; is charger wait "device" "a computer ($s)"
done
clock; usb boot; echo high-speed > $R/$UDC/current_speed
usb charger; is charger wait "device" "a computer (its speed)"
c=$(wc -l < $R/log)
usb pc; is pc pc "device" "pc, from waiting"
[ "$(wc -l < $R/log)" = "$c" ] || fail "pc, from waiting: the computer is touched"
# it shows up only once the port wakes
clock; usb charger & b=$!
sleep 0.3; echo configured > $R/$UDC/state; wait $b
is charger wait "device" "a computer that was there while the port slept"
echo "ok: never with a computer"

# no port to be seen: nothing is tried
clock; mv $R/$UDC $R/away
usb charger; is pc failed "" "no gadget"
clock; kill $KPID; mv $R/$SW $R/away
usb charger; is pc failed "" "no switch"
echo "ok: nothing without the port's files"

# at the start: a computer has 45 seconds to show up
clock 10; echo charger > $R/var/lib/clock/usb
usb boot & b=$!
sleep 0.9; is charger starting "device" "just started"
echo "46.00 1.00" > $R/proc/uptime
wait $b; is charger charger "device host" "after 45 seconds"
usb boot; is charger charger "device host" "asked again"
clock 10; echo charger > $R/var/lib/clock/usb
usb boot & b=$!
sleep 0.3; echo configured > $R/$UDC/state; wait $b
is charger wait "device" "a computer shows up"
# changed its mind meanwhile
clock 10; echo charger > $R/var/lib/clock/usb
usb boot & b=$!
sleep 0.5; usb pc; echo "46.00 1.00" > $R/proc/uptime
wait $b; is pc pc "device" "pc chosen while it waits"
# chosen during these seconds: it waits too
clock 10; usb boot; usb charger & b=$!
sleep 0.9; is charger starting "device" "chosen just after the start"
echo "46.00 1.00" > $R/proc/uptime
wait $b; is charger charger "device host" "chosen just after the start, later"
# the agent restarted while it waited: carries on
clock 300; echo charger > $R/var/lib/clock/usb
printf 'mode=charger\nstate=starting\n' > $R/run/clock/usb
usb boot; is charger charger "device host" "taken up again"
# the agent restarted after an update: the port, that slept until then, is woken up
clock; printf 'mode=pc\nstate=pc\n' > $R/run/clock/usb
usb boot; is pc pc "device" "updated while it ran"
# charger already, says a version that switched without waking the port up: done again, properly
clock; echo charger > $R/var/lib/clock/usb; printf 'mode=charger\nstate=charger\n' > $R/run/clock/usb
usb boot; is charger charger "device host" "updated while it was a charger"
echo "ok: at the start"

# the clock went down as it switched: a computer's link again, and it says so
clock; echo charger > $R/var/lib/clock/usb; echo 1 > $R/var/lib/clock/usb.trying
usb boot; is pc failed "device" "after a crash"
[ "$(cat $R/var/lib/clock/usb)" = pc ] || fail "after a crash: still charger"
[ ! -e $R/var/lib/clock/usb.trying ] || fail "after a crash: never forgotten"
usb charger; is charger charger "device host" "asked again after a crash"
[ -e $R/var/lib/clock/usb.trying ] || fail "nothing says it's being tried"
sleep 2
[ ! -e $R/var/lib/clock/usb.trying ] || fail "it worked, and that isn't noted"
# it went down as the port woke up: left asleep at the next starts, so that they don't all end so
clock; usb boot; is pc pc "device" "wakes up"
[ -e $R/noted ] || fail "nothing says that it's waking up"
[ ! -e $R/var/lib/clock/usb.waking ] || fail "woken up, and that isn't noted"
clock; : > $R/var/lib/clock/usb.waking; usb boot; is pc pc "" "it went down as the port woke up"
mv $R/run/clock/usb $R/away; usb boot; is pc pc "" "and at the start after that"
usb pc; is pc pc "device" "until it's asked for"
echo "ok: a start that went wrong"

# sending files: another function in the same gadget (a second gadget makes this kernel fail)
clock; usb boot; usb files; is files files "device" "files"
has ffs.mtp "files"
[ "$(ls $R/sys/kernel/config/usb_gadget)" = clock ] || fail "a second gadget"
[ "$(cat $R/$G/idProduct)" = 0x0100 ] || fail "files: the computer takes it for the other one"
grep -qx "umtprd -conf $R/etc/clock/usb-files.conf" $R/calls || fail "umtprd: $(cat $R/calls)"
grep -q "^su .*nobody" $R/calls || fail "umtprd runs as root"
grep -q "^mount -t functionfs -o uid=65534,gid=65534 mtp $R/dev/ffs-mtp" $R/calls || fail "$(cat $R/calls)"
c=$(wc -l < $R/log); usb files; is files files "device" "files again"
[ "$(wc -l < $R/log)" = "$c" ] || fail "files again: the computer is cut"
usb boot; is files files "device" "the agent restarted while it sends files"
u=$(cat $R/run/clock/usb.umtprd)
kill -0 $u || fail "umtprd isn't running"
usb pc; is pc pc "device" "pc, from files"
has "$LINK" "pc again"
[ "$(cat $R/$G/idProduct)" = 0x0104 ] || fail "pc again: its number"
grep -qx "umount $R/dev/ffs-mtp" $R/calls || fail "still mounted"
! kill -0 $u 2>/dev/null || fail "umtprd still runs"
[ ! -e $R/run/clock/usb.files ] || fail "it still thinks that it sends files"
# not kept: at the next start, a computer's link
clock; usb charger; usb files
is files files "device host device" "files, from charger: the 5 V go first"
[ "$(cat $R/var/lib/clock/usb)" = pc ] || fail "files, from charger: 5 V at the next start, on the computer"
# a computer was there: no charger until a restart, even if the port has forgotten it since
echo configured > $R/$UDC/state; usb pc; echo "not attached" > $R/$UDC/state
usb charger; is charger wait "device host device" "charger, after files with a computer"
clock; usb files; usb charger; is charger charger "device host" "charger, after files without a computer"
has "$LINK" "charger after files"
echo "ok: files"

# it can't: a computer's link as before, and it says so
clock; usb boot; mv $F/umtprd $F/away; usb files; is pc nofiles "device" "umtprd isn't there"
mv $F/away $F/umtprd
clock; usb boot; : > $R/umtprd-dies; usb files; is pc nofiles "device" "umtprd stops at once"
has "$LINK" "after a failure"
clock; usb boot; : > $R/no-mount; usb files; is pc nofiles "device" "no functionfs"
clock; usb boot; usb files; is files files "device" "files"
echo > $R/$G/UDC; sleep 0.8; is files files "device" "the kernel let go of the port"
has ffs.mtp "taken up again"
kill $(cat $R/run/clock/usb.umtprd); sleep 1; is pc nofiles "device" "umtprd stops by itself later"
has "$LINK" "umtprd stopped"
# stopped halfway (the clock's agent restarts): a computer's link at the next "boot"
clock; usb boot; usb files; printf 'mode=files\nstate=starting\n' > $R/run/clock/usb
usb boot; is pc pc "device" "stopped halfway to files"
has "$LINK" "stopped halfway"
echo "ok: files that can't be sent"

# + and - held: files, then not; from the clock's own setting, and with a word on the screen
said() { sed -n 's/^text=//p' $R/run/clock/notice; }
clock; usb charger
usb button; is files files "device host device" "the buttons"
said | grep -q "Branche le PC" || fail "the buttons say \"$(said)\""
[ "$(sed -n 's/^until=//p' $R/run/clock/notice)" -gt "$(date +%s)" ] || fail "what they say is over already"
usb button; is pc pc "device host device" "the buttons, again"
said | grep -q "terminé" || fail "the buttons, again, say \"$(said)\""
clock; : > $R/umtprd-dies; usb button; is pc nofiles "device" "the buttons, when it can't"
said | grep -q "pas marché" || fail "the buttons, when it can't, say \"$(said)\""
grep -q '^BOTH_LONG=".*clock-usb button"$' $KEYS || fail "the buttons don't call it"
grep '^BOTH_LONG=' $KEYS | grep -q 'clock-alarm busy ||' || fail "the buttons change the port while an alarm rings"
echo "ok: the buttons"

# what a computer may see: the wake sounds, to read, and a folder of its own; nothing else
[ "$(grep -c '^storage' $CONF)" = 2 ] || fail "what's shared: $(grep '^storage' $CONF)"
grep -q '^storage "/usr/local/share/clock/wake" .* "ro"$' $CONF || fail "the wake sounds"
grep -q '^storage "/var/lib/clock/files" .* "rw"$' $CONF || fail "the files' folder"
grep -qx 'loop_on_disconnect 1' $CONF || fail "it stops when the cable goes"
grep -qx 'wait 1' $CONF || fail "it stops if no computer comes in 40 seconds"
! grep -q '^default_[ug]id' $CONF || fail "umtprd refuses each file, as it isn't root"
grep '^PACKAGES=' $PKGS | grep -qw umtprd || fail "umtprd isn't among the clock's packages"
echo "ok: only what's to be shared"

# the report for the logs: something for each thing it looks at, and it changes nothing
clock; usb boot; c=$(cat $R/log); usb report > $T/report || fail "report"
for w in 'state=pc' 'otg_state' 'force_on' 'not attached' 'ocp-gpio' 'acm.GS0'; do
	grep -q -- "$w" $T/report || fail "the report has no $w: $(cat $T/report)"
done
[ "$(cat $R/log)" = "$c" ] || fail "the report touches the switch"
echo "ok: the report"

# made-up values
clock; echo '$(reboot)' > $R/var/lib/clock/usb; usb boot; is pc pc "device" "a made-up setting"
usb nonsense && fail "a made-up command is accepted"
usb && fail "no command is accepted"
echo "ok: made-up values"
echo PASS
