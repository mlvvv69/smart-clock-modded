/*
 * The rest of the clock, for the clock face in a browser: the dashboard's simulator, where an
 * update is tried before it goes on a clock. The face is the real one (main.c and its files);
 * around it, on the clock, scripts write files in /run/clock and run commands. Here this file
 * plays them, with made-up weather and music: clock-alarm (alarms, snooze, timer, nap),
 * clock-volume, weather-poll, air-poll, bt-media, and what the Appareil page asks of
 * clock-agent and clock-usb (there's no port here: it only says what's chosen). It's in the package with the face, so the two always go together.
 *
 * The page (dashboard/cmd/smartclock-dashboard/web/sim.js) gives it the files of the package, the
 * time and a canvas. Between the two, kept as it is so any dashboard runs any package (new
 * things go through sim_do, which says when it doesn't know):
 *   sim_api()              SIM_API: another number, another agreement
 *   sim_buf()              a buffer of SIM_BUF bytes, for sim_do's text
 *   sim_start()            the face, on; 0, or not when it couldn't
 *   sim_frame()            to call about 30 times a second: 1 when the picture changed
 *   sim_pixels()           the picture: 800 x 480, R G B A bytes
 *   sim_light()            how bright the screen is, 0-255 (the slider, not the light sensor)
 *   sim_touch(x, y, down)  the finger
 *   sim_do()               an order, in sim_buf(): see orders below; 1 when known
 * and from the page, besides WASI's calls (files, time): utc_offset(seconds since 1970), the
 * page's time zone then, in seconds.
 */
#define WEB_C
#include "web.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "lvgl.h"
#include "astro.h"
#include "src/display/lv_display_private.h"	/* last_activity_time */

#define SIM_API		1
#define SIM_BUF		4096
#define EXPORT(name)	__attribute__((export_name(name)))
#define RUN		"/run/clock"
#define VAR		"/var/lib/clock"
#define WAKE		"/usr/local/share/clock/wake"
#define N(a)		((int)(sizeof(a) / sizeof((a)[0])))

uint32_t web_px[WEB_W * WEB_H_];
bool web_drawn;
int web_x, web_y;
bool web_down, web_tapped, web_afar, web_mic;
static char buf[SIM_BUF];

/* C++'s new, when there's no memory left (ThorVG): built without exceptions, it stops there */
void *__cxa_allocate_exception(size_t n)
{
	(void)n;
	abort();
}

void __cxa_throw(void *e, void *type, void (*dest)(void *))
{
	(void)e, (void)type, (void)dest;
	abort();
}

/* ---- the time --------------------------------------------------------------------------------- */

__attribute__((import_module("sim"), import_name("utc_offset"))) int page_utc_offset(double t);

/* A POSIX zone's rule, "M3.2.0/2": that month's nth such weekday (5: the last), at that hour;
 * the time then in local seconds since 1970, for the year */
static const char *tz_rule(const char *s, int year, time_t *at)
{
	int m, w, d, h = 2, n;
	struct tm tm = { .tm_year = year - 1900, .tm_mday = 1 };

	if (sscanf(s, ",M%d.%d.%d%n", &m, &w, &d, &n) != 3)
		return NULL;
	s += n;
	if (sscanf(s, "/%d%n", &h, &n) == 1)
		s += n;
	tm.tm_mon = m - 1;
	timegm(&tm);					/* its weekday */
	tm.tm_mday = 1 + (d - tm.tm_wday + 7) % 7 + (w - 1) * 7;
	if (w == 5) {					/* the last: maybe a fourth */
		struct tm end = { .tm_year = year - 1900, .tm_mon = m, .tm_mday = 0 };

		timegm(&end);
		if (tm.tm_mday > end.tm_mday)
			tm.tm_mday -= 7;
	}
	tm.tm_hour = h;
	*at = timegm(&tm);
	return s;
}

static const char *tz_name(const char *s)
{
	while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))
		s++;
	return s;
}

/* seconds east of UTC at t: TZ's rule (the world face sets it), else the page's zone */
static int utc_offset(time_t t, int *dst)
{
	const char *s = getenv("TZ");
	time_t from, to, local;
	int std, n;
	struct tm tm;

	*dst = 0;
	if (!s || !*s || (s = tz_name(s), sscanf(s, "%d%n", &std, &n)) != 1)
		return page_utc_offset((double)t);
	std *= -3600;
	s = tz_name(s + n);
	if (*s != ',')
		return std;
	local = t + std;
	gmtime_r(&local, &tm);
	if (!(s = tz_rule(s, tm.tm_year + 1900, &from)) || !tz_rule(s, tm.tm_year + 1900, &to))
		return std;
	to -= 3600;					/* said in summer time */
	*dst = from < to ? local >= from && local < to : local >= from || local < to;
	return std + *dst * 3600;
}

