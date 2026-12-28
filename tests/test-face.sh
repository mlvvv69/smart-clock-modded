#!/bin/sh
# The clock face on this PC, touched by a scripted finger: the six tabs, their bar and the swipes, what
# opens over them and how one comes back; the settings (a face, a colour and the
# switches are kept in the file "face"), the rain in the pill, and the morning's summary, which
# opens when an alarm is stopped but not after a nap, nor when it's put on Répéter; the night
# screen's sky, black without it; the volume's bar and Répéter's length while an alarm rings; the
# USB port; the dashboard's choices, applied while it runs; and the clock used from there and listened
# to, or not. Its twenty parts run at the same time, each in its own directory.
#   BUILD=/path/to/build sh tests/test-face.sh       (LVGL in $BUILD/lvgl, as tools/clocksim.sh)
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:?set BUILD to the build directory holding lvgl/}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

make -s -C "$PROJ/userspace/clockface" SIM=1 LVGL="$BUILD/lvgl" OUT="$BUILD/clockface-sim" -j"$(nproc)"

export TZ=Europe/Paris
NOW=$(date -d '2026-12-22 07:05' +%s)

# a clock at 07:05, without an alarm ringing
fresh() {
	rm -rf "$T/run"
	mkdir "$T/run"
	printf 'BACKGROUND=auto\nGLASS=liquid\nNIGHT_SCREEN=22:00-07:00\n' > "$T/run/clockface.conf"
	printf 'cloudy\n6°  Couvert\n' > "$T/run/weather"
	printf 'Wed 07:00\n' > "$T/run/alarm-next"
	printf 'alarm1=on 07:00 Weekdays\n' > "$T/run/alarms"
	printf 'state=idle\nalarm=\nsnooze_until=\n' > "$T/run/alarm"
	today "" "" rain
}
# rain from, until (minutes from now), and what
today() {
	{
		echo "rain_start=${1:+$((NOW + $1 * 60))}"
		echo "rain_end=${2:+$((NOW + $2 * 60))}"
		printf '%s\n' "rain_kind=$3" sunrise=08:41 sunset=16:56 daylight=29700 daylight_diff=40 \
			feels=3 high=8 low=3 wind=18 gusts=42 rain_prob=20 rain_mm=0.4 'tomorrow=rainy|Averses|10|4'
	} > "$T/run/today"
	touch -d "@$NOW" "$T/run/weather" "$T/run/today"
}
# face VIEW "TOUCHES": the texts on the screen, in $T/texts
face() {
	SIM_TEXTS=1 SIM_RUN=$T/run SIM_FONTS=$PROJ/userspace/clockface/fonts SIM_TIME=$NOW SIM_VIEW=$1 \
		SIM_TOUCH="$2" SIM_OUT=$T/out.ppm "$BUILD/clockface-sim/clockface" > "$T/texts" 2> "$T/err" ||
		fail "$1 [$2]: $(cat "$T/err")"
}
shows() { grep -q "^text: .*$1" "$T/texts" || fail "$2: no \"$1\" in: $(cat "$T/texts")"; }
hides() { ! grep -q "^text: .*$1" "$T/texts" || fail "$2: \"$1\" is on the screen"; }
kept() { grep -qx "$1" "$T/run/face" || fail "$2: no $1 in: $(cat "$T/run/face")"; }

# ---- the pill ----
pill() {
for c in '20|50|rain|Pluie dans 20 min' '-10|25|rain|Pluie encore 25 min' '58||snow|Neige dans 1 h' \
	'3|40|heavy|Forte pluie dans 5 min' '|||Couvert' '200|240|rain|Couvert' '-60||rain|Couvert'; do
	fresh
	today "$(echo "$c" | cut -d'|' -f1)" "$(echo "$c" | cut -d'|' -f2)" "$(echo "$c" | cut -d'|' -f3)"
	face home ""
	shows "$(echo "$c" | cut -d'|' -f4)" "rain $c"
done
fresh
today 20 50 rain
touch -d "@$((NOW - 3600))" "$T/run/today"
face home ""
shows Couvert "an old rain forecast"
fresh
today 20 50 rain
echo rain=0 > "$T/run/face"
face home ""
shows Couvert "the rain, when it isn't to be announced"
echo "ok: the rain in the pill"
}

