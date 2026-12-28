#!/bin/sh
# Host test for rootfs-overlay/usr/local/bin/clock-alarm: each alarm's own sound, the radios
# and what happens when one doesn't play. Every path is under a temporary root
# (CLOCK_ALARM_ROOT); wget, mpg123, aplay, killall, clock-volume and bt-media are fakes (the
# second half has the real clock-volume, on a fake amp), so nothing is heard and nothing goes on the network. Needs flock, pkill (procps) and jq.
#   sh tests/test-alarm.sh [sounds | volume]     (one half, or both)
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
CA=$PROJ/rootfs-overlay/usr/local/bin/clock-alarm
T=$(mktemp -d)
FAKE=$T/fake
cleanup() {
	CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH sh "$CA" stop >/dev/null 2>&1 || true
	pkill -f "$FAKE/" 2>/dev/null || true
	rm -rf "$T"
}
trap cleanup EXIT
fail() { echo "FAIL: $*"; exit 1; }
ok() { echo "ok: $*"; }

newest=$(LC_ALL=C date -d '-9 hours' '+%d %b %Y')	# the episode out by now
mkdir -p "$FAKE" "$T/etc/clock" "$T/var/lib/clock" "$T/run/clock" "$T/usr/local/bin" \
	"$T/usr/local/share/clock/wake" "$T/usr/local/share/clock/sounds"
for w in 1-Calme 2-Brutal; do : > "$T/usr/local/share/clock/wake/$w.wav"; done
: > "$T/usr/local/share/clock/sounds/chime.wav"
cat > "$T/etc/clock/radios.conf" <<'EOF'
# test radios
good|Infos|Bonne radio|http://radio.test/good
drop|Rap|Radio qui coupe|http://radio.test/drop
bad|Rap|Radio muette|http://radio.test/bad
#off|Rap|Radio coupée|http://radio.test/good
news|Sonneries|Journal|rss:http://radio.test/feed.xml
nonews|Sonneries|Journal absent|rss:http://radio.test/nofeed.xml
slownews|Sonneries|Journal lent|rss:http://radio.test/slow.xml
EOF
cat > "$T/feed.xml" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0">
  <channel>
    <title>Le journal de 9h</title>
    <image><title>Le journal de 9h</title></image>
    <item>
      <title>Le journal de 09h00 du jeudi 17 décembre 2026</title>
      <enclosure url="http://radio.test/episode.m4a?a=1&amp;b=2" length="4432000" type="audio/x-m4a"/>
      <pubDate>Thu, @NEWEST@ 09:00:00 +0100</pubDate>
    </item>
    <item>
      <title>Le journal de 09h00 du mercredi 16 décembre 2026</title>
      <enclosure url="http://radio.test/old.m4a" length="4720000" type="audio/x-m4a"/>
    </item>
    <item>
      <title>Radio France</title>
      <enclosure url="http://radio.test/app_rf_promotion.mp3" length="0" type="audio/mpeg"/>
    </item>
  </channel>
</rss>
EOF
sed -i "s/@NEWEST@/$newest/" "$T/feed.xml"
printf 'alarm1=on 07:00 Weekdays\nalarm2=off 09:30 Weekends\nalarm3=off 06:45 Once\nvolume=85\ndawn=30\nwake=all\n' \
	> "$T/var/lib/clock/alarms"

# The fakes log their arguments to $T/log
cat > "$FAKE/wget" <<EOF
#!/bin/sh
echo "wget \$*" >> "$T/log"
out=-
prev=
for a; do [ "\$prev" = -O ] && out=\$a; prev=\$a; url=\$a; done
[ "\$out" = - ] || exec > "\$out"
case "\$url" in
*/feed.xml) cat "$T/feed.xml" ;;
*/slow.xml) sed 's/episode.m4a/slow.m4a/' "$T/feed.xml" ;;
*/slow.m4a*) head -c 150000 /dev/zero; sleep \$(cat "$T/slow"); head -c 50000 /dev/zero ;;
*/episode.m4a?a=1\&b=2) head -c 200000 /dev/zero ;;
*/good) while :; do head -c 65536 /dev/zero || exit 0; sleep 0.2; done ;;	# as wget: ends when nobody reads
*/drop) head -c 100000 /dev/zero ;;
*/api/states) cat "$T/states.json" ;;
*/api/states/media_player.*) cat "$T/player.json" 2>/dev/null ;;
*/api/*) exit 0 ;;
*) exit 1 ;;
esac
EOF
# the clock's music player: squeezelite, pid 4242, holding the speaker while $T/proc says so
printf '#!/bin/sh\n[ "$1" = squeezelite ] && echo 4242\n' > "$FAKE/pidof"
cat > "$FAKE/faad" <<EOF
#!/bin/sh
[ "\$1" = -i ] && { printf 'Samplerate:\t\t48000\nTotal channels:\t\t2\n'; exit 0; }
echo "faad \$*" >> "$T/log"
sleep 2
EOF
cat > "$FAKE/mpg123" <<EOF
#!/bin/sh
exec cat
EOF
cat > "$FAKE/aplay" <<EOF
#!/bin/sh
echo "aplay \$*" >> "$T/log"
case "\$*" in
*/dev/zero*) exit 0 ;;					# sound_device's check
*"-t raw -f S16_LE -r 48000 -c 2 -d "*) sleep 2 ;;	# the preview (shortened)
*"-t raw -f S16_LE -r 48000 -c 2"*) cat > /dev/null ;;	# a radio, until it ends
*) sleep 1 ;;						# a wake sound
esac
EOF
cat > "$FAKE/killall" <<EOF
#!/bin/sh
[ "\$1" = -q ] && shift
pkill -f "$FAKE/\$1" 2>/dev/null
exit 0
EOF
for b in clock-volume bt-media; do
	printf '#!/bin/sh\necho "%s $*" >> "%s/log"\n[ "$1" = get ] && { cat "%s/vol" 2>/dev/null || echo 60; }\nexit 0\n' "$b" "$T" "$T" \
		> "$T/usr/local/bin/$b"
