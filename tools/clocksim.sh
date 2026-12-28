#!/bin/sh
# Draw each view of the clock face on this PC, as PNG pictures, to check the look without the
# clock. Builds the face with `make SIM=1` (gcc, g++ and LVGL v9.6 in $BUILD/lvgl), makes up
# the weather, alarms and a track with a generated cover, and draws each view: over the
# wallpapers ($WALLPAPER and $WALLPAPER_NIGHT, default $BUILD/wallpaper.ppm and
# wallpaper-night.ppm, as tools/mkrootfs.sh installs them) when there are any, and the clock
# over each time-of-day background. The project's pictures have those of fonds-ecran/.
#   BUILD=/path/to/build sh tools/clocksim.sh [out-dir]       (default build/clocksim)
#   SIM_ONLY=cadran BUILD=... sh tools/clocksim.sh            only the views named cadran...
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:?set BUILD to the build directory holding lvgl/}
OUT=${1:-$PROJ/build/clocksim}
BIN=$BUILD/clockface-sim
WALLPAPER=${WALLPAPER:-$BUILD/wallpaper.ppm}
WALLPAPER_NIGHT=${WALLPAPER_NIGHT:-$BUILD/wallpaper-night.ppm}
case "$BUILD" in *' '*) echo "clocksim: BUILD can't contain spaces (make)" >&2; exit 1 ;; esac

make -s -C "$PROJ/userspace/clockface" SIM=1 LVGL="$BUILD/lvgl" OUT="$BIN" -j"$(nproc)"
mkdir -p "$OUT"
DATA=$OUT/data
rm -rf "$DATA"
mkdir -p "$DATA"
export TZ=Europe/Paris

# Two made-up covers (warm and cool), as PPM like bt-media writes them
python3 -I - "$DATA" <<'EOF'
import math, sys
def cover(path, a, b, c):
    n = 600
    out = bytearray()
    for y in range(n):
        for x in range(n):
            t = (x + y) / (2 * n)
            col = [a[i] * (1 - t) + b[i] * t for i in range(3)]
            d = math.hypot(x - 380, y - 230) / 170
            if d < 1:
                k = (1 - d) ** 0.6
                col = [col[i] * (1 - k) + c[i] * k for i in range(3)]
            if abs(y - 470 - 30 * math.sin(x / 60)) < 6:
                col = [255, 255, 255]
            out += bytes(max(0, min(255, int(v))) for v in col)
    open(path, "wb").write(b"P6\n%d %d\n255\n" % (n, n) + bytes(out))
d = sys.argv[1]
cover(d + "/warm.ppm", (120, 30, 40), (240, 120, 40), (255, 210, 120))
cover(d + "/cool.ppm", (10, 30, 90), (40, 150, 170), (150, 230, 255))
EOF

at() { date -d "${SIM_DATE:-2026-12-13} $1" +%s; }

