#!/bin/sh
# Host test for the dashboard (dashboard/) end to end, on this PC: the server, and two clocks'
# agents over made-up clock files (CLOCK_ROOT), paired with their code; the page's controls
# through the server; an update package from tools/mkupdate.sh, installed, refused, rolled
# back; and what the page's simulator gets of it (tests/test-sim.sh runs that). Needs Go, curl,
# jq and python3 with PIL; with BUILD=/path/to/build (LVGL in it) and clang for WebAssembly, the
# package has the real simulator, else a made-up one. Uses ports 18780, 18791 and 18792 on
# 127.0.0.1 (and UDP 8781, the clocks' discovery).
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
PIDS=
trap 'for p in $PIDS; do kill $p 2>/dev/null || :; done; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; for f in "$T"/*.log "$T"/c?/var/log/clock-agent.log; do [ -f "$f" ] && { echo "--- $f"; tail -20 "$f"; }; done; exit 1; }
ok() { echo "ok: $*"; }

(cd "$PROJ/dashboard" && go build -o "$T/dash" ./cmd/smartclock-dashboard && go build -o "$T/agent" ./cmd/clock-agent) ||
	fail "build"

URL=http://127.0.0.1:18780
JAR=$T/cookies
"$T/dash" -data "$T/data" -addr 127.0.0.1:18780 > "$T/dash.log" 2>&1 &
PIDS="$PIDS $!"

api() {	# method path [json]: the page's calls, logged in
	if [ -n "${3:-}" ]; then
		curl -s -b "$JAR" -c "$JAR" -X "$1" -H 'Content-Type: application/json' -d "$3" "$URL$2"
	else
		curl -s -b "$JAR" -c "$JAR" -X "$1" "$URL$2"
	fi
}
code() {	# method path [json]: the HTTP status only
	if [ -n "${3:-}" ]; then
		curl -s -o /dev/null -w '%{http_code}' -b "$JAR" -X "$1" -H 'Content-Type: application/json' -d "$3" "$URL$2"
	else
		curl -s -o /dev/null -w '%{http_code}' -b "$JAR" -X "$1" "$URL$2"
	fi
}
wait_for() {	# seconds command...: until the command succeeds
	n=$1; shift
	while ! "$@" >/dev/null 2>&1; do
		n=$((n - 1)); [ $n -gt 0 ] || return 1; sleep 1
	done
}
wait_for 10 curl -s "$URL/api/me" || fail "dashboard didn't start"

# a made-up clock: N cid port
clock() {
	c=$T/c$1
	mkdir -p "$c/etc/clock" "$c/var/lib/clock" "$c/run/clock" "$c/var/log" "$c/proc" "$c/dev" \
		"$c/sys/block/mmcblk0/device" "$c/sys/class/graphics/fb0" "$c/usr/local/bin" \
		"$c/usr/local/share/clock/wake" "$c/usr/local/share/clock/sounds"
	echo "$2" > "$c/sys/block/mmcblk0/device/cid"
	echo 2026.12.14-1000 > "$c/etc/clock/version"
	echo "DASHBOARD_URL=$URL" > "$c/etc/clock/dashboard.conf"
	echo "HA_TOKEN=keep-me" > "$c/etc/clock/ha.conf"
	echo "LATITUDE=1.5" > "$c/etc/clock/weather.conf"
	echo "old face" > "$c/usr/local/bin/clockface"
	printf 'alarm1=off 07:00 Every_day\nalarm2=off 07:00 Every_day\nalarm3=off 07:00 Every_day\nvolume=85\nwake=all\ndawn=0\n' \
		> "$c/var/lib/clock/alarms"
	echo 50 > "$c/var/lib/clock/volume"
	cp "$PROJ/rootfs-overlay/etc/clock/radios.conf" "$c/etc/clock/"
	echo "12345.6 100.0" > "$c/proc/uptime"
	echo 1920 > "$c/sys/class/graphics/fb0/stride"
	head -c $((1920 * 800)) /dev/zero > "$c/dev/fb0"
	for cmd in clock-alarm clock-volume clock-usb; do
		printf '#!/bin/sh\necho "%s $*" >> "%s/calls"\n[ "$1" != report ] || echo "the report"\n' "$cmd" "$c" > "$c/usr/local/bin/$cmd"
		chmod +x "$c/usr/local/bin/$cmd"
	done
	CLOCK_ROOT=$c AGENT_ADDR=127.0.0.1:$3 "$T/agent" serve > "$T/agent$1.log" 2>&1 &
	PIDS="$PIDS $!"
}
clock 1 1501004d4147344a52031a2a2f00b501 18791
clock 2 1501004d41473463c3a75e1e8d00a301 18792
A1="env CLOCK_ROOT=$T/c1 AGENT_ADDR=127.0.0.1:18791 $T/agent"
A2="env CLOCK_ROOT=$T/c2 AGENT_ADDR=127.0.0.1:18792 $T/agent"
S1=$($A1 serial); S2=$($A2 serial)
echo "$S1" | grep -qE '^SC1-[0-9A-Z]{4}-[0-9A-Z]{4}$' || fail "serial $S1"
[ "$S1" != "$S2" ] || fail "two clocks, one serial"
[ "$($A1 serial)" = "$S1" ] || fail "serial not stable"
ok "serials $S1 $S2"