# ---- the tabs ----
BAR="400,60"				# a tap on the clock brings the bar; its six buttons
T1=82,434 T2=209,434 T3=336,434 T4=463,434 T5=590,434 T6=717,434
tabs() {
fresh
face home "$BAR $T1"; shows "En semaine" "the alarms' tab"
face home "$BAR $T3"; shows Prévisions "the weather's tab"
face home "$BAR $T4"; shows "Smart Clock" "the music's tab"
face home "$BAR $T5"; shows Démarrer "the timer's tab"
face home "$BAR $T6"; shows "Fond d'écran" "the settings' tab"
face home "$BAR $T6 $T2"; shows Couvert "back to the clock"; hides "Fond d'écran" "back to the clock"
face home "$T6"; shows Couvert "a tap low on the clock isn't one on a bar that's away"
face home "400,10>400,300 $T5"; shows Démarrer "the control centre, then a tab under it"
# swipes: the page beside, in the bar's order, and none past the ends
R="150,200>700,200" L="700,200>150,200"
face home "$R"; shows "En semaine" "a swipe to the right"
face home "$R $R"; shows "En semaine" "past the first"
face home "$R $L"; shows Couvert "there and back"
face home "$L $L"; shows "Smart Clock" "two swipes to the left"
face home "$L $L $L"; shows Démarrer "three"
face home "$L $L $L $L $L"; shows "Fond d'écran" "past the last"
echo "ok: the tabs and the swipes"
}

# ---- what opens over a page: the arrow, or a swipe to the right, comes back to it ----
B=62,44
ways() {
fresh
face alarms "300,75"; shows Enregistrer "an alarm"
face alarms "300,75 $B"; hides Enregistrer "an alarm's arrow"; shows "En semaine" "an alarm's arrow"
face alarms "300,75 600,150 $B"; shows Enregistrer "the days' arrow"
face alarms "300,75 600,150"; shows "Le week-end" "the days"
face alarms "300,75 600,400"; shows "Son du réveil" "the sounds"
face alarms "300,75 600,400 300,440>700,440"; shows Enregistrer "a swipe on the sounds"
face timer "293,48"; shows "10 min" "the nap"
face settings "303,295"; shows "Simulateur d'aube" "a tile"
face settings "303,295 $B"; shows "Fond d'écran" "a section's arrow"
face settings "303,295 300,440>700,440"; shows "Fond d'écran" "a swipe on a section"
# a finger held on the clock: the faces, and back to the clock
face home "400,60!"; shows Titan "a finger that stays"
face home "400,60! $B"; shows Couvert "back from there"; hides Titan "back from there"
face home "$BAR $T5 400,60!"; hides Titan "a finger that stays elsewhere"
echo "ok: the ways in and back"
}

# ---- an alarm's sound: the radios turned off (their lines start with # in radios.conf) ----
sounds() {
fresh
mkdir "$T/run/wake"
: > "$T/run/wake/1-Calme.wav"; : > "$T/run/wake/2-Brutal.wav"
printf 'wake1=radio:rap\nwake2=radio:news\n' >> "$T/run/alarms"
printf 'news|Sonneries|Le journal|rss:http://x.test/f\nrap|Rap|Radio rap|http://x.test/r\n' > "$T/run/radios.conf"
face alarms ""; shows "Radio rap" "a radio"; shows "Le journal" "the news"
face alarms "300,75 600,400"; shows Sonneries "the categories"; shows Rap "the categories"
sed -i 's/^rap/#rap/' "$T/run/radios.conf"
face alarms ""; hides Radio "a radio turned off"; shows "Toutes les sonneries" "a radio turned off"
shows "Le journal" "the news, the radios off"
face alarms "300,75 600,400"; hides Rap "the radios off"; shows "Toutes à la suite" "the radios off"
shows "Le journal" "the sounds, the radios off"; shows Brutal "the sounds, the radios off"
hides Sonneries "one category: nothing to choose from"
hides "radio" "the radios off"
echo "ok: the sounds, with the radios and without"
}