done
chmod +x "$FAKE"/* "$T/usr/local/bin"/*

ca() { CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH sh "$CA" "$@"; }
cfg() { sed -n "s/^$1=//p" "$T/var/lib/clock/alarms"; }
playing() { cat "$T/run/clock/alarm.playing" 2>/dev/null || true; }
wait_for() {	# seconds what: until playing says what
	i=0
	while [ $i -lt $(($1 * 10)) ]; do
		[ "$(playing)" = "$2" ] && return 0
		sleep 0.1
		i=$((i + 1))
	done
	return 1
}
gone() {	# no fake left running but the ones named
	sleep 0.5
	! pgrep -f "$FAKE/(wget|mpg123|aplay)" >/dev/null
}

# the clock's player holds the speaker, or lets go of it
hold() { mkdir -p "$T/proc/4242/fd"; ln -sf /dev/snd/pcmC0D0p "$T/proc/4242/fd/3"; }
release() { rm -rf "$T/proc/4242"; }
alog() { cat "$T/var/log/clock-alarm.log"; }

# 0. Every function the script calls is defined (a call to a missing one only prints an error)
for f in sound_device radio_ok radio_stream start_ramp warm_start warm_gate warm_ready warm_stop \
	warm_due wake_list radio_url sound_ok alarm_sound next_time write_next silence preview log fresh \
	music_heard music_stop journal_fetch journal_get journal_wait journal_due journal_info journal_day journal_have journal_ready journal_play; do
	grep -q "^$f() {" "$CA" || fail "function $f missing"
done
ok "functions"

if [ "${1:-sounds}" = sounds ]; then

# 1. Each alarm keeps its own sound; set with a sound, and sound N
ca set 1 on 07:00 Weekdays radio:good || fail "set with a radio"
[ "$(cfg wake1)" = radio:good ] || fail "wake1 is '$(cfg wake1)'"
grep -qx 'alarm1=on 07:00 Weekdays' "$T/var/lib/clock/alarms" || fail "alarm1 line"
ca sound 2 1-Calme || fail "sound 2"
[ "$(cfg wake2)" = 1-Calme ] || fail "wake2 is '$(cfg wake2)'"
ca sound 3 music || fail "sound 3 music"
[ "$(cfg wake3)" = music ] || fail "wake3"
ok "each alarm's own sound"

# 2. What it refuses, leaving the cache as it was
cp "$T/var/lib/clock/alarms" "$T/before"
! ca set 1 on 07:00 Weekdays radio:nope 2>/dev/null || fail "an unknown radio"
! ca set 1 on 07:00 Weekdays ../../etc/passwd 2>/dev/null || fail "a path"
! ca sound 2 radio:'go od' 2>/dev/null || fail "a radio id with a space"
! ca sound 4 all 2>/dev/null || fail "alarm 4"
! ca sound 1 3-Absent 2>/dev/null || fail "a missing wake sound"
! ca wake radio:nope 2>/dev/null || fail "wake with an unknown radio"
cmp -s "$T/before" "$T/var/lib/clock/alarms" || fail "the cache changed"
ok "bad sounds refused"

# 3. Home Assistant's sync keeps the clock's own lines (dawn, wake, wakeN)
cat > "$T/states.json" <<'EOF'
[{"entity_id":"input_boolean.smart_clock_alarm_1","state":"on"},
 {"entity_id":"input_datetime.smart_clock_alarm_1_time","state":"06:30:00"},
 {"entity_id":"input_select.smart_clock_alarm_1_days","state":"Every day"}]
EOF
printf 'HA_URL=http://ha.test:8123\nHA_TOKEN=test\n' > "$T/etc/clock/ha.conf"
: > "$T/var/lib/clock/alarms.pending"
CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH timeout 3 sh "$CA" >/dev/null 2>&1 || true
grep -qx 'alarm1=on 06:30 Every_day' "$T/var/lib/clock/alarms" || fail "sync didn't run: $(cat "$T/var/lib/clock/alarms")"
[ "$(cfg wake1)" = radio:good ] && [ "$(cfg wake2)" = 1-Calme ] && [ "$(cfg wake3)" = music ] &&
	[ "$(cfg wake)" = all ] && [ "$(cfg dawn)" = 30 ] || fail "sync lost the clock's lines"
rm -f "$T/etc/clock/ha.conf"
ok "sync keeps each alarm's sound"

# 4. A radio that plays: heard through mpg123 and aplay at 48 kHz, the volume ramp running;
#    Arrêter stops all of it and puts the volume back
: > "$T/log"
ca ring 1
wait_for 5 radio || fail "the radio didn't start (playing: '$(playing)')"
sleep 1
grep -q 'wget .*-U clock-alarm-radio .*http://radio.test/good' "$T/log" || fail "no stream fetched"
grep -q 'aplay .*-t raw -f S16_LE -r 48000 -c 2' "$T/log" || fail "not played raw at 48 kHz"
grep -q 'clock-volume player' "$T/log" || fail "no volume ramp"
grep -q 'state=ringing' "$T/run/clock/alarm" || fail "not ringing"
ca stop || fail "stop"
gone || fail "the radio still runs after Arrêter: $(pgrep -af "$FAKE/" || true)"
grep -q 'clock-volume set 60' "$T/log" || fail "the volume wasn't put back"
ok "a radio rings and stops"

# 5. A radio that doesn't answer: the wake sounds at once (no long silence)
ca sound 1 radio:bad
: > "$T/log"
t0=$(date +%s)
ca ring 1
wait_for 6 wake || fail "no fallback for a silent radio"
[ $(($(date +%s) - t0)) -le 4 ] || fail "the fallback took $(($(date +%s) - t0)) s"
sleep 1.5
grep -q 'aplay .*wake/1-Calme.wav' "$T/log" && grep -q 'aplay .*wake/2-Brutal.wav' "$T/log" ||
	fail "the wake sounds aren't played: $(cat "$T/log")"
ca stop
gone || fail "still running after Arrêter"
ok "a silent radio falls back to the wake sounds"

# 5b. A radio turned off since it was chosen (its line starts with # in radios.conf): the wake
#     sounds at once, nothing asked of the network, and the alarm can still be turned off and on
sed -i 's/^wake1=.*/wake1=radio:off/' "$T/var/lib/clock/alarms"
! ca sound 1 radio:off 2>/dev/null || fail "a radio turned off can be chosen"
ca set 1 off || fail "an alarm on a radio turned off can't be turned off"
ca set 1 on 07:00 Weekdays || fail "an alarm on a radio turned off can't be turned on"
: > "$T/log"
ca ring 1
wait_for 3 wake || fail "a radio turned off: nothing heard: $(alog)"
sleep 1.5
grep -q 'aplay .*1-Calme.wav' "$T/log" || fail "a radio turned off: no wake sound: $(cat "$T/log")"
! grep -q 'radio.test' "$T/log" || fail "a radio turned off was asked for: $(cat "$T/log")"
alog | grep -q 'radio coupée ou inconnue (radio:off)' || fail "the log doesn't say why: $(alog)"
ca stop
gone || fail "still running after Arrêter"
ok "a radio turned off: the wake sounds"