# 1. The password, first launch only; the page needs it
[ "$(code GET /api/clocks)" = 401 ] || fail "clocks without login"
api POST /api/setup '{"password":"horloge42"}' | grep -q true || fail "setup"
[ "$(code POST /api/setup '{"password":"autre123"}')" = 403 ] || fail "second setup"
api POST /api/logout > /dev/null
[ "$(code POST /api/login '{"password":"faux"}')" = 401 ] || fail "wrong password"
api POST /api/login '{"password":"horloge42"}' | grep -q true || fail "login"
ok "password"

# 2. Pairing: the code the clock shows, typed on the page
pair() {	# N agent-command name
	$2 pair > "$T/pair$1.log" 2>&1 &
	pp=$!
	wait_for 10 grep -q '^state=code' "$T/c$1/run/clock/agent-pair" || fail "no code on clock $1"
	cd_=$(sed -n 's/^code=//p' "$T/c$1/run/clock/agent-pair")
	id=$(api GET /api/pending | jq -r ".[] | select(.serial == \"$($2 serial)\") | .id")
	[ -n "$id" ] || fail "no pending request for clock $1"
	[ "$(code POST /api/pending/$id/accept '{"code":"000000"}')" = 403 ] || fail "wrong code accepted"
	api POST "/api/pending/$id/accept" "{\"code\":\"$cd_\",\"name\":\"$3\"}" | jq -e .paired > /dev/null ||
		fail "right code refused"
	wait $pp || fail "pair command failed"
	grep -q '^state=done' "$T/c$1/run/clock/agent-pair" || fail "clock $1 didn't see it paired"
	[ "$(stat -c %a "$T/c$1/var/lib/clock/agent.json")" = 600 ] || fail "key file mode"
}
pair 1 "$A1" Chambre
pair 2 "$A2" Cuisine
[ "$(api GET /api/clocks | jq length)" = 2 ] || fail "two clocks listed"
grep -q '^name=Chambre' "$T/c1/run/clock/agent" || fail "clock 1 name"
grep -q "^paired=1" "$T/c1/run/clock/agent" || fail "clock 1 paired flag"
ok "pairing with the code, two clocks"

# 3. The page drives a clock through the dashboard, signed; unsigned calls are refused
ag() { api "$1" "/api/clocks/$S1/agent$2" "${3:-}"; }
ag GET /status | jq -e ".serial == \"$S1\" and .version == \"2026.12.14-1000\" and (.alarms | length) == 3" > /dev/null ||
	fail "status"
[ "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:18791/status)" = 401 ] || fail "unsigned call answered"
ag POST /alarm '{"n":1,"on":true,"time":"06:45","days":"Weekdays"}' > /dev/null
grep -qx 'clock-alarm set 1 on 06:45 Weekdays' "$T/c1/calls" || fail "alarm"
# the radios are off for now: only the news is offered. An alarm still set to one is said to ring as it
# will, with the wake sounds. Their lines without the #: they're all back
ag GET /status | jq -e '[.radios[].id] == ["journal9"]' > /dev/null || fail "radios offered: $(ag GET /status | jq -c '[.radios[].id]')"
echo 'wake2=radio:skyrock' >> "$T/c1/var/lib/clock/alarms"
ag GET /status | jq -e '.alarms[1].sound == "all"' > /dev/null || fail "an alarm on a radio that's off"
sed -i '/^wake2=/d' "$T/c1/var/lib/clock/alarms"
sed -i 's/^#\([a-z0-9]*|\)/\1/' "$T/c1/etc/clock/radios.conf"
ag GET /status | jq -e '(.radios | length) >= 20 and (.radios[] | select(.id == "rireetchansons") | .category) == "Humour"
	and .alarms[0].sound == "all"' > /dev/null || fail "radios in the status"