struct tm *web_localtime_r(const time_t *t, struct tm *tm)
{
	int dst, off = utc_offset(*t, &dst);
	time_t local = *t + off;

	gmtime_r(&local, tm);
	tm->tm_isdst = dst;
	return tm;
}

time_t web_mktime(struct tm *tm)
{
	time_t local = timegm(tm), t = local;
	int dst;

	t = local - utc_offset(t, &dst);
	t = local - utc_offset(t, &dst);
	web_localtime_r(&t, tm);
	return t;
}

static uint32_t ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

/* ---- files ------------------------------------------------------------------------------------ */

/* written whole, then put in place, as the scripts do */
__attribute__((format(printf, 2, 3))) static void put(const char *path, const char *fmt, ...)
{
	char tmp[128];
	va_list ap;
	FILE *f;

	snprintf(tmp, sizeof(tmp), "%s.new", path);
	if (!(f = fopen(tmp, "w")))
		return;
	va_start(ap, fmt);
	vfprintf(f, fmt, ap);
	va_end(ap);
	fclose(f);
	rename(tmp, path);
}

/* ---- clock-volume ------------------------------------------------------------------------------ */

static int volume = 60;
static int volume_before = -1;		/* while an alarm makes it rise: put back after it */

static void volume_put(int v)
{
	v = v < 0 ? 0 : v > 100 ? 100 : v;
	if (v == volume && access(RUN "/volume", F_OK) == 0)
		return;
	volume = v;
	put(RUN "/volume", "%d\n", volume);
}

static void volume_set(int v)		/* by hand: an alarm leaves it alone from there */
{
	volume_before = -1;
	volume_put(v);
}

/* ---- clock-alarm: the alarms, the snooze, the nap and the timer ---------------------------------- */

#define N_ALARMS	3
static struct {
	bool on;
	int h, m;
	char days[16], sound[112];
} alarms[N_ALARMS] = {
	{ true, 7, 0, "Weekdays", "radio:journal9" },
	{ false, 9, 30, "Weekends", "all" },
	{ false, 6, 45, "Once", "" },
};
static char wake_all[112] = "all";
static int dawn = 30, snooze_min = 9;
static enum { IDLE, RINGING, SNOOZED } ring_state;
static int ring_n;				/* 0: the nap */
static time_t snooze_until, nap_at, ringing_since;
static enum { T_OFF, T_RUNNING, T_PAUSED, T_RINGING } timer_state;
static time_t timer_end;
static long timer_left;

static void save_alarms(void)
{
	char s[1024];
	int n = 0;

	for (int i = 0; i < N_ALARMS; i++) {
		n += snprintf(s + n, sizeof(s) - n, "alarm%d=%s %02d:%02d %s\n", i + 1, alarms[i].on ? "on" : "off",
			      alarms[i].h, alarms[i].m, alarms[i].days);
		if (*alarms[i].sound)
			n += snprintf(s + n, sizeof(s) - n, "wake%d=%s\n", i + 1, alarms[i].sound);
	}
	put(VAR "/alarms", "%sdawn=%d\nwake=%s\nsnooze=%d\n", s, dawn, wake_all, snooze_min);
}

static bool alarm_day(int i, int wday)
{
	bool weekend = wday == 0 || wday == 6;

	return !strcmp(alarms[i].days, "Weekdays") ? !weekend : !strcmp(alarms[i].days, "Weekends") ? weekend : true;
}

static void next_alarm(void)
{
	time_t now = time(NULL), best = 0;
	char s[32] = "";
	struct tm tm;

	for (int i = 0; i < N_ALARMS; i++)
		for (int d = 0; alarms[i].on && d < 8; d++) {
			time_t t;

			web_localtime_r(&now, &tm);
			tm.tm_mday += d;
			tm.tm_hour = alarms[i].h;
			tm.tm_min = alarms[i].m;
			tm.tm_sec = 0;
			t = web_mktime(&tm);
			if (t <= now || !alarm_day(i, tm.tm_wday))
				continue;
			if (!best || t < best)
				best = t;
			break;
		}
	if (best) {
		web_localtime_r(&best, &tm);
		strftime(s, sizeof(s), "%a %H:%M", &tm);
	}
	put(RUN "/alarm-next", "%s\n", s);
}

/* clock-alarm's rise: from 30 under the clock's volume (50 at least) up to it in a minute, unless
 * it's changed meanwhile */
#define VOLUME_MIN	50
#define START_BELOW	30
#define RAMP_S		60

static void ring_volume(time_t now)
{
	int target = volume_before > VOLUME_MIN ? volume_before : VOLUME_MIN;
	long s = now - ringing_since;

	if (ring_state == RINGING && volume_before >= 0)
		volume_put(target - START_BELOW + (int)(START_BELOW * (s < 0 ? 0 : s > RAMP_S ? RAMP_S : s) / RAMP_S));
}

