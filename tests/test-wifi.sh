#!/bin/sh
# The agent's Wi-Fi without a cable, on a PC: clock-agent serve on a fake root, with
# tests/fake-wpa_cli for wpa_supplicant. Checks that:
#   - without a known network, it opens its own Wi-Fi (AP_AFTER=1 s instead of 5 min) and
#     serves the Wi-Fi page (AP_TEST_ADDR stands in for 192.168.4.1:80),
#   - the page lists the networks around, refuses a short password, connects to a network,
#   - once connected for 30 s, its own Wi-Fi closes by itself,
#   - "clock-agent hotspot on/off" (the Appareil button) opens and closes it by hand,
#   - a clock face crashing in a loop puts it in rescue mode (screen drawn in /dev/fb0).
# Run from the project: sh tests/test-wifi.sh   (needs Go and python3; about 90 s)
set -eu
PROJ=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
AGENT=$T/clock-agent
PAGE=127.0.0.1:18799
pid=
cleanup() { [ -n "$pid" ] && kill "$pid" 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT
fail() { echo "FAIL: $*"; echo "--- log"; tail -30 "$T/root/var/log/clock-agent.log" 2>/dev/null; exit 1; }
ok() { echo "ok   $*"; }
wait_for() { # seconds, command...
	n=$1; shift
	while [ "$n" -gt 0 ]; do "$@" && return 0; sleep 1; n=$((n - 1)); done
	return 1
}

(cd "$PROJ/dashboard" && go build -o "$AGENT" ./cmd/clock-agent)
R=$T/root
mkdir -p "$R/run/clock" "$R/sbin" "$R/var/lib/clock" "$R/var/log" "$R/etc/clock" "$R/dev"
ln -s "$PROJ/tests/fake-wpa_cli" "$R/sbin/wpa_cli"
echo '{"NouvelleBox":"motdepasse1","Voisin":"secret123"}' > "$R/wpa-world.json"
echo 2026.12.14-1900 > "$R/etc/clock/version"

CLOCK_ROOT=$R AGENT_ADDR=127.0.0.1:18798 AP_AFTER=1 AP_TEST_ADDR=$PAGE "$AGENT" serve > "$T/serve.out" 2>&1 &
pid=$!

# 1. no known network: its own Wi-Fi opens, with the page
wait_for 30 test -s "$R/run/clock/wifi-ap" || fail "its own Wi-Fi didn't open"
grep -q '^ssid=SmartClock-' "$R/run/clock/wifi-ap" && grep -Eq '^pass=[0-9]{8}$' "$R/run/clock/wifi-ap" ||
	fail "wifi-ap: $(cat "$R/run/clock/wifi-ap")"
grep -q 'Wi-Fi perdu : touche ici' "$R/run/clock/notice" || fail "no notice on the screen"
ok "no network: its own Wi-Fi opens ($(sed -n 's/^ssid=//p' "$R/run/clock/wifi-ap")), with a notice"
wait_for 5 curl -fs "http://$PAGE/" -o "$T/page.html" || fail "no page"
grep -q "Wi-Fi de l'horloge" "$T/page.html" && grep -q 'SC1-' "$T/page.html" || fail "page content"
for ask in generate_204 hotspot-detect.html connecttest.txt; do	# Android, iPhone, Windows
	curl -fs "http://$PAGE/$ask" | grep -q 'Connecter' || fail "captive check ($ask) didn't get the page"
done
nets=$(curl -fs "http://$PAGE/api/networks")
echo "$nets" | grep -q '"ssid":"NouvelleBox"' || fail "networks: $nets"
ok "the page answers any address (sign-in pop-up) and lists the networks around"

# 2. a short password is refused, then the right one connects
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST "http://$PAGE/api/connect" -d '{"ssid":"NouvelleBox","password":"court"}')
[ "$code" = 400 ] || fail "short password: HTTP $code"
curl -fs -X POST "http://$PAGE/api/connect" -d '{"ssid":"NouvelleBox","password":"motdepasse1"}' >/dev/null || fail "connect"
wait_for 10 sh -c "curl -fs http://$PAGE/api/state | grep -q '\"state\":\"ok\"'" || fail "state: $(curl -s "http://$PAGE/api/state")"
grep -q 'psk=' "$R/etc/wpa_supplicant/wpa_supplicant.conf" && ! grep -q motdepasse1 "$R/etc/wpa_supplicant/wpa_supplicant.conf" ||
	fail "saved config"
ok "connected to NouvelleBox from the page (key saved, never the password)"

# 3. connected: its own Wi-Fi closes by itself after 30 s
wait_for 60 sh -c "! test -e '$R/run/clock/wifi-ap'" || fail "its own Wi-Fi stayed open"
grep -q '^ssid=NouvelleBox' "$R/run/clock/wifi" || fail "wifi file: $(cat "$R/run/clock/wifi")"
curl -fs -m 2 "http://$PAGE/" >/dev/null 2>&1 && fail "the page is still there"
ok "its own Wi-Fi closed once connected; the page is gone"

# 4. by hand (Appareil): opens while connected, stays, closes
CLOCK_ROOT=$R "$AGENT" hotspot on
wait_for 6 test -s "$R/run/clock/wifi-ap" || fail "hotspot on"
grep -q '^manual=1' "$R/run/clock/wifi-ap" || fail "not manual"
! grep -q 'mot de passe' "$R/run/clock/notice" 2>/dev/null || fail "a banner over the QR code: $(cat "$R/run/clock/notice")"
sleep 12
test -s "$R/run/clock/wifi-ap" || fail "closed too soon (manual, still connected)"
CLOCK_ROOT=$R "$AGENT" hotspot off
wait_for 6 sh -c "! test -e '$R/run/clock/wifi-ap'" || fail "hotspot off"
ok "Changer de Wi-Fi opens it by hand; Fermer closes it"

# 5. the clock face crashing in a loop: rescue mode
now=$(date +%s)
for i in 1 2 3 4 5; do echo "$now"; done > "$R/run/clock/face-starts"
wait_for 10 test -e "$R/run/clock/rescue" || fail "no rescue mode"
wait_for 5 test -s "$R/dev/fb0" || fail "no rescue screen"
[ "$(wc -c < "$R/dev/fb0")" = 1536000 ] || fail "framebuffer size"
CLOCK_ROOT=$R "$AGENT" rescue off
test -e "$R/run/clock/rescue" && fail "rescue off"
ok "a face crashing in a loop gives rescue mode (screen drawn); rescue off lets it go"

echo PASS