ag POST /alarm '{"n":2,"on":true,"time":"07:10","days":"Weekdays","sound":"radio:skyrock"}' > /dev/null
grep -qx 'clock-alarm set 2 on 07:10 Weekdays radio:skyrock' "$T/c1/calls" || fail "alarm with a radio"
[ "$(code POST /api/clocks/$S1/agent/alarm '{"n":2,"on":true,"time":"07:10","days":"Weekdays","sound":"radio:nope"}')" = 400 ] ||
	fail "unknown radio accepted"
[ "$(code POST /api/clocks/$S1/agent/alarm '{"n":2,"on":true,"time":"07:10","days":"Weekdays","sound":"../x"}')" = 400 ] ||
	fail "a path accepted as a sound"
echo 'wake2=radio:skyrock' >> "$T/c1/var/lib/clock/alarms"
ag GET /status | jq -e '.alarms[1].sound == "radio:skyrock" and .alarms[2].sound == "all"' > /dev/null ||
	fail "each alarm's sound in the status"
ag POST '/alarm/ring?n=2' > /dev/null
grep -qx 'clock-alarm ring 2' "$T/c1/calls" || fail "ring with alarm 2's sound"
[ "$(code POST /api/clocks/$S1/agent/alarm '{"n":1,"on":true,"time":"6h45","days":"Weekdays"}')" = 400 ] ||
	fail "bad time accepted"
