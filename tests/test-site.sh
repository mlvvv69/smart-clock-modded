#!/bin/sh
# Host test for the dashboard updating itself (its Site page; site.go), on this PC: started the
# way ZimaOS starts it (the command of dashboard/LISEZMOI.md, over made-up folders, started
# again when it ends), it's sent a new version and has to come back as that one by itself; and
# whatever isn't one must leave it running as it was. Needs Go, curl and jq. Uses port 18783 on
# 127.0.0.1 (and UDP 8781, the clocks' discovery).
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
LOOP=
trap 'touch "$T/stop"; [ -z "$LOOP" ] || kill $LOOP 2>/dev/null || :; pkill -f "$T/bin/" || :; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; [ ! -f "$T/log" ] || { echo "--- the dashboard"; tail -20 "$T/log"; }; exit 1; }
ok() { echo "ok: $*"; }

ARCH=$(go env GOARCH)
case $ARCH in amd64) OTHER=arm64 ;; *) OTHER=amd64 ;; esac
N=smartclock-dashboard
mkdir -p "$T/data" "$T/bin" "$T/tmp" "$T/v1" "$T/v2" "$T/none" "$T/dies" "$T/mute"
export CGO_ENABLED=0 GOOS=linux

# versions 1 and 2 for both kinds of machine, 2 as dashboard/build.sh packs it; one from before
# the Site page; one that stops at once; one that starts but never answers
site() { (cd "$PROJ/dashboard" && GOARCH=$2 go build -ldflags "-s -w -X main.version=$1" -o "$T/$3/$N-$2" ./cmd/$N) || fail "build $1"; }
site 1.0 $ARCH v1; site 1.0 $OTHER v1
(BUILD=$T/build SITE_VERSION=2.0 sh "$PROJ/dashboard/build.sh" > "$T/build.log" 2>&1) || fail "build.sh: $(cat "$T/build.log")"
tar -C "$T/v2" --strip-components 1 -xzf "$T/build/dashboard/smartclock-site-2.0.tar.gz" || fail "build.sh's package"
! tar -tvzf "$T/build/dashboard/smartclock-site-2.0.tar.gz" | grep -v ' 0/0 ' || fail "the builder's name in the package"
site "" $ARCH none
for w in 'dies|println("no such luck"); os.Exit(3)' 'mute|time.Sleep(time.Hour); os.Exit(0)'; do
	d=${w%%|*}
	printf 'package main\nimport ("os"; "time")\nvar _ = time.Now\nfunc main() { %s }\n' "${w#*|}" > "$T/$d/main.go"
	(cd "$T/$d" && GOARCH=$ARCH go build -o "$N-$ARCH" main.go) || fail "build $d"
done
pack() { tar -C "$T/$1" --owner=0 --group=0 -czf "$T/$1.tar.gz" $(cd "$T/$1" && ls | grep "^$N") ; }
for d in v1 none dies mute; do pack $d; done
cp "$T/build/dashboard/smartclock-site-2.0.tar.gz" "$T/v2.tar.gz"

# the container, as in LISEZMOI.md: its command, and "restart: unless-stopped"
cp "$T/v1/$N-"* "$T/data/"
CMD=$(sed -n 's/^ *command: \["sh", "-c", "\(.*\)"\]$/\1/p' "$PROJ/dashboard/LISEZMOI.md" |
	sed "s#/usr/local/bin#$T/bin#g; s#/data#$T/data#g; s#-data $T/data#-data $T/data -addr 127.0.0.1:18783#g")
echo "$CMD" | grep -q "$N-amd64 -data $T/data -addr" || fail "the command of LISEZMOI.md: $CMD"
export TMPDIR=$T/tmp
(while [ ! -e "$T/stop" ]; do echo "== started" >> "$T/log"; sh -c "$CMD" >> "$T/log" 2>&1 || :; sleep 0.3; done) &
LOOP=$!

URL=http://127.0.0.1:18783
JAR=$T/cookies
me() { curl -s -m 3 -b "$JAR" "$URL/api/me" | jq -r ".$1"; }
wait_for() { n=$(($1 * 5)); shift; while ! "$@" > /dev/null 2>&1; do n=$((n - 1)); [ $n -gt 0 ] || return 1; sleep 0.2; done; }
is() { [ "$(me version)" = "$1" ]; }
running() { pgrep -f "$T/bin/$N-$ARCH -data" | tail -1; }
send() { curl -s -m 60 -b "$JAR" --data-binary "@$1" "$URL/api/site"; }
wait_for 10 is 1.0 || fail "version 1 doesn't start"
curl -s -c "$JAR" -H 'Content-Type: application/json' -d '{"password":"horloge42"}' "$URL/api/setup" | grep -q true || fail "setup"
[ "$(me logged_in)" = true ] || fail "login"
curl -s -b "$JAR" "$URL/api/site" | jq -e ".version == \"1.0\" and .arch == \"$ARCH\"" > /dev/null || fail "the version on the Site page"