# 6. A radio that keeps dropping: tried again, then the wake sounds
ca sound 1 radio:drop
: > "$T/log"
ca ring 1
wait_for 3 radio || fail "the dropping radio didn't start"
wait_for 10 wake || fail "no fallback for a dropping radio"
[ "$(grep -c 'wget .*-U clock-alarm-radio .*radio.test/drop' "$T/log")" -ge 3 ] ||
	fail "not tried again: $(grep -c 'radio.test/drop' "$T/log")"
ca stop
gone || fail "still running after Arrêter"
ok "a dropping radio is retried, then falls back"

# 7. Snooze and the ring again keep the radio
ca sound 1 radio:good
ca ring 1
wait_for 5 radio || fail "no radio"
ca snooze || fail "snooze"
gone || fail "the radio still runs after Répéter"
grep -q 'state=snoozed' "$T/run/clock/alarm" || fail "not snoozed"
ca ring 1
wait_for 5 radio || fail "no radio after the snooze"
ca stop
gone || fail "still running"
ok "snooze"

# 8. Deezer without Home Assistant: the wake sounds; an alarm without its own sound: wake=
ca sound 1 music
: > "$T/log"
ca ring 1
wait_for 5 wake || fail "music without Home Assistant didn't fall back"
ca stop
gone || fail "still running"
sed -i '/^wake1=/d' "$T/var/lib/clock/alarms"
ca wake 2-Brutal
: > "$T/log"
ca ring 1
wait_for 5 wake || fail "no sound"
sleep 1.5
grep -q 'wake/2-Brutal.wav' "$T/log" && ! grep -q 'wake/1-Calme.wav' "$T/log" ||
	fail "the shared sound isn't used: $(cat "$T/log")"
ca stop
gone || fail "still running"
ok "Deezer's fallback, and the shared sound"

# 9. The preview: a few seconds of a radio, stopped by the next one or off
: > "$T/log"
ca preview radio:good
sleep 0.5
grep -q 'aplay .*-c 2 -d 180' "$T/log" || fail "the radio preview isn't limited: $(cat "$T/log")"
ca preview off
gone || fail "the preview still runs after off"
ca preview 1-Calme
sleep 0.3
grep -q 'aplay -q -d 8 .*1-Calme.wav' "$T/log" || fail "no wake sound preview"
ca preview off
gone || fail "the preview still runs"
ok "previews"