ag POST /volume '{"value":80}' > /dev/null
grep -qx 'clock-volume set 80' "$T/c1/calls" || fail "volume"
ag POST /brightness '{"value":"35"}' > /dev/null
[ "$(cat "$T/c1/var/lib/clock/brightness")" = 35 ] || fail "brightness"
ag POST /alarm/setting '{"key":"dawn","value":"30"}' > /dev/null
grep -qx 'clock-alarm dawn 30' "$T/c1/calls" || fail "dawn"
# how long Répéter waits
ag GET /status | jq -e '.snooze == 9' > /dev/null || fail "Répéter's length, never chosen"
echo snooze=20 >> "$T/c1/var/lib/clock/alarms"
ag GET /status | jq -e '.snooze == 20' > /dev/null || fail "Répéter's length"
ag POST /alarm/setting '{"key":"snooze","value":"15"}' > /dev/null
grep -qx 'clock-alarm snooze-min 15' "$T/c1/calls" || fail "Répéter's length, chosen"
for v in 0 61 abc -5 ''; do
	[ "$(code POST /api/clocks/$S1/agent/alarm/setting "{\"key\":\"snooze\",\"value\":\"$v\"}")" = 400 ] ||
		fail "Répéter's length: \"$v\" accepted"
done
# the USB port: started with the agent, then chosen
grep -qx 'clock-usb boot' "$T/c1/calls" || fail "the USB port isn't started"
ag GET /status | jq -e '.usb == null' > /dev/null || fail "a USB port that says nothing"
printf 'mode=charger\nstate=wait\n' > "$T/c1/run/clock/usb"
ag GET /status | jq -e '.usb == {mode: "charger", state: "wait", files: true}' > /dev/null || fail "the USB port in the status"
for m in charger files pc; do
	ag POST /usb "{\"mode\":\"$m\"}" | jq -e '.state == "wait"' > /dev/null || fail "the USB port: $m"
	grep -qx "clock-usb $m" "$T/c1/calls" || fail "the USB port: $m isn't passed on"
done
for m in boot status button report '' 'charger; reboot'; do
	[ "$(code POST /api/clocks/$S1/agent/usb "{\"mode\":\"$m\"}")" = 400 ] || fail "the USB port: \"$m\" accepted"
done
# what the kernel says of the port is in the logs
ag GET /logs | jq -r .agent | grep -A3 -e '--- port USB ---' | grep -q 'the report' || fail "the USB port isn't in the logs"
ag POST /notice '{"text":"Le dîner est prêt !","seconds":60}' > /dev/null
grep -qx 'text=Le dîner est prêt !' "$T/c1/run/clock/notice" || fail "notice"
ag POST /bluetooth '{"visible":false}' > /dev/null
[ -e "$T/c1/var/lib/clock/bt-hidden" ] || fail "bluetooth hidden"
api GET "/api/clocks/$S1/agent/screenshot" | head -c 8 | od -An -tx1 | grep -q '89 50 4e 47' || fail "screenshot"
api PATCH "/api/clocks/$S1" '{"name":"Chambre parents","room":"Étage"}' > /dev/null
grep -q '^name=Chambre parents' "$T/c1/run/clock/agent" || fail "rename reaches the clock"
ok "remote controls"

# used from afar: the live picture, a finger and the buttons, through the page's own way
live() { curl -s -D "$T/live.h" -o "$T/live.jpg" -b "$JAR" "$URL/api/clocks/$S1/agent/live?last=${1:-}"; }
live; grep -qi '^content-type: image/jpeg' "$T/live.h" && head -c 3 "$T/live.jpg" | od -An -tx1 | grep -q 'ff d8 ff' || fail "the live picture"
id=$(tr -d '\r' < "$T/live.h" | sed -n 's/^[Xx]-[Pp]icture: //p')
[ -n "$id" ] || fail "the live picture has no name: $(cat "$T/live.h")"
{ sleep 0.5; printf '\377\377\377\377' | dd of="$T/c1/dev/fb0" conv=notrunc 2> /dev/null; } &
live "$id"; [ -s "$T/live.jpg" ] && ! grep -qi "^x-picture: $id" "$T/live.h" || fail "the live picture doesn't follow"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$URL/api/clocks/$S1/agent/live")" = 401 ] || fail "the live picture without the password"
[ "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:18791/live)" = 401 ] || fail "the clock's live picture, unsigned"
TOUCH='{"points":[[400,300,1],[400,300,0]]}'
[ "$(code POST /api/clocks/$S1/agent/touch "$TOUCH")" = 400 ] || fail "a finger, and no clock face"
mkfifo "$T/c1/run/clock/touch"
sleep 1000 3<> "$T/c1/run/clock/touch" & PIDS="$PIDS $!"	# a clock face listening
ag POST /touch "$TOUCH" | jq -e .ok > /dev/null || fail "a finger"
[ "$(timeout 1 head -n 2 "$T/c1/run/clock/touch" | tr '\n' ,)" = "400 300 1,400 300 0," ] || fail "what the clock face gets of a finger"
printf 'VOLUP="%s up"\n' "$T/c1/usr/local/bin/clock-volume" > "$T/c1/etc/clock/keys.conf"
ag POST /button '{"button":"up"}' > /dev/null
grep -qx 'clock-volume up' "$T/c1/calls" || fail "the + button"
[ "$(curl -s -o /dev/null -w '%{http_code}' -X POST -d "$TOUCH" "$URL/api/clocks/$S1/agent/touch")" = 401 ] || fail "a finger without the password"
ok "used from afar"

# the clock's look: only what the clock offers, merged into the file it keeps its choices in
look=$T/c1/var/lib/clock/face
[ "$(code GET /api/clocks/$S1/agent/look)" = 400 ] || fail "a look from a clock face that doesn't say"
ag GET /status | jq -e '.look == null' > /dev/null || fail "an older clock's status"
printf '%s\n' face=liquide colour= background=auto glass=liquid icons=line night=22:00-07:00 sky=1 rain=1 summary=1 \
	picture=0 colours=ffffff,ff9f0a 'backgrounds=wallpaper|Image;auto|Auto;day|Jour;ocean|Océan' 'faces=liquide|Liquide|0|1;titan|Titan|1|1;volets|Volets|0|0' > "$T/c1/run/clock/look"
ag GET /look | jq -e '.face == "liquide" and .rain and (.faces | length) == 3 and .faces[2] ==
	{key: "volets", name: "Volets", colour: false, back: false} and .colours[1] == "ff9f0a"
	and .backgrounds[3] == {key: "ocean", name: "Océan"}' > /dev/null || fail "look"
ag GET /status | jq -e '.look.night == "22:00-07:00"' > /dev/null || fail "look in the status"
printf 'face=volets\nsky=0\nlater=kept\n' > "$look"
ag POST /look '{"face":"titan","colour":"ff9f0a"}' | jq -e .ok > /dev/null || fail "a face and its colour"
[ "$(sort "$look" | tr '\n' ' ')" = "colour=ff9f0a face=titan later=kept sky=0 " ] || fail "merged: $(cat "$look")"
ag POST /look '{"colour":"","sky":true,"night":"21:15-06:45"}' > /dev/null
[ "$(sort "$look" | tr '\n' ' ')" = "face=titan later=kept night=21:15-06:45 sky=1 " ] || fail "merged: $(cat "$look")"
cp "$look" "$T/look.was"
for bad in '{"face":"nope"}' '{"face":3}' '{"colour":"red"}' '{"colour":"ff9f0a\nface=x"}' '{"background":"wallpaper"}' \
	'{"background":"../x"}' '{"background":"dune"}' '{"glass":""}' '{"night":"25:00-07:00"}' '{"night":"22:00-22:00"}' '{"sky":"1"}' \
	'{"picture":true}' '{"face":"titan","x":1}' '[]'; do
	[ "$(code POST /api/clocks/$S1/agent/look "$bad")" = 400 ] || fail "accepted: $bad"
done
cmp -s "$look" "$T/look.was" || fail "a refused choice changed the file"
# the sky on the night screen: only for a clock face that has it
ag GET /look | jq -e 'has("stars") or has("starlight") | not' > /dev/null || fail "stars, on a face without them"
for w in '{"stars":true}' '{"starlight":"low"}'; do
	[ "$(code POST /api/clocks/$S1/agent/look "$w")" = 400 ] || fail "accepted by a face without the sky: $w"
done
printf 'stars=0\nstarlight=medium\n' >> "$T/c1/run/clock/look"
ag GET /look | jq -e '.stars == false and .starlight == "medium"' > /dev/null || fail "the sky in the look"
ag POST /look '{"stars":true,"starlight":"high"}' | jq -e .ok > /dev/null || fail "the sky chosen"
grep -qx stars=1 "$look" && grep -qx starlight=high "$look" || fail "the sky: $(cat "$look")"
for w in '{"stars":"yes"}' '{"starlight":"blinding"}' '{"starlight":true}'; do
	[ "$(code POST /api/clocks/$S1/agent/look "$w")" = 400 ] || fail "accepted: $w"
done
# used from afar or not: only for a clock face that can, and it's the clock that refuses
ag GET /look | jq -e 'has("remote") | not' > /dev/null || fail "a face that can't be used from afar"
[ "$(code POST /api/clocks/$S1/agent/look '{"remote":false}')" = 400 ] || fail "forbidden, on a face that can't"
echo remote=1 >> "$T/c1/run/clock/look"
ag GET /status | jq -e '.look.remote == true' > /dev/null || fail "used from afar, in the status"
ag POST /look '{"remote":false}' | jq -e .ok > /dev/null && grep -qx remote=0 "$look" || fail "forbidden: $(cat "$look")"
[ "$(code POST /api/clocks/$S1/agent/touch "$TOUCH")" = 400 ] || fail "a finger, though it's forbidden"
[ "$(code POST /api/clocks/$S1/agent/button '{"button":"up"}')" = 400 ] || fail "a button, though it's forbidden"
ag POST /look '{"remote":true}' > /dev/null; ag POST /touch "$TOUCH" | jq -e .ok > /dev/null || fail "allowed again"
# its microphones: never by default, only if the switch at the back is on, and the clock face told
mkdir -p "$T/c1/usr/bin"
printf '#!/bin/sh\necho $$ > "%s/arecord"\nwhile head -c 38400 /dev/urandom; do sleep 0.09; done\n' "$T" > "$T/c1/usr/bin/arecord"
chmod +x "$T/c1/usr/bin/arecord"; echo on > "$T/c1/run/clock/mic"
mic() { curl -s -D "$T/mic.h" -o "$T/mic.pcm" -w '%{http_code}' -b "$JAR" "$URL/api/clocks/$S1/agent/mic?from=${1:-}"; }
[ "$(code POST /api/clocks/$S1/agent/look '{"mic":true}')" = 400 ] || fail "listened to, on a face that can't say it"
echo mic=0 >> "$T/c1/run/clock/look"
[ "$(mic)" = 400 ] && [ ! -e "$T/arecord" ] || fail "listened to by default"
ag GET /status | jq -e '.look.mic == false' > /dev/null || fail "the microphones, in the status"
ag POST /look '{"mic":true}' | jq -e .ok > /dev/null && grep -qx mic=1 "$look" || fail "the microphones allowed: $(cat "$look")"
[ "$(mic)" = 200 ] && [ "$(wc -c < "$T/mic.pcm")" -ge 3200 ] || fail "the microphones: $(cat "$T/mic.h")"
at=$(tr -d '\r' < "$T/mic.h" | sed -n 's/^[Xx]-[Ss]ound: //p')
[ "$(mic "$at")" = 200 ] && [ "$(tr -d '\r' < "$T/mic.h" | sed -n 's/^[Xx]-[Ss]ound: //p')" -gt "$at" ] || fail "what follows, after '$at'"
timeout 1 cat "$T/c1/run/clock/touch" | grep -qx m || fail "the clock face isn't told that it's listened to"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$URL/api/clocks/$S1/agent/mic")" = 401 ] || fail "the microphones without the password"
[ "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:18791/mic)" = 401 ] || fail "the clock's microphones, unsigned"
echo off > "$T/c1/run/clock/mic"; [ "$(mic)" = 400 ] || fail "listened to with the switch off"
sleep 1.5; ! kill -0 "$(cat "$T/arecord")" 2> /dev/null || fail "still recording with the switch off"
ok "the microphones"
cp "$T/look.was" "$look"
# (these only read the cookie: api would have them all write its file at once)
for i in 1 2 3 4 5 6; do
	curl -s -b "$JAR" -X POST -H 'Content-Type: application/json' -d "{\"rain\":$([ $((i % 2)) = 0 ] && echo true || echo false)}" \
		"$URL/api/clocks/$S1/agent/look" > /dev/null &
	k="${k:-} $!"