# scenario name, time of day, view, cover ("" for none, "-" for no music), background
# (as many at once as there are processors)
running=0
scenario() {
	case "$1" in "${SIM_ONLY:-}"*) ;; *) return 0 ;; esac
	echo "$1" >> "$DATA/asked"
	draw "$@" &
	running=$((running + 1))
	[ $((running % $(nproc))) != 0 ] || wait
}
draw() {
	name=$1 hm=$2 view=$3 cover=$4 bg=${5:-wallpaper}
	d=$DATA/$name
	t=$(at "$hm")
	mkdir -p "$d"
	printf 'TIME_FORMAT=24\nICON_STYLE=line\nBACKGROUND=%s\n' "$bg" > "$d/clockface.conf"
	[ ! -r "$WALLPAPER" ] || cp "$WALLPAPER" "$d/wallpaper.ppm"
	[ ! -r "$WALLPAPER_NIGHT" ] || cp "$WALLPAPER_NIGHT" "$d/wallpaper-night.ppm"
	# the weather now: SIM_WX="condition|text"
	printf '%s\n' "${SIM_WX:-cloudy|6°  Couvert}" | tr '|' '\n' > "$d/weather"
	touch -d "@$t" "$d/weather"	# the face hides weather older than 15 minutes
	# the day, as weather-poll writes it; rain from SIM_RAIN minutes on (negative: it's falling),
	# until SIM_RAIN_END minutes (none: it lasts), of SIM_RAIN_KIND
	{
		printf 'rain_start=%s\n' "${SIM_RAIN:+$((t + ${SIM_RAIN:-0} * 60))}"
		printf 'rain_end=%s\n' "${SIM_RAIN_END:+$((t + ${SIM_RAIN_END:-0} * 60))}"
		printf '%s\n' "rain_kind=${SIM_RAIN_KIND:-rain}" sunrise=08:41 sunset=16:55 daylight=29640 \
			daylight_diff=-38 feels=3 high=8 low=3 wind=18 gusts=42 rain_prob=${SIM_PROB:-35} \
			rain_mm=1.2 'tomorrow=rainy|Averses|10|4'
	} > "$d/today"
	touch -d "@$t" "$d/today"
	# what was chosen in the settings: SIM_CHOICES="face=titan|colour=ff9f0a"
	[ -z "${SIM_CHOICES:-}" ] || printf '%s\n' "$SIM_CHOICES" | tr '|' '\n' > "$d/face"
	printf '%s\n' 'cloudy|Auj.|8|3' 'rainy|Lun.|10|4' 'lightning-rainy|Mar.|7|0' \
		'snowy|Mer.|1|-4' 'sunny|Jeu.|4|-2' > "$d/forecast"
	printf 'Mon 07:00\n' > "$d/alarm-next"
	printf 'alarm1=on 07:00 Weekdays\nalarm2=off 09:30 Weekends\nalarm3=off 06:45 Once\n' \
		> "$d/alarms"
	printf 'state=idle\nalarm=\nsnooze_until=\n' > "$d/alarm"
	printf 'dawn=30\nwake=all\nwake1=radio:journal9\n' >> "$d/alarms"
	cp "$PROJ/rootfs-overlay/etc/clock/radios.conf" "$d/"
	# SIM_RADIOS=1: with the radios, turned off for now in radios.conf
	[ -z "${SIM_RADIOS:-}" ] || sed -i 's/^#\([a-z0-9]*|\)/\1/' "$d/radios.conf"
	[ -z "${SIM_SOUND:-}" ] || sed -i "s/^wake1=.*/wake1=$SIM_SOUND/" "$d/alarms"
	mkdir -p "$d/wake"
	for w in 1-Réveil\ calme 2-Réveil\ brutal 3-Réveil\ brutal\ 2; do : > "$d/wake/$w.wav"; done
	[ "$view" = ringing ] && printf 'state=ringing\nalarm=%s\nsnooze_until=\n' "${SIM_ALARM_N:-1}" > "$d/alarm"
	# air-poll's files: a quiet winter's day unless SIM_AIR / SIM_VIG (lines joined with |)
	printf '%s\n' "${SIM_AIR:-air=2|Moyen|Indice 31|uv=1|Faible|Max 1|pollen=0|Aucun|Pas de pollen}" |
		sed 's/|\([a-z]*=\)/\n\1/g' > "$d/air"
	printf '%s\n' "${SIM_VIG:-level=1|color=Verte|text=Pas de danger}" | tr '|' '\n' > "$d/vigilance"
	touch -d "@$t" "$d/air" "$d/vigilance"
	# the clock's own Wi-Fi, open: SIM_OWN_WIFI=1
	[ -z "${SIM_OWN_WIFI:-}" ] ||
		printf 'ssid=SmartClock-7K2M\npass=48210357\nip=192.168.4.1\nmanual=0\n' > "$d/wifi-ap"
	# the timer: SIM_TIMER=running:SECONDS_LEFT, paused:SECONDS_LEFT or ringing; SIM_NAP=MINUTES
	case "${SIM_TIMER:-}" in
	running:*) printf 'state=running\nend=%s\nleft=\n' $((t + ${SIM_TIMER#*:})) > "$d/timer" ;;
	paused:*) printf 'state=paused\nend=\nleft=%s\n' ${SIM_TIMER#*:} > "$d/timer" ;;
	ringing) printf 'state=ringing\nend=\nleft=\n' > "$d/timer" ;;
	esac
	[ -z "${SIM_NAP:-}" ] || echo $((t + SIM_NAP * 60)) > "$d/nap"
	# the night sky's: the place, and the space station's orbit on 22 December
	cp "$PROJ/rootfs-overlay/etc/clock/weather.conf" "$PROJ/tests/fixtures/iss.tle" "$d/"
	# connected, and known to the dashboard
	printf 'ssid=Maison\nip=192.168.1.42\n' > "$d/wifi"
	printf 'serial=HA1B2C3D\nversion=2026.12.15-2200\nname=Chambre\npaired=1\n' > "$d/agent"
	printf 'bt=visible\nwifi=Maison\n' > "$d/status"
	# what the USB port does: SIM_USB="mode=charger|state=wait"
	printf '%s\n' "${SIM_USB:-mode=pc|state=pc}" | tr '|' '\n' > "$d/usb"
	# SIM_UPDATE: the agent's update file, its lines joined with |
	[ -z "${SIM_UPDATE:-}" ] || printf '%s\n' "$SIM_UPDATE" | tr '|' '\n' > "$d/agent-update"
	if [ "$cover" != - ]; then
		[ -n "$cover" ] && cover=$DATA/$cover.ppm
		printf '%s\n' state=playing 'title=Nuit blanche sur la ville (version longue)' \
			'artist=Les Ondes Calmes' 'album=Horizons' duration=215 position=72 \
			"position_at=$t" "cover=$cover" source=Spotify > "$d/media"
	fi
	rm -f "$d/screen.ppm"
	SIM_RUN=$d SIM_FONTS=$PROJ/userspace/clockface/fonts SIM_TIME=$t SIM_VIEW=$view SIM_DAWN_P=${SIM_DAWN_P:-} SIM_NIGHT=${SIM_NIGHT:-} SIM_NIGHTSCREEN=${SIM_NIGHTSCREEN:-} SIM_SOUND_CAT=${SIM_SOUND_CAT:-} \
		SIM_OUT=$d/screen.ppm "$BIN/clockface"
	python3 -I - "$d/screen.ppm" "$OUT/$name.png" <<'EOF'
import struct, sys, zlib
data = open(sys.argv[1], "rb").read()
head = data.split(b"\n", 3)
w, h = map(int, head[1].split())
px = head[3]
rows = b"".join(b"\0" + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
def chunk(t, b):
    return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
png += chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b"")
open(sys.argv[2], "wb").write(png)
EOF
	echo "$OUT/$name.png"
	: > "$d/drawn"
}

scenario accueil 18:40 home -
scenario accueil-aube 07:30 home - auto
scenario accueil-jour 10:16 home - auto
scenario accueil-soir 18:40 home - auto
scenario accueil-onglets 10:16 home-bar -
scenario accueil-nuit 23:10 home - auto
scenario accueil-musique 10:16 home-music warm
scenario musique 18:40 music warm
scenario musique-froide 23:10 music cool
scenario musique-sans-pochette 10:16 music ""
scenario previsions 10:16 forecast -
scenario reveils 23:10 alarms -
scenario reveils-glisser 23:10 alarms-swipe -
scenario edition 23:10 editor -
scenario sonnerie 07:00 ringing -
scenario volume 18:40 volume -
scenario centre 18:40 cc -
scenario reglages 18:40 settings -
scenario reveil-jours 23:10 days -
scenario reveil-son 23:10 sound -
SIM_RADIOS=1 SIM_SOUND=radio:rireetchansons scenario reveil-son-radio 23:10 sound -
SIM_RADIOS=1 SIM_SOUND_CAT=2 scenario reveil-son-rap 23:10 sound -
SIM_SOUND=2-Réveil\ brutal scenario reveil-son-sonneries 23:10 sound -
SIM_NIGHT=1 scenario nuit 23:10 home -
SIM_NIGHT=1 scenario nuit-musique 23:10 home-music cool
SIM_DAWN_P=0.15 scenario aube-debut 06:35 home -
SIM_DAWN_P=0.6 scenario aube-milieu 06:50 home -
SIM_DAWN_P=0.95 scenario aube-fin 06:59 home -
# the night screen (22:00-07:00, nobody touched the screen for 5 minutes); the dawn and a
# ringing alarm come first, and outside its hours there's none
SIM_NIGHTSCREEN=1 scenario ecran-nuit 23:10 home -
SIM_NIGHTSCREEN=1 scenario ecran-nuit-musique 01:30 home-music cool
SIM_NIGHTSCREEN=1 scenario ecran-nuit-avant 21:59 home -
SIM_NIGHTSCREEN=1 scenario ecran-nuit-22h 22:00 home -
SIM_NIGHTSCREEN=1 SIM_DAWN_P=0.15 scenario ecran-nuit-aube-debut 06:35 home -
SIM_NIGHTSCREEN=1 SIM_DAWN_P=0.6 scenario ecran-nuit-aube 06:50 home -
SIM_NIGHTSCREEN=1 scenario ecran-nuit-sonnerie 06:45 ringing -
SIM_NIGHTSCREEN=1 scenario ecran-nuit-matin 07:00 home -
# the sky instead of the black, on 22 December, then the space station over the clock
SIM_NIGHTSCREEN=1 SIM_CHOICES=stars=1 SIM_DATE=2026-12-22 scenario ecran-nuit-ciel 22:30 home -
SIM_NIGHTSCREEN=1 SIM_CHOICES=stars=1 SIM_DATE=2026-12-23 scenario ecran-nuit-station 05:55 home -
# an update under way: the glass card, with its bar
SIM_UPDATE='state=downloading|version=2026.12.15-2200|progress=42' scenario maj-telechargement 18:40 home -
SIM_UPDATE='state=installing|version=2026.12.15-2200|progress=88' scenario maj-installation 10:16 home-music warm
SIM_UPDATE='state=installing|version=2026.12.15-2200' scenario maj-ancien-agent 23:10 home -
SIM_UPDATE='state=done|version=2026.12.15-2200|progress=100' scenario maj-terminee 07:30 home -
SIM_UPDATE='state=error|message=Téléchargement : Tableau de bord injoignable' scenario maj-erreur 18:40 home -
SIM_NIGHTSCREEN=1 SIM_UPDATE='state=installing|version=2026.12.15-2200|progress=70' scenario maj-la-nuit 23:10 home -
SIM_UPDATE='state=installing|version=2026.12.15-2200|progress=70' scenario maj-sonnerie 07:00 ringing -
# next to the weather: the vigilance, the air, the UV and the pollens
SIM_VIG='level=3|color=Orange|text=Orages' SIM_AIR='air=3|Dégradé|Indice 47|uv=3|Élevé|Max 7|pollen=3|Élevé|Ambroisie' scenario previsions-ete 15:20 forecast -
SIM_VIG='level=3|color=Orange|text=Orages' scenario accueil-vigilance 18:40 home -
# the timer and the nap
scenario minuteur 18:40 timer -
SIM_TIMER=running:272 scenario minuteur-en-cours 18:40 timer -
SIM_TIMER=running:272 scenario accueil-minuteur 18:40 home -
SIM_TIMER=paused:95 scenario minuteur-pause 18:40 timer -
SIM_TIMER=ringing scenario minuteur-termine 18:40 home -
scenario sieste 14:05 nap -
SIM_NAP=20 scenario sieste-reglee 14:05 nap -
SIM_NAP=20 scenario accueil-sieste 14:05 home -
SIM_ALARM_N=0 scenario sieste-sonne 14:25 ringing -
# the faces, and the pill that announces the rain
for f in liquide titan flottant verre californie solaire anneaux modulaire calendrier monde mots volets; do
	SIM_CHOICES=face=$f scenario cadran-$f 10:09 home -
done
SIM_CHOICES='face=titan|colour=64d2ff' scenario cadran-titan-bleu 18:40 home -
SIM_CHOICES=face=verre scenario cadran-verre-musique 10:09 home-music warm
SIM_CHOICES=face=titan SIM_NIGHT=1 scenario cadran-titan-nuit 21:10 home -
SIM_RAIN=21 scenario pluie-arrive 18:40 home -
SIM_WX='rainy|7°  Averses' SIM_RAIN=-20 SIM_RAIN_END=26 scenario pluie-finit 18:40 home -
# the forecast over the living weather
SIM_WX='sunny|19°  Ensoleillé' scenario ciel-soleil 11:00 forecast -
SIM_WX='rainy|7°  Averses' SIM_RAIN=-20 SIM_RAIN_END=150 scenario ciel-pluie 11:00 forecast -
SIM_WX='lightning-rainy|16°  Orage' scenario ciel-orage 15:00 forecast -
SIM_WX='snowy|-1°  Neige' SIM_RAIN=-60 SIM_RAIN_KIND=snow scenario ciel-neige 11:00 forecast -
SIM_WX='clear-night|2°  Dégagé' scenario ciel-nuit 21:30 forecast -
# the morning's summary, once the alarm is stopped
SIM_WX='partlycloudy|6°  Peu nuageux' SIM_RAIN=135 SIM_RAIN_END=200 SIM_PROB=70 scenario bilan 07:01 summary -
SIM_WX='sunny|14°  Ensoleillé' SIM_PROB=5 scenario bilan-soleil 09:30 summary -
SIM_WX='snowy|−2°  Neige' SIM_RAIN=-60 SIM_RAIN_KIND=snow SIM_VIG='level=3|color=Orange|text=Neige-verglas' \
	scenario bilan-neige 08:50 summary -
# the settings, a section each
n=0
for v in cadrans fonds ecran meteo matin nuit appareil; do
	SIM_CHOICES='face=verre' scenario reglages-$v 18:40 settings-$n -
	n=$((n + 1))
done
SIM_USB='mode=charger|state=charger' scenario reglages-usb-chargeur 18:40 settings-6 -
SIM_USB='mode=charger|state=wait' scenario reglages-usb-ordinateur 18:40 settings-6 -
SIM_USB='mode=files|state=files' scenario reglages-usb-fichiers 18:40 settings-6 -
SIM_TOUCH=700,412 scenario reglages-usb-question 18:40 settings-6 -
SIM_OWN_WIFI=1 SIM_TOUCH=692,132 scenario reglages-wifi-qr 18:40 settings-6 -
SIM_SCROLL=640 scenario reglages-cadrans-2 18:40 settings-0 -
SIM_SCROLL=300 scenario reglages-fonds-2 18:40 settings-1 -

wait
[ -s "$DATA/asked" ] || { echo "clocksim: no view named ${SIM_ONLY:-}..." >&2; exit 1; }
while read -r name; do
	[ -e "$DATA/$name/drawn" ] || { echo "clocksim: $name failed" >&2; exit 1; }
done < "$DATA/asked"