# ---- the motions ----
motions() {
fresh
# faster than they are: each one ends where the last touch sent it
SIM_TOUCH_MS=40 face home "$BAR $T1 $T6 $T3 $T5"; shows Démarrer "quick taps on the bar"
SIM_TOUCH_MS=60 face settings "303,295 $B 496,295 $B 690,105"; shows "Luminosité auto" "quick ways in and out"
SIM_TOUCH_MS=40 face alarms "300,75 600,150 $B $B $T2"; shows Couvert "quick ways out"
# a clock too slow for them: lighter motions, then none; everything still gets where it's sent
SIM_SLOW_MS=80 face home "$BAR $T5 $T6 $T5"; shows Démarrer "a slow clock"
grep -q "lighter motion (1)" "$T/err" || fail "a slow clock: nothing lighter"
SIM_SLOW_MS=160 face home "$BAR $T5 $T6 $T5 $T6 303,295 $B 496,295"; shows "Lumière du ciel" "a very slow clock"
grep -q "lighter motion (2)" "$T/err" || fail "a very slow clock: it still moves"
face home "$BAR $T5 $T6 $T5 $T6"
! grep -q "lighter motion" "$T/err" || fail "lighter motions for nothing: $(cat "$T/err")"
echo "ok: the motions, touched in the middle and on a slow clock"
}

# ---- the settings ----
settings() {
fresh
face home "400,10>400,300 717,434 207,105"
shows Titan "swiping down, Réglages, then the faces"
face settings-0 "400,260"			# Titan
kept face=titan "a tap on Titan"
face settings-0 "288,130"			# orange
kept face=titan "a colour"
kept colour=ff9f0a "a colour"
face settings-0 "65,130"			# the face's own again
! grep -q colour= "$T/run/face" || fail "the face's own colour is stored"
face settings-1 "684,126"			# frosted
kept glass=frosted "Dépoli"
face settings-1 "497,235"			# the day's background
kept background=day "the background"
kept glass=frosted "after a restart"
face settings-1 "690,390"			# in the second row
kept background=lagoon "one that isn't a time of day's"
face settings-1 "544,126"			# liquid, as in clockface.conf: not stored
! grep -q glass= "$T/run/face" || fail "a setting that's clockface.conf's is stored"
face settings-3 "716,132 716,221"
kept sky=0 "the living weather, off"
kept rain=0 "the rain, off"
face settings-5 "196,214"			# the night starts earlier
kept night=21:30-07:00 "the night's hours"
face settings-5 "716,132"
kept night=off "the night screen, off"
face settings ""
shows "Écran normal" "the night's tile"
echo "ok: the settings, and they're kept"
}
# unreadable or made-up values change nothing
broken() {
fresh
printf 'face=nope\ncolour=zz\nbackground=\nnight=99:00-07:00\nglass\n=\n' > "$T/run/face"
face home ""
shows Couvert "a broken file"
echo "ok: a broken settings file"
}

# ---- the morning's summary ----
summary() {
ringing() { printf 'state=ringing\nalarm=%s\nsnooze_until=\n' "$1" > "$T/run/alarm"; }
fresh; ringing 1; today 130 200 rain
face home "620,390"				# Arrêter
shows Bonjour "Arrêter"
shows "Pluie vers 09:15 : prends un parapluie" "the advice"
shows "16:56" "the sunset"
shows "3 jours" "the next holiday"
face home "620,390 706,54"			# and OK
hides Bonjour "OK on the summary"
face home "620,390 300,300>600,300"		# or a swipe
hides Bonjour "a swipe on the summary"
fresh; ringing 1
face home "270,390"				# Répéter
hides Bonjour "Répéter"
fresh; ringing 0
face home "620,390"
hides Bonjour "a nap"
fresh; ringing 1; echo summary=0 > "$T/run/face"
face home "620,390"
hides Bonjour "the summary, off"
fresh; ringing 1; rm "$T/run/today" "$T/run/weather"
face home "620,390"
shows Bonjour "a summary without the weather"
hides Pluie "a summary without the weather"
echo "ok: the morning's summary"
}