static void ring_put(int state, int n)
{
	static const char *const names[] = { "idle", "ringing", "snoozed" };

	if (volume_before >= 0)
		volume_set(volume_before);
	if (state == RINGING)
		volume_before = volume;
	ring_state = state;
	ring_n = n;
	ringing_since = time(NULL);
	if (state == SNOOZED)
		put(RUN "/alarm", "state=%s\nalarm=%d\nsnooze_until=%lld\n", names[state], n, (long long)snooze_until);
	else
		put(RUN "/alarm", "state=%s\nalarm=%d\nsnooze_until=\n", names[state], n);
	ring_volume(ringing_since);
}

static void nap_set(time_t at)
{
	nap_at = at;
	if (at)
		put(RUN "/nap", "%lld\n", (long long)at);
	else
		unlink(RUN "/nap");
}

static void timer_put(int state)
{
	timer_state = state;
	if (state == T_OFF)
		unlink(RUN "/timer");
	else if (state == T_RUNNING)
		put(RUN "/timer", "state=running\nend=%lld\nleft=\n", (long long)timer_end);
	else if (state == T_PAUSED)
		put(RUN "/timer", "state=paused\nend=\nleft=%ld\n", timer_left);
	else
		put(RUN "/timer", "state=ringing\nend=\nleft=\n");
}

static void clock_alarm(int argc, const char **a)
{
	time_t now = time(NULL);
	int n = argc > 2 ? atoi(a[2]) : 0;

	if (argc < 2)
		return;
	if (!strcmp(a[1], "stop")) {
		ring_put(IDLE, 0);
	} else if (!strcmp(a[1], "snooze")) {
		snooze_until = now + snooze_min * 60;
		ring_put(SNOOZED, ring_n);
	} else if (!strcmp(a[1], "set") && argc >= 6 && n >= 1 && n <= N_ALARMS) {
		n--;
		alarms[n].on = !strcmp(a[3], "on");
		sscanf(a[4], "%d:%d", &alarms[n].h, &alarms[n].m);
		snprintf(alarms[n].days, sizeof(alarms[n].days), "%s", a[5]);
		for (char *p = alarms[n].days; *p; p++)
			if (*p == ' ')
				*p = '_';
		if (argc > 6)
			snprintf(alarms[n].sound, sizeof(alarms[n].sound), "%s", a[6]);
		save_alarms();
		next_alarm();
	} else if (!strcmp(a[1], "sound") && argc > 3 && n >= 1 && n <= N_ALARMS) {
		snprintf(alarms[n - 1].sound, sizeof(alarms[0].sound), "%s", a[3]);
		save_alarms();
	} else if (!strcmp(a[1], "wake") && argc > 2) {
		snprintf(wake_all, sizeof(wake_all), "%s", a[2]);
		save_alarms();
	} else if (!strcmp(a[1], "dawn") && argc > 2) {
		dawn = n;
		save_alarms();
	} else if (!strcmp(a[1], "snooze-min") && n >= 1 && n <= 60) {
		snooze_min = n;
		save_alarms();
	} else if (!strcmp(a[1], "nap") && argc > 2) {
		nap_set(n ? now + n * 60 : 0);
	} else if (!strcmp(a[1], "timer") && argc > 2) {
		long s = argc > 3 ? atol(a[3]) : 0;

		if (!strcmp(a[2], "start") || (!strcmp(a[2], "add") && (timer_state == T_OFF || timer_state == T_RINGING))) {
			timer_end = now + s;
			timer_put(T_RUNNING);
		} else if (!strcmp(a[2], "pause") && timer_state == T_RUNNING) {
			timer_left = timer_end > now ? (long)(timer_end - now) : 1;
			timer_put(T_PAUSED);
		} else if (!strcmp(a[2], "resume") && timer_state == T_PAUSED) {
			timer_end = now + timer_left;
			timer_put(T_RUNNING);
		} else if (!strcmp(a[2], "add")) {
			timer_end += s;
			timer_left += s;
			timer_put(timer_state);
		} else if (!strcmp(a[2], "stop")) {
			timer_put(T_OFF);
		}
	}
}