# 10. Warm: a radio alarm's stream started before, silent; the ring uses it (no new
#     connection, so no new ad) and Arrêter stops it
ca sound 1 radio:good
: > "$T/log"
ca warm 1 || fail "warm"
sleep 2
[ -e "$T/run/clock/alarm.warm.alive" ] || fail "the warm stream isn't read"
grep -q 'wget .*-U clock-alarm-radio-warm .*radio.test/good' "$T/log" || fail "no warm connection"
ca ring 1
wait_for 5 radio || fail "the warm radio isn't heard"
sleep 1
grep -q "déjà connectée" "$T/var/log/clock-alarm.log" || fail "the ring didn't use the warm stream"
[ "$(grep -c 'wget .*-U clock-alarm-radio .*radio.test/good' "$T/log")" = 0 ] ||
	fail "a second connection (and its ad)"
ca stop
gone || fail "the warm radio still runs after Arrêter: $(pgrep -af "$FAKE/" || true)"
[ ! -e "$T/run/clock/alarm.warm" ] || fail "warm files left"
ok "warm: rings without a new connection"

# 11. A warm stream nobody rings for stops by itself
CLOCK_ALARM_ROOT=$T CLOCK_ALARM_WARM_MAX_S=2 PATH=$FAKE:$PATH sh "$CA" warm 1
sleep 5
gone || fail "the unused warm stream still runs"
ok "warm: given up when nobody rings"

# 12. The daemon: alarm 1 at the next minute, a radio; it warms it, then rings with it
[ "$(date +%S | sed 's/^0//')" -le 45 ] || sleep $((62 - $(date +%S | sed 's/^0//')))
next=$(date -d "@$(($(date +%s) + 60))" +%H:%M)
ca set 1 on "$next" Every_day radio:good
: > "$T/var/log/clock-alarm.log"
CLOCK_ALARM_ROOT=$T CLOCK_ALARM_WARM_S=120 PATH=$FAKE:$PATH sh "$CA" >/dev/null 2>&1 &
daemon=$!
i=0
while ! grep -q "connectée d'avance" "$T/var/log/clock-alarm.log" && [ $i -lt 15 ]; do sleep 1; i=$((i + 1)); done
grep -q "connectée d'avance" "$T/var/log/clock-alarm.log" || { kill $daemon; fail "the daemon didn't warm"; }
wait_for 80 radio || { kill $daemon; fail "the alarm didn't ring: $(cat "$T/var/log/clock-alarm.log")"; }
sleep 1
grep -q "déjà connectée" "$T/var/log/clock-alarm.log" || { kill $daemon; fail "rang without the warm stream"; }
kill $daemon
ca stop
gone || fail "still running"
ok "the daemon warms a radio alarm, then rings with it"
cat "$T/var/log/clock-alarm.log" | sed 's/^/    /'

# 13. The timer: start, pause, resume, +1 min, stop
tget() { sed -n "s/^$1=//p" "$T/run/clock/timer" 2>/dev/null; }
alive() { pid=$(cat "$T/run/clock/timer.pid" 2>/dev/null) && kill -0 "$pid" 2>/dev/null; }
ca timer start 300
[ "$(tget state)" = running ] || fail "timer not running"
left=$(($(tget end) - $(date +%s)))
[ $left -ge 298 ] && [ $left -le 300 ] || fail "timer end: $left s left"
alive || fail "no sleeper"
ca timer pause
[ "$(tget state)" = paused ] && [ "$(tget left)" -ge 298 ] || fail "pause: $(cat "$T/run/clock/timer")"
alive && fail "the sleeper runs while paused"
ca timer add 60
[ "$(tget left)" -ge 358 ] || fail "+1 min while paused: $(tget left)"
ca timer resume
[ "$(tget state)" = running ] && [ $(($(tget end) - $(date +%s))) -ge 356 ] || fail "resume"
ca timer add 60
[ $(($(tget end) - $(date +%s))) -ge 416 ] || fail "+1 min while running"
ca timer stop
[ ! -e "$T/run/clock/timer" ] || fail "timer left after stop"
alive && fail "sleeper left after stop"
ok "timer: start, pause, +1 min, resume, stop"

# 14. Over: the chime until Arrêter; +1 min from there starts it again
: > "$T/log"
ca timer start 2
sleep 4
[ "$(tget state)" = ringing ] || fail "timer over but not ringing: $(cat "$T/run/clock/timer" 2>/dev/null)"
grep -q 'aplay .*chime.wav' "$T/log" || fail "no chime: $(cat "$T/log")"
ca timer add 60
[ "$(tget state)" = running ] || fail "+1 min after the end"
ca timer stop
sleep 1
[ ! -e "$T/run/clock/timer" ] && ! alive || fail "still ringing after stop"
pgrep -f "$FAKE/aplay" >/dev/null && fail "the chime goes on after stop"
ok "timer: rings when over, stops"

# 15. Bad values refused
for a in "start 0" "start 6000" "start abc" "add" "start" "bogus"; do
	ca timer $a 2>/dev/null && fail "timer $a accepted"
done
for a in 0 abc 1000 ""; do ca nap $a 2>/dev/null && fail "nap '$a' accepted"; done
ok "bad timer and nap values refused"