# ---- the volume, and how long Répéter waits ----
volume() {
ringing() { fresh; printf 'state=ringing\nalarm=1\nsnooze_until=\n' > "$T/run/alarm"; echo 60 > "$T/run/volume"; }
ringing
face home ""
shows "Répéter · 9 min" "nothing chosen"
shows "60$" "the volume while it rings"
ringing; echo snooze=20 >> "$T/run/alarms"
face home ""; shows "Répéter · 20 min" "20 minutes chosen"
ringing; echo snooze=9999 >> "$T/run/alarms"
face home ""; shows "Répéter · 9 min" "a made-up length"
ringing
face home "243,272"; shows "2[45]$" "a touch on the bar"; shows Répéter "it still rings"
face home "560,272>243,272"; shows "2[45]$" "a finger along the bar"; shows Répéter "it still rings, after a slide"
face home "560,272>60,272"; grep -qx "text: 0" "$T/texts" || fail "down to nothing: $(cat "$T/texts")"
# the same in the control centre and in Réglages
fresh; echo 60 > "$T/run/volume"
face home "400,10>400,300 354,190"; shows "50$" "the control centre's"
face settings-2 "390,347"; shows "50$" "Réglages'"
# Répéter's length, a step at a time or held
fresh
face settings-4 ""; shows "9 min$" "Répéter in Réglages"
face settings-4 "722,413"; shows "10 min$" "a minute more"
face settings-4 "722,413 722,413"; shows "12 min$" "then by more"
face settings-4 "526,413 526,413"; shows "7 min$" "less"
echo snooze=60 >> "$T/run/alarms"
face settings-4 "722,413"; shows "60 min$" "an hour at most"
face settings-4 "526,413"; shows "45 min$" "from an hour"
fresh; echo snooze=1 >> "$T/run/alarms"
face settings-4 "526,413"; shows "1 min$" "a minute at least"
fresh; echo snooze=13 >> "$T/run/alarms"	# not one of the steps
face settings-4 "722,413"; shows "15 min$" "the step above"
face settings-4 "526,413"; shows "12 min$" "the step under"
fresh
face settings-4 "722,413!"; hides "10 min$" "a finger that stays goes on"
echo "ok: the volume while it rings, and Répéter's length"
}

# ---- the USB port ----
usb() {
at() { fresh; printf 'mode=%s\nstate=%s\n' "$1" "$2" > "$T/run/usb"; face settings-6 "${3:-}"; }
fresh; face settings-6 ""
hides "Port USB" "a clock that doesn't say what its port does"
at pc pc; shows "Port USB" "the port"; shows "relier l'horloge à un ordinateur" "PC"
at charger charger; shows "amais d.ordinateur" "charger"
at charger wait; shows "Débranche l.ordinateur" "a computer is plugged in"
at charger starting; shows "Vérification" "the clock is starting"
at pc failed; shows "Chargeur n.a pas marché" "it didn't work"
at charger unsure; shows "Devrait donner du courant" "a charger that can't be checked"
at files starting; shows "Préparation" "files, on the way"
at files files; shows "Branche un PC" "files"
at pc nofiles; shows "envoi de fichiers n.a pas marché" "files didn't work"
# Chargeur is asked twice, PC and Fichiers aren't
at pc pc "700,412"; shows "Ne branche jamais un ordinateur" "the warning"
at pc pc "700,412 262,332"; hides "Ne branche jamais" "Annuler"; shows "relier l'horloge à un ordinateur" "Annuler"
at pc pc "700,412 538,332"; hides "Ne branche jamais" "yes"; shows "Vérification" "yes"
at charger charger "484,412"; hides "Ne branche jamais" "PC, at once"
at pc pc "592,412"; hides "Ne branche jamais" "Fichiers, at once"; shows "Préparation" "Fichiers, at once"
echo "ok: the USB port"
}