done
wait $k
[ "$(grep -c . "$look")" = 5 ] || fail "several at once: $(cat "$look")"
ok "the clock's look"

# 4. A wallpaper (any picture, made 800x480) and a wake sound
python3 -I -c "from PIL import Image; Image.new('RGB', (1200, 1600), (120, 40, 200)).save('$T/pic.jpg')"
curl -s -b "$JAR" --data-binary "@$T/pic.jpg" "$URL/api/clocks/$S1/wallpaper?which=night" | grep -q true || fail "wallpaper"
[ "$(stat -c %s "$T/c1/etc/clock/wallpaper-night.ppm")" = $((15 + 800 * 480 * 3)) ] || fail "wallpaper size"
head -c 15 "$T/c1/etc/clock/wallpaper-night.ppm" | grep -q 'P6' || fail "wallpaper format"
grep -q '^background=' "$look" && fail "the night's picture changed the background"
ag POST /look '{"background":"ocean"}' | jq -e .ok > /dev/null && grep -qx background=ocean "$look" || fail "a background"
curl -s -b "$JAR" --data-binary "@$T/pic.jpg" "$URL/api/clocks/$S1/wallpaper?which=day" | grep -q true || fail "the day's wallpaper"
grep -qx 'background=wallpaper' "$look" && grep -qx 'face=titan' "$look" || fail "a picture sent doesn't show: $(cat "$look")"
python3 -I -c "
import wave
w = wave.open('$T/s.wav', 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000)
w.writeframes(b'\0' * 48000 * 4); w.close()"
curl -s -b "$JAR" --data-binary "@$T/s.wav" "$URL/api/clocks/$S1/sound?name=R%C3%A9veil%20doux" | jq -e '.name == "1-Réveil doux"' > /dev/null ||
	fail "sound"
