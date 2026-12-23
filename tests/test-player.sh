#!/bin/sh
# The music player's name (rootfs-overlay/usr/local/bin/music-player), on the PC (needs jq):
#   sh tests/test-player.sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/etc/clock" "$T/var/lib/clock" "$T/usr/local/bin"
printf '#!/bin/sh\n[ "$1" = serial ] && echo SC1-AB12-CD34\n' > "$T/usr/local/bin/clock-agent"
chmod 755 "$T/usr/local/bin/clock-agent"
is() {
	got=$(MUSIC_PLAYER_ROOT=$T sh rootfs-overlay/usr/local/bin/music-player --name)
	[ "$got" = "$1" ] || { echo "FAIL: \"$got\", expected \"$1\""; exit 1; }
	echo "ok: $1"
}
named() { jq -n --arg n "$1" '{name: $n}' > "$T/var/lib/clock/agent.json"; }
is "Smart Clock CD34"			# never paired
named "";		is "Smart Clock CD34"
named Salon;		is "Smart Clock Salon"
named 'Chambre d’"été" $(id)';	is 'Smart Clock Chambre d’"été" $(id)'
named "Smart Clock salon";	is "Smart Clock salon"
echo 'HA_URL=http://ha.test' > "$T/etc/clock/ha.conf";	is "Smart Clock salon"
named Bureau
echo 'HA_PLAYER=media_player.smart_clock' >> "$T/etc/clock/ha.conf";	is "Smart Clock"
rm "$T/etc/clock/ha.conf" "$T/var/lib/clock/agent.json" "$T/usr/local/bin/clock-agent"
is "Smart Clock"
n=$(grep -c '^::respawn:/usr/local/bin/music-player$' rootfs-overlay/etc/inittab)
[ "$n" = 1 ] || { echo "FAIL: not in inittab"; exit 1; }

# Bluetooth: the same name as the player's, so two clocks show apart on a phone; set once
F=$T/fake; mkdir -p "$F" "$T/run/clock"
echo "Smart Clock" > "$T/alias"
cat > "$F/bluetoothctl" <<EOF
#!/bin/sh
case "\$1" in
show) printf '\tName: Smart Clock\n\tAlias: %s\n\tPowered: yes\n\tDiscoverable: yes\n\tPairable: yes\n' "\$(cat "$T/alias")" ;;
system-alias) echo "\$2" > "$T/alias"; echo set >> "$T/sets" ;;
esac
EOF
printf '#!/bin/sh\necho "Smart Clock Salon"\n' > "$T/usr/local/bin/music-player"
printf '#!/bin/sh\nexec /bin/sleep 0.2\n' > "$F/sleep"
chmod 755 "$F"/* "$T/usr/local/bin/music-player"
BT_TRUST_ROOT=$T PATH=$F:$PATH timeout 2 sh rootfs-overlay/usr/local/bin/clock-bt-trust || true
[ "$(cat "$T/alias")" = "Smart Clock Salon" ] || { echo "FAIL: Bluetooth name \"$(cat "$T/alias")\""; exit 1; }
[ "$(wc -l < "$T/sets")" = 1 ] || { echo "FAIL: Bluetooth name set again and again"; exit 1; }
grep -qx 'bt=visible' "$T/run/clock/status" || { echo "FAIL: status"; exit 1; }
echo "ok: Bluetooth name"
echo PASS