# ---- the Wi-Fi, lost: a QR code to join the clock's own from a phone ----
wifi() {
own() { printf 'ssid=SmartClock-7K2M\npass=48210357\nip=192.168.4.1\nmanual=0\n' > "$T/run/wifi-ap"; }
lost() { fresh; printf 'ssid=\nip=\n' > "$T/run/wifi"; }
QR='qr WIFI:T:WPA;S:SmartClock-7K2M;P:48210357;;$'
cat > "$T/agent" <<AGENT
#!/bin/sh
echo "\$*" >> "$T/run/asked"
case "\$*" in
"hotspot on") [ -e "$T/broken" ] && echo "message=le pilote n'a pas créé ap0" > "$T/run/wifi-ap.error" ||
	printf 'ssid=SmartClock-7K2M\npass=48210357\nip=192.168.4.1\nmanual=1\n' > "$T/run/wifi-ap" ;;
"hotspot off") rm "$T/run/wifi-ap" ;;
esac
AGENT
chmod +x "$T/agent"
export SIM_AGENT="$T/agent" SIM_TOUCH_MS=1300
fresh; printf 'ssid=Maison\nip=192.168.1.42\n' > "$T/run/wifi"; face settings-6 ""
shows "Maison · 192.168.1.42" "connected"; shows "Changer" "connected"; hides "Scanne" "connected"
lost; face settings-6 ""; shows "Pas connecté" "no Wi-Fi"; shows "Connecter$" "no Wi-Fi"
# Connecter: the clock's own Wi-Fi opens, and its code shows by itself
lost; face settings-6 "692,132"
grep -qx "hotspot on" "$T/run/asked" || fail "Connecter: the clock's own Wi-Fi isn't asked for"
shows "Scanne ce code" "Connecter"; shows "$QR" "Connecter"
for line in "Wi-Fi SmartClock-7K2M" "Mot de passe 48210357" "Page 192.168.4.1"; do	# to type
	grep -qx "$line" "$T/texts" || fail "Connecter: no \"$line\" in: $(cat "$T/texts")"
done
# OK puts it away, QR code brings it back, Arrêter closes the clock's own Wi-Fi
lost; own; face settings-6 ""; hides "Scanne" "opened by itself: nothing over the settings"; shows "QR code$" "its button"
lost; own; face settings-6 "692,132"; shows "$QR" "QR code"
lost; own; face settings-6 "692,132 690,418"; hides "Scanne" "OK"
[ -e "$T/run/wifi-ap" ] || fail "OK closed the clock's own Wi-Fi"
lost; own; face settings-6 "692,132 490,418"; hides "Scanne" "Arrêter"
[ ! -e "$T/run/wifi-ap" ] || fail "Arrêter didn't close the clock's own Wi-Fi"
# it can't: said, and it can be tried again
lost; : > "$T/broken"; face settings-6 "692,132"; rm "$T/broken"
hides "Scanne" "no Wi-Fi of its own"; shows "pilote" "why"; shows "Connecter$" "again"
# connected since: an old failure is no news; a new one is
fresh; printf 'ssid=Maison\nip=192.168.1.42\n' > "$T/run/wifi"; echo "message=le pilote n'a pas créé ap0" > "$T/run/wifi-ap.error"
face settings-6 ""; shows "Maison · 192.168.1.42" "an old failure"; hides "pilote" "an old failure"
: > "$T/broken"; face settings-6 "692,132"; rm "$T/broken"; shows "pilote" "a new failure, connected"; shows "Changer$" "still connected"
# the banner on the clock leads there; another message doesn't
lost; own; printf 'until=%s\ntext=Wi-Fi perdu : touche ici\n' $((NOW + 3600)) > "$T/run/notice"
face home "400,50"; shows "$QR" "the banner"
[ ! -e "$T/run/notice" ] || fail "the banner stays"
lost; own; printf 'until=%s\ntext=À table !\n' $((NOW + 3600)) > "$T/run/notice"
face home "400,50"; hides "Scanne" "another message"
unset SIM_AGENT SIM_TOUCH_MS
echo "ok: the Wi-Fi's QR code"
}