# only for who's logged in
[ "$(curl -s -o /dev/null -w '%{http_code}' --data-binary "@$T/v2.tar.gz" "$URL/api/site")" = 401 ] || fail "updated without logging in"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$URL/api/site")" = 401 ] || fail "read without logging in"
ok "only once logged in"

# whatever isn't a version of the site: refused with the reason, and nothing moves
boot=$(me boot); sha256sum "$T/data/$N-"* "$T/bin/$N-"* > "$T/was"
printf 'hello' > "$T/junk"
head -c 100000 "$T/v2.tar.gz" > "$T/cut.tar.gz"
mkdir "$T/clock"; echo '{"version":"2026.12.15-0900","files":[]}' > "$T/clock/manifest.json"
tar -C "$T/clock" -czf "$T/clock.tar.gz" manifest.json
refused() {	# file, what the reason has to say
	r=$(send "$1" | jq -r .error)
	echo "$r" | grep -q "$2" || fail "$(basename "$1") refused with: $r"
	[ "$(me boot)" = "$boot" ] || fail "$(basename "$1"): the site restarted"
	sha256sum -c --quiet "$T/was" || fail "$(basename "$1"): a program changed"
	[ "$(ls "$T/data" "$T/bin" "$T/tmp" | grep -c '\.new\|site-')" = 0 ] || fail "$(basename "$1") left files: $(ls "$T/data" "$T/bin" "$T/tmp")"
}
refused "$T/junk" "pas une mise à jour du site"
refused "$T/cut.tar.gz" "incomplet"
refused "$T/clock.tar.gz" "Mises à jour"
refused "$T/v2/$N-$OTHER" "$N-$ARCH"
refused "$T/none.tar.gz" "trop ancien"
refused "$T/dies.tar.gz" "ne démarre pas"
refused "$T/mute.tar.gz" "ne démarre pas"
ok "refused, the site still running: junk, cut short, a clock's, another machine's, too old, broken"

# and the clocks' page says where a site's file goes
curl -s -b "$JAR" --data-binary "@$T/v2.tar.gz" "$URL/api/packages" | jq -r .error | grep -q "onglet Site" || fail "the site's file sent as a clock's"
ok "a site's file on the clocks' page"

# a new version: it comes back by itself as that one, still logged in, the clocks kept
sum() { sha256sum "$1" | cut -c1-64; }
send "$T/v2.tar.gz" | jq -e '.version == "2.0"' > /dev/null || fail "version 2 refused"
wait_for 10 is 2.0 || fail "didn't come back as version 2"
[ "$(me boot)" != "$boot" ] || fail "same start"
[ "$(me logged_in)" = true ] || fail "logged out by the update"
for a in amd64 arm64; do
	[ "$(sum "$T/data/$N-$a")" = "$(sum "$T/v2/$N-$a")" ] || fail "the $a program isn't kept for the next start"
done
[ "$(grep -c '== started' "$T/log")" = 1 ] || fail "the container had to be started again"
[ "$(ls "$T/data" "$T/bin" "$T/tmp" | grep -c '\.new\|site-')" = 0 ] || fail "left files: $(ls "$T/data" "$T/bin" "$T/tmp")"
ok "version 2, back by itself"

# the app started again in ZimaOS: still version 2
boot=$(me boot); kill "$(running)"
wait_for 10 sh -c "[ \"\$(curl -s $URL/api/me | jq -r .boot)\" != \"$boot\" ] && curl -s $URL/api/me | grep -q 2.0" || fail "after a restart of the app"
ok "still version 2 after a restart of the app"

# one program alone, as in the folder of before; and a .tar, as Safari leaves a .tar.gz
send "$T/v1/$N-$ARCH" | jq -e '.version == "1.0"' > /dev/null || fail "a program alone"
wait_for 10 is 1.0 || fail "didn't come back from a program alone"
[ "$(sum "$T/data/$N-$OTHER")" = "$(sum "$T/v2/$N-$OTHER")" ] || fail "the other machine's program changed"
gzip -dc "$T/v2.tar.gz" > "$T/v2.tar"
send "$T/v2.tar" | jq -e '.version == "2.0"' > /dev/null || fail "a .tar"
wait_for 10 is 2.0 || fail "didn't come back from a .tar"
ok "a program alone, and a .tar"

echo "PASS test-site"