[ -f "$T/c1/usr/local/share/clock/wake/1-Réveil doux.wav" ] || fail "sound file"
printf 'not audio' > "$T/bad.bin"
[ "$(curl -s -o /dev/null -w '%{http_code}' -b "$JAR" --data-binary "@$T/bad.bin" "$URL/api/clocks/$S1/sound?name=x")" = 400 ] ||
	fail "junk sound accepted"
ok "wallpaper and wake sound"

# 5. An update package from a build (tools/mkupdate.sh), and the clocks asking for it
R=$T/build/alpine/rootfs
mkdir -p "$R/etc/clock" "$R/usr/local/bin" "$R/usr/local/share/clock/wake" "$R/etc/wpa_supplicant"
echo 2026.12.15-0900 > "$R/etc/clock/version"
echo "new face" > "$R/usr/local/bin/clockface"; chmod 755 "$R/usr/local/bin/clockface"
echo "HA_TOKEN=from-the-pc" > "$R/etc/clock/ha.conf"
echo "LATITUDE=2.5" > "$R/etc/clock/weather.conf"
echo "secret" > "$R/etc/wpa_supplicant/wpa_supplicant.conf"
echo "x" > "$R/usr/local/share/clock/wake/1-Mine.wav"
echo "::respawn:/usr/local/bin/clockface" > "$R/etc/inittab"
mkdir -p "$R/usr/share/fonts/clock"
echo "a font" > "$R/usr/share/fonts/clock/Inter-Regular.otf"
# what's already compiled there saves this one a full build
[ ! -d "${BUILD:-/none}/clockface-web" ] || cp -a "$BUILD/clockface-web" "$T/build/"
LVGL=${BUILD:-/none}/lvgl BUILD=$T/build sh "$PROJ/tools/mkupdate.sh" "Plus de basses" > "$T/mkupdate.log" 2>&1 || fail "mkupdate"
PKG=$T/build/smartclock-update-2026.12.15-0900.tar.gz
tar -xzOf "$PKG" manifest.json | jq -e '(.files | sort) == ["/etc/inittab", "/usr/local/bin/clockface", "/usr/share/fonts/clock/Inter-Regular.otf"] and .version == "2026.12.15-0900"' > /dev/null ||
	fail "package contents: $(tar -tzf "$PKG" | tr '\n' ' ')"
