#!/bin/sh
# clockkeys: the two buttons, against made-up pins (files, read every 50 ms as when the kernel gives
# no interrupts). Both pressed is a gesture of its own; held for 2 seconds it's another one, and
# only that one: the music isn't paused on the way.
#   sh tests/test-keys.sh
set -u

PROJ=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
PID=
trap 'kill $PID 2>/dev/null; rm -rf "${T:?}"' EXIT
fail() { echo "FAIL: $1" >&2; exit 1; }

UP=429 DOWN=576 MIC=410
for g in $UP $DOWN $MIC; do mkdir -p $T/gpio/gpio$g/edge; done	# no interrupts: edge can't be written
CC=${CC:-cc}
$CC -O2 -Wall -Werror -DGPIO_DIR="\"$T/gpio\"" -DCONF="\"$T/keys.conf\"" -DMIC_STATE="\"$T/mic\"" \
	-DACCEL_I2C="\"$T/none\"" -o $T/clockkeys $PROJ/userspace/clockkeys.c || fail "it doesn't build"

# volume up is low while pressed, volume down high
press() { [ $1 = up ] && echo 0 > $T/gpio/gpio$UP/value || echo 1 > $T/gpio/gpio$DOWN/value; }
release() { [ $1 = up ] && echo 1 > $T/gpio/gpio$UP/value || echo 0 > $T/gpio/gpio$DOWN/value; }
start() { # BOTH_LONG's action
	kill $PID 2>/dev/null
	{
		for e in VOLUP VOLDOWN BOTH; do echo "$e=\"echo $e >> $T/did\""; done
		echo "BOTH_LONG=\"$1\""
	} > $T/keys.conf
	release up; release down; echo 1 > $T/gpio/gpio$MIC/value
	$T/clockkeys 2> $T/err & PID=$!
	sleep 0.2
	: > $T/did
}
did() { sleep 0.2; got=$(tr '\n' ' ' < $T/did | sed 's/ $//'); [ "$got" = "$1" ] || fail "$2: \"$got\", not \"$1\""; : > $T/did; }
LONG="echo BOTH_LONG >> $T/did"

start "$LONG"
press up; sleep 0.1; release up; did VOLUP "volume up"
press down; sleep 0.1; release down; did VOLDOWN "volume down"
echo "ok: the volume"

press up; press down; sleep 0.4; did "" "both, still held: which one it is isn't known yet"
release up; release down; did BOTH "both, let go"
press down; press up; sleep 0.3; release down; did BOTH "both, let go one after the other"
sleep 0.7; release up; did "" "the last one let go"
echo "ok: both"

press up; press down; sleep 1.6; did "" "both, not for 2 seconds yet"
sleep 0.4; did BOTH_LONG "both, for 2 seconds"
sleep 0.5; release up; sleep 0.1; release down; did "" "let go after 2 seconds: nothing more"
press up; sleep 0.1; release up; did VOLUP "volume up afterwards"
echo "ok: both, held"

# nothing on the long one: the short one needn't wait
start ""
press up; press down; did BOTH "both, with nothing on the long one"
release up; release down; did "" "let go, with nothing on the long one"
echo "ok: both, at once when there's nothing else"
echo PASS
