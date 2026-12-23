#!/bin/sh
# Host test for rootfs-overlay/usr/local/bin/bt-media (needs jq and awk). D-Bus is faked:
# DBUS_SEND points at a script that prints a recorded GetManagedObjects reply and logs
# every other call.
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BM=$PROJ/rootfs-overlay/usr/local/bin/bt-media
FX=$PROJ/tests/fixtures/bluez-objects.txt
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
has() { printf '%s\n' "$1" | grep -qxF -- "$2" || fail "missing '$2' in:
$1"; }

fake() {	# fake dbus-send replying with $1
	cat > "$T/dbus-send" <<EOF
#!/bin/sh
case "\$*" in
*GetManagedObjects*) cat "$1" ;;
*) echo "\$*" >> "$T/calls" ;;
esac
EOF
	chmod +x "$T/dbus-send"
	: > "$T/calls"
}

# 1. The player and its track, with quotes, accents, & and / kept as they are.
out=$(sh "$BM" --parse "$FX")
has "$out" 'path=/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF/player0'
has "$out" 'device=/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF'
has "$out" 'state=playing'
has "$out" 'title=Lune "rousse" & ciel'
has "$out" 'artist=Zoé Nuit'
has "$out" 'album=Été / Hiver'
has "$out" 'duration=213'
has "$out" 'position=61'
has "$out" 'source=Deezer'

# 2. Two players: the one playing wins, even when listed second.
{ sed 's/string "playing"/string "paused"/' "$FX"
  sed -n '/player0"$/,$p' "$FX" | sed 's/player0/player1/; s/Lune "rousse" & ciel/Autre/'
} > "$T/two.txt"
out=$(sh "$BM" --parse "$T/two.txt")
has "$out" 'path=/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF/player1'
has "$out" 'title=Autre'
has "$out" 'state=playing'

# 3. A phone connected without an AVRCP player: idle, but the device is known for controls.
sed '/player0"$/,$d' "$FX" > "$T/noplayer.txt"
out=$(sh "$BM" --parse "$T/noplayer.txt")
has "$out" 'state=idle'
has "$out" 'path='
has "$out" 'device=/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF'

# 4. Nothing connected (or bluetoothd down): idle, nothing else.
: > "$T/empty.txt"
out=$(sh "$BM" --parse "$T/empty.txt")
has "$out" 'state=idle'
has "$out" 'device='

# 5. Cover search URL: encoded, version/feat. noise dropped from the title.
url=$(sh "$BM" --cover-query "AC/DC" "Back & Black (Remastered 2009)")
[ "$url" = 'https://api.deezer.com/search/track?limit=1&q=artist%3A%22AC%2FDC%22%20track%3A%22Back%20%26%20Black%22' ] ||
	fail "cover query: $url"
url=$(sh "$BM" --cover-query "Daft Punk" "One More Time - Radio Edit")
case "$url" in *track%3A%22One%20More%20Time%22) ;; *) fail "radio edit: $url" ;; esac

# 6. Controls go to the player; play_pause pauses what plays.
fake "$FX"
DBUS_SEND="$T/dbus-send" sh "$BM" next
DBUS_SEND="$T/dbus-send" sh "$BM" play_pause
grep -q 'dev_AA_BB_CC_DD_EE_FF/player0 org.bluez.MediaPlayer1.Next$' "$T/calls" || fail "next: $(cat "$T/calls")"
grep -q 'dev_AA_BB_CC_DD_EE_FF/player0 org.bluez.MediaPlayer1.Pause$' "$T/calls" || fail "play_pause: $(cat "$T/calls")"

# 7. Without a player, controls fall back to the device's MediaControl1.
fake "$T/noplayer.txt"
DBUS_SEND="$T/dbus-send" sh "$BM" play_pause
grep -q 'dev_AA_BB_CC_DD_EE_FF org.bluez.MediaControl1.Play$' "$T/calls" || fail "fallback: $(cat "$T/calls")"

# 8. Nothing connected: a control fails cleanly.
fake "$T/empty.txt"
if DBUS_SEND="$T/dbus-send" sh "$BM" next 2>/dev/null; then fail "next without a phone succeeded"; fi

# 9. One poll writes /run/clock/media in ha-media's format (+ source), no cover lookup.
fake "$FX"
mkdir -p "$T/run"
DBUS_SEND="$T/dbus-send" BT_MEDIA_RUN="$T/run" COVER_LOOKUP=0 sh "$BM" --once
m=$(cat "$T/run/media")
has "$m" 'state=playing'
has "$m" 'title=Lune "rousse" & ciel'
has "$m" 'duration=213'
has "$m" 'position=61'
has "$m" 'cover='
has "$m" 'source=Deezer'
printf '%s\n' "$m" | grep -qE '^position_at=[0-9]{9,}$' || fail "position_at in: $m"

echo PASS