# sent without a simulator first, as the packages of before
python3 -I - "$PKG" "$T/plain.tar.gz" "$T/sim.tar.gz" <<'PY'
import io, json, sys, tarfile
pkg, plain, sim = sys.argv[1:]
members = [(m, t.extractfile(m).read() if m.isfile() else None) for t in [tarfile.open(pkg)] for m in t]
had = any(m.name == "sim/clockface.wasm" for m, _ in members)
def write(out, with_sim):
    with tarfile.open(out, "w:gz") as t:
        def add(m, data):
            m.size = len(data or b"")
            t.addfile(m, io.BytesIO(data) if data is not None else None)
        for m, data in members:
            if m.name == "manifest.json":
                j = json.loads(data)
                j.pop("sim", None)
                if with_sim:
                    j["sim"] = 1
                data = json.dumps(j).encode()
            elif m.name.split("/")[0] == "sim" and not with_sim:
                continue
            add(m, data)
        if with_sim and not had:
            add(tarfile.TarInfo("sim/clockface.wasm"), b"\0asm made up")
write(plain, False)
write(sim, True)
print("simulator: " + ("the real one" if had else "a made-up one"))
PY
curl -s -b "$JAR" --data-binary "@$T/plain.tar.gz" "$URL/api/packages" | jq -e '.sim == 0' > /dev/null || fail "upload without a simulator"
[ "$(code GET /api/packages/2026.12.15-0900/sim)" = 404 ] || fail "a simulator from a package without one"
tar -tzf "$PKG" | grep -q '^sim/clockface.wasm$' || PKG=$T/sim.tar.gz
curl -s -b "$JAR" --data-binary "@$PKG" "$URL/api/packages" | jq -e '.version == "2026.12.15-0900" and .sim == 1' > /dev/null || fail "upload"
curl -s --compressed -b "$JAR" "$URL/api/packages/2026.12.15-0900/sim" > "$T/got.tar"
[ "$(tar -tf "$T/got.tar" | sort | tr '\n' ' ')" = "root/usr/share/fonts/clock/Inter-Regular.otf sim/clockface.wasm " ] ||
	fail "what the simulator gets: $(tar -tf "$T/got.tar" | tr '\n' ' ')"
tar -xOf "$T/got.tar" sim/clockface.wasm | cmp - "$T/build/clockface-web/clockface.wasm" 2> /dev/null ||
	[ "$PKG" = "$T/sim.tar.gz" ] || fail "the simulator changed on the way"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$URL/api/packages/2026.12.15-0900/sim")" = 401 ] || fail "the simulator without logging in"
ok "simulator: only for a package that has one, and once logged in"
api GET /api/clocks | jq -e '[.[] | .update] == ["2026.12.15-0900", "2026.12.15-0900"]' > /dev/null || fail "offered to both"
api PATCH /api/packages/2026.12.15-0900 "{\"target\":\"some\",\"serials\":[\"$S2\"]}" > /dev/null
$A1 update check > /dev/null 2>&1 || :
grep -q '^state=none' "$T/c1/run/clock/agent-update" || fail "clock 1 offered a version meant for clock 2"
api PATCH /api/packages/2026.12.15-0900 '{"target":"all"}' > /dev/null
$A1 update check > /dev/null 2>&1
grep -q '^state=available' "$T/c1/run/clock/agent-update" || fail "check"
grep -q '^version=2026.12.15-0900' "$T/c1/run/clock/agent-update" || fail "check version"
ok "package made, uploaded, targeted"

echo state=ringing > "$T/c1/run/clock/alarm"
$A1 update install > /dev/null 2>&1 && fail "installed while ringing"
: > "$T/c1/run/clock/alarm"
# from the page, as the Installer button does: the clock fetches it itself; meanwhile, the
# progress the clock face's bar shows, as it goes
(while :; do sed -n 's/^progress=//p' "$T/c1/run/clock/agent-update" 2>/dev/null; sleep 0.02; done) \
	> "$T/progress.log" & WATCH=$!
ag POST /update '{"action":"install"}' > /dev/null
wait_for 15 grep -q '^state=done' "$T/c1/run/clock/agent-update" || fail "install: $(cat "$T/c1/run/clock/agent-update")"
sleep 0.1; kill $WATCH
grep -q '^progress=100$' "$T/c1/run/clock/agent-update" || fail "progress not at 100 when done"
awk 'NF { if ($1 + 0 < last) bad = 1; last = $1 + 0 } END { exit bad || last != 100 }' "$T/progress.log" ||
	fail "progress went back: $(uniq "$T/progress.log" | tr '\n' ' ')"