/* What clock-alarm's loop does, for the minutes since the last time: the page can make them fly */
static void alarm_tick(time_t now, bool jumped)
{
	static time_t fired = -1, last;		/* minutes: when it rang, and the last seen */
	time_t min = now / 60;
	struct tm tm;

	if (jumped || !last) {
		fired = -1;
		last = min;
	}
	for (time_t m = last > fired ? last : fired + 1; m <= min; m++) {
		time_t t = m * 60;

		web_localtime_r(&t, &tm);
		for (int i = 0; i < N_ALARMS && fired != m; i++)
			if (alarms[i].on && alarms[i].h == tm.tm_hour && alarms[i].m == tm.tm_min &&
			    alarm_day(i, tm.tm_wday)) {
				fired = m;
				if (ring_state != RINGING)
					ring_put(RINGING, i + 1);
				if (!strcmp(alarms[i].days, "Once")) {
					alarms[i].on = false;
					save_alarms();
				}
				next_alarm();
			}
	}
	last = min;
	if (nap_at && now >= nap_at) {
		nap_set(0);
		if (ring_state != RINGING)
			ring_put(RINGING, 0);
	}
	if (ring_state == SNOOZED && now >= snooze_until)
		ring_put(RINGING, ring_n);
	else if (ring_state == RINGING && now - ringing_since >= 1800)
		ring_put(IDLE, 0);
	ring_volume(now);
	if (timer_state == T_RUNNING && now >= timer_end) {
		timer_put(T_RINGING);
		timer_end = now;
	} else if (timer_state == T_RINGING && now - timer_end >= 120) {
		timer_put(T_OFF);
	}
}

/* ---- weather-poll and air-poll: a made-up day ------------------------------------------------------ */

static const struct scene {
	const char *key, *cond, *cond_night, *text, *text_night;
	int temp, feels, high, low, wind, gusts, prob;
	int rain_from, rain_to;			/* minutes from now; the same: dry. rain_to 0: it lasts */
	const char *kind, *mm;
	const char *vigilance;			/* orange, for that; NULL: green */
} scenes[] = {
	{ "partly", "partlycloudy", "partlycloudy-night", "Éclaircies", "Quelques nuages", 14, 13, 17, 8, 12, 25, 10, 0, 0, "", "0", NULL },
	{ "sunny", "sunny", "clear-night", "Ensoleillé", "Ciel dégagé", 21, 21, 24, 11, 8, 18, 0, 0, 0, "", "0", NULL },
	{ "cloudy", "cloudy", "cloudy", "Couvert", "Couvert", 9, 7, 11, 5, 18, 34, 20, 0, 0, "", "0", NULL },
	{ "rain-soon", "cloudy", "cloudy", "Couvert", "Couvert", 11, 9, 13, 7, 20, 42, 80, 20, 95, "rain", "3", NULL },
	{ "rain", "rainy", "rainy", "Pluie", "Pluie", 10, 8, 12, 7, 24, 48, 95, -30, 150, "rain", "8", NULL },
	{ "storm", "lightning-rainy", "lightning-rainy", "Orage", "Orage", 18, 18, 26, 15, 32, 78, 100, -10, 60, "heavy", "21", "Orages" },
	{ "snow", "snowy", "snowy", "Neige", "Neige", -1, -5, 1, -4, 15, 30, 90, -60, 0, "snow", "6", "Neige-verglas" },
	{ "fog", "fog", "fog", "Brouillard", "Brouillard", 4, 2, 8, 2, 4, 9, 5, 0, 0, "", "0", NULL },
	{ "windy", "windy", "windy", "Vent fort", "Vent fort", 12, 8, 13, 9, 55, 96, 30, 0, 0, "", "1", "Vent violent" },
};
static const struct scene *scene = &scenes[0];
static time_t scene_from;			/* chosen then: the rain moves on */
static time_t weather_at;			/* written then */

/* the sun's day in Paris, near enough: minutes of the day, local */
static void sun(time_t now, int *rise, int *set)
{
	int dst, off = utc_offset(now, &dst);
	struct tm tm;
	double b, noon, decl, half;

	web_localtime_r(&now, &tm);
	b = 2 * M_PI * (tm.tm_yday - 81) / 364;
	noon = 720 - 4 * 2.35 - (9.87 * sin(2 * b) - 7.53 * cos(b) - 1.5 * sin(b)) + off / 60.0;
	decl = 0.4093 * sin(2 * M_PI * (tm.tm_yday - 80) / 365.25);
	half = acos((sin(-0.01454) - sin(0.8527) * sin(decl)) / (cos(0.8527) * cos(decl))) * 720 / M_PI;
	*rise = ((int)(noon - half) + 2880) % 1440;
	*set = ((int)(noon + half) + 2880) % 1440;
}