# ---- the sky, on the night screen ----
stars() {
night() {	# "CHOICES" "TOUCHES" [time]: the night of 22 December, untouched
	fresh
	NOW=$(date -d "${3:-2026-12-22 22:30}" +%s)
	printf '%b' "$1" > "$T/run/face"
	printf 'LATITUDE=45.76\nLONGITUDE="4.84"\n' > "$T/run/weather.conf"
	[ -n "${NO_ORBIT:-}" ] || cp "$PROJ/tests/fixtures/iss.tle" "$T/run/"
	SIM_NIGHTSCREEN=${LONG-1} face "${VIEW:-home}" "$2"
}
light() { [ "$(cat "$T/run/nightscreen" 2>/dev/null)" = "$1" ] || fail "$2: light $(cat "$T/run/nightscreen" 2>&1), expected $1"; }
night "" ""
hides ORION "the black night screen"
light 1 "the black night screen"
night 'stars=1\n' ""
for w in ORION TAUREAU Sirius Bételgeuse Saturne Lune S; do shows "$w" "the sky of 22 December"; done
hides Véga "a star under the horizon"
shows "Station spatiale à 05:5" "the station's next pass"
light 2 "the sky"
night 'stars=1\nstarlight=low\n' ""; light 1 "low"
night 'stars=1\nstarlight=high\n' ""; light 5 "high"
night 'stars=1\nstarlight=blinding\n' ""; light 2 "an unknown light"
night 'stars=1\n' "" "2026-12-23 05:55"
shows ISS "the station over the clock"
shows "Station spatiale, encore" "how long it stays"
night 'stars=1\n' "" "2027-01-15 05:55"
hides Station "an orbit three weeks old"
NO_ORBIT=1 night 'stars=1\n' ""
shows ORION "the sky without the station"
hides Station "the sky without the station"
# a finger that slides looks elsewhere (here to the east), and the sky stays; a tap closes it
LONG=0 VIEW=settings-5 night 'stars=1\n' ""
SEE=598,311
LONG=0 VIEW=settings-5 night '' "716,311"
kept stars=1 "the switch in Réglages"
LONG=0 VIEW=settings-5 night 'stars=1\n' "693,394"
kept starlight=high "its light in Réglages"
LONG=0 VIEW=settings-5 night '' "$SEE"
shows ORION "Voir le ciel"
LONG=0 VIEW=settings-5 night '' "$SEE 200,200>700,200"
shows LION "a slide"
hides BALEINE "a slide"
LONG=0 VIEW=settings-5 night '' "$SEE 200,200~700,200"
shows LION "a quick slide"
hides BALEINE "a quick slide"
LONG=0 VIEW=settings-5 night '' "$SEE 200,200>700,200 400,200"
shows "Ciel étoilé" "a tap closes the sky: Réglages again"
[ ! -e "$T/run/nightscreen" ] || fail "the night's light stays after the tap"
LONG=0 VIEW=settings-5 night '' "$SEE" "2026-12-22 17:00"
shows "Station spatiale à 05:5" "the sky by day"
[ ! -e "$T/run/nightscreen" ] || fail "the night's light, by day"
echo "ok: the sky on the night screen"
}

# ---- the dashboard's choices ----
# a face file written while it runs gives, to the pixel, what starting with that file does
applied() {	# name, the file (none: taken away), the one before
	mkdir "$T/$1"
	for k in live start; do
		fresh
		[ -z "${3:-}" ] || printf '%b' "$3" > "$T/run/face"
		[ $k = live ] || { rm -f "$T/run/face"; [ -z "$2" ] || printf '%b' "$2" > "$T/run/face"; }
		mv "$T/run" "$T/$1/$k"
	done
	shown() {	# live or start, and how long
		SIM_FB=$T/$1/$2.fb SIM_IDLE_MS=$3 SIM_RUN=$T/$1/$2 SIM_FONTS=$PROJ/userspace/clockface/fonts \
			SIM_TIME=$NOW SIM_VIEW=home SIM_OUT=/dev/null "$BUILD/clockface-sim/clockface" > /dev/null
	}
	shown "$1" live 5000 & j=$!
	sleep 1.2
	if [ -n "$2" ]; then
		printf '%b' "$2" > "$T/$1/live/face.new"
		mv "$T/$1/live/face.new" "$T/$1/live/face"
	else
		rm "$T/$1/live/face"
	fi
	shown "$1" start 1
	wait $j
	cmp -s "$T/$1/live.fb" "$T/$1/start.fb" || fail "$1, applied while it runs: not the same picture"
	cmp -s "$T/$1/live/look" "$T/$1/start/look" || fail "$1: $(diff "$T/$1/live/look" "$T/$1/start/look")"
}
remote() {
	js=
	while IFS='~' read -r name now before; do
		( T=$T/$name; mkdir "$T"; trap - EXIT; applied c "$now" "$before" ) &
		js="$js $!"
	done <<-END
		face~face=titan\n~
		colour~face=titan\ncolour=ff9f0a\n~face=titan\n
		background~face=liquide\nbackground=day\n~
		other~background=forest\n~face=verre\nbackground=lagoon\n
		glass~glass=frosted\n~
		icons~icons=ha\n~
		sky~stars=1\nstarlight=high\n~stars=1\n
		gone~~face=volets\nglass=frosted\nbackground=night\n
	END
	for j in $js; do
		wait "$j" || return 1
	done
	grep -qx 'face=titan' "$T/colour/c/live/look" && grep -qx 'colour=ff9f0a' "$T/colour/c/live/look" &&
		grep -q '^faces=liquide|Liquide|0|1;titan|Titan|1|1;' "$T/colour/c/live/look" || fail "what the dashboard reads"
	echo "ok: the dashboard's choices, at once"
}