ok "update progress $(uniq "$T/progress.log" | tr '\n' ' ')"
[ "$(cat "$T/c1/etc/clock/version")" = 2026.12.15-0900 ] || fail "version after install"
[ "$(cat "$T/c1/usr/local/bin/clockface")" = "new face" ] || fail "face not replaced"
[ -x "$T/c1/usr/local/bin/clockface" ] || fail "face not executable"
[ -z "$(find "$T/c1" -name '*.wasm')" ] || fail "the simulator landed on the clock"
grep -q keep-me "$T/c1/etc/clock/ha.conf" || fail "ha.conf overwritten"
grep -q 'LATITUDE=1.5' "$T/c1/etc/clock/weather.conf" || fail "the clock's town overwritten"
[ ! -e "$T/c1/usr/local/share/clock/wake/1-Mine.wav" ] || fail "wake sound from the PC installed"
[ "$(cat "$T/c1/etc/inittab")" = "::respawn:/usr/local/bin/clockface" ] || fail "inittab"
wait_for 5 sh -c "curl -s -b '$JAR' '$URL/api/clocks' | jq -e '.[] | select(.serial == \"$S1\") | .events[0].kind == \"installed\" and .update == \"\"'" ||
	fail "dashboard didn't hear of the install"
ok "install (and not while ringing)"

$A1 update rollback > /dev/null 2>&1 || fail "rollback"
[ "$(cat "$T/c1/etc/clock/version")" = 2026.12.14-1000 ] || fail "version after rollback"
[ "$(cat "$T/c1/usr/local/bin/clockface")" = "old face" ] || fail "face after rollback"
[ ! -e "$T/c1/etc/inittab" ] || fail "a file the update added stayed"
ok "rollback"

# a face that doesn't come back: rolled back by itself
: > "$T/c2/run/clock/test-face-dies"
$A2 update install > /dev/null 2>&1 && fail "install with a dying face succeeded"
grep -q '^state=rolledback' "$T/c2/run/clock/agent-update" || fail "no automatic rollback"
[ "$(cat "$T/c2/usr/local/bin/clockface")" = "old face" ] || fail "face after automatic rollback"
[ "$(cat "$T/c2/etc/clock/version")" = 2026.12.14-1000 ] || fail "version after automatic rollback"
ok "automatic rollback"

# a package changed on the server after upload: refused
python3 -I -c "
f = open('$T/data/packages/2026.12.15-0900.tar.gz', 'r+b'); f.seek(100); b = f.read(1); f.seek(100)
f.write(bytes([b[0] ^ 0xff])); f.close()"
$A1 update install > /dev/null 2>&1 && fail "tampered package installed"
grep -q '^state=error' "$T/c1/run/clock/agent-update" || fail "tampered: no error"
[ "$(cat "$T/c1/etc/clock/version")" = 2026.12.14-1000 ] || fail "tampered package changed the version"
ok "tampered package refused"

# 6. Forgetting a clock: its key goes on both sides
api DELETE "/api/clocks/$S1" > /dev/null
[ ! -e "$T/c1/var/lib/clock/agent.json" ] || fail "clock kept its key"
[ "$(api GET /api/clocks | jq length)" = 1 ] || fail "clock still listed"
[ "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:18791/status)" = 403 ] || fail "unpaired agent answers"
ok "unpair"

# every file field is a wide drop zone (dropZone in app.js), none a bare browser button
W=$PROJ/dashboard/cmd/smartclock-dashboard/web
[ "$(grep -o 'type="file"' "$W/app.js" | wc -l)" -eq 1 ] && [ "$(grep -o '\${dropZone(' "$W/app.js" | wc -l)" -eq 4 ] ||
	fail "a file field isn't a drop zone"
# and each file goes with its progress shown (upload in app.js): fetch can't tell it
[ "$(grep -c '[^n] upload(`\|[^n] upload("' "$W/app.js")" -eq 4 ] && ! grep -n 'api("POST".*\(files\[0\]\|, f)\)' "$W/app.js" ||
	fail "a file sent without its progress"
ok "files: dropped on wide zones, sent with their progress"

# the page: a key handler written "e.key === ... && ..." returns false for every other key and
# cancels it, so nothing can be typed in that field (the login and pairing-code bug)
! grep -nE '\.onkey(down|press)[^;]*=>[^{]*&&' "$PROJ/dashboard/cmd/smartclock-dashboard/web/app.js" ||
	fail "a key handler cancels typing"
ok "key handlers let typing through"

echo "PASS test-dashboard"