static void weather_write(time_t now)
{
	static const char *const days[] = { "Dim.", "Lun.", "Mar.", "Mer.", "Jeu.", "Ven.", "Sam." };
	static const struct { const char *cond; int high, low; } next[] = {
		{ "rainy", 12, 6 }, { "sunny", 15, 5 }, { "partlycloudy", 16, 8 }, { "lightning-rainy", 13, 9 },
	};
	const struct scene *s = scene;
	char from[24] = "", to[24] = "", temp[16];
	int rise, set, rise0, set0, m;
	struct tm tm;
	bool day;

	weather_at = now;
	web_localtime_r(&now, &tm);
	sun(now, &rise, &set);
	sun(now - 86400, &rise0, &set0);
	m = tm.tm_hour * 60 + tm.tm_min;
	day = m >= rise && m < set;
	snprintf(temp, sizeof(temp), "%s%d", s->temp < 0 ? "−" : "", abs(s->temp));
	put(RUN "/weather", "%s\n%s°  %s\n", day ? s->cond : s->cond_night, temp, day ? s->text : s->text_night);
	put(RUN "/forecast", "%s|Auj.|%d|%d\n%s|%s|%d|%d\n%s|%s|%d|%d\n%s|%s|%d|%d\n%s|%s|%d|%d\n",
	    s->cond, s->high, s->low,
	    next[0].cond, days[(tm.tm_wday + 1) % 7], next[0].high, next[0].low,
	    next[1].cond, days[(tm.tm_wday + 2) % 7], next[1].high, next[1].low,
	    next[2].cond, days[(tm.tm_wday + 3) % 7], next[2].high, next[2].low,
	    next[3].cond, days[(tm.tm_wday + 4) % 7], next[3].high, next[3].low);
	if (*s->kind && (!s->rain_to || now < scene_from + s->rain_to * 60)) {
		snprintf(from, sizeof(from), "%lld", (long long)scene_from + s->rain_from * 60);
		if (s->rain_to)
			snprintf(to, sizeof(to), "%lld", (long long)scene_from + s->rain_to * 60);
	}
	put(RUN "/today", "rain_start=%s\nrain_end=%s\nrain_kind=%s\nsunrise=%02d:%02d\nsunset=%02d:%02d\n"
	    "daylight=%d\ndaylight_diff=%d\nfeels=%d\nhigh=%d\nlow=%d\nwind=%d\ngusts=%d\nrain_prob=%d\nrain_mm=%s\n"
	    "tomorrow=%s|Pluie|%d|%d\n", from, to, *from ? s->kind : "", rise / 60, rise % 60, set / 60, set % 60,
	    (set - rise) * 60, (set - rise - set0 + rise0) * 60, s->feels, s->high, s->low,
	    s->wind, s->gusts, s->prob, s->mm, next[0].cond, next[0].high, next[0].low);
	put(RUN "/air", "air=2|Moyen|Indice 31\nuv=%d|%s|Max %d\npollen=0|Aucun|Pas de pollen\n",
	    s->temp > 18 ? 2 : 1, s->temp > 18 ? "Modéré" : "Faible", s->temp > 18 ? 5 : 1);
	if (s->vigilance)
		put(RUN "/vigilance", "level=3\ncolor=Orange\ntext=%s\n", s->vigilance);
	else
		put(RUN "/vigilance", "level=1\ncolor=Verte\ntext=Pas de danger\n");
	put(RUN "/light", "%d\n", day ? 300 : 40);
}

/* ---- bt-media: a phone playing three made-up songs --------------------------------------------------- */

static const struct { const char *title, *artist, *album; int len; uint32_t a, b, c; } songs[] = {
	{ "Nuit blanche sur la ville", "Les Ondes Calmes", "Horizons", 215, 0x781e28, 0xf07828, 0xffd278 },
	{ "Le Grand Large", "Mer du Nord", "Marées", 187, 0x0a1e5a, 0x2896aa, 0x96e6ff },
	{ "Jardin d'hiver", "Clairière", "Quatre saisons", 242, 0x12331f, 0x5a9a4a, 0xf0f0b0 },
};
static int song;
static enum { M_IDLE, M_PLAYING, M_PAUSED } music;
static time_t song_from;			/* it would have started then */
static int song_pos;				/* paused there */

static void cover_write(int n, const char *path)	/* a gradient and a sun, 300 x 300 */
{
	enum { S = 300 };
	static uint8_t px[S * S * 3];
	FILE *f;

	if (access(path, F_OK) == 0 || !(f = fopen(path, "wb")))
		return;
	for (int y = 0; y < S; y++)
		for (int x = 0; x < S; x++) {
			float t = (x + y) / (2.f * S), d = hypotf(x - 190, y - 115) / 85, k = d < 1 ? powf(1 - d, 0.6f) : 0;

			for (int c = 0; c < 3; c++) {
				int sh = 16 - 8 * c;
				float v = (songs[n].a >> sh & 255) * (1 - t) + (songs[n].b >> sh & 255) * t;

				px[(y * S + x) * 3 + c] = (uint8_t)(v * (1 - k) + (songs[n].c >> sh & 255) * k);
			}
		}
	fprintf(f, "P6\n%d %d\n255\n", S, S);
	fwrite(px, 1, sizeof(px), f);
	fclose(f);
}