# ---- used from the dashboard: a finger that comes through the pipe "touch" (clock-agent) ----
# far VIEW STEPS [MS]: as face, with that finger. A step: x,y,down (several joined by / come at once),
# +S (nothing for S seconds), vol:N (the volume changes). MS: how long it all lasts (2600)
far() {
	rm -f "$T/run/touch"
	SIM_TEXTS=1 SIM_RUN=$T/run SIM_FONTS=$PROJ/userspace/clockface/fonts SIM_TIME=$NOW SIM_VIEW=$1 \
		SIM_TOUCH="=${3:-2600}" SIM_OUT=$T/out.ppm "$BUILD/clockface-sim/clockface" > "$T/texts" 2> "$T/err" & j=$!
	n=100
	until [ -p "$T/run/touch" ]; do
		n=$((n - 1)); [ $n -gt 0 ] || { kill $j; fail "$1: no pipe for a finger from afar"; }
		sleep 0.02
	done
	sleep 0.6
	for step in $2; do
		case $step in
		+*) sleep "${step#+}" ;;
		vol:*) echo "${step#vol:}" > "$T/run/volume" ;;
		*) echo "$step" | tr ',/' ' \n' > "$T/run/touch" ;;
		esac
	done
	wait $j || fail "$1 [$2]: $(cat "$T/err")"
}
SIGN="Contrôle à distance" TAP="400,60,1/400,60,0 +0.8" ALARMS="82,434,1/82,434,0"
afar() {
fresh
far home ""; shows Couvert "nobody"; hides "$SIGN" "nobody"
far home "$TAP $ALARMS"; shows "En semaine" "two taps"; shows "$SIGN" "two taps"
far home "150,200,1 +0.05 350,200,1/550,200,1 +0.05 700,200,1 700,200,0"; shows "En semaine" "a slide"
far home "150,200,1/700,200,1/700,200,0"; shows "En semaine" "a slide that comes in one go"
far home "400,60,1 +0.4 400,60,1 +0.4 400,60,1 +0.4 400,60,1 400,60,0"; shows Titan "a finger that stays"
echo "ok: a finger from the dashboard"
}
lost() {
fresh
far home "999,60,1/oops/400,60/-5,60,1/1,2,3"; shows Couvert "nonsense"; hides "$SIGN" "nonsense"
far home "-"; shows Couvert "a button"; hides "$SIGN" "a button"; [ "$(dot)" = blue ] || fail "a button: $(dot)"
# the page is closed, or the Wi-Fi lost, with the finger down: it's no tap, and the next one works
far home "$TAP 82,434,1" 4400; shows Couvert "a finger lost"; hides "En semaine" "a finger lost"
far home "$TAP 82,434,1 +1.8 $ALARMS" 4600; shows "En semaine" "after a finger lost"
echo "ok: a finger lost on the way"
}
# the sign: its words at first, a dot after, then nothing
sign() {
fresh
far home "$TAP" 6000; hides "$SIGN" "the sign, its words gone"
[ "$(dot)" = blue ] || fail "the sign's dot: $(dot)"
far home "$TAP" 11000; [ "$(dot)" != blue ] || fail "the sign stays"
echo "ok: the sign"
}
# forbidden, or not
allowed() {
fresh
echo remote=0 > "$T/run/face"
far home "$TAP $ALARMS"; shows Couvert "forbidden"; hides "En semaine" "forbidden"; hides "$SIGN" "forbidden"
grep -qx remote=0 "$T/run/look" || fail "forbidden: the dashboard isn't told"
fresh
face home ""; grep -qx remote=1 "$T/run/look" || fail "allowed at the start: the dashboard isn't told"
# in Réglages, Appareil
SIM_SCROLL=1000 face settings-6 ""; shows "Contrôle à distance" "the setting"
SIM_SCROLL=1000 face settings-6 "$REMOTE_AT"; kept remote=0 "forbidden in Réglages"
SIM_SCROLL=1000 face settings-6 "$REMOTE_AT"; kept remote=1 "allowed in Réglages"
echo "ok: the clock used from the dashboard, or not"
}
# the microphones listened to: it's said the whole time, and before anything else
HEARD="Micro écouté" M4="m +0.9 m +0.9 m +0.9 m"
heard() {
fresh
far home "$M4 +0.9 m" 5800; shows "$HEARD" "listened to, for a while"; shows Couvert "listened to"
far home "m" 5000; hides "$HEARD" "not listened to any more"; [ "$(dot)" != orange ] || fail "not listened to any more: a dot"
far home "$M4 $TAP" 4800; shows "$HEARD" "listened to and used"; hides "$SIGN" "listened to and used"
echo "ok: the microphones' sign"
}
heard_not_hidden() {
fresh
echo remote=0 > "$T/run/face"
far home "m +0.9 m" 2600; shows "$HEARD" "listened to, on a clock that isn't used from afar"
echo 40 > "$T/run/volume"
far home "m +0.4 vol:55 +0.6 m" 2000; hides "$HEARD" "under the volume's bar"; [ "$(dot)" = orange ] || fail "under the volume's bar: $(dot)"
far home "m +0.4 vol:40 +0.6 $M4 +0.9 m" 6200; shows "$HEARD" "after the volume's bar"
fresh
far home "m $TAP" 5600; hides "$HEARD" "only used, now"; [ "$(dot)" = blue ] || fail "only used, now: $(dot)"
echo "ok: the microphones' sign isn't hidden"
}
heard_allowed() {
fresh
face home ""; grep -qx mic=0 "$T/run/look" || fail "the microphones: allowed at the start"
SIM_SCROLL=1000 face settings-6 ""; shows "Écoute du micro" "the setting"
SIM_SCROLL=1000 face settings-6 "$MIC_AT"; kept mic=1 "allowed in Réglages"; kept remote=1 "allowed in Réglages, the other one"
grep -qx mic=1 "$T/run/look" || fail "allowed: the dashboard isn't told"
SIM_SCROLL=1000 face settings-6 "$MIC_AT"; kept mic=0 "forbidden in Réglages"
echo "ok: the microphones listened to, or not"
}
# the middle of the screen's top edge, where the sign's dot is: blue, on black whatever is behind
# (orange: the microphones)
dot() {
	python3 -I -c "
d = open('$T/out.ppm', 'rb').read()[15:]
r, g, b = d[(8 * 800 + 400) * 3:][:3]
around = max(d[(8 * 800 + 390) * 3:][:3])
print('blue' if b > 200 and r < 100 and around < 60 else 'orange' if r > 200 and b < 90 and around < 60 else (r, g, b, around))"
}
REMOTE_AT=714,212 MIC_AT=714,322

ALL=$T
for part in ${PARTS:-pill tabs ways sounds motions settings broken summary volume usb wifi stars remote afar lost sign allowed heard heard_not_hidden heard_allowed}; do
	mkdir "$ALL/$part"
	( T=$ALL/$part; trap - EXIT; "$part" ) &
	jobs="${jobs:-} $!"
done
for j in $jobs; do
	wait "$j" || bad=1
done
[ -z "${bad:-}" ] || exit 1
echo "PASS test-face"