# 16. The nap: set, cancel; due, it rings as alarm 0 and is gone
ca set 1 off 07:00 Weekdays		# test 12's alarm, due again this minute
ca nap 20
n=$(cat "$T/run/clock/nap")
[ $((n - $(date +%s))) -ge 1199 ] || fail "nap time"
ca nap off
[ ! -e "$T/run/clock/nap" ] || fail "nap not cancelled"
echo $(($(date +%s) - 1)) > "$T/run/clock/nap"
CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH sh "$CA" >/dev/null 2>&1 &
daemon=$!
i=0
while ! grep -q '^state=ringing' "$T/run/clock/alarm" 2>/dev/null && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
kill $daemon
grep -q '^state=ringing' "$T/run/clock/alarm" && grep -q '^alarm=0' "$T/run/clock/alarm" ||
	fail "the nap didn't ring: $(cat "$T/run/clock/alarm")"
[ ! -e "$T/run/clock/nap" ] || fail "nap file left"
ca stop
gone || fail "still running after the nap"
ok "nap: rings as alarm 0"

# 17. Deezer through Home Assistant: heard only when the clock's player holds the speaker;
#     silent (Home Assistant says "playing", nothing comes out), or stopping: the wake sounds
printf 'HA_URL=http://ha.test:8123\nHA_TOKEN=test\nHA_PLAYER=media_player.smart_clock\n' \
	> "$T/etc/clock/ha.conf"
sed -i '/^media=/d; /^sound=/d' "$T/var/lib/clock/alarms"
echo 'media=deezer://playlist/1' >> "$T/var/lib/clock/alarms"
ca sound 1 music
echo '{"entity_id":"media_player.smart_clock","state":"playing"}' > "$T/player.json"

#   a) heard: the music, the amp's volume raised with it, no wake sound
hold
: > "$T/log"; : > "$T/var/log/clock-alarm.log"
ca ring 1
sleep 4
alog | grep -q "la musique joue" || fail "music heard but not taken: $(alog)"
grep -q 'music_assistant/play_media' "$T/log" || fail "no play_media"
grep -q 'clock-volume player' "$T/log" || fail "the amp's volume isn't set"
[ "$(playing)" != wake ] || fail "wake sounds over the music"
#   b) then it stops (the speaker let go): the wake sounds within MUSIC_QUIET_S and a bit
release
wait_for 25 wake || fail "the music stopped, nothing took over: $(alog)"
alog | grep -q "la musique s'est arrêtée" || fail "not logged"
grep -q 'media_player/media_stop' "$T/log" || fail "the failed music isn't stopped"
ca stop
gone || fail "still running"

#   c) Home Assistant says "playing" but the clock's player never takes the speaker
: > "$T/var/log/clock-alarm.log"
CLOCK_ALARM_ROOT=$T CLOCK_ALARM_MUSIC_START_S=3 PATH=$FAKE:$PATH sh "$CA" ring 1
wait_for 8 wake || fail "silent music, no wake sounds: $(alog)"
alog | grep -q "ne joue pas sur l'horloge" || fail "not logged: $(alog)"
ca stop
gone || fail "still running"
rm -f "$T/etc/clock/ha.conf" "$T/player.json"
ok "Deezer: heard on the clock, or the wake sounds"

# 18. The news (a podcast): its latest episode fetched (not the older one, not the promotion),
#     heard once, then the wake sounds; no feed: the wake sounds at once
J=$T/var/lib/clock/journal.m4a
ca sound 1 radio:news
: > "$T/log"; : > "$T/var/log/clock-alarm.log"
ca warm 1 || fail "warm: no episode: $(alog)"
[ "$(wc -c < $J)" = 200000 ] || fail "episode not fetched: $(cat "$T/log")"
grep -q 'episode.m4a?a=1&b=2' "$T/log" || fail "wrong episode (or &amp; kept): $(cat "$T/log")"
grep -q 'du jeudi 17' "$J.info" || fail "title"
: > "$T/log"
ca ring 1
sleep 1
[ "$(playing)" = radio ] || fail "the news isn't playing: $(playing)"
grep -q "faad .*journal.m4a" "$T/log" || fail "not decoded: $(cat "$T/log")"
grep -q 'feed.xml' "$T/log" && fail "fetched again though fresh"
wait_for 8 wake || fail "no wake sounds after the news: $(alog)"
alog | grep -q "journal écouté" || fail "not logged: $(alog)"
ca stop
gone || fail "still running"
pgrep -f "$FAKE/faad" >/dev/null && fail "faad left"
#   unreachable feed: the wake sounds at once
ca sound 1 radio:nonews
: > "$T/var/log/clock-alarm.log"
ca ring 1
wait_for 5 wake || fail "no feed, no wake sounds: $(alog)"
alog | grep -q "pas de journal" || fail "not logged: $(alog)"
ca stop
gone || fail "still running"
#   the preview: the episode, limited
ca sound 1 radio:news
: > "$T/log"
ca preview radio:news
sleep 1
grep -q "faad .*journal.m4a" "$T/log" || fail "no preview: $(cat "$T/log")"
grep -q 'aplay .*-t raw -f S16_LE -r 48000 -c 2 -d 180' "$T/log" || fail "the preview isn't limited: $(cat "$T/log")"
ca preview off
sleep 0.5
pgrep -f "$FAKE/faad" >/dev/null && fail "preview left running"
#   the daemon fetches it ahead (here: any alarm within a day)
rm -f "$J" "$J.info" "$T/run/clock/journal.tried"
ca set 1 on 07:00 Every_day radio:news
: > "$T/var/log/clock-alarm.log"
CLOCK_ALARM_ROOT=$T CLOCK_ALARM_JOURNAL_AHEAD_S=90000 PATH=$FAKE:$PATH timeout 8 sh "$CA" >/dev/null 2>&1 || true
[ -s "$J" ] || fail "not fetched ahead: $(alog)"
alog | grep -q "journal téléchargé" || fail "not logged: $(alog)"
ok "the news: fetched ahead, heard once, then the wake sounds"