static void music_put(void)
{
	time_t now = time(NULL);
	char cover[64];

	if (music == M_IDLE) {
		put(RUN "/media", "state=idle\n");
		return;
	}
	snprintf(cover, sizeof(cover), RUN "/cover-%d.ppm", song);
	cover_write(song, cover);
	put(RUN "/media", "state=%s\ntitle=%s\nartist=%s\nalbum=%s\nduration=%d\nposition=%d\nposition_at=%lld\n"
	    "cover=%s\nsource=Spotify\n", music == M_PLAYING ? "playing" : "paused", songs[song].title,
	    songs[song].artist, songs[song].album, songs[song].len,
	    music == M_PLAYING ? (int)(now - song_from) : song_pos, (long long)now, cover);
}

static void song_go(int by)
{
	song = (song + by + N(songs)) % N(songs);
	song_from = time(NULL);
	song_pos = 0;
	music_put();
}

static void bt_media(const char *cmd)
{
	time_t now = time(NULL);
	bool play = !strcmp(cmd, "play") || (!strcmp(cmd, "play_pause") && music != M_PLAYING);

	if (!strcmp(cmd, "next")) {
		song_go(1);
	} else if (!strcmp(cmd, "previous")) {
		song_go(-1);
	} else if (!strcmp(cmd, "stop")) {
		music = M_IDLE;
		music_put();
	} else if (play) {
		song_from = now - song_pos;
		music = M_PLAYING;
		music_put();
	} else if (music == M_PLAYING) {
		song_pos = (int)(now - song_from);
		music = M_PAUSED;
		music_put();
	}
}

/* ---- clock-usb: what's chosen, at once, and no computer in sight ------------------------------------------------ */

static bool usb_files;

static void usb_set(const char *mode)
{
	usb_files = !strcmp(mode, "files");
	if (!strcmp(mode, "pc") || !strcmp(mode, "charger") || !strcmp(mode, "files"))
		put(RUN "/usb", "mode=%s\nstate=%s\n", mode, mode);
}

/* + and - held on the clock: files, or back to a computer's link (clock-usb button) */
static void usb_button(void)
{
	usb_set(usb_files ? "pc" : "files");
	put(RUN "/notice", "until=%ld\ntext=%s\n", (long)time(NULL) + 15,
	    usb_files ? "Envoi de fichiers. Branche le PC à l'horloge." : "Envoi de fichiers terminé.");
}

/* ---- the Wi-Fi, and the clock's own when it's lost (clock-agent's hotspot.go) ---------------------------- */

static void own_wifi(bool on, bool asked)
{
	if (!on) {
		unlink(RUN "/wifi-ap");
		return;
	}
	put(RUN "/wifi-ap", "ssid=SmartClock-7K2M\npass=48210357\nip=192.168.4.1\nmanual=%d\n", asked);
	if (!asked)
		put(RUN "/notice", "until=%ld\ntext=Wi-Fi perdu : touche ici pour le QR code qui reconnecte l'horloge.\n",
		    (long)time(NULL) + 86400);
}

static void wifi(bool on)
{
	put(RUN "/wifi", on ? "ssid=Maison\nip=192.168.1.50\n" : "ssid=\nip=\n");
	own_wifi(!on, false);
	if (on)
		put(RUN "/notice", "until=%ld\ntext=Wi-Fi : connectée à « Maison »\n", (long)time(NULL) + 15);
}

/* ---- what the face runs ------------------------------------------------------------------------------ */

int web_exec(const char *path, const char *arg0, ...)
{
	const char *a[8] = { arg0 }, *name = strrchr(path, '/');
	int n = 1;
	va_list ap;

	va_start(ap, arg0);
	while (n < N(a) - 1 && (a[n] = va_arg(ap, const char *)))
		n++;
	va_end(ap);
	name = name ? name + 1 : path;
	if (!strcmp(name, "clock-alarm"))
		clock_alarm(n, a);
	else if (!strcmp(name, "clock-volume") && n > 2 && !strcmp(a[1], "set"))
		volume_set(atoi(a[2]));
	else if (!strcmp(name, "clock-usb") && n > 1)
		usb_set(a[1]);
	else if (!strcmp(name, "bt-media") && n > 1)
		bt_media(a[1]);
	else if (!strcmp(name, "clock-agent") && n > 1 && !strcmp(a[1], "pair"))
		put(RUN "/agent-pair", n > 2 ? "state=idle\n" : "state=error\nmessage=Le simulateur ne s'associe pas.\n");
	else if (!strcmp(name, "clock-agent") && n > 1 && !strcmp(a[1], "update"))
		put(RUN "/agent-update", "state=none\n");
	else if (!strcmp(name, "clock-agent") && n > 2 && !strcmp(a[1], "hotspot"))
		own_wifi(!strcmp(a[2], "on"), true);
	return 0;
}

