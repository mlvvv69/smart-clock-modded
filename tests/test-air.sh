#!/bin/sh
# Host test for rootfs-overlay/usr/local/bin/air-poll's converters (needs jq), and when it asks
# for the space station's orbit.
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
AP=$PROJ/rootfs-overlay/usr/local/bin/air-poll
AIR=$PROJ/tests/fixtures/open-meteo-air.json
MA=$PROJ/tests/fixtures/meteoalarm.json
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
at() { date -d "$1" +%s; }
export WEATHER_CONF=$T/none

# 1. Air: index 47 (Dégradé), UV up to 7.4 (Élevé), ragweed at 61 grains/m³ (Élevé) beats
#    grasses at 18 (Modéré)
out=$(sh "$AP" --air "$AIR") || fail "air exited $?"
[ "$out" = 'air=3|Dégradé|Indice 47
uv=3|Élevé|Max 7
pollen=3|Élevé|Ambroisie' ] || fail "air: $out"

# 2. Bands at their edges; no pollen at all; no hourly data
jq '.current.european_aqi = 20 | .hourly.uv_index = [11] | .hourly.ragweed_pollen = [0] |
    .hourly.grass_pollen = [0] | .hourly.mugwort_pollen = [0]' "$AIR" > "$T/a.json"
out=$(sh "$AP" --air "$T/a.json")
[ "$out" = 'air=1|Bon|Indice 20
uv=5|Extrême|Max 11
pollen=0|Aucun|Pas de pollen' ] || fail "edges: $out"
jq '.current.european_aqi = 130 | del(.hourly)' "$AIR" > "$T/b.json"
out=$(sh "$AP" --air "$T/b.json" | head -1)
[ "$out" = 'air=6|Extrême|Indice 130' ] || fail "no hourly: $out"
echo '{"error":true,"reason":"x"}' > "$T/err.json"
if sh "$AP" --air "$T/err.json" >/dev/null 2>&1; then fail "accepted an error reply"; fi

# 3. Vigilance at 16:00 in the Rhône: orange storms (the yellow heatwave and a past orange
#    are under it, the all-clear and the English text don't count)
out=$(NOW=$(at '2026-08-20 16:00 +0200') sh "$AP" --vigilance "$MA" Rhône)
[ "$out" = 'level=3
color=Orange
text=Orages' ] || fail "16:00: $out"

# 4. At 10:00: the flood warning (orange) is on, the storms not yet
out=$(NOW=$(at '2026-08-20 10:00 +0200') sh "$AP" --vigilance "$MA" Rhône)
[ "$out" = 'level=3
color=Orange
text=Pluie-inondation' ] || fail "10:00: $out"

# 5. The next morning at 8: the heatwave alone; elsewhere, or after it all: green
out=$(NOW=$(at '2026-08-21 08:00 +0200') sh "$AP" --vigilance "$MA" Rhône)
[ "$out" = 'level=2
color=Jaune
text=Canicule' ] || fail "next day: $out"
out=$(NOW=$(at '2026-08-20 16:00 +0200') sh "$AP" --vigilance "$MA" Savoie)
[ "$out" = 'level=1
color=Verte
text=Pas de danger' ] || fail "Savoie: $out"
if sh "$AP" --vigilance "$T/err.json" Rhône >/dev/null 2>&1; then fail "accepted a bad feed"; fi

# 6. The URLs carry the place; no vigilance URL without a département
printf 'LATITUDE=45.76\nLONGITUDE=4.84\nVIGILANCE=Rhône\n' > "$T/w.conf"
out=$(WEATHER_CONF="$T/w.conf" sh "$AP" --url)
case "$out" in
https://air-quality-api.open-meteo.com/v1/air-quality\?latitude=45.76\&longitude=4.84\&*"
https://feeds.meteoalarm.org/api/v1/warnings/feeds-france") ;;
*) fail "urls: $out" ;;
esac
printf 'VIGILANCE=\n' > "$T/w.conf"
[ "$(WEATHER_CONF="$T/w.conf" sh "$AP" --url | wc -l)" = 1 ] || fail "a vigilance URL without a département"

# 7. The station's orbit: two whole lines, or nothing
printf 'ISS (ZARYA)             \r\n%s\r\n%s\r\n' \
	'1 25544U 98067A   26356.41438001  .00006286  00000+0  11819-3 0  9997' \
	'2 25544  51.6325  88.4731 0006733 155.1090 205.0224 15.49955939600937' > "$T/tle"
[ "$(sh "$AP" --orbit "$T/tle")" = '1 25544U 98067A   26356.41438001  .00006286  00000+0  11819-3 0  9997
2 25544  51.6325  88.4731 0006733 155.1090 205.0224 15.49955939600937' ] || fail "orbit: $(sh "$AP" --orbit "$T/tle")"
echo 'No GP data found' > "$T/none.tle"
head -c 120 "$T/tle" > "$T/cut.tle"
for f in none cut; do
	if sh "$AP" --orbit "$T/$f.tle" > "$T/out"; then fail "accepted an orbit: $f"; fi
	[ ! -s "$T/out" ] || fail "$f: $(cat "$T/out")"
done

# 8. It's asked for only with the sky on, twice a day, and not again at once after a failure
mkdir "$T/var" "$T/run"
due() { CLOCK_VAR=$T/var AIR_OUT=$T/run sh "$AP" --orbit-due; }
if due; then fail "the orbit, without a choice made"; fi
echo stars=0 > "$T/var/face"
if due; then fail "the orbit, with the sky off"; fi
printf 'face=titan\nstars=1\n' > "$T/var/face"
due || fail "no orbit asked for"
touch "$T/run/orbit-asked"
if due; then fail "asked again at once"; fi
touch -d '-31 minutes' "$T/run/orbit-asked"
due || fail "not asked again"
touch "$T/var/iss.tle"
if due; then fail "a fresh orbit, asked again"; fi
touch -d '-13 hours' "$T/var/iss.tle"
due || fail "an old orbit stays"

# 9. The whole of it running, with a made-up network and quick minutes: the sky switched on, the
#    orbit comes once, and a bad answer leaves the one there
mkdir "$T/bin"
cat > "$T/bin/wget" <<EOF
#!/bin/sh
for a; do u=\$a; done
case "\$u" in
*celestrak*) echo orbit >> "$T/asked"; while [ "\$1" != -O ]; do shift; done; cp "$T/answer" "\$2" ;;
*) exit 1 ;;
esac
EOF
printf '#!/bin/sh\nexec /bin/sleep 0.05\n' > "$T/bin/sleep"
chmod 755 "$T/bin/wget" "$T/bin/sleep"
live() { PATH=$T/bin:$PATH CLOCK_VAR=$T/var AIR_OUT=$T/run timeout "$1" sh "$AP" || :; }
rm -f "$T/run/orbit-asked" "$T/var/iss.tle"
cp "$T/tle" "$T/answer"
echo stars=0 > "$T/var/face"
{ /bin/sleep 1; [ ! -e "$T/asked" ] || echo early > "$T/early"; echo stars=1 > "$T/var/face"; } &
live 3
[ ! -e "$T/early" ] || fail "the orbit fetched with the sky off"
[ "$(cat "$T/asked" 2>/dev/null)" = orbit ] || fail "asked: $(cat "$T/asked" 2>&1)"
[ "$(sh "$AP" --orbit "$T/tle")" = "$(cat "$T/var/iss.tle")" ] || fail "the orbit kept: $(cat "$T/var/iss.tle")"
touch -d '-13 hours' "$T/var/iss.tle"
rm "$T/run/orbit-asked"
cp "$T/none.tle" "$T/answer"
live 1
[ "$(grep -c . "$T/asked")" = 2 ] || fail "asked: $(cat "$T/asked")"
[ "$(sh "$AP" --orbit "$T/tle")" = "$(cat "$T/var/iss.tle")" ] || fail "a bad answer replaced the orbit"

echo PASS