# 18b. The news still being fetched when the alarm rings (a slow Wi-Fi): waited for, fetched
#      once, played whole; too slow: the wake sounds, without a long silence
ca sound 1 radio:slownews
rm -f "$J" "$J.info"; echo 4 > "$T/slow"
: > "$T/log"; : > "$T/var/log/clock-alarm.log"
ca warm 1 & w=$!
sleep 1
ca ring 1
wait_for 12 radio || fail "the news being fetched isn't played: $(alog)"
[ "$(wc -c < $J)" = 200000 ] || fail "the episode is cut: $(wc -c < $J) bytes"
[ "$(grep -c 'slow.m4a' "$T/log")" = 1 ] || fail "fetched twice at once: $(cat "$T/log")"
wait $w || true
ca stop
gone || fail "still running"
rm -f "$J" "$J.info"; echo 30 > "$T/slow"
: > "$T/var/log/clock-alarm.log"
CLOCK_ALARM_ROOT=$T CLOCK_ALARM_JOURNAL_WAIT_S=3 PATH=$FAKE:$PATH sh "$CA" ring 1
wait_for 8 wake || fail "silent while the news is fetched: $(alog)"
ca stop
gone || fail "still running"
ok "the news on a slow network"

#      the daemon, no alarm due: a new episode is fetched as soon as it's out and takes the old
#      one's place; the latest one here: nothing is asked; not out yet: asked, kept
day() { timeout 4 env CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH sh "$CA" >/dev/null 2>&1 || true; }
sed -i 's/^\(alarm[123]\)=on/\1=off/' "$T/var/lib/clock/alarms"
ca sound 1 radio:news
echo "yesterday's" > "$J"
printf 'feed=http://radio.test/feed.xml\nurl=http://radio.test/old.m4a\ndate=%s\ntitle=hier\n' \
	"$(LC_ALL=C date -d '-33 hours' '+%d %b %Y')" > "$J.info"
cp "$J.info" "$T/old.info"
rm -f "$T/run/clock/journal.tried"
: > "$T/log"
day
[ "$(wc -c < $J)" = 200000 ] || fail "the new episode isn't here: $(alog)"
grep -qx "date=$newest" "$J.info" || fail "info: $(cat "$J.info")"
[ "$(ls "$T/var/lib/clock" | grep -c '^journal')" = 2 ] || fail "left behind: $(ls "$T/var/lib/clock")"
rm -f "$T/run/clock/journal.tried"; : > "$T/log"
day
grep -q 'radio.test' "$T/log" && fail "asked again with the latest episode here"
#      not out yet (the feed still has yesterday's): kept, not fetched again, asked in 5 min
cp "$T/feed.xml" "$T/feed.new"
sed -i "s/$newest/$(LC_ALL=C date -d '-33 hours' '+%d %b %Y')/" "$T/feed.xml"
sed "s|^url=.*|url=http://radio.test/episode.m4a?a=1\&b=2|" "$T/old.info" > "$J.info"
echo "yesterday's" > "$J"
rm -f "$T/run/clock/journal.tried"; : > "$T/log"
timeout 9 env CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH sh "$CA" >/dev/null 2>&1 || true
[ "$(cat "$J")" = "yesterday's" ] || fail "yesterday's episode wasn't kept"
[ "$(grep -c feed.xml "$T/log")" = 1 ] || fail "the feed asked too often: $(cat "$T/log")"
#      no Internet at the alarm: yesterday's is heard; an older one isn't
cp "$FAKE/wget" "$T/wget.was"; printf '#!/bin/sh\nexit 1\n' > "$FAKE/wget"
ca ring 1
wait_for 6 radio || fail "yesterday's news not heard without Internet: $(alog)"
ca stop
sed -i 's/^date=.*/date=01 Jan 2020/' "$J.info"
ca ring 1
wait_for 6 wake || fail "old news, or nothing: $(alog)"
ca stop
gone || fail "still running"
cp "$T/wget.was" "$FAKE/wget"; mv "$T/feed.new" "$T/feed.xml"
ok "the news: fetched when out, in place of the one before"

# 18c. A sound being tried when an alarm rings: it stops
ca sound 1 1-Calme
ca preview radio:good
sleep 1
ca ring 1
sleep 0.3
pgrep -f "$FAKE/wget .*radio.test/good" >/dev/null && fail "the preview plays over the alarm"
ca stop
gone || fail "still running"
ok "an alarm stops the sound being tried"