/* ---- the night sky ------------------------------------------------------------------------------------ */

/* "Ciel étoilé" on, as if it had been chosen in Réglages */
static void stars_on(void)
{
	char kept[1024] = "", line[128];
	FILE *f = fopen(VAR "/face", "r");

	while (f && fgets(line, sizeof(line), f))
		if (strncmp(line, "stars=", 6) && strlen(kept) + strlen(line) < sizeof(kept))
			strcat(kept, line);
	if (f)
		fclose(f);
	put(VAR "/face", "%sstars=1\n", kept);
}

static double place(const char *key, double other)
{
	char line[128];
	double v = other;
	FILE *f = fopen("/etc/clock/weather.conf", "r");

	while (f && fgets(line, sizeof(line), f))
		if (!strncmp(line, key, strlen(key)) && line[strlen(key)] == '=')
			v = atof(line + strlen(key) + 1);
	if (f)
		fclose(f);
	return v;
}

static int check(const char *l)
{
	int sum = 0;

	for (; *l; l++)
		sum += *l >= '0' && *l <= '9' ? *l - '0' : *l == '-';
	return sum % 10;
}

/* air-poll's file, with an orbit made up so that the station comes over the clock: it's rising now,
 * and at its highest in four minutes */
static void station_now(void)
{
	const double tilt = 51.64 * M_PI / 180, speed = 15.5 * 360 / 86400;	/* degrees a second */
	double lat = place("LATITUDE", 48.8566) * M_PI / 180, lon = place("LONGITUDE", 2.3522), now = (double)time(NULL);
	double s = sin(lat) / sin(tilt), along = asin(s > 1 ? 1 : s < -1 ? -1 : s);	/* from the equator */
	double node = astro_gmst(astro_jd(now + 240)) * 180 / M_PI + lon + 5 -
		      atan2(cos(tilt) * sin(along), cos(along)) * 180 / M_PI;
	time_t t = (time_t)now;
	struct tm tm;
	char a[80], b[80];

	gmtime_r(&t, &tm);
	snprintf(a, sizeof(a), "1 25544U 98067A   %02d%012.8f  .00000000  00000+0  00000+0 0  999", tm.tm_year % 100,
		 tm.tm_yday + 1 + (tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec) / 86400.0);
	snprintf(b, sizeof(b), "2 25544  51.6400 %8.4f 0005000   0.0000 %8.4f 15.50000000    1", fmod(node + 720, 360),
		 fmod(along * 180 / M_PI - 240 * speed + 720, 360));
	put(VAR "/iss.tle", "%s%d\n%s%d\n", a, check(a), b, check(b));
}

/* ---- the page's side --------------------------------------------------------------------------------- */

EXPORT("sim_api") int sim_api(void)
{
	return SIM_API;
}

EXPORT("sim_buf") char *sim_buf(void)
{
	return buf;
}

EXPORT("sim_pixels") uint32_t *sim_pixels(void)
{
	return web_px;
}

EXPORT("sim_start") int sim_start(void)
{
	static char name[] = "clockface";
	static char *argv[] = { name, NULL };
	static const char *const wake[] = { "1-Réveil calme", "2-Réveil brutal", "3-Oiseaux" };
	char ver[64] = "", path[160];
	FILE *f;

	if ((f = fopen("/etc/clock/version", "r"))) {
		if (fgets(ver, sizeof(ver), f))
			ver[strcspn(ver, "\n")] = 0;
		fclose(f);
	}
	put(RUN "/agent", "serial=SIMULATEUR\nversion=%s\npaired=1\nname=Simulateur\n", ver);
	put(RUN "/status", "bt=visible\nwifi=Maison\n");
	put(RUN "/wifi", "ssid=Maison\nip=192.168.1.50\n");
	for (int i = 0; i < N(wake); i++) {		/* names for the sound chooser */
		snprintf(path, sizeof(path), WAKE "/%s.wav", wake[i]);
		if ((f = fopen(path, "w")))
			fclose(f);
	}
	save_alarms();
	next_alarm();
	ring_put(IDLE, 0);
	volume_set(volume);
	usb_set("pc");
	scene_from = time(NULL);
	weather_write(scene_from);
	music_put();
	return clockface_main(1, argv);
}

/* The scripts' turn: twice a second, and the weather again when it's getting old or the time has
 * jumped (the page can set it) */
