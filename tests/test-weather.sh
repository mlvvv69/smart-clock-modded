#!/bin/sh
# Host test for rootfs-overlay/usr/local/bin/weather-poll --convert (needs jq).
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
WP=$PROJ/rootfs-overlay/usr/local/bin/weather-poll
FX=$PROJ/tests/fixtures/open-meteo.json
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }

# 1. Overcast afternoon, 6.4 °C; 2026-12-13 is a Sunday.
out=$(sh "$WP" --convert "$FX" | awk '/^--$/ && ++n == 2 { exit } { print }') || fail "convert exited $?"
expected='cloudy
6°  Couvert
--
cloudy|Auj.|8|3
rainy|Lun.|10|4
lightning-rainy|Mar.|7|0
snowy|Mer.|1|-4
sunny|Jeu.|4|-2'
[ "$out" = "$expected" ] || fail "got:
$out"

# 2. Partly cloudy at night, just below zero: night icon, no "-0".
jq '.current.weather_code = 2 | .current.is_day = 0 | .current.temperature_2m = -0.3' \
	"$FX" > "$T/night.json"
out=$(sh "$WP" --convert "$T/night.json" | sed -n 1,2p)
[ "$out" = 'partlycloudy-night
0°  Quelques nuages' ] || fail "night: $out"

# 3. Clear night below zero: a real minus sign in the text.
jq '.current.weather_code = 0 | .current.is_day = 0 | .current.temperature_2m = -2.6' \
	"$FX" > "$T/cold.json"
out=$(sh "$WP" --convert "$T/cold.json" | sed -n 1,2p)
[ "$out" = 'clear-night
−3°  Ciel dégagé' ] || fail "cold: $out"

# 4. An unknown code still gives an icon and a text; garbage gives nothing and fails.
jq '.current.weather_code = 42' "$FX" > "$T/odd.json"
out=$(sh "$WP" --convert "$T/odd.json" | sed -n 1p)
[ "$out" = exceptional ] || fail "unknown code: $out"
echo '{"error":true,"reason":"bad"}' > "$T/err.json"
if sh "$WP" --convert "$T/err.json" >/dev/null 2>&1; then fail "accepted an error reply"; fi

# 5. The request URL carries the configured place.
printf 'LATITUDE=45.76\nLONGITUDE=4.84\n' > "$T/w.conf"
url=$(WEATHER_CONF="$T/w.conf" sh "$WP" --url)
case "$url" in
https://api.open-meteo.com/v1/forecast\?latitude=45.76\&longitude=4.84\&*) ;;
*) fail "url: $url" ;;
esac

# 6. What the morning's summary needs, and no rain in the next hours (Paris, 2026-12-22).
FY=$PROJ/tests/fixtures/open-meteo-today.json
today() { sh "$WP" --convert "$1" | awk '/^--$/ { n++; next } n == 2'; }
[ "$(today "$FY")" = 'rain_start=
rain_end=
rain_kind=
sunrise=08:41
sunset=16:56
daylight=29688
daylight_diff=5
feels=5
high=10
low=6
wind=10
gusts=39
rain_prob=100
rain_mm=12
tomorrow=rainy|Pluie faible|10|6' ] || fail "today: $(today "$FY")"

# 7. Rain: its values are for the quarter of an hour before them. 18:45 UTC+1 is 1797961500.
rain() { jq ".minutely_15.precipitation = $1 | .minutely_15.snowfall = $2" "$FY" > "$T/r.json"
	 today "$T/r.json" | sed -n '1,3s/.*=//p' | tr '\n' ' '; }
none='[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0]'
[ "$(rain '[0,0,0.3,0.5,0,0,0,0,0,0,0,0,0,0,0,0]' "$none")" = '1797961500 1797963300 rain ' ] ||
	fail "rain at 18:45 for half an hour: $(rain '[0,0,0.3,0.5,0,0,0,0,0,0,0,0,0,0,0,0]' "$none")"
[ "$(rain '[9,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0]' "$none")" = '   ' ] || fail "rain that's over"
[ "$(rain '[0,0,0.3,0,2.4,0,0,0,0,0,0,0,0,0,0,0]' "$none")" = '1797961500 1797964200 heavy ' ] ||
	fail "a dry quarter in the rain ended it"
[ "$(rain '[0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1]' "$none")" = '1797960600  rain ' ] || fail "rain all along"
[ "$(rain '[0,0,0.3,0.5,0,0,0,0,0,0,0,0,0,0,0,0]' '[0,0,0.2,0.3,0,0,0,0,0,0,0,0,0,0,0,0]')" = \
	'1797961500 1797963300 snow ' ] || fail "snow"

echo PASS