# 18d. A one-off alarm rung while Home Assistant is down stays off: told later, before the sync
printf 'HA_URL=http://ha.test:8123\nHA_TOKEN=test\n' > "$T/etc/clock/ha.conf"
cp "$FAKE/wget" "$T/wget.was"
printf '#!/bin/sh\nexit 1\n' > "$FAKE/wget"
[ "$(date +%S | sed 's/^0//')" -le 50 ] || sleep 12
sed -i "s/^alarm1=.*/alarm1=on $(date +%H:%M) Once/" "$T/var/lib/clock/alarms"
rm -f "$T/var/lib/clock/alarms.pending"
CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH timeout 4 sh "$CA" >/dev/null 2>&1 || true
ca stop
cp "$T/wget.was" "$FAKE/wget"
grep -q '^alarm1=off .* Once' "$T/var/lib/clock/alarms" || fail "the one-off alarm is still on"
grep -qx 1 "$T/var/lib/clock/alarms.pending" || fail "Home Assistant would switch the one-off alarm on again"
rm -f "$T/etc/clock/ha.conf" "$T/var/lib/clock/alarms.pending"
ok "a one-off alarm stays off when Home Assistant was down"

# 19. The alarm's volume: the clock's own (90 here), never under 50 (30 here: 50); the ramp
#     starts 30 steps under it and stops there
ca sound 1 1-Calme
for v in 90:90 60:60 30:50; do
	echo ${v%:*} > "$T/vol"
	: > "$T/log"
	ca ring 1
	sleep 1
	first=$(sed -n 's/^clock-volume player \([0-9]*\)$/\1/p' "$T/log" | head -1)
	[ "$first" = $((${v#*:} - 30)) ] || fail "volume ${v%:*}: the ramp starts at $first: $(cat "$T/log")"
	ca stop
	gone || fail "still running"
done
rm -f "$T/vol"
ok "the alarm rings at the clock's volume (50 at least)"

fi
[ "${1:-volume}" = volume ] || { echo PASS; exit 0; }

# 20. One volume, and it can be changed while the alarm rings: with the real clock-volume (its
#     amp a fake) and keys.conf's own commands. The rise is hurried: 30 steps in 6 s
B=$T/usr/local/bin
printf '#!/bin/sh\necho "i2ctransfer $*" >> "%s/log"\n' "$T" > "$FAKE/i2ctransfer"
cat > "$B/clock-volume" <<EOF
#!/bin/sh
CLOCK_VOLUME_ROOT=$T exec sh "$PROJ/rootfs-overlay/usr/local/bin/clock-volume" "\$@"
EOF
cat > "$B/clock-alarm" <<EOF
#!/bin/sh
CLOCK_ALARM_ROOT=$T exec sh "$CA" "\$@"
EOF
chmod +x "$FAKE/i2ctransfer" "$B/clock-volume" "$B/clock-alarm"
cv() { PATH=$FAKE:$PATH "$B/clock-volume" "$@" > /dev/null; }
level() { cat "$T/run/clock/volume"; }
fast() { CLOCK_ALARM_ROOT=$T CLOCK_ALARM_RAMP_S=6 PATH=$FAKE:$PATH sh "$CA" "$@"; }
key() {	# VOLUP or VOLDOWN, pressed
	PATH=$FAKE:$PATH sh -c "$(sed -n "s/^$1=\"\(.*\)\"$/\1/p" "$PROJ/rootfs-overlay/etc/clock/keys.conf" |
		sed "s|/usr/local/bin|$B|g")" > /dev/null
}
rang() { [ "$(sed -n 's/^state=//p' "$T/run/clock/alarm")" = ringing ] || fail "$1: not ringing any more"; }
ca sound 1 1-Calme

#   a) left alone: from 50 up to the clock's 80, no higher, and still 80 afterwards
cv set 80
fast ring 1
sleep 2
v=$(level)
[ "$v" -gt 50 ] && [ "$v" -lt 75 ] || fail "2 s into the rise: $v"
sleep 7
[ "$(level)" = 80 ] || fail "at the end of the rise: $(level)"
ca stop
[ "$(level)" = 80 ] || fail "left alone, the volume is $(level) afterwards"
fast ring 1; sleep 2; ca stop
[ "$(level)" = 80 ] || fail "stopped during the rise, the volume is $(level) afterwards"
ok "the rise ends at the clock's volume, and leaves it as it was"

#   b) lowered while it rises: it stays there, now and after Arrêter
: > "$T/log"
fast ring 1
sleep 1
cv set 35
sleep 4
rang "lowered"
[ "$(level)" = 35 ] || fail "lowered to 35 while ringing, it's $(level) 4 s later"
grep -q 'aplay .*wake/' "$T/log" || fail "no sound any more"
ca stop
[ "$(level)" = 35 ] || fail "after Arrêter the volume chosen is lost: $(level)"
[ ! -e "$T/run/clock/alarm.volume" ] || fail "a volume to put back is left"
#      the same level as the rise has just then is a choice too
cv set 80
fast ring 1
sleep 1
v=$(level); cv set "$v"
sleep 3
[ "$(level)" = "$v" ] || fail "set to $v while ringing, it's $(level) 3 s later"
ca stop
#      once it's at the top, and with Répéter
cv set 60
fast ring 1
sleep 8
cv set 40
sleep 1
ca snooze
[ "$(level)" = 40 ] || fail "after Répéter the volume chosen is lost: $(level)"
ca stop
ok "lowered while it rings: it stays"

#   c) the clock's buttons do it, and only that: the alarm still rings
cv set 80
fast ring 1
sleep 1
key VOLDOWN; v=$(level)
key VOLDOWN
[ "$(level)" = $((v - 5)) ] || fail "the − button: $v then $(level)"
key VOLUP; key VOLUP
[ "$(level)" = $((v + 5)) ] || fail "the + button: $(level) instead of $((v + 5))"
sleep 3
[ "$(level)" = $((v + 5)) ] || fail "the rise goes on after the buttons: $(level)"
rang "the buttons"
for k in BOTH DOUBLE_TAP; do
	sed -n "s/^$k=//p" "$PROJ/rootfs-overlay/etc/clock/keys.conf" | grep -q 'clock-alarm busy ||' || fail "$k while ringing"
done
ca stop
ok "the volume buttons work while it rings"

#   d) the timer's end while the alarm rings changes nothing; alone, it's at 60 at least, and
#      a volume chosen meanwhile stays
cv set 30
ca timer start 1
sleep 3
[ "$(level)" = 60 ] || fail "the timer rings at $(level)"
fast ring 1
sleep 1
v=$(level)
ca timer stop
sleep 0.2
[ "$(level)" -ge "$v" ] || fail "the timer's end lowers the alarm: $v then $(level)"
sleep 7
[ "$(level)" = 60 ] || fail "the rise stopped at $(level) with the timer"
ca stop
[ "$(level)" = 30 ] || fail "the volume from before the timer is lost: $(level)"
cv set 80
fast ring 1
sleep 1
cv set 20
ca timer start 1
sleep 3
[ "$(level)" = 20 ] || fail "the timer's end raises the alarm to $(level)"
ca timer stop; ca stop
[ "$(level)" = 20 ] || fail "after both, $(level)"
ca timer start 1
sleep 3
cv set 45
ca timer stop
[ "$(level)" = 45 ] || fail "chosen while the timer rang, lost: $(level)"
ok "the timer and the alarm keep to the one volume"

#   e) Deezer: the player's own rise stops too
printf 'HA_URL=http://ha.test:8123\nHA_TOKEN=test\nHA_PLAYER=media_player.smart_clock\n' > "$T/etc/clock/ha.conf"
echo 'media=deezer://playlist/1' >> "$T/var/lib/clock/alarms"
echo '{"entity_id":"media_player.smart_clock","state":"playing"}' > "$T/player.json"
ca sound 1 music
hold
cv set 80
sleep 1
fast ring 1
sleep 3
grep -q 'volume_set' "$T/log" || fail "the player's volume doesn't rise"
cv set 35
sleep 1
: > "$T/log"
sleep 2
grep -q 'volume_set' "$T/log" && fail "the player's rise goes on: $(cat "$T/log")"
[ "$(level)" = 35 ] || fail "Deezer lowered to 35, it's $(level)"
ca stop
[ "$(level)" = 35 ] || fail "Deezer, after Arrêter: $(level)"
release
: > "$T/etc/clock/ha.conf"
ca sound 1 1-Calme
gone || fail "still running"
ok "Deezer's volume too"

# 21. How long Répéter waits: 9 minutes until chosen, then the choice, which the sync keeps
waits() {	# minutes, what
	ca ring 1; sleep 0.3; ca snooze || fail "$2: snooze"
	s=$(($(sed -n 's/^snooze_until=//p' "$T/run/clock/alarm") - $(date +%s)))
	[ $s -le $(($1 * 60)) ] && [ $s -ge $(($1 * 60 - 2)) ] || fail "$2: Répéter waits $s s, not $1 min"
	ca stop
}
waits 9 "nothing chosen"
ca snooze-min 20 || fail "snooze-min 20"
[ "$(cfg snooze)" = 20 ] || fail "snooze= is '$(cfg snooze)'"
waits 20 "20 minutes"
for a in 0 61 100 -5 abc 5.5 '1 2' ''; do ca snooze-min "$a" 2>/dev/null && fail "snooze-min '$a' accepted"; done
[ "$(cfg snooze)" = 20 ] || fail "a refused value was kept: $(cfg snooze)"
ca snooze-min 1 && ca snooze-min 60 || fail "1 and 60 minutes"
waits 60 "an hour"
sed -i 's/^snooze=.*/snooze=nonsense/' "$T/var/lib/clock/alarms"
waits 9 "a broken file"
ca snooze-min 15
echo '[]' > "$T/states.json"
printf 'HA_URL=http://ha.test:8123\nHA_TOKEN=test\n' > "$T/etc/clock/ha.conf"
CLOCK_ALARM_ROOT=$T PATH=$FAKE:$PATH timeout 3 sh "$CA" >/dev/null 2>&1 || true
grep -q '^sound=' "$T/var/lib/clock/alarms" || fail "the sync didn't run: $(cat "$T/var/lib/clock/alarms")"
[ "$(cfg snooze)" = 15 ] || fail "Home Assistant's sync lost it: $(cfg snooze)"
ok "Répéter waits as long as chosen"

echo PASS