static void tick(void)
{
	static time_t last;
	static int last_min = -1;
	time_t now = time(NULL);
	bool jumped = last && (now < last || now > last + 90);

	if (jumped) {
		scene_from = now;
		if (music == M_PLAYING)
			song_go(0);
	}
	if (jumped || now - weather_at >= 300)
		weather_write(now);
	if (jumped || (int)(now / 60) != last_min) {
		last_min = (int)(now / 60);
		next_alarm();
	}
	alarm_tick(now, jumped);
	if (music == M_PLAYING && now - song_from >= songs[song].len)
		song_go(1);
	last = now;
}

EXPORT("sim_frame") int sim_frame(void)
{
	static uint32_t last;
	uint32_t now = ms();
	bool drawn;

	if (now - last >= 500) {
		last = now;
		tick();
	}
	lv_timer_handler();
	drawn = web_drawn;
	web_drawn = false;
	return drawn;
}

EXPORT("sim_touch") void sim_touch(int x, int y, int down)
{
	web_x = x < 0 ? 0 : x >= WEB_W ? WEB_W - 1 : x;
	web_y = y < 0 ? 0 : y >= WEB_H_ ? WEB_H_ - 1 : y;
	web_down = down;
	if (down)
		web_tapped = true;
}

/* The control centre's slider: a part of full light, never quite dark (one couldn't see to put it
 * back). On Auto, and during the dawn, full: a browser has no light sensor. */
EXPORT("sim_light") int sim_light(void)
{
	FILE *f;
	int p = 0;

	if (access(RUN "/dawn", F_OK) == 0 || !(f = fopen(VAR "/brightness", "r")))
		return 255;
	if (fscanf(f, "%d", &p) != 1)
		p = 100;
	fclose(f);
	return p < 1 || p > 100 ? 255 : 50 + 205 * p / 100;
}

/*
 * orders:
 *   weather KEY      one of scenes[]: partly, sunny, cloudy, rain-soon, rain, storm, snow, fog, windy
 *   music on|off     the phone starts playing, or stops
 *   ring             alarm 1 rings now
 *   dawn HH:MM       alarm 1 every day at HH:MM, with a dawn 30 minutes before
 *   untouched [S]    as if nobody had touched the screen for S seconds, or an hour (the night screen)
 *   timer SECONDS    the timer, started
 *   stars            the night screen with the sky, chosen, and as untouched (in its hours)
 *   station          the same, and the space station coming over
 *   buttons          + and - on the clock, held for 2 seconds
 *   wifi on|off      the Wi-Fi is found again, or lost (and the clock opens its own)
 *   remote           someone uses the clock from the dashboard: its sign
 *   mic on|off       someone listens to its microphones from there: its sign too
 */
EXPORT("sim_do") int sim_do(void)
{
	char what[32] = "", arg[64] = "";
	int h, m;

	buf[SIM_BUF - 1] = 0;
	sscanf(buf, "%31s %63[^\n]", what, arg);
	if (!strcmp(what, "weather")) {
		for (int i = 0; i < N(scenes); i++)
			if (!strcmp(scenes[i].key, arg)) {
				scene = &scenes[i];
				scene_from = time(NULL);
				weather_write(scene_from);
				return 1;
			}
		return 0;
	}
	if (!strcmp(what, "music")) {
		bt_media(!strcmp(arg, "on") ? "play" : "stop");
		return 1;
	}
	if (!strcmp(what, "ring")) {
		ring_put(RINGING, 1);
		return 1;
	}
	if (!strcmp(what, "dawn") && sscanf(arg, "%d:%d", &h, &m) == 2) {
		alarms[0].on = true;
		alarms[0].h = h;
		alarms[0].m = m;
		strcpy(alarms[0].days, "Every_day");
		dawn = 30;
		save_alarms();
		next_alarm();
		return 1;
	}
	if (!strcmp(what, "untouched")) {
		lv_display_get_default()->last_activity_time = lv_tick_get() - (atoi(arg) > 0 ? atoi(arg) : 3600) * 1000;
		return 1;
	}
	if (!strcmp(what, "stars") || !strcmp(what, "station")) {
		stars_on();
		if (!strcmp(what, "station"))
			station_now();
		lv_display_get_default()->last_activity_time = lv_tick_get() - 3600 * 1000;
		return 1;
	}
	if (!strcmp(what, "wifi")) {
		wifi(!strcmp(arg, "on"));
		return 1;
	}
	if (!strcmp(what, "buttons")) {
		usb_button();
		return 1;
	}
	if (!strcmp(what, "remote")) {
		web_afar = true;
		return 1;
	}
	if (!strcmp(what, "mic")) {
		web_mic = !strcmp(arg, "on");
		return 1;
	}
	if (!strcmp(what, "timer") && atoi(arg) > 0) {
		timer_end = time(NULL) + atoi(arg);
		timer_put(T_RUNNING);
		return 1;
	}
	return 0;
}
