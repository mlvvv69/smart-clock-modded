/*
 * clockface: the Smart Clock's screen, in a "Liquid Glass" style (docs/superpowers/specs/
 * 2026-12-13-liquid-glass-gen1-design.md), with LVGL on /dev/fb0.
 *
 * LVGL renders the 800x480 landscape screen; the flush callback rotates each area into the
 * 480x800 framebuffer (the panel is mounted sideways) and pans after the last area of a
 * frame, because the display only composes a new frame on a pan (docs/08-display.md).
 *
 * The clock: the time, large and thin, over a background that follows the time of day
 * (dawn, day, evening, night: gfx.c), the date in French, and a glass pill with the weather
 * (/run/clock/weather, from weather-poll or ha-poll: the condition on the first line, the
 * text on the second, e.g. "6°  Couvert"; hidden once older than 15 minutes) and the next
 * alarm. That's the first of twelve faces (faces.c), chosen in Réglages. When rain or snow is
 * near (/run/clock/today, from weather-poll), the pill says so: "Pluie dans 20 min".
 *
 * Six pages side by side: the alarms, the clock, the weather, the music, the timer and Réglages. A
 * swipe goes to the one beside, and a bar of six big buttons, at the bottom, to any of them; on the
 * clock it's away until the screen is touched. All of it is made for a finger on a 4 inch screen:
 * no text under 18 px, nothing to touch under 60 px or so ("the tabs", below). What moves does so as
 * on an iPhone, and stays light ("motion").
 *   - The weather (/run/clock/forecast) shows over a sky that lives with it (sky.c: sun, rain, snow,
 *     fog, lightning, stars; a touch stirs it).
 *   - The alarms (clock-alarm): an on/off switch each, and a tap on one to change its time, days and
 *     sound.
 *   - The timer and the nap (clock-alarm too).
 *   - Réglages, a tile a subject: the face and its colour, the background and the glass, the screen
 *     and the sound, the weather, the alarm's surroundings (dawn, summary, Répéter), the night screen, and
 *     Appareil (the Wi-Fi, pairing with the dashboard, updates: clock-agent, see dashboard/; and what
 *     the USB port does: clock-usb). A finger held on the clock opens the faces.
 * Swiping down, on any page, opens the control centre: the brightness (a slider, or Auto: autobright,
 * through /var/lib/clock/brightness) and the volume (clock-volume: one for the music and the alarms). A message
 * from the dashboard shows as a banner at the top (/run/clock/notice) until a tap. The dashboard can
 * also touch the screen (/run/clock/touch), unless Appareil says no, and listen to the microphones, if
 * it says yes; a sign shows meanwhile.
 *
 * While an alarm rings, Répéter / Arrêter and the volume's bar cover everything (the buttons change
 * the volume then, but only the screen snoozes or stops it); while snoozed, tapping the bell stops
 * it. How long Répéter waits is chosen in Réglages. With the dawn simulator on,
 * the screen rises like a sunrise before the alarm (update_dawn). Stopping an alarm opens the
 * morning's summary: the weather and what to take, sunrise and sunset, the moon, the next holiday.
 *
 * Music (/run/clock/media, written by bt-media for a phone playing over Bluetooth, or by
 * ha-media): the cover with its colours blurred over the whole screen, a source pill and a
 * progress bar in its tint, the title, the artist, and previous / play-pause / next.
 * Tapping the cover goes back to the clock, where a pill shows the track (or, with nothing
 * playing, how to connect a phone); tapping the pill comes back. The page also goes away 30
 * seconds after playback stops.
 *
 * When /run/clock/volume changes (clock-volume), a glass capsule shows it for 2 seconds.
 *
 * Settings in /etc/clock/clockface.conf (what's chosen in Réglages goes over them, and is kept in
 * /var/lib/clock/face, which updates leave alone; the dashboard's Cadran page writes there too, and
 * reads what's in use in /run/clock/look):
 *   TIME_FORMAT=24          12 or 24 hour time
 *   ICON_STYLE=line         the weather icons: "line" (white line icons, as in the design)
 *                           or "ha" (Home Assistant's colour icons, ha-icons/)
 *   BACKGROUND=wallpaper    the background: the picture in WALLPAPER ("wallpaper"; when
 *                           there's none, as "auto"), by the time of day ("auto"), or
 *                           always "dawn", "day", "evening" or "night"
 *   WALLPAPER_NIGHT=/etc/clock/wallpaper-night.ppm
 *                           the picture at night: when the room is dark (autobright's
 *                           reading in /run/clock/light at NIGHT_DARK=5 or under), or
 *                           after NIGHT_IDLE_MIN=10 minutes without a touch; empty for none
 *   NIGHT_SCREEN=22:00-07:00
 *                           the night screen: black, with only the time, between those
 *                           hours (off: never); /run/clock/nightscreen tells autobright to
 *                           keep the backlight very low (its NIGHT_CURVE). A touch brings
 *                           the normal screen back for NIGHT_SCREEN_TOUCH_S=90 seconds;
 *                           the dawn simulator and a ringing alarm always come first, and
 *                           after an alarm has rung it waits for the next night. Instead
 *                           of the black, Réglages offers the sky over the clock (stars.c),
 *                           for the place in weather.conf (LATITUDE, LONGITUDE)
 *   WALLPAPER=/etc/clock/wallpaper.ppm
 *                           that picture: PPM (P6) or baseline JPEG, any size, centre-cropped
 *                           to the screen's shape
 *   MEDIA_CTL=/usr/local/bin/bt-media
 *                           what the media buttons run, with play_pause, next or previous
 *   GLASS=liquid            the glass: "liquid" (clear, its rim bending what's behind and
 *                           catching the light, glass.c) or "frosted" (blurred and whitened)
 *
 *   clockface [-f font-dir]     (default /usr/share/fonts/clock)
 *
 * Built with SIM=1, it draws one view into a PPM file instead of running, to check the look
 * on a PC: see tools/clocksim.sh. Built with WEB=1, it runs in a browser: the dashboard's
 * simulator (web/web.c).
 */
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#ifndef WEB
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <linux/input.h>
#endif

#include "lvgl.h"
#include "gfx.h"
#include "icons.h"
#include "glass.h"
#include "sky.h"
#include "stars.h"
#include "ui.h"
#include "faces.h"

#define SCREEN_W	GFX_W
#define SCREEN_H	GFX_H
#define DRAW_LINES	SCREEN_H	/* whole frames: a blur needs what's around it */

#define WEATHER_MAX_AGE	(15 * 60)
#define FORECAST_DAYS	5
#define SLIDE_MS	380	/* a page, the tabs' bar and the control centre sliding in */
#define EDGE		20	/* what the pages leave at the left and at the right */
#define PAGE_Y		16	/* a page's own part: from there to there, the tabs' bar under it */
#define PAGE_END	384
#define PAGE_W		(SCREEN_W - 2 * EDGE)
#define PAGE_H		(PAGE_END - PAGE_Y)
#define VOLUME_CTL	"/usr/local/bin/clock-volume"
#define BACKLIGHT	"/sys/class/leds/lcd-backlight/brightness"

#define TOUCH_DEV	"/dev/input/event1"
#define MEDIA_LINGER_S	30
#define ALARM_CTL	"/usr/local/bin/clock-alarm"
#define USB_CTL		"/usr/local/bin/clock-usb"
#define VOLUME_MAX	100
#define VOLUME_SHOW_MS	2000
#define N_ALARMS	3
#define LISTEN_IDLE_MS	180000		/* the sound chooser, while a radio may be playing */
#define GREEN		0x34c759	/* a switch that's on */
#define ORANGE		0xff9f0a	/* the ringing alarm's Arrêter */
#define SEV_GREEN	0x30d158	/* severities: vigilance, air, UV, pollens */
#define SEV_YELLOW	0xffd60a
#define SEV_ORANGE	0xff9f0a
#define SEV_RED		0xff453a
#define AIR_MAX_AGE	(3 * 3600)	/* air-poll's files older than that: not shown */
#define NO_TINT		0xe6e8ff	/* the music view's tint without a cover */
#define THUMB		42		/* the cover in the pill on the clock */

static char weather_file[256], forecast_file[256], media_file[256], alarm_file[256],
	    alarm_next_file[256], volume_file[256], alarms_file[256], conf_file[256],
	    brightness_file[256], status_file[256], dawn_file[256], wake_dir[256],
	    air_file[256], vigilance_file[256], timer_file[256], nap_file[256],
	    usb_file[256];
static char font_dir[256] = "/usr/share/fonts/clock";
static char media_ctl[300] = "/usr/local/bin/bt-media";

static bool time_12h;
static enum { STYLE_LINE, STYLE_HA } icon_style = STYLE_LINE;
static int fixed_moment = -1;		/* BACKGROUND=..., one of backs[]; -1: by the time of day */
static bool bg_wallpaper = true;	/* BACKGROUND=wallpaper */
static char wallpaper_file[300];
static uint8_t *wallpaper;		/* the picture, 800 x 480 RGB, when it's the background */
static char night_file[300];
static uint8_t *wallpaper_night;	/* the night's picture (WALLPAPER_NIGHT), when there's one */
static bool night;			/* showing it: the room is dark, or nobody touched the screen */
static int night_dark = 5;		/* NIGHT_DARK: light readings this low or under are dark */
static int night_idle_min = 10;		/* NIGHT_IDLE_MIN: minutes without a touch */
static int ns_from = 22 * 60, ns_to = 7 * 60;	/* NIGHT_SCREEN, minutes of the day;
						   equal: no night screen */
static int ns_touch_s = 90;		/* NIGHT_SCREEN_TOUCH_S */
static char nightscreen_file[300];	/* /run/clock/nightscreen: on, for autobright */
static bool night_held_off;		/* brightness raised by hand: the day picture, dark room or
					 * not, until the room lights up or nobody touches it */
static time_t sim_now;			/* the simulator's clock; 0 on the clock */

/* What's chosen on the clock, in Réglages: kept in /var/lib/clock/face, as an update replaces
 * /etc/clock/clockface.conf (see save_choices) */
static char choices_file[256], look_file[256], today_file[256], touch_file[256];
static char place_file[256], orbit_file[256];	/* for the night sky: weather.conf, and air-poll's iss.tle */
static enum face_id face_id = FACE_LIQUID;
static uint32_t face_colour;		/* 0: the face's own */
static bool show_sky = true, show_rain = true, show_summary = true;
static bool show_stars;			/* the night screen: the sky above, instead of black */
static bool afar_ok = true;		/* the clock may be used from the dashboard */
static bool mic_ok;			/* and its microphones listened to: only if someone said so */
static const uint8_t star_lights[] = { 1, 2, 5 };	/* times NIGHT_CURVE's light, for it: */
static const char *const star_light_keys[] = { "low", "medium", "high" };
#define N_LIGHTS	3
static int star_light = 1;		/* one of those */
static struct face_data face_data = { .sunrise = -1, .sunset = -1 };	/* what the faces show */

static const lv_font_t *f_time, *f_time_m, *f_title, *f_date, *f_body, *f_body_b, *f_pill, *f_pill_b,
		       *f_small;

static uint32_t tick_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static time_t now_s(void)
{
#ifdef SIM
	static uint32_t from;

	if (getenv("SIM_LIVE")) {	/* it runs, instead of standing still */
		if (!from)
			from = tick_ms();
		return sim_now + (tick_ms() - from) / 1000;
	}
#endif
	return sim_now ? sim_now : time(NULL);
}

/* ---- the display -------------------------------------------------------------------------- */

#ifdef SIM
static uint32_t sim_fb[SCREEN_W * SCREEN_H];
static uint32_t *sim_panel;		/* SIM_FB: a file laid out as the clock's /dev/fb0 */
static unsigned long sim_flushed;	/* pixels sent to the screen, for SIM_IDLE_MS */
static int sim_slow;			/* SIM_SLOW_MS: a whole screen takes that long to show */

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
	const uint32_t *src = (const uint32_t *)px_map;
	int32_t w = lv_area_get_width(area), x, y;

	sim_flushed += (unsigned long)w * lv_area_get_height(area);
	if (sim_slow)
		usleep(1000L * sim_slow * w * lv_area_get_height(area) / (SCREEN_W * SCREEN_H));

	for (y = area->y1; y <= area->y2; y++)
		for (x = area->x1; x <= area->x2; x++)
			sim_fb[y * SCREEN_W + x] = src[(y - area->y1) * w + (x - area->x1)];
	for (y = area->y1; sim_panel && y <= area->y2; y++)
		for (x = area->x1; x <= area->x2; x++) {
			uint32_t s = sim_fb[y * SCREEN_W + x];

			sim_panel[x * SCREEN_H + SCREEN_H - 1 - y] = 0xff000000 | (s & 0xff00) | ((s >> 16) & 0xff) |
								     ((s & 0xff) << 16);
		}
	lv_display_flush_ready(disp);
}
#elif defined(WEB)
static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
	const uint32_t *src = (const uint32_t *)px_map;
	int32_t x, y;

	for (y = area->y1; y <= area->y2; y++)
		for (x = area->x1; x <= area->x2; x++, src++)
			web_px[y * SCREEN_W + x] = 0xff000000 | (*src & 0xff00) | ((*src >> 16) & 0xff) |
						   ((*src & 0xff) << 16);
	web_drawn = true;
	lv_display_flush_ready(disp);
}
#else
static int fb_fd;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static unsigned char *fb;

/*
 * Screen (sx, sy) is framebuffer (479 - sy, sx): screen columns are framebuffer rows.
 * LVGL's XRGB8888 is bytes B, G, R, X; the framebuffer wants R, G, B, X.
 */
static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
	const uint32_t *src = (const uint32_t *)px_map;
	int32_t w = lv_area_get_width(area);
	int32_t sx, sy;

	for (sx = area->x1; sx <= area->x2; sx++) {
		uint32_t *row = (uint32_t *)(fb + (size_t)sx * fix.line_length);

		/* walk up the screen so the framebuffer writes are sequential */
		for (sy = area->y2; sy >= area->y1; sy--) {
			uint32_t s = src[(sy - area->y1) * w + (sx - area->x1)];

			row[var.xres - 1 - sy] = 0xff000000 | (s & 0x0000ff00) |
						 ((s >> 16) & 0xff) | ((s & 0xff) << 16);
		}
	}
	if (lv_display_flush_is_last(disp)) {
		var.yoffset = 0;
		ioctl(fb_fd, FBIOPAN_DISPLAY, &var);
	}
	lv_display_flush_ready(disp);
}
#endif

static void *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	void *data = NULL;
	long n;

	if (!f)
		return NULL;
	if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
		data = malloc(n);
		if (data && fread(data, 1, n, f) != (size_t)n) {
			free(data);
			data = NULL;
		}
		*len = n;
	}
	fclose(f);
	return data;
}

/* ---- building blocks ---------------------------------------------------------------------- */

static void spill_cb(lv_event_t *e)
{
	lv_event_set_ext_draw_size(e, 48);	/* a glass shadow: 30 px blur, 10 px down */
}

/* A bare container: no theme style, no scrolling, taps go through to what's under it, and
 * its children's shadows aren't cut at its edges (LVGL only redraws a container's children
 * within the container's own area and its "ext draw size") */
lv_obj_t *box(lv_obj_t *parent)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, false);
	lv_obj_set_overflow_visible(o, true);
	lv_obj_add_event_cb(o, spill_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
	lv_obj_refresh_ext_draw_size(o);
	lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	return o;
}

void row_layout(lv_obj_t *o, lv_flex_align_t main, int32_t gap)
{
	lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(o, main, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(o, gap, 0);
}

lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_opa_t opa)
{
	lv_obj_t *l = lv_label_create(parent);

	lv_label_set_text(l, "");
	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, lv_color_white(), 0);
	lv_obj_set_style_text_opa(l, opa, 0);
	return l;
}

/* one line, cut with "..." past its width */
void one_line(lv_obj_t *l)
{
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
}

lv_obj_t *icon(lv_obj_t *parent, enum icon_id id, int px, lv_opa_t opa)
{
	lv_obj_t *i = lv_image_create(parent);

	lv_image_set_src(i, icon_get(id, px));
	lv_obj_set_style_image_opa(i, opa, 0);
	return i;
}

/* an icon in a colour (0: white again) */
void ic_tint(lv_obj_t *img, uint32_t c)
{
	lv_obj_set_style_image_recolor(img, lv_color_hex(c), 0);
	lv_obj_set_style_image_recolor_opa(img, c ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

/* the y of a label's box for its (first) baseline at y */
int32_t top_at(const lv_font_t *f, int32_t baseline)
{
	return baseline - (f->line_height - f->base_line);
}

void set_text_if(lv_obj_t *label, const char *t)
{
	if (strcmp(lv_label_get_text(label), t))
		lv_label_set_text(label, t);
}

void set_icon_if(lv_obj_t *img, const void *src)
{
	if (lv_image_get_src(img) != src)
		lv_image_set_src(img, src);
}

/* "-3" -> "−3" (a real minus sign), and a degree sign */
static void fmt_deg(char *out, size_t len, const char *n)
{
	snprintf(out, len, "%s%.5s°", *n == '-' ? "−" : "", *n == '-' ? n + 1 : n);
}

/* ---- fonts ---------------------------------------------------------------------------------- */

static lv_font_t *font(const char *file, int size)
{
	static struct {
		char path[300];
		void *data;
		size_t len;
	} files[4];
	char path[300];
	int i;

	snprintf(path, sizeof(path), "%s/%s", font_dir, file);
	for (i = 0; i < 4 && files[i].data; i++)
		if (!strcmp(files[i].path, path))
			return lv_tiny_ttf_create_data(files[i].data, files[i].len, size);
	if (i == 4)
		return NULL;
	if (!(files[i].data = read_file(path, &files[i].len))) {
		/* Alpine's font-inter: one variable font, drawn at its default weight */
		snprintf(path, sizeof(path), "/usr/share/fonts/inter/InterVariable.ttf");
		if (!(files[i].data = read_file(path, &files[i].len))) {
			perror(path);
			exit(1);
		}
		fprintf(stderr, "clockface: no %s/%s, using %s\n", font_dir, file, path);
	}
	snprintf(files[i].path, sizeof(files[i].path), "%s/%s", font_dir, file);
	return lv_tiny_ttf_create_data(files[i].data, files[i].len, size);
}

/* one font per weight and size, shared by the views and the faces */
const lv_font_t *ui_font(enum weight w, int px)
{
	static const char *const file[] = { "InterDisplay-ExtraLight.otf", "Inter-Regular.otf",
					    "Inter-SemiBold.otf" };
	static struct {
		enum weight w;
		int px;
		lv_font_t *f;
	} made[48];
	int i;

	for (i = 0; i < 48 && made[i].f; i++)
		if (made[i].w == w && made[i].px == px)
			return made[i].f;
	if (i == 48)
		return made[0].f;
	made[i].w = w;
	made[i].px = px;
	made[i].f = font(file[w], px);
	return made[i].f;
}

/* ---- glass ---------------------------------------------------------------------------------- */

static lv_style_t st_glass, st_glass_dark, st_glass_pressed;
static bool glass_liquid = true;	/* GLASS=liquid: clear, its rim bending the light (glass.c) */

/* Liquid: only a soft shadow, as glass.c makes the glass itself. Frosted: white 24% at the top to
 * 10% at the bottom, a 1 px rim, a soft shadow. By day, on the bright blue, the lower part is a
 * dark blue instead so white text still reads. */
static void glass_styles(enum moment m)
{
	static bool init;
	static int made = -1;			/* for that glass_liquid */

	if (!init) {
		lv_style_init(&st_glass);
		lv_style_init(&st_glass_dark);
		lv_style_init(&st_glass_pressed);
		for (int i = 0; i < 2; i++) {
			lv_style_t *s = i ? &st_glass_dark : &st_glass;

			lv_style_set_bg_color(s, lv_color_white());
			lv_style_set_bg_grad_dir(s, LV_GRAD_DIR_VER);
			lv_style_set_border_color(s, lv_color_white());
			lv_style_set_border_width(s, 1);
			lv_style_set_shadow_color(s, lv_color_black());
			lv_style_set_shadow_width(s, 30);
			lv_style_set_shadow_offset_y(s, 10);
			lv_style_set_border_post(s, true);	/* the rim stays sharp: see below */
		}
		lv_style_set_bg_main_opa(&st_glass_dark, 61);
		lv_style_set_bg_grad_color(&st_glass_dark, lv_color_white());
		lv_style_set_bg_grad_opa(&st_glass_dark, 26);
		lv_style_set_shadow_opa(&st_glass_dark, 56);
		lv_style_set_bg_main_opa(&st_glass_pressed, 120);
		lv_style_set_bg_grad_opa(&st_glass_pressed, 90);
		init = true;
	}
	if (made != glass_liquid) {
		made = glass_liquid;
		lv_style_set_bg_opa(&st_glass, glass_liquid ? LV_OPA_TRANSP : LV_OPA_COVER);
		lv_style_set_bg_opa(&st_glass_dark, glass_liquid ? LV_OPA_TRANSP : LV_OPA_COVER);
		/* Frosted: LVGL blurs the glass once its translucent background is drawn, so what's
		 * behind shows blurred (its backdrop blur would ignore the rounded corners). Not for
		 * the music controls: that background is blurred already. */
		lv_style_set_blur_radius(&st_glass, glass_liquid ? 0 : 96);
		lv_style_set_border_opa(&st_glass_dark, glass_liquid ? 0 : 71);
		lens_enable(glass_liquid);
		lv_obj_report_style_change(&st_glass_dark);
	}
	lv_style_set_bg_main_opa(&st_glass, backs[m].shade ? 56 : 64);
	lv_style_set_bg_grad_color(&st_glass, backs[m].shade ? lv_color_hex(backs[m].shade) : lv_color_white());
	lv_style_set_bg_grad_opa(&st_glass, backs[m].shade ? 46 : 28);
	lv_style_set_border_opa(&st_glass, glass_liquid ? 0 : 77);
	lv_style_set_shadow_opa(&st_glass, 51);
	lv_obj_report_style_change(&st_glass);
}

/* its shadows: a sixth of what a picture of a page costs */
static void glass_shadows(bool on)
{
	lv_style_set_shadow_opa(&st_glass, on ? 51 : 0);
	lv_style_set_shadow_opa(&st_glass_dark, on ? 56 : 0);
}

void glass(lv_obj_t *o, int32_t radius, bool dark)
{
	lv_obj_add_style(o, dark ? &st_glass_dark : &st_glass, 0);
	lv_obj_add_style(o, &st_glass_pressed, LV_STATE_PRESSED);
	lens_attach(o);
	lv_obj_set_style_radius(o, radius, 0);
}

/* a glass button filled with its background colour, or glass again */
static void glass_fill(lv_obj_t *o, bool on)
{
	if (on)
		lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	else
		lv_obj_remove_local_style_prop(o, LV_STYLE_BG_OPA, 0);
}

/* The light on the glass goes round with the time, as the sun: from the left in the morning,
 * from above in the middle of the day, from the right in the evening; the moon does the same,
 * softer. In steps of a quarter of an hour, as each one redraws the screen. */
static void glass_light(const struct tm *tm)
{
	float h = tm->tm_hour + tm->tm_min / 15 / 4.0f;
	bool day = h >= 6 && h < 21;
	float way = day ? (h - 6) / 15 : (h < 6 ? h + 3 : h - 21) / 9;	/* 0 rising, 1 setting */

	if (lens_light((way - 0.5f) * 2.2f, day ? 1 : 0.8f) && glass_liquid)
		lv_obj_invalidate(lv_screen_active());
}

/* a round button: a translucent white disc (or nothing) with an icon */
static lv_obj_t *round_button(lv_obj_t *parent, int32_t size, lv_opa_t bg, enum icon_id id, int px,
			      lv_event_cb_t cb, void *data, lv_obj_t **icon_out)
{
	lv_obj_t *b = box(parent), *i;

	lv_obj_set_size(b, size, size);
	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(b, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(b, bg, 0);
	lv_obj_set_style_bg_opa(b, bg + 50, LV_STATE_PRESSED);
	lv_obj_set_clickable(b, true);
	lv_obj_set_ext_click_area(b, 12);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, data);
	i = icon(b, id, px, LV_OPA_COVER);
	lv_obj_center(i);
	if (icon_out)
		*icon_out = i;
	return b;
}

/* a pill button with a label: glass, or "solid" in a colour */
static lv_obj_t *pill_button(lv_obj_t *parent, const char *t, int32_t w, int32_t h,
			     const lv_font_t *font, lv_event_cb_t cb, void *data)
{
	lv_obj_t *b = box(parent), *l;

	lv_obj_set_size(b, w, h);
	glass(b, h / 2, false);
	lv_obj_set_clickable(b, true);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, data);
	l = text(b, font, LV_OPA_COVER);
	lv_label_set_text(l, t);
	lv_obj_center(l);
	return b;
}

static void solid(lv_obj_t *b, uint32_t bg, uint32_t fg)
{
	lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
	lv_obj_set_style_bg_main_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad_color(b, lv_color_hex(bg), 0);
	lv_obj_set_style_bg_main_opa(b, 210, LV_STATE_PRESSED);
	lv_obj_set_style_bg_grad_opa(b, 210, LV_STATE_PRESSED);
	lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_hex(fg), 0);
	lv_obj_set_style_blur_radius(b, 0, 0);	/* nothing shows through */
	glass_fill(b, true);
}

/* The six pages, side by side in this order: the tabs of the bar at the bottom. What opens from one
 * of them (an alarm's editor, a section of the settings) covers the whole screen, bar included. */
enum tab { TAB_ALARMS, TAB_CLOCK, TAB_WEATHER, TAB_MUSIC, TAB_TIMER, TAB_SETTINGS, N_TABS };
static lv_obj_t *page[N_TABS];
static enum tab tab = TAB_CLOCK, tab_was = TAB_CLOCK;	/* the second: sliding away, else the same */
static void go_to(enum tab t, bool slide);
static void choose_tab(enum tab t);

/* the views (made further down) */
static lv_obj_t *al_list, *al_edit, *al_snd, *tm_panel, *st, *st_sub, *sum, *alarm_panel, *dawn_panel, *ns_panel;

/* ---- motion ---------------------------------------------------------------------------------
 * As on an iPhone: what comes from beside slides in and settles, what opens from something comes over
 * it from the right and goes back there. It has to stay light, for this processor: things only move,
 * drawn as they are; nothing is blurred, shrunk or faded as a whole. They follow the time, not the
 * pictures: with too much to draw there are fewer of them, never a slower motion; and when there are
 * really too few (lag), the shadows and the finery go first, then the motion itself. */
#define PUSH_MS		360
#define LAG_LIGHT_MS	62		/* a picture that takes that long: no finery */
#define LAG_NONE_MS	115		/* and that long: things are there at once */
static int lag;				/* 0, 1 (plain motion) or 2 (none) */
static uint32_t lag_since, lag_from;
static int lag_n;
static lv_obj_t *sky_on;		/* the picture of the weather playing, or NULL */

/* quick to leave, long to settle */
static int32_t path_ios(const lv_anim_t *a)
{
	int32_t t = lv_map(a->act_time, 0, a->duration, 0, LV_BEZIER_VAL_MAX);

	return a->start_value + (a->end_value - a->start_value) * lv_cubic_bezier(t, 328, 737, 0, 1024) / 1024;
}

/* a little past, and back */
static int32_t path_spring(const lv_anim_t *a)
{
	int32_t t = lv_map(a->act_time, 0, a->duration, 0, LV_BEZIER_VAL_MAX);

	return a->start_value + (a->end_value - a->start_value) * lv_cubic_bezier(t, 348, 1500, 560, 1024) / 1024;
}

static void motion(void *var, lv_anim_exec_xcb_t cb, int32_t from, int32_t to, int ms, int delay,
		   lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
	lv_anim_t a;

	lv_anim_delete(var, cb);
	lv_anim_init(&a);
	lv_anim_set_var(&a, var);
	lv_anim_set_exec_cb(&a, cb);
	lv_anim_set_values(&a, from, to);
	lv_anim_set_duration(&a, ms);
	lv_anim_set_delay(&a, delay);
	lv_anim_set_path_cb(&a, path);
	if (done)
		lv_anim_set_completed_cb(&a, done);
	lv_anim_start(&a);
}

/* before a motion of the whole screen, at each of its pictures, and after it */
static void lag_start(void)
{
	lens_moving(true);		/* the glass' rim: its colours part less finely */
	if (lag)
		glass_shadows(false);
	lag_n = -1;
	if (lag == 2 && tick_ms() - lag_since > 600000)	/* something else kept it busy, maybe */
		lag = 1;
}

static void lag_step(void)
{
	if (++lag_n == 0)
		lag_from = tick_ms();
}

static void lag_stop(void)
{
	lens_moving(sky_on != NULL);
	if (lag) {
		glass_shadows(true);
		lv_obj_invalidate(lv_screen_active());
	}
}

/* it went to its end: how did it go? */
static void lag_end(void)
{
	static int slow;
	int ms;

	lag_stop();
	if (lag_n < 1)
		return;
	ms = (tick_ms() - lag_from) / lag_n;
	if (ms < LAG_LIGHT_MS) {
		slow = 0;
		if (lag && ms < 40)
			lag--;
	} else if (++slow >= 2) {	/* twice in a row */
		slow = 0;
		if (lag < (ms >= LAG_NONE_MS ? 2 : 1)) {
			lag++;
			lag_since = tick_ms();
			fprintf(stderr, "clockface: %d ms a picture, lighter motion (%d)\n", ms, lag);
		}
	}
}

/* a part of a control, to its new place */
static void glide_cb(void *var, int32_t x)
{
	lv_obj_set_x(var, x);
}

static void glide_x(lv_obj_t *o, int32_t to, bool slide)
{
	int32_t from = lv_obj_get_style_x(o, LV_PART_MAIN);

	lv_anim_delete(o, glide_cb);
	if (slide && lag < 2 && from != to)
		motion(o, glide_cb, from, to, 300, 0, path_ios, NULL);
	else
		lv_obj_set_x(o, to);
}

/* an icon that has just been chosen: it springs */
static void pop_scale(void *var, int32_t s)
{
	lv_image_set_scale(var, s);
}

static void icon_pop(lv_obj_t *ic)
{
	if (lag < 2)
		motion(ic, pop_scale, 176, 256, 420, 0, path_spring, NULL);
}

/* What's in a view comes up one after the other */
static void rise_y(void *var, int32_t y)
{
	lv_obj_set_style_translate_y(var, y, 0);
}

static void rise(lv_obj_t *const *o, int n)
{
	for (int i = 0; i < n; i++)
		if (lag)
			rise_y(o[i], 0);
		else
			motion(o[i], rise_y, 70 + 30 * i, 0, 420 + 60 * i, 0, path_ios, NULL);
}

/* A view opened from another (an alarm, its days, a section of the settings) comes over it from the
 * right, the other giving way a little; and goes back there. */
static lv_obj_t *mover, *under;
static bool leaving;
static lv_obj_t *beneath(lv_obj_t *v);
static void pushed(bool in);
static bool sliding(void);

static void push_x(void *var, int32_t x)
{
	(void)var;
	lag_step();
	lv_obj_set_x(mover, x);
	if (under)
		lv_obj_set_x(under, lag ? 0 : (x - SCREEN_W) / 4);
}

static void push_done(lv_anim_t *a)
{
	lv_obj_t *v = mover;

	if (!v)
		return;
	if (a)
		lag_end();
	lv_obj_set_x(v, 0);
	if (under)
		lv_obj_set_x(under, 0);
	if (leaving)
		lv_obj_set_hidden(v, true);
	mover = NULL;
	pushed(!leaving);
}

/* what's still moving is there */
static void settle(void)
{
	if (!mover)
		return;
	lag_stop();
	lv_anim_delete(&mover, push_x);
	push_done(NULL);
	lv_obj_update_layout(lv_screen_active());	/* now, for the touch about to look for its place */
}

static void push_to(lv_obj_t *v, int32_t from, int32_t to)
{
	mover = v;
	leaving = to != 0;
	under = beneath(v);
	lv_obj_set_hidden(v, false);
	if (lag > 1) {
		push_done(NULL);
		return;
	}
	lag_start();
	motion(&mover, push_x, from, to, PUSH_MS, 0, path_ios, push_done);
}

static void push(lv_obj_t *v)
{
	settle();
	if (lv_obj_is_hidden(v))
		push_to(v, SCREEN_W, 0);
}

static void pop(lv_obj_t *v)
{
	settle();
	if (!lv_obj_is_hidden(v))
		push_to(v, 0, SCREEN_W);
}

static void pop_now(lv_obj_t *v)
{
	settle();
	lv_obj_set_hidden(v, true);
}

/* A finger comes down while a view is on its way: it's there, or gone, so that the touch is for what
 * will be under the finger, never for what's leaving. For the touch screen's reader, and the one
 * from afar: was is whether that finger was down. */
static lv_indev_state_t touched(bool *was, bool down)
{
	if (down && !*was)
		settle();
	*was = down;
	return down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static bool moving_views(void)
{
	return mover || sliding();
}

/* ---- backgrounds ------------------------------------------------------------------------- */

static uint32_t *home_px[2], *music_px[2];
static lv_image_dsc_t home_dsc[2], music_dsc[2];
static int home_cur, music_cur, cur_moment = -1;
static lv_obj_t *home_users[24];		/* objects drawing the home background */
static int n_home_users;
static lv_obj_t *np_panel;
static bool have_cover;
static uint8_t *cover_rgb;
static uint32_t tint = NO_TINT;

static void dsc_init(lv_image_dsc_t *d, const uint32_t *px)
{
	d->header.magic = LV_IMAGE_HEADER_MAGIC;
	d->header.cf = LV_COLOR_FORMAT_XRGB8888;
	d->header.w = SCREEN_W;
	d->header.h = SCREEN_H;
	d->header.stride = SCREEN_W * 4;
	d->data = (const uint8_t *)px;
	d->data_size = SCREEN_W * SCREEN_H * 4;
}

/* a page: see-through, over the background, which stays put while the pages slide. Swipes, and taps
 * beside what it holds, go through to the screen (on_swipe, on_tap). */
static lv_obj_t *new_page(lv_obj_t *parent)
{
	lv_obj_t *p = box(parent);

	lv_obj_set_size(p, SCREEN_W, SCREEN_H);
	lv_obj_set_hidden(p, true);
	return p;
}

/* full screen and opaque, drawing the time of day's background */
static lv_obj_t *panel(lv_obj_t *parent)
{
	lv_obj_t *p = box(parent);

	lv_obj_set_size(p, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(p, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
	if (cur_moment >= 0)
		lv_obj_set_style_bg_image_src(p, &home_dsc[home_cur], 0);
	if (n_home_users < (int)(sizeof(home_users) / sizeof(home_users[0])))
		home_users[n_home_users++] = p;
	else
		fprintf(stderr, "clockface: too many panels for home_users\n");
	lv_obj_set_clickable(p, true);	/* nothing underneath gets the taps */
	lv_obj_set_gesture_bubble(p, false);	/* nor the swipes */
	lv_obj_set_hidden(p, true);
	return p;
}

static void render_music_bg(void)
{
	if (!np_panel)
		return;
	music_cur = !music_cur;
	gfx_music_bg(music_px[music_cur], have_cover ? cover_rgb : NULL, tint, home_px[home_cur]);
	lv_obj_set_style_bg_image_src(np_panel, &music_dsc[music_cur], 0);
}

static enum moment moment_at(int hour)
{
	if (fixed_moment >= 0)
		return fixed_moment;
	if (hour >= 6 && hour < 9)
		return MOMENT_AUBE;
	if (hour >= 9 && hour < 17)
		return MOMENT_JOUR;
	if (hour >= 17 && hour < 21)
		return MOMENT_SOIR;
	return MOMENT_NUIT;
}

static void ink(lv_obj_t *row, lv_opa_t opa)
{
	uint32_t i;

	for (i = 0; i < lv_obj_get_child_count(row); i++)
		lv_obj_set_style_text_opa(lv_obj_get_child(row, i), opa, 0);
}

static lv_obj_t *alarm_time;

/* A new background fades in over the old one (FADE_MS) on bg_fade, which sits under everything
 * else; then it becomes the background everywhere. */
#define FADE_MS		3000
static lv_obj_t *bg_fade;

static void use_background(int cur)
{
	int i;

	home_cur = cur;
	for (i = 0; i < n_home_users; i++)
		lv_obj_set_style_bg_image_src(home_users[i], &home_dsc[home_cur], 0);
	if (!have_cover)
		render_music_bg();
	lens_forget();
}

static void fade_opa(void *var, int32_t opa)
{
	(void)var;
	lv_obj_set_style_bg_image_opa(bg_fade, (lv_opa_t)opa, 0);
}

static void fade_done(lv_anim_t *a)
{
	(void)a;
	use_background(!home_cur);
	lv_obj_set_hidden(bg_fade, true);
}

static bool is_dim(void)
{
	return cur_moment == MOMENT_NUIT || night;
}

static void update_face(lv_timer_t *t);

/* The background (a picture is drawn once, the time of day's every time it changes), the
 * glass, and softer text at night; redraw for a new picture, which fades in */
static void paint_background(bool redraw)
{
	static bool drawn;
	enum moment m = cur_moment;
	const uint8_t *pic = night && wallpaper_night ? wallpaper_night : bg_wallpaper ? wallpaper : NULL;
	bool dim = is_dim();

	if (redraw || !pic || !drawn) {
		int next;

		if (bg_fade && !lv_obj_is_hidden(bg_fade)) {	/* still fading: finish that one */
			lv_anim_delete(bg_fade, fade_opa);
			fade_done(NULL);
		}
		next = !home_cur;
		if (pic)
			gfx_wallpaper(home_px[next], pic);
		else
			gfx_home_bg(home_px[next], SCREEN_W, SCREEN_H, m);
		if (drawn && bg_fade && !(st_sub && !lv_obj_is_hidden(st_sub))) {
			lv_anim_t a;

			lv_obj_set_style_bg_image_src(bg_fade, &home_dsc[next], 0);
			fade_opa(NULL, LV_OPA_TRANSP);
			lv_obj_set_hidden(bg_fade, false);
			lv_anim_init(&a);
			lv_anim_set_var(&a, bg_fade);
			lv_anim_set_exec_cb(&a, fade_opa);
			lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
			lv_anim_set_duration(&a, FADE_MS);
			lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
			lv_anim_set_completed_cb(&a, fade_done);
			lv_anim_start(&a);
		} else {
			use_background(next);
		}
		drawn = true;
	}
	glass_styles(pic ? MOMENT_NUIT : m);	/* the bright ones have a darker glass */
	ink(alarm_time, dim ? 209 : 247);
	update_face(NULL);
}

static void set_moment(enum moment m)
{
	if ((int)m == cur_moment)
		return;
	cur_moment = m;
	paint_background(false);
}

/* Night: the room is dark (autobright's reading in light_file, with some hysteresis so a
 * flicker of light doesn't swap pictures), or the screen hasn't been touched for a while.
 * A touch in a lit room brings the day's picture back. */
static char light_file[256];
static void brightness_auto(int min_age_s);

static void update_night(lv_timer_t *t)
{
	static bool dark;
	bool n;
	FILE *f;
	int v;

	(void)t;
	if ((f = fopen(light_file, "r"))) {
		if (fscanf(f, "%d", &v) == 1) {
			if (!dark && v <= night_dark) {
				dark = true;
				/* the room went dark: a brightness set by hand in the light (more
				 * than 2 minutes ago, not just now, by the slider) goes back to auto */
				brightness_auto(120);
			} else if (dark && v > night_dark * 2 + 3)
				dark = false;
		}
		fclose(f);
	}
	if (!wallpaper_night)
		return;
	if (!dark)
		night_held_off = false;		/* light again: the next dark is night again */
	n = dark && !night_held_off;
	if (lv_display_get_inactive_time(NULL) >= (uint32_t)night_idle_min * 60000) {
		n = true;
		night_held_off = false;
	}
#ifdef SIM
	if (getenv("SIM_NIGHT"))
		n = *getenv("SIM_NIGHT") == '1';
#endif
	if (n != night) {
		night = n;
		if (cur_moment >= 0)
			paint_background(true);
	}
}

/* ---- the time ---------------------------------------------------------------------------- */

/*
 * The big time: hours, colon and minutes as three labels, so the colon can sit at the
 * digits' middle. Inter's own colon sits at lowercase height and only rises between digits
 * through an OpenType substitution, which TinyTTF doesn't apply.
 */
lv_obj_t *big_time_create(lv_obj_t *parent, const lv_font_t *font, int px)
{
	lv_obj_t *row = box(parent), *l;
	int i;

	row_layout(row, LV_FLEX_ALIGN_CENTER, -px / 30);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	for (i = 0; i < 3; i++) {
		l = text(row, font, 247);
		lv_label_set_text(l, i == 1 ? ":" : "");
		lv_obj_set_style_text_letter_space(l, -px / 27, 0);
	}
	lv_obj_set_style_translate_y(lv_obj_get_child(row, 1), -px * 108 / 1000, 0);
	return row;
}

static void minute_in(void *var, int32_t v)	/* 0-255 */
{
	lv_obj_set_style_text_opa(var, v, 0);
	lv_obj_set_style_translate_y(var, (255 - v) / 12, 0);
}

void big_time_set(lv_obj_t *row, const char *hm)	/* "10:16" */
{
	const char *colon = strchr(hm, ':');
	lv_obj_t *mm = lv_obj_get_child(row, 2);
	char h[8];

	if (!colon)
		return;
	snprintf(h, sizeof(h), "%.*s", (int)(colon - hm), hm);
	set_text_if(lv_obj_get_child(row, 0), h);
	if (!strcmp(lv_label_get_text(mm), colon + 1))
		return;
	/* seen changing, on the clock (not a preview, nor in the dark) */
	if (*lv_label_get_text(mm) && lag < 2 && tab == TAB_CLOCK && !sliding() && lv_obj_is_visible(row) &&
	    lv_obj_get_display(row) == lv_display_get_default() && ns_panel && lv_obj_is_hidden(ns_panel))
		motion(mm, minute_in, 0, 255, 460, 0, path_ios, NULL);
	lv_label_set_text(mm, colon + 1);
}

const char *const jours[7] = { "dimanche", "lundi", "mardi", "mercredi", "jeudi",
				     "vendredi", "samedi" };
const char *const mois[12] = { "janvier", "février", "mars", "avril", "mai", "juin",
				    "juillet", "août", "septembre", "octobre", "novembre",
				    "décembre" };

static lv_obj_t *np_time;

static void update_time(lv_timer_t *t)
{
	static char last[64];
	char buf[64];
	time_t now = now_s();
	struct tm tm;

	(void)t;
	localtime_r(&now, &tm);
	strftime(buf, sizeof(buf), time_12h ? "%-I:%M" : "%H:%M", &tm);
	if (strcmp(buf, last)) {
		strcpy(last, buf);
		big_time_set(alarm_time, buf);
		set_text_if(np_time, buf);
		set_moment(moment_at(tm.tm_hour));
		glass_light(&tm);
	}
}

/* ---- the weather pill --------------------------------------------------------------------- */

/* Home Assistant's weather card icons (ha-icons/, Apache 2.0), for ICON_STYLE=ha */
#ifdef WEB		/* WebAssembly wants each symbol's type and size */
#define HA_PNG(sym, file)							\
		".globl " sym "\n.type " sym ",@object\n" sym ":\n"		\
		".incbin \"ha-icons/" file ".png\"\n"				\
		".size " sym ", .-" sym "\n"					\
		".globl " sym "_end\n.type " sym "_end,@object\n" sym "_end:\n"	\
		".int8 0\n.size " sym "_end, 1\n"
#define HA_ICON(sym, file)							\
	extern const unsigned char ha_##sym##_s[], ha_##sym##_s_end[],		\
				   ha_##sym##_l[], ha_##sym##_l_end[];		\
	__asm__(".section .rodata.ha_" #sym ",\"\",@\n"				\
		HA_PNG("ha_" #sym "_s", file "-56")				\
		HA_PNG("ha_" #sym "_l", file "-96"));
#else
#define HA_ICON(sym, file)							\
	extern const unsigned char ha_##sym##_s[], ha_##sym##_s_end[],		\
				   ha_##sym##_l[], ha_##sym##_l_end[];		\
	__asm__(".section .rodata\n"						\
		".global ha_" #sym "_s\n.global ha_" #sym "_s_end\n"		\
		".global ha_" #sym "_l\n.global ha_" #sym "_l_end\n"		\
		"ha_" #sym "_s:\n.incbin \"ha-icons/" file "-56.png\"\n"	\
		"ha_" #sym "_s_end:\n"						\
		"ha_" #sym "_l:\n.incbin \"ha-icons/" file "-96.png\"\n"	\
		"ha_" #sym "_l_end:\n.previous\n");
#endif
HA_ICON(sunny, "sunny")
HA_ICON(clear_night, "clear-night")
HA_ICON(partlycloudy, "partlycloudy")
HA_ICON(partlycloudy_night, "partlycloudy-night")
HA_ICON(cloudy, "cloudy")
HA_ICON(fog, "fog")
HA_ICON(hail, "hail")
HA_ICON(lightning, "lightning")
HA_ICON(lightning_rainy, "lightning-rainy")
HA_ICON(pouring, "pouring")
HA_ICON(rainy, "rainy")
HA_ICON(snowy, "snowy")
HA_ICON(snowy_rainy, "snowy-rainy")
HA_ICON(windy, "windy")
HA_ICON(windy_variant, "windy-variant")
HA_ICON(exceptional, "exceptional")

#define HA(cond, sym) { cond, { ha_##sym##_s, ha_##sym##_l }, { ha_##sym##_s_end, ha_##sym##_l_end } }
static const struct {
	const char *condition;
	const unsigned char *png[2], *png_end[2];	/* 56 px, 96 px */
} ha_icons[] = {
	HA("sunny", sunny), HA("clear-night", clear_night), HA("partlycloudy", partlycloudy),
	HA("partlycloudy-night", partlycloudy_night), HA("cloudy", cloudy), HA("fog", fog),
	HA("hail", hail), HA("lightning", lightning), HA("lightning-rainy", lightning_rainy),
	HA("pouring", pouring), HA("rainy", rainy), HA("snowy", snowy),
	HA("snowy-rainy", snowy_rainy), HA("windy", windy), HA("windy-variant", windy_variant),
	HA("exceptional", exceptional),
};
#define N_HA	(sizeof(ha_icons) / sizeof(ha_icons[0]))
static lv_image_dsc_t ha_dsc[N_HA][2];

static void init_ha_icons(void)
{
	size_t i;
	int l;

	for (i = 0; i < N_HA; i++) {
		for (l = 0; l < 2; l++) {
			lv_image_dsc_t *d = &ha_dsc[i][l];

			d->header.magic = LV_IMAGE_HEADER_MAGIC;
			d->header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
			d->header.w = d->header.h = l ? 96 : 56;
			d->data = ha_icons[i].png[l];
			d->data_size = ha_icons[i].png_end[l] - ha_icons[i].png[l];
		}
	}
}

void set_weather_icon(lv_obj_t *img, const char *condition, int px)
{
	if (icon_style == STYLE_HA) {
		size_t i, n = N_HA - 1;		/* "exceptional" */
		int l = px > 56, src = l ? 96 : 56;

		for (i = 0; i < N_HA; i++)
			if (!strcmp(condition, ha_icons[i].condition))
				n = i;
		set_icon_if(img, &ha_dsc[n][l]);
		lv_image_set_scale(img, 256 * px / src);
		lv_obj_set_size(img, px, px);
		lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CENTER);
	} else {
		set_icon_if(img, icon_get(icon_for_condition(condition), px));
	}
}

struct pill {
	lv_obj_t *box, *icon, *temp, *cond, *vig, *div, *al, *al_icon, *al_text;
	bool card;			/* two lines, beside a dial */
};
static struct pill pill;		/* the clock's */
static bool pill_away;			/* the music's pill has its place */
static lv_obj_t *home;
static void kv_get(const char *path, const char *key, char *out, size_t len);
static void fmt_clock(char *out, size_t len, time_t t);

/* a file written in the last max_s seconds */
static bool recent(const char *path, long max_s)
{
	struct stat st;

	return stat(path, &st) == 0 && now_s() - st.st_mtime < max_s;
}

static const uint32_t vig_colors[] = { SEV_GREEN, SEV_GREEN, SEV_YELLOW, SEV_ORANGE, SEV_RED };

/* Météo-France's vigilance (air-poll): 1 verte .. 4 rouge, or 0 when unknown; its colour's
 * name and the dangers */
static int vigilance(char *color, size_t cn, char *what, size_t wn)
{
	char v[16];
	int l;

	if (!recent(vigilance_file, AIR_MAX_AGE))
		return 0;
	kv_get(vigilance_file, "level", v, sizeof(v));
	l = atoi(v);
	if (l < 1 || l > 4)
		return 0;
	if (color)
		kv_get(vigilance_file, "color", color, cn);
	if (what)
		kv_get(vigilance_file, "text", what, wn);
	return l;
}

/* the divider only between weather and alarm; the pill only with one of them */
static void pill_parts(void)
{
	bool w, a;

	if (!pill.box)
		return;
	w = !lv_obj_is_hidden(pill.cond);
	a = !lv_obj_is_hidden(pill.al);
	lv_obj_set_hidden(pill.div, pill.card || !(w && a));
	lv_obj_set_hidden(pill.box, pill_away || !(w || a));
}

/* The day, from weather-poll (/run/clock/today): the rain of the next four hours to the quarter
 * of an hour, the sun, and today's and tomorrow's figures. Not there when Home Assistant gives
 * the weather. */
static struct {
	bool ok;			/* written today, not long ago */
	time_t rain_start, rain_end;	/* 0: none; no end: it lasts past the four hours */
	char kind[8];			/* rain, heavy, snow */
	int sunrise, sunset;		/* minutes of the day, -1: unknown */
	long daylight, daylight_diff;	/* seconds; the difference with yesterday */
	char feels[12], high[12], low[12], wind[12], gusts[12], rain_prob[8], rain_mm[12];
	char tomorrow[96];		/* condition|text|high|low */
} today = { .sunrise = -1, .sunset = -1 };
static struct {
	char condition[32], temp[24], cond[64];		/* "" when unknown */
} wx;

static int hm_min(const char *hm)
{
	int h, m;

	return sscanf(hm, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60 ? h * 60 + m : -1;
}

static void load_today(void)
{
	char line[160], *v;
	FILE *f;

	memset(&today, 0, sizeof(today));
	today.sunrise = today.sunset = -1;
	if (!recent(today_file, 6 * 3600) || !(f = fopen(today_file, "r")))
		return;
	today.ok = true;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (!(v = strchr(line, '=')))
			continue;
		*v++ = 0;
		if (!strcmp(line, "rain_start"))
			today.rain_start = atol(v);
		else if (!strcmp(line, "rain_end"))
			today.rain_end = atol(v);
		else if (!strcmp(line, "rain_kind"))
			snprintf(today.kind, sizeof(today.kind), "%.7s", v);
		else if (!strcmp(line, "sunrise"))
			today.sunrise = hm_min(v);
		else if (!strcmp(line, "sunset"))
			today.sunset = hm_min(v);
		else if (!strcmp(line, "daylight"))
			today.daylight = atol(v);
		else if (!strcmp(line, "daylight_diff"))
			today.daylight_diff = atol(v);
		else if (!strcmp(line, "feels"))
			snprintf(today.feels, sizeof(today.feels), "%.11s", v);
		else if (!strcmp(line, "high"))
			snprintf(today.high, sizeof(today.high), "%.11s", v);
		else if (!strcmp(line, "low"))
			snprintf(today.low, sizeof(today.low), "%.11s", v);
		else if (!strcmp(line, "wind"))
			snprintf(today.wind, sizeof(today.wind), "%.11s", v);
		else if (!strcmp(line, "gusts"))
			snprintf(today.gusts, sizeof(today.gusts), "%.11s", v);
		else if (!strcmp(line, "rain_prob"))
			snprintf(today.rain_prob, sizeof(today.rain_prob), "%.7s", v);
		else if (!strcmp(line, "rain_mm"))
			snprintf(today.rain_mm, sizeof(today.rain_mm), "%.11s", v);
		else if (!strcmp(line, "tomorrow"))
			snprintf(today.tomorrow, sizeof(today.tomorrow), "%.95s", v);
	}
	fclose(f);
	/* rain forecast long ago isn't worth announcing */
	if (!recent(today_file, 30 * 60) || (today.rain_end && now_s() >= today.rain_end))
		today.rain_start = today.rain_end = 0;
}

/* The rain (or the snow) coming within the hour, or ending: "Pluie dans 20 min", "Pluie encore
 * 25 min"; far: up to four hours ahead, "Pluie vers 21:15", and "Pluie en cours". False when
 * there's nothing to say. To the nearest 5 minutes: the forecast is by the quarter of an hour. */
static const char *rain_word(void)
{
	return !strcmp(today.kind, "snow") ? "Neige" : !strcmp(today.kind, "heavy") ? "Forte pluie" : "Pluie";
}

static bool rain_say(char *out, size_t n, bool far)
{
	const char *what = rain_word();
	time_t now = now_s();
	long m;
	char hm[16];

	if (!today.rain_start)
		return false;
	if (now >= today.rain_start) {
		m = (today.rain_end - now + 59) / 60;
		if (today.rain_end && m <= 90)
			snprintf(out, n, "%s encore %ld min", what, LV_MAX((m + 2) / 5 * 5, 5));
		else if (far)
			snprintf(out, n, "%s en cours", what);
		else
			return false;
		return true;
	}
	m = LV_MAX(((today.rain_start - now + 59) / 60 + 2) / 5 * 5, 5);
	if (m < 60) {
		snprintf(out, n, "%s dans %ld min", what, m);
	} else if (m == 60) {
		snprintf(out, n, "%s dans 1 h", what);
	} else if (far) {
		fmt_clock(hm, sizeof(hm), today.rain_start);
		snprintf(out, n, "%s vers %s", what, hm);
	} else {
		return false;
	}
	return true;
}

/* what the faces show of the day */
static void day_to_face(void)
{
	struct face_data *d = &face_data;
	char v[96], *p, *q;

	d->weather = *wx.condition;
	snprintf(d->condition, sizeof(d->condition), "%s", wx.condition);
	snprintf(d->temp, sizeof(d->temp), "%.15s", wx.temp);
	snprintf(d->cond, sizeof(d->cond), "%s", wx.cond);
	d->high[0] = d->low[0] = d->rain_word[0] = d->rain[0] = d->rain_detail[0] = d->air[0] = d->air_detail[0] = 0;
	if (*today.high && *today.low) {
		fmt_deg(d->high, sizeof(d->high), today.high);
		fmt_deg(d->low, sizeof(d->low), today.low);
	}
	d->sunrise = today.sunrise;
	d->sunset = today.sunset;
	if (rain_say(v, sizeof(v), true)) {
		snprintf(d->rain_word, sizeof(d->rain_word), "%s", rain_word());
		snprintf(d->rain, sizeof(d->rain), "%.63s", v + strlen(rain_word()) + 1);
		if (today.rain_end) {
			fmt_clock(v, sizeof(v), today.rain_end);
			snprintf(d->rain_detail, sizeof(d->rain_detail), "jusqu'à %.15s", v);
		}
	} else if (*today.rain_prob) {
		snprintf(d->rain, sizeof(d->rain), "%s %%", today.rain_prob);
		snprintf(d->rain_detail, sizeof(d->rain_detail), "de risque aujourd'hui");
	}
	if (recent(air_file, AIR_MAX_AGE)) {
		kv_get(air_file, "air", v, sizeof(v));
		if ((p = strchr(v, '|'))) {
			if ((q = strchr(++p, '|')))
				*q = 0;
			snprintf(d->air, sizeof(d->air), "%.31s", p);
		}
		kv_get(air_file, "uv", v, sizeof(v));
		if ((p = strchr(v, '|'))) {
			if ((q = strchr(++p, '|')))
				*q = 0;
			snprintf(d->air_detail, sizeof(d->air_detail), "UV : %.40s", p);
		}
	}
}

static void update_weather(lv_timer_t *t)
{
	char condition[32] = "", line[96] = "", say[48], *temp = line, *cond = line, *sep;
	struct stat st;
	bool rain;
	FILE *f;

	(void)t;
	if (stat(weather_file, &st) == 0 && now_s() - st.st_mtime < WEATHER_MAX_AGE &&
	    (f = fopen(weather_file, "r"))) {
		if (fgets(condition, sizeof(condition), f) && fgets(line, sizeof(line), f)) {
			condition[strcspn(condition, "\n")] = 0;
			line[strcspn(line, "\n")] = 0;
		} else {
			condition[0] = line[0] = 0;
		}
		fclose(f);
	}
	/* "6°  Couvert": the temperature, then the condition */
	if ((sep = strstr(line, "  "))) {
		*sep = 0;
		cond = sep + 2;
		while (*cond == ' ')
			cond++;
	} else {
		temp = "";
	}
	snprintf(wx.condition, sizeof(wx.condition), "%s", condition);
	snprintf(wx.temp, sizeof(wx.temp), "%.23s", temp);
	snprintf(wx.cond, sizeof(wx.cond), "%.63s", cond);
	load_today();
	day_to_face();
	update_face(NULL);
	if (!pill.box)
		return;
	/* the rain about to fall, or to stop, takes the place of the weather's name */
	rain = show_rain && rain_say(say, sizeof(say), false);
	if (rain)
		set_weather_icon(pill.icon, !strcmp(today.kind, "snow") ? "snowy" :
					    !strcmp(today.kind, "heavy") ? "pouring" : "rainy", 28);
	else if (*condition)
		set_weather_icon(pill.icon, condition, 28);
	set_text_if(pill.temp, temp);
	set_text_if(pill.cond, rain ? say : cond);
	lv_obj_set_hidden(pill.icon, !*condition);
	lv_obj_set_hidden(pill.temp, !*condition || !*temp);
	lv_obj_set_hidden(pill.cond, !*condition);
	/* a yellow, orange or red warning: a triangle in its colour after the weather */
	{
		int l = vigilance(NULL, 0, NULL, 0);

		lv_obj_set_hidden(pill.vig, !*condition || l < 2);
		if (l >= 2)
			ic_tint(pill.vig, vig_colors[l]);
	}
	pill_parts();
}

/* ---- now playing --------------------------------------------------------------------------- */

static struct media {
	char state[16], title[160], artist[160], album[160], cover[160], source[64];
	long duration, position, position_at;
} media;
static lv_obj_t *np_hit, *np_note, *np_src, *np_src_text, *np_title, *np_artist, *np_bar,
		*np_elapsed, *np_remain, *np_play;
static lv_obj_t *mini, *mini_thumb, *mini_note, *mini_title, *mini_artist, *mini_play;
static bool np_dismissed;		/* the clock was asked for: the music doesn't come back by itself */
static time_t np_inactive_since;
static uint32_t thumb_px[2][THUMB * THUMB];
static lv_image_dsc_t thumb_dsc[2];
static int thumb_cur;
static lv_obj_t *forecast_panel;

static bool media_active(void)
{
	return !strcmp(media.state, "playing") || !strcmp(media.state, "paused");
}

static bool media_playing(void)
{
	return !strcmp(media.state, "playing");
}

static void media_command(const char *cmd)
{
	if (fork() == 0) {
		execl(media_ctl, media_ctl, cmd, (char *)NULL);
		_exit(127);
	}
}

static void show_play_state(bool playing)
{
	set_icon_if(np_play, icon_get(playing ? IC_PAUSE : IC_PLAY, 38));
	set_icon_if(mini_play, icon_get(playing ? IC_PAUSE : IC_PLAY, 20));
}

static void on_media_button(lv_event_t *e)
{
	const char *cmd = lv_event_get_user_data(e);

	media_command(cmd);
	if (!strcmp(cmd, "play_pause"))	/* show it straight away; the media file confirms */
		show_play_state(!media_playing());
}

static void home_layout(void);

static void on_cover_tap(lv_event_t *e)
{
	(void)e;
	choose_tab(TAB_CLOCK);
}

static void on_mini_tap(lv_event_t *e)
{
	(void)e;
	choose_tab(TAB_MUSIC);
}

static void fmt_time(char *buf, size_t len, const char *sign, long s)
{
	snprintf(buf, len, "%s%ld:%02ld", sign, s / 60, s % 60);
}

static void update_progress(void)
{
	long pos = media.position;
	char buf[48];

	if (media_playing() && media.position_at > 0)
		pos += now_s() - media.position_at;
	if (media.duration > 0 && pos > media.duration)
		pos = media.duration;
	if (pos < 0)
		pos = 0;
	lv_bar_set_range(np_bar, 0, media.duration > 0 ? media.duration : 1);
	lv_bar_set_value(np_bar, media.duration > 0 ? pos : 0, LV_ANIM_OFF);
	fmt_time(buf, sizeof(buf), "", pos);
	set_text_if(np_elapsed, media.duration > 0 ? buf : "");
	fmt_time(buf, sizeof(buf), "−", media.duration - pos);
	set_text_if(np_remain, media.duration > 0 ? buf : "");
}

/* Reload media_file when it changes; returns whether it did */
static bool load_media(void)
{
	static struct timespec last;
	struct stat st;
	char line[256], *v;
	FILE *f;

	if (stat(media_file, &st) ||
	    (st.st_mtim.tv_sec == last.tv_sec && st.st_mtim.tv_nsec == last.tv_nsec))
		return false;
	last = st.st_mtim;
	if (!(f = fopen(media_file, "r")))
		return false;
	/* position and position_at are kept when the player briefly has none (Home Assistant
	 * drops them while playback changes state), so the bar doesn't jump to 0:00 */
	media.state[0] = media.title[0] = media.artist[0] = media.album[0] = 0;
	media.cover[0] = media.source[0] = 0;
	media.duration = 0;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (!(v = strchr(line, '=')))
			continue;
		*v++ = 0;
		if (!strcmp(line, "state"))
			snprintf(media.state, sizeof(media.state), "%s", v);
		else if (!strcmp(line, "title"))
			snprintf(media.title, sizeof(media.title), "%s", v);
		else if (!strcmp(line, "artist"))
			snprintf(media.artist, sizeof(media.artist), "%s", v);
		else if (!strcmp(line, "album"))
			snprintf(media.album, sizeof(media.album), "%s", v);
		else if (!strcmp(line, "cover"))
			snprintf(media.cover, sizeof(media.cover), "%s", v);
		else if (!strcmp(line, "source"))
			snprintf(media.source, sizeof(media.source), "%s", v);
		else if (!strcmp(line, "duration"))
			media.duration = atol(v);
		else if (!strcmp(line, "position") && *v)
			media.position = atol(v);
		else if (!strcmp(line, "position_at") && *v)
			media.position_at = atol(v);
	}
	fclose(f);
	return true;
}

/* The cover: it makes the whole music screen's background (gfx_music_bg), its tint colours
 * the bar and the source pill, and a small copy goes in the pill on the clock */
static void set_cover(const char *path)
{
	have_cover = *path && gfx_load_cover(path, COVER_SIZE, cover_rgb) == 0;
	if (*path && !have_cover)
		fprintf(stderr, "clockface: can't read the cover %s\n", path);
	tint = have_cover ? gfx_cover_tint(cover_rgb, COVER_SIZE) : NO_TINT;
	if (have_cover) {
		thumb_cur = !thumb_cur;
		gfx_thumb(thumb_px[thumb_cur], THUMB, 12, cover_rgb, COVER_SIZE);
		lv_image_set_src(mini_thumb, &thumb_dsc[thumb_cur]);
	}
	lv_obj_set_hidden(mini_thumb, !have_cover);
	lv_obj_set_hidden(mini_note, have_cover);
	lv_obj_set_hidden(np_note, have_cover);
	lv_obj_set_style_bg_color(np_src, lv_color_hex(tint), 0);
	lv_obj_set_style_bg_color(np_bar, lv_color_hex(tint), LV_PART_INDICATOR);
	render_music_bg();
}

#define NP_X	(COVER_X + COVER_SIZE + 26)	/* beside the cover */
#define NP_W	(SCREEN_W - EDGE - NP_X)

/* the title: one line, or two when it's long; the bottom line stays put */
static void set_title(const char *t)
{
	lv_point_t size;
	int lines;

	set_text_if(np_title, t);
	lv_text_get_size(&size, t, f_title, 0, 0, NP_W, LV_TEXT_FLAG_NONE);
	lines = size.y > lv_font_get_line_height(f_title) ? 2 : 1;
	lv_obj_set_height(np_title, lines * lv_font_get_line_height(f_title));
	lv_obj_set_y(np_title, top_at(f_title, 168) - (lines - 1) * lv_font_get_line_height(f_title));
}

/* The track's texts; with nothing playing, how to get music */
static void media_texts(void)
{
	bool on = media_active() && *media.title;
	char a[180];

	set_title(on ? media.title : "Aucune musique");
	set_text_if(np_artist, on ? media.artist : "Choisis « Smart Clock » en Bluetooth");
	set_text_if(np_src_text, media.source);
	lv_obj_set_hidden(np_src, !on || !*media.source);
	set_text_if(mini_title, on ? media.title : "Aucune musique");
	snprintf(a, sizeof(a), !on ? "· Bluetooth « Smart Clock »" : *media.artist ? "· %s" : "%s",
		 media.artist);
	set_text_if(mini_artist, a);
	lv_obj_set_hidden(lv_obj_get_parent(mini_play), !media_active());
}

static bool home_covered(void);

static void update_media(lv_timer_t *t)
{
	static char last_title[160], last_state[16], cover_src[160] = "\1";

	(void)t;
	if (load_media()) {
		/* a new track, or starting to play, brings the view back */
		if (strcmp(media.title, last_title) || (media_playing() && strcmp(last_state, "playing")))
			np_dismissed = false;
		snprintf(last_title, sizeof(last_title), "%s", media.title);
		snprintf(last_state, sizeof(last_state), "%s", media.state);

		show_play_state(media_playing());
		if (strcmp(media.cover, cover_src)) {
			snprintf(cover_src, sizeof(cover_src), "%s", media.cover);
			set_cover(media.cover);
		}
	}

	/* playing: from the clock to it (not from the other pages: someone is using them); and back
	 * once there has been nothing for a while */
	if (media_active()) {
		np_inactive_since = 0;
		if (!np_dismissed && tab == TAB_CLOCK)
			go_to(TAB_MUSIC, t && !home_covered());
	} else if (tab == TAB_MUSIC) {
		if (!np_inactive_since)
			np_inactive_since = now_s();
		else if (now_s() - np_inactive_since >= MEDIA_LINGER_S &&
			 lv_display_get_inactive_time(NULL) >= MEDIA_LINGER_S * 1000)
			go_to(TAB_CLOCK, true);
	}
	media_texts();
	if (tab == TAB_MUSIC)
		update_progress();
	home_layout();
}

static void create_now_playing(lv_obj_t *scr)
{
	lv_obj_t *ctl, *o;

	np_panel = box(scr);
	lv_obj_set_size(np_panel, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(np_panel, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(np_panel, LV_OPA_COVER, 0);
	lv_obj_set_hidden(np_panel, true);

	/* the cover is part of the background; this takes its taps */
	np_hit = box(np_panel);
	lv_obj_set_pos(np_hit, COVER_X, COVER_Y);
	lv_obj_set_size(np_hit, COVER_SIZE, COVER_SIZE);
	lv_obj_set_clickable(np_hit, true);
	lv_obj_add_event_cb(np_hit, on_cover_tap, LV_EVENT_CLICKED, NULL);
	np_note = icon(np_hit, IC_NOTE, 120, 128);
	lv_obj_center(np_note);

	np_time = text(np_panel, f_time_m, LV_OPA_COVER);
	lv_obj_set_style_text_letter_space(np_time, -2, 0);
	lv_obj_set_pos(np_time, NP_X - 2, top_at(f_time_m, 66));

	np_src = box(np_panel);
	lv_obj_align(np_src, LV_ALIGN_TOP_RIGHT, -EDGE, 22);
	lv_obj_set_height(np_src, 44);
	lv_obj_set_style_radius(np_src, 22, 0);
	lv_obj_set_style_bg_opa(np_src, 71, 0);
	lv_obj_set_style_border_color(np_src, lv_color_white(), 0);
	lv_obj_set_style_border_opa(np_src, 71, 0);
	lv_obj_set_style_border_width(np_src, 1, 0);
	lv_obj_set_style_pad_left(np_src, 12, 0);
	lv_obj_set_style_pad_right(np_src, 16, 0);
	row_layout(np_src, LV_FLEX_ALIGN_START, 8);
	icon(np_src, IC_NOTE, 20, LV_OPA_COVER);
	np_src_text = text(np_src, f_pill_b, LV_OPA_COVER);
	lv_obj_set_style_max_width(np_src_text, 150, 0);
	one_line(np_src_text);

	np_title = text(np_panel, f_title, LV_OPA_COVER);
	lv_obj_set_x(np_title, NP_X);
	lv_obj_set_width(np_title, NP_W);
	lv_label_set_long_mode(np_title, LV_LABEL_LONG_MODE_DOTS);
	set_title("");

	np_artist = text(np_panel, f_body, 200);
	lv_obj_set_pos(np_artist, NP_X, top_at(f_body, 202));
	lv_obj_set_width(np_artist, NP_W);
	one_line(np_artist);

	np_bar = lv_bar_create(np_panel);
	lv_obj_remove_style_all(np_bar);
	lv_obj_set_pos(np_bar, NP_X, 224);
	lv_obj_set_size(np_bar, NP_W, 10);
	lv_obj_set_style_radius(np_bar, 5, 0);
	lv_obj_set_style_bg_color(np_bar, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(np_bar, 46, 0);
	lv_obj_set_style_radius(np_bar, 5, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(np_bar, 242, LV_PART_INDICATOR);
	lv_obj_set_clickable(np_bar, false);

	np_elapsed = text(np_panel, f_small, 200);
	lv_obj_set_pos(np_elapsed, NP_X, top_at(f_small, 259));
	np_remain = text(np_panel, f_small, 200);
	lv_obj_set_style_text_align(np_remain, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_width(np_remain, 120);
	lv_obj_set_pos(np_remain, NP_X + NP_W - 120, top_at(f_small, 259));

	/* big enough to hit half asleep */
	ctl = box(np_panel);
	lv_obj_set_pos(ctl, NP_X, 280);
	lv_obj_set_size(ctl, NP_W, PAGE_END - 280);
	glass(ctl, 40, true);
	lv_obj_set_style_pad_hor(ctl, 18, 0);
	row_layout(ctl, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);
	round_button(ctl, 84, LV_OPA_TRANSP, IC_PREV, 38, on_media_button, "previous", NULL);
	o = round_button(ctl, 84, 66, IC_PLAY, 38, on_media_button, "play_pause", &np_play);
	lv_obj_set_style_border_color(o, lv_color_white(), 0);
	lv_obj_set_style_border_opa(o, 60, 0);
	lv_obj_set_style_border_width(o, 1, 0);
	round_button(ctl, 84, LV_OPA_TRANSP, IC_NEXT, 38, on_media_button, "next", NULL);
}

#define MINI_W	500

/* the pill with the track on the clock (or, with nothing playing, how to get music) */
static void create_mini(lv_obj_t *parent)
{
	lv_obj_t *th, *txt;

	mini = box(parent);
	lv_obj_set_size(mini, MINI_W, 60);
	glass(mini, 30, false);
	lv_obj_set_style_pad_left(mini, 8, 0);
	lv_obj_set_style_pad_right(mini, 8, 0);
	row_layout(mini, LV_FLEX_ALIGN_START, 14);
	lv_obj_set_clickable(mini, true);
	lv_obj_add_event_cb(mini, on_mini_tap, LV_EVENT_CLICKED, NULL);

	th = box(mini);
	lv_obj_set_size(th, THUMB, THUMB);
	lv_obj_set_style_radius(th, 12, 0);
	lv_obj_set_style_bg_color(th, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(th, 46, 0);
	mini_thumb = lv_image_create(th);
	lv_obj_center(mini_thumb);
	lv_obj_set_hidden(mini_thumb, true);
	mini_note = icon(th, IC_NOTE, 22, 200);
	lv_obj_center(mini_note);

	txt = box(mini);
	lv_obj_set_flex_grow(txt, 1);
	row_layout(txt, LV_FLEX_ALIGN_START, 6);
	mini_title = text(txt, f_pill_b, LV_OPA_COVER);
	lv_obj_set_style_max_width(mini_title, 260, 0);
	one_line(mini_title);
	mini_artist = text(txt, f_pill, 199);
	lv_obj_set_flex_grow(mini_artist, 1);
	one_line(mini_artist);

	round_button(mini, 46, 51, IC_PAUSE, 22, on_media_button, "play_pause", &mini_play);
}

/* ---- the clock's layout --------------------------------------------------------------------- */

/* The face chosen, and where it leaves room for the pills: the weather and the alarm, and the
 * music (on Liquide, under them; on the others, in their place while something plays). */
static lv_obj_t *face, *home_layout_done;	/* the second: laid out for that face */

static void home_layout(void)
{
	static bool done_music;
	const struct face_info *info = &faces[face_id];
	bool music = media_active();

	if (!face || (home_layout_done == face && done_music == music))
		return;
	home_layout_done = face;
	done_music = music;
	pill_away = info->pill == PILL_NONE || (face_id != FACE_LIQUID && music);
	pill_parts();
	lv_obj_set_hidden(mini, info->pill == PILL_NONE || (face_id != FACE_LIQUID && !music));
	lv_obj_set_hidden(mini_artist, info->pill == PILL_CARD);
	lv_obj_set_style_max_width(mini_title, info->pill == PILL_CARD ? info->w - 148 : 260, 0);
	if (info->pill == PILL_CARD) {
		lv_obj_set_width(mini, info->w);
		lv_obj_align(mini, LV_ALIGN_BOTTOM_LEFT, info->x, info->y - SCREEN_H);
	} else {
		lv_obj_set_width(mini, MINI_W);
		lv_obj_align(mini, LV_ALIGN_TOP_MID, 0, face_id == FACE_LIQUID ? 378 : info->y + 3);
	}
}

/* something else covers the clock: its second hand can wait */
static bool home_covered(void)
{
	lv_obj_t *over[] = { sum, alarm_panel, dawn_panel, ns_panel };

	if (lv_obj_is_hidden(home))
		return true;
	for (int i = 0; i < (int)(sizeof(over) / sizeof(over[0])); i++)
		if (over[i] && !lv_obj_is_hidden(over[i]))
			return true;
	return false;
}

/* the time, and what changed around it; NULL: something else than the time */
static void update_face(lv_timer_t *t)
{
	static time_t shown;
	time_t now = now_s();

	if (!face || (t && now / 60 == shown / 60 && (now == shown || home_covered())))
		return;
	shown = now;
	face_data.dim = is_dim();
	face_data.colour = face_colour;
	face_data.h12 = time_12h;
	face_update(face, now, &face_data);
}

/* ---- the living weather -------------------------------------------------------------------- */

/* The scene behind the forecast and the morning's summary (sky.c): one picture, drawn again a few
 * times a second while one of them shows it. How often follows what a frame costs, so that it
 * never takes more than half of a core and the touch stays quick. */
#define SKY_MIN_MS	66
#define SKY_MAX_MS	300
static uint32_t *sky_px;
static lv_image_dsc_t sky_dsc;
static lv_obj_t *sky_on;		/* the image showing it, or NULL */
static lv_timer_t *sky_timer;
static uint32_t sky_last;

/* the moon's phase: 0 new, 0.5 full */
static float moon_phase(time_t t)
{
	double p = fmod((t - 947182440) / 86400.0 / 29.530588853, 1);	/* new on 2000-01-06, 18:14 UTC */

	return p < 0 ? p + 1 : p;
}

/* the sun up? and how far through its day, 0-1 */
static bool daytime(float *through)
{
	time_t now = now_s();
	struct tm tm;
	int m, rise = today.sunrise, set = today.sunset;

	localtime_r(&now, &tm);
	m = tm.tm_hour * 60 + tm.tm_min;
	if (rise < 0 || set <= rise) {
		rise = 7 * 60;
		set = 20 * 60;
	}
	*through = (float)(m - rise) / (set - rise);
	return m >= rise && m < set;
}

/* Draw the scene for the weather now, with the snow settling on those edges; false when there's
 * none to show */
static bool sky_ready(const int16_t (*ledges)[3], int n)
{
	float through;
	bool day;

	if (!show_sky || !*wx.condition)
		return false;
	if (!sky_px) {
		if (!(sky_px = malloc(SCREEN_W * SCREEN_H * 4)))
			return false;
		dsc_init(&sky_dsc, sky_px);
	}
	day = daytime(&through);
	sky_set(sky_for(wx.condition), !day, through, moon_phase(now_s()));
	sky_ledges(ledges, n);
	sky_draw(sky_px);
	lens_forget();
	return true;
}

static void sky_tick(lv_timer_t *t)
{
	uint32_t t0 = tick_ms(), took, dt = t0 - sky_last;

	if (!sky_on || lv_obj_is_hidden(sky_on)) {
		lv_timer_pause(t);
		return;
	}
	sky_last = t0;
	sky_step(LV_MIN(dt, 400) / 1000.0f);
	sky_draw(sky_px);
	lv_obj_invalidate(sky_on);
	lv_refr_now(lv_display_get_default());	/* not the previews' */
	took = tick_ms() - t0;
	lv_timer_set_period(t, LV_CLAMP(SKY_MIN_MS, took * 2, SKY_MAX_MS));
}

static void sky_play(lv_obj_t *img)		/* NULL: stop */
{
	sky_on = img;
	lens_moving(img != NULL);
	if (!img) {
		lv_timer_pause(sky_timer);
		return;
	}
	sky_last = tick_ms();
	lv_timer_resume(sky_timer);
}

/* a finger on the scene: a drop runs, the snow scatters, the sun flares; a finger that slides
 * over the glass gathers the drops on its way */
static void on_sky_press(lv_event_t *e)
{
	static lv_point_t last;
	lv_point_t p;

	if (!sky_on)
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	if (lv_event_get_code(e) == LV_EVENT_PRESSING && abs(p.x - last.x) + abs(p.y - last.y) < 40)
		return;
	last = p;
	sky_touch(p.x, p.y);
}

/* a full-screen image for it, hidden until there's a scene */
static lv_obj_t *sky_image(lv_obj_t *parent)
{
	lv_obj_t *i;

	if (!sky_timer) {
		sky_timer = lv_timer_create(sky_tick, 100, NULL);
		lv_timer_pause(sky_timer);
	}
	i = lv_image_create(parent);
	lv_obj_set_size(i, SCREEN_W, SCREEN_H);
	lv_obj_set_hidden(i, true);
	return i;
}

/* ---- the forecast ------------------------------------------------------------------------- */

static lv_obj_t *fc_tile[FORECAST_DAYS], *fc_day[FORECAST_DAYS], *fc_icon[FORECAST_DAYS];
static lv_obj_t *fc_high[FORECAST_DAYS], *fc_low[FORECAST_DAYS], *fc_loading, *fc_row;
static lv_obj_t *fc_sky, *fc_head, *fc_sub;
/* under the days: the vigilance, the air, the UV and the pollens (air-poll) */
enum { CHIP_VIG, CHIP_AIR, CHIP_UV, CHIP_POLLEN, N_CHIPS };
static lv_obj_t *fc_chips, *fc_chip[N_CHIPS], *fc_chip_ic[N_CHIPS], *fc_chip_v[N_CHIPS],
		*fc_chip_d[N_CHIPS];

#define FC_Y		94		/* the days, under the weather now */
#define FC_DAYS_H	168
#define FC_CHIPS_Y	(FC_Y + FC_DAYS_H + 12)

/* Fill the tiles from forecast_file; returns the number of days */
static int load_forecast(void)
{
	char line[128], *f[4], *p, deg[24];
	FILE *fp = fopen(forecast_file, "r");
	int n = 0, i;

	if (!fp)
		return 0;
	while (n < FORECAST_DAYS && fgets(line, sizeof(line), fp)) {
		line[strcspn(line, "\n")] = 0;
		for (i = 0, p = line; i < 4; i++) {
			f[i] = p;
			p += strcspn(p, "|");
			if (*p)
				*p++ = 0;
		}
		set_weather_icon(fc_icon[n], f[0], 52);
		set_text_if(fc_day[n], f[1]);
		fmt_deg(deg, sizeof(deg), f[2]);
		set_text_if(fc_high[n], deg);
		fmt_deg(deg, sizeof(deg), f[3]);
		set_text_if(fc_low[n], *f[3] ? deg : "");
		n++;
	}
	fclose(fp);
	return n;
}

/* one of air-poll's lines, "3|Dégradé|Indice 47", into a chip; its level's colour from
 * colors (by level, from 0); false when there's none */
static bool fill_chip(int c, const char *key, const uint32_t *colors, int max)
{
	char v[96], *word, *detail;
	int l;

	kv_get(air_file, key, v, sizeof(v));
	if (!*v || !(word = strchr(v, '|')))
		return false;
	*word++ = 0;
	detail = strchr(word, '|');
	if (detail)
		*detail++ = 0;
	l = atoi(v);
	set_text_if(fc_chip_v[c], word);
	set_text_if(fc_chip_d[c], detail ? detail : "");
	ic_tint(fc_chip_ic[c], l >= 0 && l <= max ? colors[l] : 0);
	return true;
}

static void fill_extras(void)
{
	static const uint32_t air_c[] = { 0, SEV_GREEN, SEV_GREEN, SEV_YELLOW, SEV_ORANGE, SEV_RED, SEV_RED };
	static const uint32_t uv_c[] = { 0, SEV_GREEN, SEV_YELLOW, SEV_ORANGE, SEV_RED, SEV_RED };
	static const uint32_t pollen_c[] = { SEV_GREEN, SEV_GREEN, SEV_YELLOW, SEV_ORANGE, SEV_RED };
	char color[16], what[96];
	bool air = recent(air_file, AIR_MAX_AGE), any = false;
	int l = vigilance(color, sizeof(color), what, sizeof(what)), i, h;

	if (l) {
		set_text_if(fc_chip_v[CHIP_VIG], color);
		set_text_if(fc_chip_d[CHIP_VIG], what);
		ic_tint(fc_chip_ic[CHIP_VIG], vig_colors[l]);
	}
	lv_obj_set_hidden(fc_chip[CHIP_VIG], !l);
	lv_obj_set_hidden(fc_chip[CHIP_AIR], !(air && fill_chip(CHIP_AIR, "air", air_c, 6)));
	lv_obj_set_hidden(fc_chip[CHIP_UV], !(air && fill_chip(CHIP_UV, "uv", uv_c, 5)));
	lv_obj_set_hidden(fc_chip[CHIP_POLLEN],
			  !(air && fill_chip(CHIP_POLLEN, "pollen", pollen_c, 4)));
	for (i = 0; i < N_CHIPS; i++)
		any |= !lv_obj_is_hidden(fc_chip[i]);
	/* the days, the chips under them; or the days alone, taller */
	h = any ? FC_DAYS_H : PAGE_END - FC_Y;
	lv_obj_set_hidden(fc_chips, !any);
	lv_obj_set_height(fc_row, h);
	for (i = 0; i < FORECAST_DAYS; i++) {
		lv_obj_set_height(fc_tile[i], h);
		lv_obj_set_style_pad_ver(fc_tile[i], any ? 12 : 36, 0);
	}
}

/* above the days: the weather now, and the rain or the sun next */
static void fill_forecast_head(void)
{
	char b[96], hm[16], say[48];
	float through;
	bool day = daytime(&through);

	snprintf(b, sizeof(b), "%s%s%s", wx.temp, *wx.temp ? "  " : "", wx.cond);
	set_text_if(fc_head, *wx.condition ? b : "Prévisions");
	b[0] = 0;
	if (rain_say(say, sizeof(say), true)) {
		snprintf(b, sizeof(b), "%s", say);
	} else if (today.sunrise >= 0) {
		int m = day ? today.sunset : today.sunrise;

		snprintf(hm, sizeof(hm), "%02d:%02d", m / 60, m % 60);
		snprintf(b, sizeof(b), "%s du soleil à %s", day ? "Coucher" : "Lever", hm);
	}
	set_text_if(fc_sub, *wx.condition ? b : "");
	lv_obj_set_y(fc_head, top_at(f_title, *wx.condition && *b ? 48 : 62));
}

static void fill_forecast(void)
{
	int n = load_forecast(), i;

	lv_obj_set_hidden(fc_loading, n > 0);
	for (i = 0; i < FORECAST_DAYS; i++)
		lv_obj_set_hidden(fc_tile[i], i >= n);
	fill_extras();
	fill_forecast_head();
}

/* what the page was filled from: its files' times, and the weather its sky shows */
static int64_t fc_stamp;
static char fc_scene[40];

static int64_t weather_stamp(void)
{
	const char *const files[] = { weather_file, forecast_file, today_file, air_file, vigilance_file };
	int64_t sum = 0;
	struct stat st;

	for (size_t i = 0; i < sizeof(files) / sizeof(*files); i++)
		sum = sum * 31 + (stat(files[i], &st) == 0 ? st.st_mtime : 0);
	return sum;
}

static void weather_scene(char *b, size_t size)
{
	float through;

	snprintf(b, size, "%s%d", wx.condition, daytime(&through));
}

/* The page comes in: up to date, with the scene of the weather ready behind it, still while it
 * slides, alive once it's there */
static void weather_in(void)
{
	int16_t top[FORECAST_DAYS + N_CHIPS][3];
	int n = 0;

	fc_stamp = weather_stamp();
	weather_scene(fc_scene, sizeof(fc_scene));
	fill_forecast();
	/* the snow settles on the days and on the chips */
	lv_obj_update_layout(forecast_panel);
	for (int i = 0; i < FORECAST_DAYS + N_CHIPS; i++) {
		lv_obj_t *o = i < FORECAST_DAYS ? fc_tile[i] : fc_chip[i - FORECAST_DAYS];
		lv_area_t a;

		if (lv_obj_is_hidden(o))
			continue;
		lv_obj_get_coords(o, &a);
		top[n][0] = a.x1 + 24;
		top[n][1] = a.x2 - 24;
		top[n++][2] = a.y1;
	}
	if (sky_ready((const int16_t (*)[3])top, n)) {
		lv_image_set_src(fc_sky, &sky_dsc);
		lv_obj_set_hidden(fc_sky, false);
	}
}

static void weather_there(void)
{
	if (!lv_obj_is_hidden(fc_sky))
		sky_play(fc_sky);
}

/* leaving: the same picture while it slides away */
static void weather_out(void)
{
	if (sky_on == fc_sky)
		sky_play(NULL);
}

/* The page is one to stay on: once a second, what has changed since weather_in, and another scene when
 * the weather, or the day, has turned */
static void follow_weather(lv_timer_t *t)
{
	char scene[sizeof(fc_scene)];

	(void)t;
	if (tab != TAB_WEATHER || sliding())
		return;
	if (weather_stamp() != fc_stamp) {
		update_weather(NULL);
		fc_stamp = weather_stamp();
		fill_forecast();
	}
	weather_scene(scene, sizeof(scene));
	if (strcmp(scene, fc_scene)) {
		weather_out();
		lv_obj_set_hidden(fc_sky, true);
		weather_in();
		weather_there();
	} else {
		fill_forecast_head();		/* the minutes before the rain */
	}
}

/* a tile: an icon and a caption, a word, a detail */
static lv_obj_t *info_tile(lv_obj_t *parent, enum icon_id id, const char *caption, lv_obj_t **ic,
			   lv_obj_t **cap, lv_obj_t **value, lv_obj_t **detail)
{
	lv_obj_t *c = box(parent), *top, *l;

	glass(c, 26, false);
	lv_obj_set_style_pad_hor(c, 18, 0);
	lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(c, 1, 0);
	top = box(c);
	lv_obj_set_width(top, lv_pct(100));
	row_layout(top, LV_FLEX_ALIGN_START, 8);
	*ic = icon(top, id, 22, LV_OPA_COVER);
	l = text(top, f_pill, 191);
	lv_label_set_text(l, caption);
	if (cap)
		*cap = l;
	*value = text(c, f_body_b, LV_OPA_COVER);
	lv_obj_set_style_margin_top(*value, 3, 0);
	*detail = text(c, f_small, 200);
	lv_obj_set_width(*detail, lv_pct(100));
	lv_label_set_long_mode(*detail, LV_LABEL_LONG_MODE_DOTS);
	return c;
}

static void create_forecast(lv_obj_t *scr)
{
	lv_obj_t *row;
	int i;

	forecast_panel = new_page(scr);
	lv_obj_set_clickable(forecast_panel, true);	/* a finger plays with the weather */
	lv_obj_add_event_cb(forecast_panel, on_sky_press, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(forecast_panel, on_sky_press, LV_EVENT_PRESSING, NULL);

	fc_head = text(forecast_panel, f_title, LV_OPA_COVER);
	lv_obj_set_pos(fc_head, EDGE + 6, top_at(f_title, 48));
	fc_sub = text(forecast_panel, f_pill, 230);
	lv_obj_set_pos(fc_sub, EDGE + 7, top_at(f_pill, 78));

	row = fc_row = box(forecast_panel);
	lv_obj_set_pos(row, EDGE, FC_Y);
	lv_obj_set_size(row, PAGE_W, FC_DAYS_H);
	row_layout(row, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);
	for (i = 0; i < FORECAST_DAYS; i++) {
		lv_obj_t *t = fc_tile[i] = box(row), *two;

		lv_obj_set_size(t, 142, FC_DAYS_H);
		glass(t, 28, false);
		lv_obj_set_style_pad_ver(t, 6, 0);
		lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(t, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
				      LV_FLEX_ALIGN_CENTER);
		fc_day[i] = text(t, f_body_b, LV_OPA_COVER);
		fc_icon[i] = lv_image_create(t);
		two = box(t);			/* side by side: the highest, the lowest */
		row_layout(two, LV_FLEX_ALIGN_CENTER, 9);
		fc_high[i] = text(two, f_title, LV_OPA_COVER);
		fc_low[i] = text(two, f_body, 170);
	}
	/* the chips: an icon in the level's colour and a caption, the word, a detail */
	fc_chips = box(forecast_panel);
	lv_obj_set_pos(fc_chips, EDGE, FC_CHIPS_Y);
	lv_obj_set_size(fc_chips, PAGE_W, PAGE_END - FC_CHIPS_Y);
	row_layout(fc_chips, LV_FLEX_ALIGN_START, 12);
	for (i = 0; i < N_CHIPS; i++) {
		static const enum icon_id ic[N_CHIPS] = { IC_ALERT, IC_LEAF, IC_SUN, IC_FLOWER };
		static const char *const cap[N_CHIPS] = { "Vigilance", "Air", "UV", "Pollens" };
		lv_obj_t *c = fc_chip[i] = info_tile(fc_chips, ic[i], cap[i], &fc_chip_ic[i], NULL,
						     &fc_chip_v[i], &fc_chip_d[i]);

		lv_obj_set_height(c, PAGE_END - FC_CHIPS_Y);
		lv_obj_set_flex_grow(c, 1);
		lv_obj_set_hidden(c, true);
	}
	lv_obj_set_hidden(fc_chips, true);

	fc_loading = text(forecast_panel, f_body, 204);
	lv_label_set_text(fc_loading, "Prévisions en cours de chargement…");
	lv_obj_center(fc_loading);
	lv_obj_set_hidden(fc_loading, true);
	lv_timer_create(follow_weather, 1000, NULL);
}

/* ---- the volume capsule --------------------------------------------------------------------- */

static lv_obj_t *vol_panel, *vol_icon, *vol_bar, *vol_value;
static lv_timer_t *vol_hide_timer;
static char alarm_state[64];		/* clock-alarm's state: idle, ringing, snoozed */
static char alarm_next[32];		/* the next alarm, "Mon 07:00", or empty */

#define VOL_Y	22
static void vol_y(void *var, int32_t y)
{
	lv_obj_set_y(var, y);
}

static void vol_gone(lv_anim_t *a)
{
	(void)a;
	lv_obj_set_hidden(vol_panel, true);
}

static void hide_volume(lv_timer_t *t)
{
	(void)t;
	lv_timer_pause(vol_hide_timer);
	if (lag > 1)
		vol_gone(NULL);
	else
		motion(vol_panel, vol_y, VOL_Y, -80, 260, 0, lv_anim_path_ease_in, vol_gone);
}

static void show_volume(int level)
{
	char buf[16];

	lv_bar_set_value(vol_bar, level, LV_ANIM_OFF);
	set_icon_if(vol_icon, icon_get(level == 0 ? IC_MUTE : level < VOLUME_MAX / 2 ?
				       IC_VOLUME_LOW : IC_VOLUME, 24));
	snprintf(buf, sizeof(buf), "%d", level);
	set_text_if(vol_value, buf);
	lv_anim_delete(vol_panel, NULL);
	if (lv_obj_is_hidden(vol_panel) && lag < 2)
		motion(vol_panel, vol_y, -80, VOL_Y, 340, 0, path_ios, NULL);
	else
		vol_y(vol_panel, VOL_Y);
	lv_obj_set_hidden(vol_panel, false);
	lv_obj_move_foreground(vol_panel);	/* over the alarm editor */
	lv_timer_reset(vol_hide_timer);
	lv_timer_resume(vol_hide_timer);
}

static bool cc_is_open(void);
static bool vol_held(void);
static void vol_bars(int level);

/* Show the volume when volume_file changes (not for its state at startup) */
static void check_volume(lv_timer_t *t)
{
	static struct timespec last;
	static bool started;
	struct stat st;
	FILE *f;
	int level = -1;

	(void)t;
	if (stat(volume_file, &st))
		return;
	if (st.st_mtim.tv_sec == last.tv_sec && st.st_mtim.tv_nsec == last.tv_nsec)
		return;
	if (started && vol_held())		/* our own steps coming back: once it's let go */
		return;
	last = st.st_mtim;
	if (!started) {
		started = true;
		return;
	}
	if ((f = fopen(volume_file, "r"))) {
		if (fscanf(f, "%d", &level) != 1)
			level = -1;
		fclose(f);
	}
	if (level < 0)
		return;
	level = LV_MIN(level, VOLUME_MAX);
	vol_bars(level);
	/* a ringing alarm and the control centre have their own bar */
	if (strcmp(alarm_state, "ringing") && !cc_is_open())
		show_volume(level);
}

static void create_volume(lv_obj_t *scr)
{
	vol_panel = box(scr);
	lv_obj_set_size(vol_panel, 340, 54);
	lv_obj_align(vol_panel, LV_ALIGN_TOP_MID, 0, 22);
	glass(vol_panel, 27, false);
	lens_frost(vol_panel);			/* over the time */
	lv_obj_set_style_pad_hor(vol_panel, 22, 0);
	row_layout(vol_panel, LV_FLEX_ALIGN_START, 16);
	lv_obj_set_hidden(vol_panel, true);

	vol_icon = icon(vol_panel, IC_VOLUME, 24, LV_OPA_COVER);
	vol_bar = lv_bar_create(vol_panel);
	lv_obj_remove_style_all(vol_bar);
	lv_obj_set_flex_grow(vol_bar, 1);
	lv_obj_set_height(vol_bar, 8);
	lv_bar_set_range(vol_bar, 0, VOLUME_MAX);
	lv_obj_set_style_radius(vol_bar, 4, 0);
	lv_obj_set_style_bg_color(vol_bar, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(vol_bar, 61, 0);
	lv_obj_set_style_radius(vol_bar, 4, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(vol_bar, lv_color_white(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(vol_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	vol_value = text(vol_panel, f_pill_b, LV_OPA_COVER);
	lv_obj_set_width(vol_value, 38);
	lv_obj_set_style_text_align(vol_value, LV_TEXT_ALIGN_RIGHT, 0);

	vol_hide_timer = lv_timer_create(hide_volume, VOLUME_SHOW_MS, NULL);
	lv_timer_pause(vol_hide_timer);
	check_volume(NULL);
	lv_timer_create(check_volume, 100, NULL);
}

/* ---- the tabs -------------------------------------------------------------------------------
 * The clock is six pages side by side (enum tab). A bar of six big buttons, at the bottom, goes to
 * any of them, and a swipe to the one beside, in the same order. On the clock the bar is away, to
 * leave the face alone: a tap on the screen (or a swipe up) brings it for BAR_MS; so does the
 * control centre, swiped down from any page. Left alone, a page goes back to the clock. */
#define BAR_Y		396
#define BAR_H		76
#define BAR_X		12
#define BAR_CELL	127
#define BAR_MS		6000
static const struct {
	const char *name;
	enum icon_id icon;
	int idle_s;			/* back to the clock after that long untouched; 0: it stays */
} tabs[N_TABS] = {
	[TAB_ALARMS]   = { "Réveils",  IC_BELL,	     30 },
	[TAB_CLOCK]    = { "Horloge",  IC_FACE,	     0 },
	[TAB_WEATHER]  = { "Météo",    IC_CLOUD_SUN, 30 },
	[TAB_MUSIC]    = { "Musique",  IC_NOTE,	     0 },	/* update_media does it */
	[TAB_TIMER]    = { "Minuteur", IC_TIMER,     30 },
	[TAB_SETTINGS] = { "Réglages", IC_GEAR,	     120 },
};
static lv_obj_t *bar, *bar_sel, *bar_ic[N_TABS], *bar_name[N_TABS], *bar_shade;
static int32_t bar_index;		/* its place among the screen's children: over the pages only */
static bool bar_peek;			/* asked for on the clock */

static void open_cc(void);
static void cc_close_now(void);
static bool cc_is_open(void);
static void alarms_in(void);
static void alarms_out(void);
static void timer_in(void);
static void settings_in(void);
static void settings_out(void);
static void open_section(int sec, bool from_clock);
static bool dev_busy(void);
static bool timer_on(void);
static bool st_from_clock;		/* the faces, from a finger held on the clock: back there */

static void bar_y(void *var, int32_t y)
{
	(void)var;
	lv_obj_set_y(bar, y);
	lv_obj_set_style_opa(bar_shade, (lv_opa_t)(255 * (SCREEN_H - y) / (SCREEN_H - BAR_Y)), 0);
}

static void bar_gone(lv_anim_t *a)
{
	(void)a;
	lv_obj_set_hidden(bar, true);
	lv_obj_set_hidden(bar_shade, true);
}

/* there or away, as things are now */
static void bar_update(bool slide)
{
	bool on = tab != TAB_CLOCK || bar_peek || cc_is_open();
	int32_t to = on ? BAR_Y : SCREEN_H;

	if (!bar)
		return;
	if (on) {
		lv_obj_set_hidden(bar, false);
		if (tab == TAB_CLOCK)
			lv_obj_set_hidden(bar_shade, !bar_peek);
	}
	lv_anim_delete(bar, bar_y);
	if (!slide || lag > 1 || lv_obj_get_style_y(bar, LV_PART_MAIN) == to) {
		bar_y(NULL, to);
		if (!on)
			bar_gone(NULL);
		return;
	}
	motion(bar, bar_y, lv_obj_get_style_y(bar, LV_PART_MAIN), to, SLIDE_MS, 0, path_ios, on ? NULL : bar_gone);
}

/* the white drop, on its way: its front runs ahead of its back, so that it stretches, then gathers */
static int32_t sel_from, sel_to;

static void bar_sel_run(void *var, int32_t t)		/* 0-1024 */
{
	int32_t front = sel_from + (sel_to - sel_from) * lv_cubic_bezier(t, 200, 860, 120, 1024) / 1024;
	int32_t back = sel_from + (sel_to - sel_from) * lv_cubic_bezier(t, 460, 380, 200, 1024) / 1024;

	(void)var;
	lv_obj_set_x(bar_sel, LV_MIN(front, back));
	lv_obj_set_width(bar_sel, BAR_CELL + abs(front - back));
}

/* the page we're on, in white */
static void bar_mark(bool slide)
{
	int32_t to = 7 + tab * BAR_CELL;

	if (!bar)
		return;
	for (int i = 0; i < N_TABS; i++) {
		ic_tint(bar_ic[i], i == (int)tab ? 0x1c1c1e : 0);
		lv_obj_set_style_text_color(bar_name[i], lv_color_hex(i == (int)tab ? 0x1c1c1e : 0xffffff), 0);
	}
	lv_anim_delete(bar_sel, bar_sel_run);
	sel_from = lv_obj_get_style_x(bar_sel, LV_PART_MAIN);
	sel_to = to;
	if (!slide || lag > 1 || lv_obj_is_hidden(bar)) {
		bar_sel_run(NULL, 1024);
		return;
	}
	motion(bar_sel, bar_sel_run, 0, 1024, 440, 0, lv_anim_path_linear, NULL);
	icon_pop(bar_ic[tab]);
}

/* x: the new page's, from the side it comes in; the one before goes out at the other. The scene of
 * the weather, over the background, fades with its page. */
static void slide_x(void *var, int32_t x)
{
	static bool spread;
	int32_t w;

	(void)var;
	lag_step();
	lv_obj_set_x(page[tab], x);
	/* its pieces, a little behind it, and the further the more: they gather as it settles */
	if ((spread || x) && !lag && tab != TAB_CLOCK && tab != TAB_MUSIC) {
		spread = x != 0;
		for (uint32_t i = 0; i < lv_obj_get_child_count(page[tab]); i++) {
			lv_obj_t *o = lv_obj_get_child(page[tab], i);
			int32_t at = lv_obj_get_style_x(o, LV_PART_MAIN);

			lv_obj_set_style_translate_x(o, x * ((x > 0 ? at : SCREEN_W - at - lv_obj_get_width(o)) +
							      lv_obj_get_style_y(o, LV_PART_MAIN)) / (4 * SCREEN_W), 0);
		}
	}
	if (tab_was != tab)
		lv_obj_set_x(page[tab_was], x + (tab > tab_was ? -SCREEN_W : SCREEN_W));
	w = LV_MIN(abs(lv_obj_get_x(forecast_panel)), SCREEN_W);
	lv_obj_set_style_image_opa(fc_sky, lv_obj_is_hidden(forecast_panel) ? 0 :
				   (lv_opa_t)(255 * (SCREEN_W - w) / SCREEN_W), 0);
}

static void slide_done(lv_anim_t *a)
{
	if (a)
		lag_end();
	slide_x(NULL, 0);
	if (tab_was != tab) {
		lv_obj_set_hidden(page[tab_was], true);
		lv_obj_set_x(page[tab_was], 0);
		if (tab_was == TAB_WEATHER)
			lv_obj_set_hidden(fc_sky, true);
		tab_was = tab;
	}
	if (tab == TAB_WEATHER)
		weather_there();
}

static bool sliding(void)
{
	return lv_anim_get(page, slide_x) != NULL;
}

static void go_to(enum tab t, bool slide)
{
	settle();
	alarms_out();				/* what covers the pages goes */
	settings_out();
	cc_close_now();
	bar_peek = false;
	if (t == tab) {
		bar_update(slide);
		return;
	}
	if (sliding()) {			/* still on its way: it's there */
		lv_anim_delete(page, slide_x);
		lag_stop();
		slide_done(NULL);
	}
	if (tab == TAB_WEATHER)
		weather_out();
	tab_was = tab;
	tab = t;
	lv_obj_set_hidden(page[t], false);
	if (t == TAB_WEATHER)
		weather_in();
	else if (t == TAB_ALARMS)
		alarms_in();
	else if (t == TAB_TIMER)
		timer_in();
	else if (t == TAB_SETTINGS)
		settings_in();
	else if (t == TAB_CLOCK)
		update_face(NULL);
	else
		update_progress();
	bar_mark(slide);
	bar_update(slide);
	if (!slide || lag > 1) {
		slide_done(NULL);
		return;
	}
	lag_start();
	motion(page, slide_x, tab > tab_was ? SCREEN_W : -SCREEN_W, 0, SLIDE_MS, 0, path_ios, slide_done);
}

/* what a view opens over */
static lv_obj_t *beneath(lv_obj_t *v)
{
	if (v == al_edit)
		return al_list;
	if (v != st_sub)
		return al_edit;
	if (!st_from_clock)
		return st;
	/* from the clock and back to it: the settings' page isn't seen */
	lv_obj_set_hidden(st, true);
	lv_obj_set_hidden(home, false);
	return home;
}

/* it's there, or gone */
static void pushed(bool in)
{
	if (under == home) {
		lv_obj_set_hidden(home, tab != TAB_CLOCK);
		lv_obj_set_hidden(st, tab != TAB_SETTINGS);
		bar_update(false);
		if (!in)
			st_from_clock = false;
	}
}

/* chosen by hand: away from the music, it doesn't come back until the next track */
static void choose_tab(enum tab t)
{
	if (t == TAB_CLOCK || tab == TAB_MUSIC)
		np_dismissed = true;
	if (t == TAB_MUSIC) {
		np_dismissed = false;
		np_inactive_since = 0;
	}
	go_to(t, true);
}

static void on_bar(lv_event_t *e)
{
	choose_tab((enum tab)(intptr_t)lv_event_get_user_data(e));
}

/* Swipes, on any page: to the page beside, or down for the control centre. A swipe isn't also a tap
 * on what it started on. */
static void on_swipe(lv_event_t *e)
{
	lv_indev_t *indev = lv_indev_active();
	lv_dir_t dir = lv_indev_get_gesture_dir(indev);

	(void)e;
	if (dir == LV_DIR_TOP && tab != TAB_CLOCK)
		return;
	lv_indev_wait_release(indev);
	if (dir == LV_DIR_LEFT && tab + 1 < N_TABS) {
		choose_tab(tab + 1);
	} else if (dir == LV_DIR_RIGHT && tab > 0) {
		choose_tab(tab - 1);
	} else if (dir == LV_DIR_BOTTOM) {
		open_cc();
	} else if (dir == LV_DIR_TOP) {
		bar_peek = true;
		bar_update(true);
	}
}

/* a tap on the clock: the bar, or away with it */
static void on_tap(lv_event_t *e)
{
	(void)e;
	if (tab != TAB_CLOCK)
		return;
	bar_peek = !bar_peek;
	bar_update(true);
}

/* a finger that stays on the clock: the faces, to choose another */
static void on_hold(lv_event_t *e)
{
	(void)e;
	if (tab != TAB_CLOCK)
		return;
	lv_indev_wait_release(lv_indev_active());
	open_section(0, true);
}

/* left alone: back to the clock, unless there's something to watch */
static void check_tabs(lv_timer_t *t)
{
	uint32_t alone = lv_display_get_inactive_time(NULL), most = tabs[tab].idle_s * 1000;

	(void)t;
	if (bar_peek && alone > BAR_MS) {
		bar_peek = false;
		bar_update(true);
	}
	if (tab == TAB_ALARMS && !lv_obj_is_hidden(al_snd))
		most = LISTEN_IDLE_MS;
	if (!most || alone < most || (tab == TAB_TIMER && timer_on()) || (tab == TAB_SETTINGS && dev_busy()))
		return;
	go_to(TAB_CLOCK, home_layout_done != NULL && lv_obj_is_hidden(ns_panel));
}

static void create_bar(lv_obj_t *scr)
{
	lv_obj_t *c;

	/* on the clock, what's under it fades */
	bar_shade = box(home);
	lv_obj_set_pos(bar_shade, 0, SCREEN_H - 220);
	lv_obj_set_size(bar_shade, SCREEN_W, 220);
	lv_obj_set_style_bg_color(bar_shade, lv_color_black(), 0);
	lv_obj_set_style_bg_grad_color(bar_shade, lv_color_black(), 0);
	lv_obj_set_style_bg_grad_dir(bar_shade, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(bar_shade, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_main_opa(bar_shade, 0, 0);
	lv_obj_set_style_bg_grad_opa(bar_shade, 215, 0);
	lv_obj_set_style_bg_main_stop(bar_shade, 0, 0);
	lv_obj_set_style_bg_grad_stop(bar_shade, 150, 0);
	lv_obj_set_hidden(bar_shade, true);

	bar = box(scr);
	lv_obj_set_pos(bar, BAR_X, SCREEN_H);
	lv_obj_set_size(bar, SCREEN_W - 2 * BAR_X, BAR_H);
	glass(bar, BAR_H / 2, false);
	lens_frost(bar);
	lv_obj_remove_style(bar, &st_glass_pressed, LV_STATE_PRESSED);
	lv_obj_set_clickable(bar, true);		/* between two buttons: nothing */
	lv_obj_set_ext_click_area(bar, 10);
	lv_obj_set_hidden(bar, true);
	bar_sel = box(bar);
	lv_obj_set_pos(bar_sel, 7 + tab * BAR_CELL, 6);
	lv_obj_set_size(bar_sel, BAR_CELL, BAR_H - 12);
	lv_obj_set_style_radius(bar_sel, (BAR_H - 12) / 2, 0);
	lv_obj_set_style_bg_color(bar_sel, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(bar_sel, 240, 0);
	for (int i = 0; i < N_TABS; i++) {
		c = box(bar);
		lv_obj_set_pos(c, 7 + i * BAR_CELL, 0);
		lv_obj_set_size(c, BAR_CELL, BAR_H);
		lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_clickable(c, true);
		lv_obj_set_ext_click_area(c, 10);	/* down to the edge of the screen */
		lv_obj_set_style_opa(c, 150, LV_STATE_PRESSED);
		lv_obj_add_event_cb(c, on_bar, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		bar_ic[i] = icon(c, tabs[i].icon, 28, LV_OPA_COVER);
		bar_name[i] = text(c, ui_font(BOLD, 18), LV_OPA_COVER);
		lv_label_set_text(bar_name[i], tabs[i].name);
	}
	bar_index = lv_obj_get_index(bar);
	bar_mark(false);
	lv_timer_create(check_tabs, 500, NULL);
}

/* ---- settings ----------------------------------------------------------------------------- */

/* The backgrounds offered: the picture, the time of day's, then backs[] */
#define N_BGS	(2 + N_BACKS)

static const char *bg_key(int b)
{
	return b >= 2 ? backs[b - 2].key : b ? "auto" : "wallpaper";
}

static const char *bg_name(int b)
{
	return b >= 2 ? backs[b - 2].name : b ? "Auto" : "Image";
}

static int bg_get(void)
{
	return fixed_moment >= 0 ? fixed_moment + 2 : bg_wallpaper ? 0 : 1;
}

static void bg_set(int b)
{
	fixed_moment = b >= 2 ? b - 2 : -1;
	bg_wallpaper = b == 0;
}

static void load_conf(void)
{
	char line[300];
	FILE *f = fopen(conf_file, "r");
	int i;

	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (!strcmp(line, "TIME_FORMAT=12"))
			time_12h = true;
		else if (!strcmp(line, "TIME_FORMAT=24"))
			time_12h = false;
		else if (!strcmp(line, "ICON_STYLE=ha"))
			icon_style = STYLE_HA;
		else if (!strcmp(line, "ICON_STYLE=line"))
			icon_style = STYLE_LINE;
		else if (!strcmp(line, "GLASS=liquid"))
			glass_liquid = true;
		else if (!strcmp(line, "GLASS=frosted"))
			glass_liquid = false;
		else if (!strncmp(line, "MEDIA_CTL=", 10) && line[10])
			snprintf(media_ctl, sizeof(media_ctl), "%s", line + 10);
		else if (!strncmp(line, "WALLPAPER=", 10) && line[10])
			snprintf(wallpaper_file, sizeof(wallpaper_file), "%s", line + 10);
		else if (!strncmp(line, "WALLPAPER_NIGHT=", 16))
			snprintf(night_file, sizeof(night_file), "%s", line + 16);
		else if (!strncmp(line, "NIGHT_DARK=", 11))
			night_dark = atoi(line + 11);
		else if (!strncmp(line, "NIGHT_IDLE_MIN=", 15) && atoi(line + 15) > 0)
			night_idle_min = atoi(line + 15);
		else if (!strncmp(line, "NIGHT_SCREEN=", 13)) {
			int h1, m1, h2, m2;

			if (sscanf(line + 13, "%d:%d-%d:%d", &h1, &m1, &h2, &m2) == 4 &&
			    h1 >= 0 && h1 < 24 && h2 >= 0 && h2 < 24 && m1 >= 0 && m1 < 60 &&
			    m2 >= 0 && m2 < 60) {
				ns_from = h1 * 60 + m1;
				ns_to = h2 * 60 + m2;
			} else {
				ns_from = ns_to = 0;	/* "off", or unreadable */
				if (strcmp(line + 13, "off"))
					fprintf(stderr, "clockface: unknown %s, no night screen\n",
						line);
			}
		} else if (!strncmp(line, "NIGHT_SCREEN_TOUCH_S=", 21) && atoi(line + 21) > 0)
			ns_touch_s = atoi(line + 21);
		else if (!strncmp(line, "BACKGROUND=", 11)) {
			bg_set(1);
			for (i = 0; i < N_BGS; i++)
				if (!strcmp(line + 11, bg_key(i)))
					bg_set(i);
		} else if (!strncmp(line, "ICON_STYLE=", 11))
			fprintf(stderr, "clockface: unknown %s\n", line);
	}
	fclose(f);
}

/*
 * What's chosen in Réglages, in choices_file: only what differs from clockface.conf, so that a
 * setting nobody touched keeps following it.
 *   face=liquide      faces[].key
 *   colour=ff9f0a     none: the face's own
 *   background=, glass=, icons=, night=   as BACKGROUND, GLASS, ICON_STYLE, NIGHT_SCREEN
 *   sky=, rain=, summary=   0: no living weather, no rain in the pill, no morning's summary
 *   stars=, starlight=      1: the night screen is the sky above; how bright: low, medium, high
 * The dashboard's choices come the same way: clock-agent writes them there (look.go), and
 * watch_choices applies them. What's in use, and what there is to choose from, is in look_file.
 */
static struct {
	int bg, liquid, icons, from, to;
} conf_was;			/* clockface.conf's */
static struct stat choices_st;	/* choices_file when it was last read or written here */

static void publish_look(void);

static void save_choices(void)
{
	char tmp[300];
	FILE *f;

	snprintf(tmp, sizeof(tmp), "%s.tmp", choices_file);	/* not clock-agent's .new */
	if (!(f = fopen(tmp, "w")))
		return;
	fprintf(f, "face=%s\n", faces[face_id].key);
	if (face_colour)
		fprintf(f, "colour=%06x\n", (unsigned)face_colour);
	if (bg_get() != conf_was.bg)
		fprintf(f, "background=%s\n", bg_key(bg_get()));
	if (glass_liquid != conf_was.liquid)
		fprintf(f, "glass=%s\n", glass_liquid ? "liquid" : "frosted");
	if ((int)icon_style != conf_was.icons)
		fprintf(f, "icons=%s\n", icon_style == STYLE_HA ? "ha" : "line");
	if (ns_from != conf_was.from || ns_to != conf_was.to) {
		if (ns_from == ns_to)
			fprintf(f, "night=off\n");
		else
			fprintf(f, "night=%02d:%02d-%02d:%02d\n", ns_from / 60, ns_from % 60, ns_to / 60, ns_to % 60);
	}
	fprintf(f, "sky=%d\nrain=%d\nsummary=%d\nstars=%d\nstarlight=%s\nremote=%d\nmic=%d\n", show_sky,
		show_rain, show_summary, show_stars, star_light_keys[star_light], afar_ok, mic_ok);
	if (fclose(f) == 0 && rename(tmp, choices_file) == 0)
		stat(choices_file, &choices_st);
	publish_look();
}

static void load_choices(void)
{
	char line[100], *v;
	FILE *f;

	/* what the file doesn't say is as in clockface.conf */
	face_id = FACE_LIQUID;
	face_colour = 0;
	bg_set(conf_was.bg);
	glass_liquid = conf_was.liquid;
	icon_style = conf_was.icons;
	ns_from = conf_was.from;
	ns_to = conf_was.to;
	show_sky = show_rain = show_summary = true;
	show_stars = false;
	afar_ok = true;
	mic_ok = false;
	star_light = 1;
	memset(&choices_st, 0, sizeof(choices_st));
	stat(choices_file, &choices_st);
	if (!(f = fopen(choices_file, "r")))
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (!(v = strchr(line, '=')))
			continue;
		*v++ = 0;
		if (!strcmp(line, "face")) {
			for (int i = 0; i < N_FACES; i++)
				if (!strcmp(v, faces[i].key))
					face_id = i;
		} else if (!strcmp(line, "colour")) {
			face_colour = strtoul(v, NULL, 16) & 0xffffff;
		} else if (!strcmp(line, "background")) {
			for (int i = 0; i < N_BGS; i++)
				if (!strcmp(v, bg_key(i)))
					bg_set(i);
		} else if (!strcmp(line, "glass")) {
			glass_liquid = strcmp(v, "frosted") != 0;
		} else if (!strcmp(line, "icons")) {
			icon_style = !strcmp(v, "ha") ? STYLE_HA : STYLE_LINE;
		} else if (!strcmp(line, "night")) {
			int h1, m1, h2, m2;

			if (!strcmp(v, "off"))
				ns_from = ns_to = 0;
			else if (sscanf(v, "%d:%d-%d:%d", &h1, &m1, &h2, &m2) == 4 && h1 >= 0 && h1 < 24 &&
				 h2 >= 0 && h2 < 24 && m1 >= 0 && m1 < 60 && m2 >= 0 && m2 < 60) {
				ns_from = h1 * 60 + m1;
				ns_to = h2 * 60 + m2;
			}
		} else if (!strcmp(line, "sky")) {
			show_sky = atoi(v);
		} else if (!strcmp(line, "rain")) {
			show_rain = atoi(v);
		} else if (!strcmp(line, "summary")) {
			show_summary = atoi(v);
		} else if (!strcmp(line, "stars")) {
			show_stars = atoi(v);
		} else if (!strcmp(line, "remote")) {
			afar_ok = atoi(v);
		} else if (!strcmp(line, "mic")) {
			mic_ok = atoi(v);
		} else if (!strcmp(line, "starlight")) {
			for (int i = 0; i < N_LIGHTS; i++)
				if (!strcmp(v, star_light_keys[i]))
					star_light = i;
		}
	}
	fclose(f);
}

/* ---- alarms ------------------------------------------------------------------------------- */

static lv_obj_t *al_bell, *al_ring_l, *al_again_l;
static int snooze_min;			/* how long Répéter waits, minutes (clock-alarm's snooze=) */
static char al_alarm_text[128];		/* the bell's text, when the timer or a nap doesn't take it */
static int al_ringing_n;		/* the alarm ringing: 0 is the nap */
static void al_pill_refresh(void);
static bool timer_or_nap_tap(void);

static void alarm_command(const char *cmd)
{
	if (fork() == 0) {
		execl(ALARM_CTL, ALARM_CTL, cmd, (char *)NULL);
		_exit(127);
	}
}

static void open_summary(void);
static void dawn_release(void);

/* the alarm has been stopped, by hand: the day ahead (not after a nap, alarm 0) */
static void alarm_stopped(void)
{
	if (al_ringing_n < 1 || !show_summary)
		return;
	dawn_release();			/* its light, over the summary otherwise */
	open_summary();
}

static void on_alarm_button(lv_event_t *e)
{
	const char *cmd = lv_event_get_user_data(e);

	alarm_command(cmd);
	lv_obj_set_hidden(alarm_panel, true);	/* clock-alarm confirms through alarm_file */
	if (!strcmp(cmd, "stop"))
		alarm_stopped();
}

/* The bell: stops a snoozed alarm, otherwise opens the alarm list */
static void on_bell_tap(lv_event_t *e)
{
	(void)e;
	if (!strcmp(alarm_state, "snoozed")) {
		alarm_command("stop");
		alarm_stopped();
	} else if (!timer_or_nap_tap())
		choose_tab(TAB_ALARMS);
}

/* "HH:MM" (24 h) in the clock face's format */
static void fmt_hm(char *out, size_t len, const char *hm)
{
	int h, m;

	if (sscanf(hm, "%d:%d", &h, &m) != 2) {
		snprintf(out, len, "%s", hm);
		return;
	}
	if (time_12h)
		snprintf(out, len, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
	else
		snprintf(out, len, "%02d:%02d", h, m);
}

static bool file_changed(const char *path, struct timespec *last)
{
	struct stat st;

	if (stat(path, &st))
		return false;
	if (st.st_mtim.tv_sec == last->tv_sec && st.st_mtim.tv_nsec == last->tv_nsec)
		return false;
	*last = st.st_mtim;
	return true;
}

static time_t next_alarm_time(void);

static void load_snooze(void)
{
	char v[16];

	kv_get(alarms_file, "snooze", v, sizeof(v));
	snooze_min = atoi(v);
	if (snooze_min < 1 || snooze_min > 60)
		snooze_min = 9;			/* clock-alarm's, until chosen */
}

/* how long until t: "dans 7 h 30", "dans 45 min", "dans 2 j 4 h". Rounded up to the minute, so
 * it agrees with the time shown (at 18:40:30, 07:00 is in 12 h 20). */
static void fmt_until(char *out, size_t len, time_t t)
{
	long m = (long)(t - now_s() + 59) / 60;

	if (m < 1)
		snprintf(out, len, "maintenant");
	else if (m < 60)
		snprintf(out, len, "dans %ld min", m);
	else if (m < 1440 && m % 60)
		snprintf(out, len, "dans %ld h %02ld", m / 60, m % 60);
	else if (m < 1440)
		snprintf(out, len, "dans %ld h", m / 60);
	else if (m % 1440 >= 60)
		snprintf(out, len, "dans %ld j %ld h", m / 1440, m % 1440 / 60);
	else
		snprintf(out, len, "dans %ld j", m / 1440);
}

static void update_alarm(lv_timer_t *t)
{
	static struct timespec last_state, last_next;
	char *next = alarm_next;
	static long snooze_until;
	bool changed = false;
	char line[64], buf[128], hm[16];
	FILE *f;

	(void)t;
	if (file_changed(alarm_file, &last_state) && (f = fopen(alarm_file, "r"))) {
		alarm_state[0] = 0;
		snooze_until = 0;
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\n")] = 0;
			if (!strncmp(line, "state=", 6))
				snprintf(alarm_state, sizeof(alarm_state), "%s", line + 6);
			else if (!strncmp(line, "snooze_until=", 13))
				snooze_until = atol(line + 13);
			else if (!strncmp(line, "alarm=", 6))
				al_ringing_n = atoi(line + 6);
		}
		fclose(f);
		changed = true;
	}
	if (file_changed(alarm_next_file, &last_next) && (f = fopen(alarm_next_file, "r"))) {
		if (!fgets(next, sizeof(alarm_next), f))
			next[0] = 0;
		next[strcspn(next, "\n")] = 0;
		fclose(f);
		changed = true;
	}
	/* ringing: the full-screen view, above everything */
	if (changed && !strcmp(alarm_state, "ringing")) {
		set_text_if(al_ring_l, al_ringing_n == 0 ? "Sieste" : "Réveil");
		load_snooze();
		snprintf(buf, sizeof(buf), "Répéter · %d min", snooze_min);
		set_text_if(al_again_l, buf);
		lv_obj_set_hidden(vol_panel, true);
		cc_close_now();
		lv_obj_set_hidden(alarm_panel, false);
		lv_obj_move_foreground(alarm_panel);
	} else if (changed) {
		lv_obj_set_hidden(alarm_panel, true);
	}

	/* the bell: "Rappel · 07:39" while snoozed, or how long until the next alarm ("dans
	 * 7 h 30"), which moves on by itself */
	buf[0] = 0;
	if (!strcmp(alarm_state, "snoozed") && snooze_until) {
		time_t u = snooze_until;
		struct tm tm;

		localtime_r(&u, &tm);
		strftime(hm, sizeof(hm), "%H:%M", &tm);
		fmt_hm(line, sizeof(line), hm);
		snprintf(buf, sizeof(buf), "Rappel · %s", line);
	} else {
		time_t at = next_alarm_time();

		if (at)
			fmt_until(buf, sizeof(buf), at);
	}
	snprintf(al_alarm_text, sizeof(al_alarm_text), "%s", *buf ? buf : "Aucun réveil");
	al_pill_refresh();
}

/* ---- the alarm editor ---------------------------------------------------------------------
 * Long-press the clock (or tap the bell) for the list of alarms: each with its time, days and
 * sound, and an on / off switch; a tap on one to change it. The editor has the time wheels on
 * the left and two big rows on the right, Jours and Son, each opening a screen of big
 * choices. The sound is the alarm's own: "all" (every wake sound in turn), a wake sound (a file
 * in wake_dir without .wav), "music" (the Deezer playlist set in Home Assistant, through Music
 * Assistant) or "radio:ID" (a station of radios.conf). Changes go through `clock-alarm set`,
 * which keeps Home Assistant's helpers in step when there are some; the list reads
 * clock-alarm's copy of them (alarms_file).
 */
static const char *const day_names[] = { "Every day", "Weekdays", "Weekends", "Once" };
static const char *const day_labels[] = { "Tous les jours", "En semaine", "Le week-end",
					  "Une fois" };
#define N_DAYS		(sizeof(day_names) / sizeof(day_names[0]))
#define SOUND_LEN	112

static struct {
	bool on;
	int h, m, days;		/* 24 h; days indexes day_names */
	char sound[SOUND_LEN];
} alarms[N_ALARMS];

/* the dawn's length in minutes (clock-alarm's dawn=), 0 for none */
static int dawn_min;

/* the radios, from radios.conf (id|category|name|stream), and their categories in the order
 * they first come; those in "Sonneries" (cat -1: France Inter's news, a podcast) go with the
 * wake sounds */
#define MAX_RADIOS	64
#define MAX_CATS	10
static struct {
	char id[40], name[48];
	int cat;
} radios[MAX_RADIOS];
static char radio_cats[MAX_CATS][24];
static int n_radios, n_cats;
static char radios_file[300];

/* the wake sounds: file names without .wav, sorted */
#define MAX_WAKE	4
static char wake_names[MAX_WAKE][96];
static int n_wake;
static bool have_music;		/* Home Assistant set up: the alarm can play Music Assistant */

static lv_obj_t *al_time[N_ALARMS], *al_days[N_ALARMS], *al_sound[N_ALARMS],
	*al_sound_ic[N_ALARMS], *al_switch[N_ALARMS];
static lv_obj_t *al_edit_title, *al_hour, *al_min, *al_ampm, *al_edit_days_l,
	*al_edit_sound_l, *al_edit_sound_ic;
static lv_obj_t *al_days_pick, *al_day[N_DAYS];
static int al_editing, al_edit_days;
static char al_edit_sound[SOUND_LEN];
static struct timespec al_file_time;

/* a string into a buffer, cut to fit */
static void scopy(char *d, size_t n, const char *s)
{
	size_t k = strlen(s);

	if (k >= n)
		k = n - 1;
	memcpy(d, s, k);
	d[k] = 0;
}

static int cmp_str(const void *a, const void *b)
{
	return strcmp(a, b);
}

static void find_wake_sounds(void)
{
	DIR *d = opendir(wake_dir);
	struct dirent *e;
	size_t len;

	n_wake = 0;
	if (!d)
		return;
	while ((e = readdir(d)) && n_wake < MAX_WAKE) {
		len = strlen(e->d_name);
		if (len < 5 || len > 95 || strcmp(e->d_name + len - 4, ".wav"))
			continue;
		snprintf(wake_names[n_wake], sizeof(wake_names[0]), "%.*s", (int)(len - 4), e->d_name);
		n_wake++;
	}
	closedir(d);
	qsort(wake_names, n_wake, sizeof(wake_names[0]), cmp_str);
}

/* "2-Réveil brutal" -> "Réveil brutal" */
static const char *wake_label(const char *name)
{
	const char *p = name;

	while (*p >= '0' && *p <= '9')
		p++;
	return *p == '-' && p != name ? p + 1 : name;
}

static bool radio_id_ok(const char *s)
{
	size_t n = strlen(s);

	if (!n || n >= sizeof(radios[0].id))
		return false;
	for (; *s; s++)
		if (!isalnum((unsigned char)*s))
			return false;
	return true;
}

static void load_radios(void)
{
	char line[600], *f[4], *p;
	FILE *fp = fopen(radios_file, "r");
	int k, c;

	n_radios = n_cats = 0;
	if (!fp)
		return;
	while (n_radios < MAX_RADIOS && fgets(line, sizeof(line), fp)) {
		line[strcspn(line, "\r\n")] = 0;
		if (*line == '#')
			continue;
		for (k = 0, p = line; k < 4 && p; k++) {
			f[k] = p;
			if ((p = strchr(p, '|')))
				*p++ = 0;
		}
		if (k < 4 || !radio_id_ok(f[0]) || !*f[1] || !*f[2] || !*f[3])
			continue;
		for (c = 0; c < n_cats && strcmp(radio_cats[c], f[1]); c++)
			;
		if (!strcmp(f[1], "Sonneries"))
			c = -1;
		else if (c == n_cats) {
			if (n_cats == MAX_CATS)
				continue;
			snprintf(radio_cats[n_cats++], sizeof(radio_cats[0]), "%s", f[1]);
		}
		snprintf(radios[n_radios].id, sizeof(radios[0].id), "%s", f[0]);
		snprintf(radios[n_radios].name, sizeof(radios[0].name), "%s", f[2]);
		radios[n_radios++].cat = c;
	}
	fclose(fp);
}

/* "radio:ID" -> its index in radios, else -1 */
static int find_radio(const char *sound)
{
	int i;

	if (strncmp(sound, "radio:", 6))
		return -1;
	for (i = 0; i < n_radios; i++)
		if (!strcmp(radios[i].id, sound + 6))
			return i;
	return -1;
}

/* what a sound is called on the screen, and its icon */
static const char *sound_label(const char *s, enum icon_id *ic)
{
	int r;

	*ic = IC_BELL;
	if (!strncmp(s, "radio:", 6)) {
		*ic = IC_RADIO;
		r = find_radio(s);
		return r >= 0 ? radios[r].name : "Radio";
	}
	if (!strcmp(s, "music")) {
		*ic = IC_NOTE;
		return "Deezer";
	}
	if (!*s || !strcmp(s, "all") || n_wake == 0)
		return n_wake > 1 ? "Toutes les sonneries" : "Sonnerie";
	return wake_label(s);
}

/* selected: solid white with dark text; not: glass */
static void pill_selected(lv_obj_t *b, bool sel, bool enabled)
{
	lv_obj_set_style_bg_main_opa(b, sel ? 240 : 64, 0);
	lv_obj_set_style_bg_grad_opa(b, sel ? 240 : 28, 0);
	lv_obj_set_style_bg_grad_color(b, lv_color_white(), 0);
	lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_hex(sel ? 0x1c1c1e : 0xffffff), 0);
	lv_obj_set_style_opa(b, enabled ? LV_OPA_COVER : 110, 0);
	glass_fill(b, sel);
	/* nothing shows through the white: without the frosting its corners stay smooth */
	if (sel)
		lv_obj_set_style_blur_radius(b, 0, 0);
	else
		lv_obj_remove_local_style_prop(b, LV_STYLE_BLUR_RADIUS, 0);
}

static void alarm_setting(const char *what, const char *value)
{
	if (fork() == 0) {
		execl(ALARM_CTL, ALARM_CTL, what, value, (char *)NULL);
		_exit(127);
	}
}

static void alarm_set(int n)	/* clock-alarm set N on|off HH:MM DAYS SOUND */
{
	char num[12], hm[8];

	snprintf(num, sizeof(num), "%d", n + 1);
	snprintf(hm, sizeof(hm), "%02d:%02d", alarms[n].h, alarms[n].m);
	if (fork() == 0) {
		execl(ALARM_CTL, ALARM_CTL, "set", num, alarms[n].on ? "on" : "off", hm,
		      day_names[alarms[n].days], *alarms[n].sound ? alarms[n].sound : "all",
		      (char *)NULL);
		_exit(127);
	}
}

/* alarms_file lines: alarmN=on|off HH:MM Every_day, dawn=MIN, wake=SOUND (the sound of alarms
 * without their own: what the settings chose before each alarm had one) and wakeN=SOUND */
static void load_alarms(void)
{
	char line[200], onoff[8], days[32], global[SOUND_LEN] = "all", own[N_ALARMS][SOUND_LEN];
	FILE *f = fopen(alarms_file, "r");
	int n, h, m, i;

	if (!f)
		return;
	memset(own, 0, sizeof(own));
	dawn_min = 0;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (!strncmp(line, "dawn=", 5)) {
			dawn_min = atoi(line + 5);
			if (dawn_min < 0 || dawn_min > 60)
				dawn_min = 0;
			continue;
		}
		if (!strncmp(line, "wake=", 5)) {
			scopy(global, sizeof(global), line + 5);
			continue;
		}
		if (sscanf(line, "wake%d=", &n) == 1 && n >= 1 && n <= N_ALARMS && strchr(line, '=')) {
			scopy(own[n - 1], sizeof(own[0]), strchr(line, '=') + 1);
			continue;
		}
		if (sscanf(line, "alarm%d=%7s %d:%d %31s", &n, onoff, &h, &m, days) != 5 ||
		    n < 1 || n > N_ALARMS)
			continue;
		n--;
		alarms[n].on = !strcmp(onoff, "on");
		alarms[n].h = h;
		alarms[n].m = m;
		for (i = 0; days[i]; i++)
			if (days[i] == '_')
				days[i] = ' ';
		for (i = 0; i < (int)N_DAYS; i++)
			if (!strcmp(days, day_names[i]))
				alarms[n].days = i;
	}
	fclose(f);
	for (i = 0; i < N_ALARMS; i++) {
		scopy(alarms[i].sound, SOUND_LEN, *own[i] ? own[i] : global);
		/* a radio turned off since (radios.conf): it rings with every wake sound, and
		 * clock-alarm would refuse the radio with the alarm's next change */
		if (!strncmp(alarms[i].sound, "radio:", 6) && find_radio(alarms[i].sound) < 0)
			strcpy(alarms[i].sound, "all");
	}
}

static void fill_alarm_list(void)
{
	char hm[8], buf[16];
	enum icon_id ic;
	const char *s;
	int i;

	for (i = 0; i < N_ALARMS; i++) {
		snprintf(hm, sizeof(hm), "%02d:%02d", alarms[i].h, alarms[i].m);
		fmt_hm(buf, sizeof(buf), hm);
		set_text_if(al_time[i], buf);
		set_text_if(al_days[i], day_labels[alarms[i].days]);
		s = sound_label(alarms[i].sound, &ic);
		set_text_if(al_sound[i], s);
		set_icon_if(al_sound_ic[i], icon_get(ic, 22));
		lv_obj_set_style_text_opa(al_time[i], alarms[i].on ? LV_OPA_COVER : 115, 0);
		lv_obj_set_style_text_opa(al_days[i], alarms[i].on ? 230 : 102, 0);
		lv_obj_set_style_text_opa(al_sound[i], alarms[i].on ? 179 : 90, 0);
		lv_obj_set_style_image_opa(al_sound_ic[i], alarms[i].on ? 179 : 90, 0);
		lv_obj_set_state(al_switch[i], LV_STATE_CHECKED, alarms[i].on);
	}
}

/* The three alarms are a page; what opens from it covers the screen: one alarm (al_edit), then its
 * days (al_days_pick) or its sound (al_snd) */
static void alarms_in(void)
{
	load_radios();
	find_wake_sounds();
	load_alarms();
	fill_alarm_list();
}

/* the editor away, without saving */
static void alarms_out(void)
{
	if (!al_edit)
		return;
	settle();
	if (!lv_obj_is_hidden(al_snd))
		alarm_setting("preview", "off");
	lv_obj_set_hidden(al_edit, true);
	lv_obj_set_hidden(al_days_pick, true);
	lv_obj_set_hidden(al_snd, true);
}

static void on_alarm_switch(lv_event_t *e)
{
	int n = (int)(intptr_t)lv_event_get_user_data(e);

	alarms[n].on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
	fill_alarm_list();
	alarm_set(n);
}

/* the editor's two rows: the days and the sound chosen so far */
static void show_edit_values(void)
{
	enum icon_id ic;

	set_text_if(al_edit_days_l, day_labels[al_edit_days]);
	set_text_if(al_edit_sound_l, sound_label(al_edit_sound, &ic));
	set_icon_if(al_edit_sound_ic, icon_get(ic, 24));
}

static void edit_alarm(int n)
{
	int h = alarms[n].h;

	al_editing = n;
	al_edit_days = alarms[n].days;
	scopy(al_edit_sound, sizeof(al_edit_sound), alarms[n].sound);
	lv_label_set_text_fmt(al_edit_title, "Réveil %d", n + 1);
	if (time_12h) {
		lv_roller_set_selected(al_hour, (h % 12 ? h % 12 : 12) - 1, LV_ANIM_OFF);
		lv_roller_set_selected(al_ampm, h >= 12, LV_ANIM_OFF);
	} else {
		lv_roller_set_selected(al_hour, h, LV_ANIM_OFF);
	}
	lv_roller_set_selected(al_min, alarms[n].m, LV_ANIM_OFF);
	show_edit_values();
	push(al_edit);
}

static void on_alarm_row(lv_event_t *e)
{
	edit_alarm((int)(intptr_t)lv_event_get_user_data(e));
}

static void on_edit_cancel(lv_event_t *e)
{
	(void)e;
	pop(al_edit);
}

/* Save: the new time, days and sound, and the alarm switched on */
static void on_edit_save(lv_event_t *e)
{
	int n = al_editing, h = lv_roller_get_selected(al_hour);

	(void)e;
	if (time_12h)
		h = (h + 1) % 12 + (lv_roller_get_selected(al_ampm) ? 12 : 0);
	alarms[n].h = h;
	alarms[n].m = lv_roller_get_selected(al_min);
	alarms[n].days = al_edit_days;
	scopy(alarms[n].sound, SOUND_LEN, al_edit_sound);
	alarms[n].on = true;
	alarm_set(n);
	fill_alarm_list();
	pop(al_edit);
}

/* ---- the days: four big choices; a tap picks one and goes back to the editor ---- */
static void open_days_pick(lv_event_t *e)
{
	int i;

	(void)e;
	for (i = 0; i < (int)N_DAYS; i++)
		pill_selected(al_day[i], i == al_edit_days, true);
	push(al_days_pick);
}

static void on_days_back(lv_event_t *e)
{
	(void)e;
	pop(al_days_pick);
}

static void on_day_pick(lv_event_t *e)
{
	al_edit_days = (int)(intptr_t)lv_event_get_user_data(e);
	pop(al_days_pick);
	show_edit_values();
}

/* ---- the sound: a category at the top (Sonneries, then the radios' own), its sounds as big
 * tiles; a tap picks one and plays a few seconds of it (clock-alarm preview). Without radios
 * there's nothing to choose at the top: the tiles take its place, and are taller ---- */
#define SND_CATS_H	(n_cats ? 60 + 14 : 0)
#define SND_TILES_H	(248 + 74 - SND_CATS_H)
#define MAX_TILES	24
static lv_obj_t *snd_cat[MAX_CATS + 1], *snd_tiles, *snd_tile[MAX_TILES], *snd_hint;
static char snd_tile_sound[MAX_TILES][SOUND_LEN];
static int n_tiles;

static void show_tiles_selected(void)
{
	int i;

	for (i = 0; i < n_tiles; i++)
		pill_selected(snd_tile[i], !strcmp(snd_tile_sound[i], al_edit_sound) ||
				  (!strcmp(snd_tile_sound[i], "all") && !*al_edit_sound), true);
}

static void on_tile(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);

	scopy(al_edit_sound, sizeof(al_edit_sound), snd_tile_sound[i]);
	show_tiles_selected();
	alarm_setting("preview", al_edit_sound);
}

static void add_tile(const char *sound, const char *label)
{
	lv_obj_t *t, *l;

	if (n_tiles == MAX_TILES)
		return;
	t = box(snd_tiles);
	lv_obj_set_size(t, 244, (SND_TILES_H - 16) / 2);
	glass(t, 28, false);
	lv_obj_set_clickable(t, true);
	lv_obj_set_style_pad_hor(t, 22, 0);
	lv_obj_add_event_cb(t, on_tile, LV_EVENT_CLICKED, (void *)(intptr_t)n_tiles);
	l = text(t, f_body_b, LV_OPA_COVER);
	lv_label_set_text(l, label);
	lv_obj_set_width(l, lv_pct(100));
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
	snd_tile[n_tiles] = t;
	scopy(snd_tile_sound[n_tiles++], SOUND_LEN, sound);
}

static void show_sound_cat(int c)	/* 0: Sonneries; 1 on: radio_cats[c - 1] */
{
	char s[SOUND_LEN];
	int i;

	for (i = 0; i <= n_cats; i++)
		pill_selected(snd_cat[i], i == c, true);
	lv_obj_clean(snd_tiles);
	n_tiles = 0;
	if (c == 0) {
		if (n_wake != 1)
			add_tile("all", n_wake ? "Toutes à la suite" : "Sonnerie");
		for (i = 0; i < n_wake; i++)
			add_tile(wake_names[i], wake_label(wake_names[i]));
		if (have_music)		/* the playlist set in Home Assistant */
			add_tile("music", "Deezer");
		for (i = 0; i < n_radios; i++) {	/* the news */
			if (radios[i].cat != -1)
				continue;
			memcpy(s, "radio:", 6);
			scopy(s + 6, sizeof(s) - 6, radios[i].id);
			add_tile(s, radios[i].name);
		}
	} else {
		for (i = 0; i < n_radios; i++) {
			if (radios[i].cat != c - 1)
				continue;
			memcpy(s, "radio:", 6);
			scopy(s + 6, sizeof(s) - 6, radios[i].id);
			add_tile(s, radios[i].name);
		}
	}
	/* more than two rows: they scroll (and are cut at the edges) */
	lv_obj_set_scrollable(snd_tiles, n_tiles > 6);
	lv_obj_set_overflow_visible(snd_tiles, n_tiles <= 6);
	lv_obj_scroll_to_y(snd_tiles, 0, LV_ANIM_OFF);
	lv_label_set_text(snd_hint, c ? "Touche une radio pour l'écouter. Sans Internet, ta sonnerie prend le relais."
				    : "Touche un son pour l'écouter. Le journal est suivi de ta sonnerie.");
	show_tiles_selected();
}

static void on_sound_cat(lv_event_t *e)
{
	show_sound_cat((int)(intptr_t)lv_event_get_user_data(e));
}

static void open_sound_pick(lv_event_t *e)
{
	int r = find_radio(al_edit_sound);

	(void)e;
	show_sound_cat(r >= 0 ? radios[r].cat + 1 : 0);
	push(al_snd);
}

static void on_sound_done(lv_event_t *e)
{
	(void)e;
	alarm_setting("preview", "off");
	pop(al_snd);
	show_edit_values();
}

/* Follow changes made elsewhere (Home Assistant) */
static void check_alarms(lv_timer_t *t)
{
	(void)t;
	if (tab == TAB_ALARMS && file_changed(alarms_file, &al_file_time)) {
		load_alarms();
		fill_alarm_list();
	}
}

/* The top of what opens from a page: a big arrow back, in the corner, and the title. Every one has
 * the same, and a swipe to the right does as the arrow. */
#define HEAD_Y		12
#define HEAD_H		64
#define HEAD_END	(HEAD_Y + HEAD_H + 12)	/* where the rest starts */

static void on_back_swipe(lv_event_t *e)
{
	lv_event_cb_t back = (lv_event_cb_t)lv_event_get_user_data(e);

	if (lv_indev_get_gesture_dir(lv_indev_active()) != LV_DIR_RIGHT)
		return;
	lv_indev_wait_release(lv_indev_active());
	back(e);
}

static lv_obj_t *head(lv_obj_t *view, const char *title, lv_event_cb_t back)
{
	lv_obj_t *b = box(view), *l;

	lv_obj_set_pos(b, EDGE, HEAD_Y);
	lv_obj_set_size(b, 84, HEAD_H);
	glass(b, HEAD_H / 2, false);
	lv_obj_set_clickable(b, true);
	lv_obj_set_ext_click_area(b, 14);
	lv_obj_add_event_cb(b, back, LV_EVENT_CLICKED, NULL);
	l = icon(b, IC_CHEVRON, 34, LV_OPA_COVER);
	lv_obj_set_style_transform_rotation(l, 1800, 0);
	lv_obj_set_style_transform_pivot_x(l, lv_pct(50), 0);
	lv_obj_set_style_transform_pivot_y(l, lv_pct(50), 0);
	lv_obj_align(l, LV_ALIGN_CENTER, -2, 0);
	l = text(view, f_title, LV_OPA_COVER);
	lv_label_set_text(l, title);
	lv_obj_set_pos(l, EDGE + 84 + 22, top_at(f_title, HEAD_Y + 43));
	lv_obj_add_event_cb(view, on_back_swipe, LV_EVENT_GESTURE, (void *)back);
	return l;
}

static lv_obj_t *roller(lv_obj_t *parent, const char *options, bool infinite, int w,
			const lv_font_t *font)
{
	lv_obj_t *r = lv_roller_create(parent);

	lv_obj_remove_style_all(r);
	lv_roller_set_options(r, options, infinite ? LV_ROLLER_MODE_INFINITE : LV_ROLLER_MODE_NORMAL);
	lv_obj_set_width(r, w);
	lv_obj_set_style_text_font(r, font, 0);
	lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(r, lv_color_white(), 0);
	lv_obj_set_style_text_opa(r, 90, 0);
	lv_obj_set_style_text_line_space(r, 10, 0);
	lv_obj_set_style_anim_duration(r, 200, 0);
	lv_obj_set_style_bg_color(r, lv_color_white(), LV_PART_SELECTED);
	lv_obj_set_style_bg_opa(r, 41, LV_PART_SELECTED);
	lv_obj_set_style_radius(r, 18, LV_PART_SELECTED);
	lv_obj_set_style_text_color(r, lv_color_white(), LV_PART_SELECTED);
	lv_obj_set_style_text_opa(r, LV_OPA_COVER, LV_PART_SELECTED);
	lv_obj_set_style_text_font(r, font, LV_PART_SELECTED);
	lv_roller_set_visible_row_count(r, 3);	/* after the font: it sets the height */
	return r;
}

/* an iOS switch: green when on */
static lv_obj_t *alarm_switch(lv_obj_t *parent)
{
	lv_obj_t *sw = lv_switch_create(parent);

	lv_obj_set_size(sw, 92, 56);
	lv_obj_set_ext_click_area(sw, 20);
	lv_obj_set_style_bg_color(sw, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(sw, 64, 0);
	lv_obj_set_style_border_width(sw, 0, 0);
	lv_obj_set_style_bg_opa(sw, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(sw, lv_color_hex(GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);
	lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_INDICATOR | LV_STATE_CHECKED);
	lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
	lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_pad_all(sw, -4, LV_PART_KNOB);
	lv_obj_set_style_shadow_width(sw, 8, LV_PART_KNOB);
	lv_obj_set_style_shadow_opa(sw, 60, LV_PART_KNOB);
	return sw;
}

/* one of the editor's rows: a caption over a value, a chevron at the right; a tap opens cb */
static lv_obj_t *edit_row(lv_obj_t *parent, const char *caption, lv_event_cb_t cb,
			  lv_obj_t **value_row)
{
	lv_obj_t *r = box(parent), *col, *l;

	lv_obj_set_size(r, lv_pct(100), (SCREEN_H - 16 - HEAD_END - 14) / 2);
	glass(r, 28, false);
	lv_obj_set_clickable(r, true);
	lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, NULL);
	lv_obj_set_style_pad_left(r, 28, 0);
	lv_obj_set_style_pad_right(r, 20, 0);
	row_layout(r, LV_FLEX_ALIGN_SPACE_BETWEEN, 10);
	col = box(r);
	lv_obj_set_flex_grow(col, 1);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(col, 8, 0);
	l = text(col, f_pill, 191);
	lv_label_set_text(l, caption);
	*value_row = box(col);
	lv_obj_set_width(*value_row, lv_pct(100));
	row_layout(*value_row, LV_FLEX_ALIGN_START, 10);
	icon(r, IC_CHEVRON, 26, 191);
	return r;
}

#define AL_ROW_H	((PAGE_H - 2 * 10) / N_ALARMS)

static void create_alarm_editor(lv_obj_t *scr)
{
	static char hours[24 * 3], minutes[60 * 3];
	lv_obj_t *row, *col, *l, *sw, *v;
	int i;

	al_list = new_page(scr);
	for (i = 0; i < N_ALARMS; i++) {
		row = box(al_list);
		lv_obj_set_pos(row, EDGE, PAGE_Y + i * (AL_ROW_H + 10));
		lv_obj_set_size(row, PAGE_W, AL_ROW_H);
		glass(row, 30, false);
		lv_obj_set_style_pad_left(row, 30, 0);
		lv_obj_set_style_pad_right(row, 26, 0);
		row_layout(row, LV_FLEX_ALIGN_START, 28);
		lv_obj_set_clickable(row, true);
		lv_obj_add_event_cb(row, on_alarm_row, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		al_time[i] = text(row, f_time_m, LV_OPA_COVER);
		lv_obj_set_style_text_letter_space(al_time[i], -2, 0);
		lv_obj_set_width(al_time[i], time_12h ? 300 : 190);

		col = box(row);		/* the days, and the sound under them */
		lv_obj_set_flex_grow(col, 1);
		lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_row(col, 6, 0);
		al_days[i] = text(col, f_body, 230);
		v = box(col);
		lv_obj_set_width(v, lv_pct(100));
		row_layout(v, LV_FLEX_ALIGN_START, 8);
		al_sound_ic[i] = icon(v, IC_BELL, 22, 179);
		al_sound[i] = text(v, f_pill, 179);
		lv_obj_set_flex_grow(al_sound[i], 1);
		one_line(al_sound[i]);

		sw = al_switch[i] = alarm_switch(row);
		lv_obj_add_event_cb(sw, on_alarm_switch, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
	}

	/* editing one: the time wheels on the left; Jours and Son on the right, Enregistrer at the
	 * top */
	al_edit = panel(scr);
	al_edit_title = head(al_edit, "Réveil", on_edit_cancel);
	solid(pill_button(al_edit, "Enregistrer", 210, HEAD_H, f_body_b, on_edit_save, NULL),
	      0xffffff, 0x1c1c1e);
	lv_obj_set_pos(lv_obj_get_child(al_edit, -1), SCREEN_W - EDGE - 210, HEAD_Y);

	row = box(al_edit);
	lv_obj_set_pos(row, EDGE, HEAD_END);
	lv_obj_set_size(row, 372, SCREEN_H - 16 - HEAD_END);
	glass(row, 32, false);
	row_layout(row, LV_FLEX_ALIGN_CENTER, 4);
	hours[0] = minutes[0] = 0;
	for (i = 0; i < (time_12h ? 12 : 24); i++)	/* 1-12, or 00-23 */
		sprintf(hours + strlen(hours), "%s%.*d", i ? "\n" : "", time_12h ? 1 : 2,
			time_12h ? i + 1 : i);
	for (i = 0; i < 60; i++)
		sprintf(minutes + strlen(minutes), i ? "\n%02d" : "%02d", i);
	al_hour = roller(row, hours, true, time_12h ? 110 : 150, f_time_m);
	l = text(row, f_time_m, LV_OPA_COVER);
	lv_label_set_text(l, ":");
	lv_obj_set_style_translate_y(l, -7, 0);
	al_min = roller(row, minutes, true, time_12h ? 110 : 150, f_time_m);
	if (time_12h)
		al_ampm = roller(row, "AM\nPM", false, 90, f_body_b);

	col = box(al_edit);
	lv_obj_set_pos(col, EDGE + 372 + 16, HEAD_END);
	lv_obj_set_size(col, PAGE_W - 372 - 16, SCREEN_H - 16 - HEAD_END);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(col, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START,
			      LV_FLEX_ALIGN_START);
	edit_row(col, "Jours", open_days_pick, &v);
	al_edit_days_l = text(v, f_title, LV_OPA_COVER);
	edit_row(col, "Son", open_sound_pick, &v);
	al_edit_sound_ic = icon(v, IC_BELL, 24, LV_OPA_COVER);
	al_edit_sound_l = text(v, f_body_b, LV_OPA_COVER);
	lv_obj_set_flex_grow(al_edit_sound_l, 1);
	lv_label_set_long_mode(al_edit_sound_l, LV_LABEL_LONG_MODE_WRAP);

	/* the days */
	al_days_pick = panel(scr);
	head(al_days_pick, "Jours", on_days_back);
	for (i = 0; i < (int)N_DAYS; i++) {
		int h = (SCREEN_H - 16 - HEAD_END - 16) / 2;
		lv_obj_t *t = box(al_days_pick);

		lv_obj_set_pos(t, EDGE + (i % 2) * (372 + 16), HEAD_END + (i / 2) * (h + 16));
		lv_obj_set_size(t, 372, h);
		glass(t, 32, false);
		lv_obj_set_clickable(t, true);
		lv_obj_add_event_cb(t, on_day_pick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		l = text(t, f_title, LV_OPA_COVER);
		lv_label_set_text(l, day_labels[i]);
		lv_obj_center(l);
		al_day[i] = t;
	}

	/* the sound */
	al_snd = panel(scr);
	head(al_snd, "Son du réveil", on_sound_done);
	row = box(al_snd);
	lv_obj_set_pos(row, EDGE, HEAD_END);
	lv_obj_set_size(row, PAGE_W, 60);
	row_layout(row, LV_FLEX_ALIGN_SPACE_BETWEEN, 6);
	load_radios();
	for (i = 0; i <= n_cats; i++) {
		lv_obj_t *p = box(row);

		lv_obj_set_height(p, 60);
		glass(p, 30, false);
		lv_obj_set_clickable(p, true);
		lv_obj_set_style_pad_hor(p, 20, 0);
		row_layout(p, LV_FLEX_ALIGN_CENTER, 0);
		lv_obj_add_event_cb(p, on_sound_cat, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		l = text(p, f_pill_b, LV_OPA_COVER);
		lv_label_set_text(l, i ? radio_cats[i - 1] : "Sonneries");
		snd_cat[i] = p;
	}
	lv_obj_set_hidden(row, n_cats == 0);
	snd_tiles = box(al_snd);
	lv_obj_set_pos(snd_tiles, EDGE, HEAD_END + SND_CATS_H);
	lv_obj_set_size(snd_tiles, PAGE_W, SND_TILES_H);
	lv_obj_set_flex_flow(snd_tiles, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_column(snd_tiles, 14, 0);
	lv_obj_set_style_pad_row(snd_tiles, 16, 0);
	lv_obj_set_scroll_dir(snd_tiles, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(snd_tiles, LV_SCROLLBAR_MODE_OFF);
	snd_hint = text(al_snd, f_small, 200);
	lv_obj_set_pos(snd_hint, EDGE + 6, top_at(f_small, 465));
	lv_obj_set_width(snd_hint, PAGE_W);

	lv_timer_create(check_alarms, 1000, NULL);
}


/* ---- how long Répéter waits, and the dawn's length, for Réglages ------------------------------- */
static const int snooze_steps[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 15, 20, 25, 30, 45, 60 };
#define N_SNOOZE	(int)(sizeof(snooze_steps) / sizeof(snooze_steps[0]))
static lv_timer_t *snooze_timer;	/* running: a length not saved yet */

/* the next step up or down, from any length */
static void snooze_step(bool more)
{
	int i;

	if (more) {
		for (i = 0; i < N_SNOOZE - 1 && snooze_steps[i] <= snooze_min; i++)
			;
	} else {
		for (i = N_SNOOZE - 1; i > 0 && snooze_steps[i] >= snooze_min; i--)
			;
	}
	snooze_min = snooze_steps[i];
}

static void save_snooze(lv_timer_t *t)
{
	char v[16];

	lv_timer_pause(t);
	snprintf(v, sizeof(v), "%d", snooze_min);
	alarm_setting("snooze-min", v);
}

static const int dawn_lengths[] = { 15, 30, 45 };
#define N_DAWN		(int)(sizeof(dawn_lengths) / sizeof(dawn_lengths[0]))
static int dawn_len = 30;		/* the length chosen, kept while it's off */

static void save_dawn(void)
{
	char v[16];

	snprintf(v, sizeof(v), "%d", dawn_min);
	alarm_setting("dawn", v);
}

/* ---- the dawn simulator -------------------------------------------------------------------
 * dawn_min minutes before the next alarm the clock gives way to a colour that rises like a
 * sunrise, from a deep red to daylight white, while the backlight climbs exponentially from
 * its lowest level to its highest (as light grows at dawn; studies on dawn simulation used a
 * 30 minute ramp, red light first: it reaches through closed eyelids and disturbs sleep
 * least). The level goes to autobright through /run/clock/dawn. The ramp runs from when the
 * clock first sees the alarm inside the window: an alarm set for a few minutes later gets no
 * dawn (DAWN_MIN_S), rather than a jump to full light. While that alarm rings the screen stays
 * at full brightness; snoozed, it goes back to normal. A tap on the dawn, or a touch on the
 * brightness controls, puts it away until the next alarm. */
#define DAWN_MIN_S	300
static time_t dawn_dismissed;		/* the alarm whose dawn was put away */
static time_t dawn_for, dawn_from;	/* the alarm the ramp is for, and when it started */
static bool dawn_lit;			/* the dawn ran for the alarm now ringing */

/* the next alarm ("Mon 07:00") as a time, or 0 */
static time_t next_alarm_time(void)
{
	static const char *const wd[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
	char day[8];
	int h, m, d;
	time_t now = now_s();

	if (sscanf(alarm_next, "%7s %d:%d", day, &h, &m) != 3)
		return 0;
	for (d = 0; d <= 7; d++) {
		time_t t = now + d * 86400;
		struct tm tm;

		localtime_r(&t, &tm);
		tm.tm_hour = h;
		tm.tm_min = m;
		tm.tm_sec = 0;
		tm.tm_isdst = -1;
		t = mktime(&tm);
		localtime_r(&t, &tm);
		if (t > now - 60 && !strcmp(wd[tm.tm_wday], day))
			return t;
	}
	return 0;
}

/* the sky's colour at p (0-1) */
static lv_color_t dawn_color(double p)
{
	static const struct { double p; uint8_t r, g, b; } k[] = {
		{ 0.00, 110, 8, 0 }, { 0.20, 230, 36, 0 }, { 0.45, 255, 105, 18 },
		{ 0.70, 255, 186, 110 }, { 0.90, 255, 238, 214 }, { 1.00, 255, 255, 255 },
	};
	int i;

	for (i = 1; i < (int)(sizeof(k) / sizeof(k[0])) - 1 && p > k[i].p; i++)
		;
	double f = (p - k[i - 1].p) / (k[i].p - k[i - 1].p);

	if (f < 0)
		f = 0;
	if (f > 1)
		f = 1;
	return lv_color_make(k[i - 1].r + (k[i].r - k[i - 1].r) * f,
			     k[i - 1].g + (k[i].g - k[i - 1].g) * f,
			     k[i - 1].b + (k[i].b - k[i - 1].b) * f);
}

static void dawn_level(int level)	/* 1-255, or 0 to give the backlight back */
{
	static int last = -1;
	char tmp[300];
	FILE *f;

	if (level == 0) {
		if (last != 0)
			unlink(dawn_file);
		last = 0;
		return;
	}
	/* rewritten every time: autobright ignores a file that's gone stale */
	snprintf(tmp, sizeof(tmp), "%s.new", dawn_file);
	if ((f = fopen(tmp, "w"))) {
		fprintf(f, "%d\n", level);
		if (fclose(f) == 0)
			rename(tmp, dawn_file);
	}
	last = level;
}

static void show_dawn(double p)
{
	lv_color_t c = dawn_color(p);

	if (!lv_color_eq(lv_obj_get_style_bg_color(dawn_panel, 0), c))
		lv_obj_set_style_bg_color(dawn_panel, c, 0);
	if (lv_obj_is_hidden(dawn_panel)) {
		cc_close_now();
		lv_obj_set_hidden(dawn_panel, false);
		lv_obj_move_foreground(dawn_panel);
	}
}

static void update_dawn(lv_timer_t *t)
{
	static struct timespec seen;
	time_t now = now_s(), at;
	bool alarm_on = !strcmp(alarm_state, "ringing") || !strcmp(alarm_state, "snoozed");

	(void)t;
	if (file_changed(alarms_file, &seen))
		load_alarms();
#ifdef SIM
	if (getenv("SIM_DAWN_P") && *getenv("SIM_DAWN_P")) {
		show_dawn(atof(getenv("SIM_DAWN_P")));
		return;
	}
#endif
	if (alarm_on) {
		lv_obj_set_hidden(dawn_panel, true);
		/* ringing after a dawn: full light; snoozed: back to normal */
		dawn_level(dawn_lit && !strcmp(alarm_state, "ringing") ? 255 : 0);
		return;
	}
	/* the dawn has ended and the alarm is about to ring (clock-alarm checks each minute) */
	if (dawn_lit && now >= dawn_for && now < dawn_for + 90) {
		show_dawn(1);
		dawn_level(255);
		return;
	}
	dawn_lit = false;
	at = next_alarm_time();
	if (dawn_min > 0 && at && now < at && now >= at - dawn_min * 60 && at != dawn_dismissed) {
		double p;
		int level;

		if (at != dawn_for) {			/* a new alarm in the window */
			dawn_for = at;
			dawn_from = now;
			if (at - now < DAWN_MIN_S) {	/* too close for a dawn */
				dawn_dismissed = at;
				goto off;
			}
		}
		/* from the window's start, or from when the clock first saw it */
		if (dawn_from < at - dawn_min * 60)
			dawn_from = at - dawn_min * 60;
		p = (double)(now - dawn_from) / (at - dawn_from);
		level = (int)(pow(255, p) + 0.5);
		show_dawn(p);
		dawn_level(level < 1 ? 1 : level);
		dawn_lit = true;
		return;
	}
off:
	lv_obj_set_hidden(dawn_panel, true);
	dawn_level(0);
}

/* put the dawn away until the next alarm, and give the backlight back */
static void dawn_release(void)
{
	time_t at = next_alarm_time();

	if (at && at - now_s() <= dawn_min * 60)
		dawn_dismissed = at;
	dawn_lit = false;
	lv_obj_set_hidden(dawn_panel, true);
	dawn_level(0);
}

static void on_dawn_tap(lv_event_t *e)
{
	(void)e;
	dawn_release();
}

static void create_dawn(lv_obj_t *scr)
{
	dawn_panel = box(scr);
	lv_obj_set_size(dawn_panel, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_opa(dawn_panel, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(dawn_panel, lv_color_black(), 0);
	lv_obj_set_clickable(dawn_panel, true);
	lv_obj_set_gesture_bubble(dawn_panel, false);
	lv_obj_add_event_cb(dawn_panel, on_dawn_tap, LV_EVENT_CLICKED, NULL);
	lv_obj_set_hidden(dawn_panel, true);
	update_dawn(NULL);
	lv_timer_create(update_dawn, 2000, NULL);
}

static void create_ring_volume(void);

static void create_alarm_views(lv_obj_t *scr)
{
	lv_obj_t *row, *l, *b;

	char ha[300];

	find_wake_sounds();
	snprintf(ha, sizeof(ha), "/etc/clock/ha.conf");
#ifdef SIM
	if (getenv("SIM_RUN"))
		snprintf(ha, sizeof(ha), "%s/ha.conf", getenv("SIM_RUN"));
#endif
	have_music = access(ha, F_OK) == 0;
	create_alarm_editor(scr);
	create_dawn(scr);

	/* ringing: above the editor */
	alarm_panel = panel(scr);
	row = box(alarm_panel);
	row_layout(row, LV_FLEX_ALIGN_CENTER, 10);
	al_bell = icon(row, IC_BELL, 26, LV_OPA_COVER);
	l = al_ring_l = text(row, f_body_b, 230);
	lv_label_set_text(l, "Réveil");
	lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 20);

	alarm_time = big_time_create(alarm_panel, f_time, 190);
	lv_obj_align(alarm_time, LV_ALIGN_TOP_MID, 0, top_at(f_time, 210));
	create_ring_volume();

	row = box(alarm_panel);
	row_layout(row, LV_FLEX_ALIGN_CENTER, 24);
	lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -40);
	al_again_l = lv_obj_get_child(pill_button(row, "Répéter", 420, 100, f_title, on_alarm_button, "snooze"), 0);
	b = pill_button(row, "Arrêter", 260, 100, f_title, on_alarm_button, "stop");
	solid(b, ORANGE, 0xffffff);

	update_alarm(NULL);
	lv_timer_create(update_alarm, 500, NULL);
	update_dawn(NULL);
}


/* ---- the timer and the nap ------------------------------------------------------------------
 * A page, with two halves at its top: Minuteur, wheels (minutes, seconds) and presets, then a
 * countdown with +1 min, Pause and Arrêter; clock-alarm keeps the time and
 * rings (/run/clock/timer), so it goes on if the face restarts. Sieste: an alarm in 10 to 60
 * minutes (clock-alarm nap: rung as alarm 0, the alarms' own sound, Répéter and Arrêter).
 * While either runs, the bell's place in the pill on the clock shows it.
 */
#define N_PRESETS	6
#define N_NAPS		6
static const int tm_presets[N_PRESETS] = { 60, 180, 300, 600, 900, 1800 };
static const int nap_mins[N_NAPS] = { 10, 15, 20, 30, 45, 60 };
static lv_obj_t *tm_tab[2], *tm_set, *tm_run, *tm_nap, *tm_nap_on, *tm_hint;
static lv_obj_t *tm_min, *tm_sec, *tm_left, *tm_end, *tm_pause, *tm_ring, *tm_ring_time;
static lv_obj_t *nap_sub[N_NAPS], *nap_at, *nap_in;
static char tm_state[16];		/* running, paused, ringing, or empty */
static long tm_end_s, tm_left_s, nap_s;
static int tm_tab_cur;

static void ctl(const char *a, const char *b, const char *c)
{
	if (fork() == 0) {
		execl(ALARM_CTL, ALARM_CTL, a, b, c, (char *)NULL);
		_exit(127);
	}
}

static void timer_read(void)
{
	char v[32];
	FILE *f;

	kv_get(timer_file, "state", tm_state, sizeof(tm_state));
	kv_get(timer_file, "end", v, sizeof(v));
	tm_end_s = atol(v);
	kv_get(timer_file, "left", v, sizeof(v));
	tm_left_s = atol(v);
	nap_s = 0;
	if ((f = fopen(nap_file, "r"))) {
		if (fscanf(f, "%ld", &nap_s) != 1)
			nap_s = 0;
		fclose(f);
	}
}

static bool timer_on(void)
{
	return !strcmp(tm_state, "running") || !strcmp(tm_state, "paused");
}

static long timer_remaining(void)
{
	long s = !strcmp(tm_state, "running") ? tm_end_s - now_s() :
		 !strcmp(tm_state, "paused") ? tm_left_s : 0;

	return s < 0 ? 0 : s;
}

static void fmt_mmss(char *out, size_t len, long s)
{
	int v = s < 0 ? 0 : s > 5999 ? 5999 : (int)s;

	snprintf(out, len, "%02d:%02d", v / 60, v % 60);
}

static void fmt_clock(char *out, size_t len, time_t t)	/* "14:35" in the face's format */
{
	struct tm tm;
	char hm[8];

	localtime_r(&t, &tm);
	strftime(hm, sizeof(hm), "%H:%M", &tm);
	fmt_hm(out, len, hm);
}

/* The bell's place in the pill: the timer counting down, else the nap, else the alarm */
static void al_pill_refresh(void)
{
	char buf[64], hm[16];
	enum icon_id ic = IC_BELL;

	if (timer_on()) {
		fmt_mmss(hm, sizeof(hm), timer_remaining());
		snprintf(buf, sizeof(buf), !strcmp(tm_state, "paused") ? "%s · pause" : "%s", hm);
		ic = IC_TIMER;
	} else if (nap_s) {
		fmt_clock(hm, sizeof(hm), nap_s);
		snprintf(buf, sizeof(buf), "Sieste %s", hm);
		ic = IC_MOON;
	} else {
		snprintf(buf, sizeof(buf), "%.63s", al_alarm_text);
	}
	face_data.alarm_icon = icon_get(ic, 26);
	snprintf(face_data.alarm, sizeof(face_data.alarm), "%s", buf);
	if (!pill.box)
		return;
	set_icon_if(pill.al_icon, icon_get(ic, 24));
	set_text_if(pill.al_text, buf);
	pill_parts();
}

static void timer_show(void)
{
	char buf[64], hm[16];
	int i;

	pill_selected(tm_tab[0], tm_tab_cur == 0, true);
	pill_selected(tm_tab[1], tm_tab_cur == 1, true);
	lv_obj_set_hidden(tm_set, tm_tab_cur != 0 || timer_on());
	lv_obj_set_hidden(tm_run, tm_tab_cur != 0 || !timer_on());
	lv_obj_set_hidden(tm_nap, tm_tab_cur != 1 || nap_s);
	lv_obj_set_hidden(tm_nap_on, tm_tab_cur != 1 || !nap_s);
	lv_obj_set_hidden(tm_hint, tm_tab_cur != 1 || nap_s);
	if (timer_on()) {
		fmt_mmss(buf, sizeof(buf), timer_remaining());
		set_text_if(tm_left, buf);
		if (!strcmp(tm_state, "paused")) {
			set_text_if(tm_end, "En pause");
		} else {
			fmt_clock(hm, sizeof(hm), tm_end_s);
			snprintf(buf, sizeof(buf), "Sonne à %s", hm);
			set_text_if(tm_end, buf);
		}
		set_text_if(tm_pause, !strcmp(tm_state, "paused") ? "Reprendre" : "Pause");
	}
	for (i = 0; i < N_NAPS; i++) {
		fmt_clock(hm, sizeof(hm), now_s() + nap_mins[i] * 60);
		snprintf(buf, sizeof(buf), "réveil à %s", hm);
		set_text_if(nap_sub[i], buf);
	}
	if (nap_s) {
		long m = (nap_s - now_s() + 59) / 60;

		fmt_clock(hm, sizeof(hm), nap_s);
		set_text_if(nap_at, hm);
		snprintf(buf, sizeof(buf), m > 1 ? "dans %ld minutes" : "dans une minute", m);
		set_text_if(nap_in, buf);
	}
}

static void timer_tick(lv_timer_t *t)
{
	bool ring;

	(void)t;
	timer_read();
	al_pill_refresh();
	/* over: its own view, unless an alarm rings (its view, and its sound, come first) */
	ring = !strcmp(tm_state, "ringing") && strcmp(alarm_state, "ringing");
	if (ring && lv_obj_is_hidden(tm_ring)) {
		cc_close_now();
		lv_obj_set_hidden(tm_ring, false);
		lv_obj_move_foreground(tm_ring);
	} else if (!ring && !lv_obj_is_hidden(tm_ring)) {
		lv_obj_set_hidden(tm_ring, true);
	}
	if (tab == TAB_TIMER)
		timer_show();
}

/* the page comes in: on what's running, if something is */
static void timer_in(void)
{
	timer_read();
	if (timer_on())
		tm_tab_cur = 0;
	else if (nap_s)
		tm_tab_cur = 1;
	timer_show();
}

/* a tap on the pill's bell while the timer or a nap runs: them */
static bool timer_or_nap_tap(void)
{
	if (!timer_on() && !nap_s)
		return false;
	choose_tab(TAB_TIMER);
	return true;
}

static void on_tm_tab(lv_event_t *e)
{
	tm_tab_cur = (int)(intptr_t)lv_event_get_user_data(e);
	timer_show();
}

static void on_tm_preset(lv_event_t *e)
{
	int s = tm_presets[(int)(intptr_t)lv_event_get_user_data(e)];

	lv_roller_set_selected(tm_min, s / 60, LV_ANIM_ON);
	lv_roller_set_selected(tm_sec, s % 60, LV_ANIM_ON);
}

/* the state as clock-alarm will write it, at once (it confirms through timer_file) */
static void timer_now(const char *state, long end, long left)
{
	snprintf(tm_state, sizeof(tm_state), "%s", state);
	tm_end_s = end;
	tm_left_s = left;
	timer_show();
	al_pill_refresh();
}

static void on_tm_start(lv_event_t *e)
{
	long s = lv_roller_get_selected(tm_min) * 60 + lv_roller_get_selected(tm_sec);
	char v[16];

	(void)e;
	if (s < 1)
		return;
	snprintf(v, sizeof(v), "%ld", s);
	ctl("timer", "start", v);
	timer_now("running", now_s() + s, 0);
}

static void on_tm_add(lv_event_t *e)
{
	(void)e;
	ctl("timer", "add", "60");
	if (!strcmp(tm_state, "paused"))
		timer_now("paused", 0, tm_left_s + 60);
	else if (!strcmp(tm_state, "running"))
		timer_now("running", tm_end_s + 60, 0);
	else
		timer_now("running", now_s() + 60, 0);
	lv_obj_set_hidden(tm_ring, true);
}

static void on_tm_pause(lv_event_t *e)
{
	long left = timer_remaining();

	(void)e;
	if (!strcmp(tm_state, "running")) {
		ctl("timer", "pause", NULL);
		timer_now("paused", 0, left ? left : 1);
	} else if (!strcmp(tm_state, "paused")) {
		ctl("timer", "resume", NULL);
		timer_now("running", now_s() + tm_left_s, 0);
	}
}

static void on_tm_stop(lv_event_t *e)
{
	(void)e;
	ctl("timer", "stop", NULL);
	timer_now("", 0, 0);
	lv_obj_set_hidden(tm_ring, true);
}

static void on_nap(lv_event_t *e)
{
	int m = nap_mins[(int)(intptr_t)lv_event_get_user_data(e)];
	char v[8];

	snprintf(v, sizeof(v), "%d", m);
	ctl("nap", v, NULL);
	nap_s = now_s() + m * 60;
	timer_show();
	al_pill_refresh();
}

static void on_nap_cancel(lv_event_t *e)
{
	(void)e;
	ctl("nap", "off", NULL);
	nap_s = 0;
	timer_show();
	al_pill_refresh();
}

/* the left glass box, under the two halves */
#define TM_W	372		/* a column */
#define TM_Y	(PAGE_Y + 64 + 12)

static lv_obj_t *tm_box(lv_obj_t *parent)
{
	lv_obj_t *b = box(parent);

	lv_obj_set_pos(b, EDGE, TM_Y);
	lv_obj_set_size(b, TM_W, PAGE_END - TM_Y);
	glass(b, 32, false);
	return b;
}

/* the right column */
static lv_obj_t *tm_col(lv_obj_t *parent)
{
	lv_obj_t *c = box(parent);

	lv_obj_set_pos(c, SCREEN_W - EDGE - TM_W, PAGE_Y);
	lv_obj_set_size(c, TM_W, PAGE_H);
	return c;
}

/* a big number in a box: the font's 64 px, scaled */
static lv_obj_t *big_number(lv_obj_t *parent)
{
	lv_obj_t *l = text(parent, f_time_m, LV_OPA_COVER);

	lv_obj_set_style_transform_scale(l, 256 * 3 / 2, 0);
	lv_obj_set_style_transform_pivot_x(l, lv_pct(50), 0);
	lv_obj_set_style_transform_pivot_y(l, lv_pct(50), 0);
	lv_obj_set_style_margin_ver(l, 22, 0);
	return l;
}

static void create_timer(lv_obj_t *scr)
{
	static char mins[100 * 3], secs[60 * 3];
	lv_obj_t *b, *c, *l, *col;
	int i;

	tm_panel = new_page(scr);
	for (i = 0; i < 2; i++) {
		b = tm_tab[i] = pill_button(tm_panel, i ? "Sieste" : "Minuteur", (TM_W - 10) / 2, 64, f_body_b, on_tm_tab,
					    (void *)(intptr_t)i);
		lv_obj_set_pos(b, EDGE + i * (TM_W + 10) / 2, PAGE_Y);
	}

	/* setting it: the wheels, the presets, Démarrer */
	tm_set = box(tm_panel);
	lv_obj_set_size(tm_set, SCREEN_W, SCREEN_H);
	b = tm_box(tm_set);
	row_layout(b, LV_FLEX_ALIGN_CENTER, 4);
	mins[0] = secs[0] = 0;
	for (i = 0; i < 100; i++)
		sprintf(mins + strlen(mins), i ? "\n%02d" : "%02d", i);
	for (i = 0; i < 60; i++)
		sprintf(secs + strlen(secs), i ? "\n%02d" : "%02d", i);
	tm_min = roller(b, mins, false, 150, f_time_m);
	l = text(b, f_time_m, LV_OPA_COVER);
	lv_label_set_text(l, ":");
	lv_obj_set_style_translate_y(l, -7, 0);
	tm_sec = roller(b, secs, true, 150, f_time_m);
	lv_roller_set_selected(tm_min, 5, LV_ANIM_OFF);
	col = tm_col(tm_set);
	for (i = 0; i < N_PRESETS; i++) {
		char t[16];

		snprintf(t, sizeof(t), "%d min", tm_presets[i] / 60);
		b = pill_button(col, t, (TM_W - 12) / 2, 78, f_body_b, on_tm_preset, (void *)(intptr_t)i);
		lv_obj_set_style_radius(b, 26, 0);
		lv_obj_set_pos(b, (i % 2) * (TM_W + 12) / 2, (i / 2) * (78 + 12));
	}
	b = pill_button(col, "Démarrer", TM_W, PAGE_H - 270, f_title, on_tm_start, NULL);
	solid(b, 0xffffff, 0x1c1c1e);
	lv_obj_set_style_radius(b, 30, 0);
	lv_obj_set_pos(b, 0, 270);

	/* running: the countdown; +1 min, Pause, Arrêter */
	tm_run = box(tm_panel);
	lv_obj_set_size(tm_run, SCREEN_W, SCREEN_H);
	b = tm_box(tm_run);
	lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	c = box(b);
	row_layout(c, LV_FLEX_ALIGN_CENTER, 10);
	icon(c, IC_TIMER, 24, 230);
	l = text(c, f_body_b, 230);
	lv_label_set_text(l, "Minuteur");
	tm_left = big_number(b);
	tm_end = text(b, f_body, 191);
	col = tm_col(tm_run);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(col, 13, 0);
	b = pill_button(col, "+1 min", lv_pct(100), 114, f_title, on_tm_add, NULL);
	lv_obj_set_style_radius(b, 28, 0);
	b = pill_button(col, "Pause", lv_pct(100), 114, f_title, on_tm_pause, NULL);
	lv_obj_set_style_radius(b, 28, 0);
	tm_pause = lv_obj_get_child(b, 0);
	b = pill_button(col, "Arrêter", lv_pct(100), 114, f_title, on_tm_stop, NULL);
	lv_obj_set_style_radius(b, 28, 0);
	solid(b, ORANGE, 0xffffff);

	/* the nap: six lengths, each with the time it rings */
	tm_nap = box(tm_panel);
	lv_obj_set_size(tm_nap, SCREEN_W, SCREEN_H);
	for (i = 0; i < N_NAPS; i++) {
		char t[16];

		b = box(tm_nap);
		lv_obj_set_pos(b, EDGE + (i % 3) * (244 + 14), TM_Y + (i / 3) * (140 + 12));
		lv_obj_set_size(b, 244, 140);
		glass(b, 28, false);
		lv_obj_set_clickable(b, true);
		lv_obj_add_event_cb(b, on_nap, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
				      LV_FLEX_ALIGN_CENTER);
		lv_obj_set_style_pad_row(b, 6, 0);
		l = text(b, f_title, LV_OPA_COVER);
		snprintf(t, sizeof(t), nap_mins[i] < 60 ? "%d min" : "1 h", nap_mins[i]);
		lv_label_set_text(l, t);
		nap_sub[i] = text(b, f_pill, 179);
	}
	tm_hint = text(tm_panel, f_small, 200);
	lv_obj_set_pos(tm_hint, SCREEN_W - EDGE - TM_W + 6, PAGE_Y + 9);
	lv_obj_set_width(tm_hint, TM_W - 6);
	lv_label_set_text(tm_hint, "Elle sonne comme un réveil,\navec ta sonnerie habituelle.");

	/* a nap set: when, and Annuler */
	tm_nap_on = box(tm_panel);
	lv_obj_set_size(tm_nap_on, SCREEN_W, SCREEN_H);
	b = tm_box(tm_nap_on);
	lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	c = box(b);
	row_layout(c, LV_FLEX_ALIGN_CENTER, 10);
	icon(c, IC_MOON, 24, 230);
	l = text(c, f_body_b, 230);
	lv_label_set_text(l, "Réveil de la sieste");
	nap_at = big_number(b);
	nap_in = text(b, f_body, 191);
	col = tm_col(tm_nap_on);
	b = pill_button(col, "Annuler la sieste", lv_pct(100), 114, f_title, on_nap_cancel, NULL);
	lv_obj_set_style_radius(b, 28, 0);
	lv_obj_set_y(b, PAGE_H - 114);
	solid(b, ORANGE, 0xffffff);
	l = text(col, f_body, 210);
	lv_obj_set_pos(l, 8, 76);
	lv_obj_set_width(l, lv_pct(95));
	lv_label_set_text(l, "Elle sonne avec ta sonnerie habituelle, en montant doucement, "
			     "avec Répéter et Arrêter comme un réveil.");

	/* over: as an alarm ringing, 00:00 and Minuteur terminé, +1 min and Arrêter */
	tm_ring = panel(scr);
	c = box(tm_ring);
	row_layout(c, LV_FLEX_ALIGN_CENTER, 10);
	icon(c, IC_TIMER, 26, LV_OPA_COVER);
	l = text(c, f_body_b, 230);
	lv_label_set_text(l, "Minuteur terminé");
	lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 44);
	tm_ring_time = big_time_create(tm_ring, f_time, 190);
	big_time_set(tm_ring_time, "00:00");
	lv_obj_align(tm_ring_time, LV_ALIGN_TOP_MID, 0, top_at(f_time, 262));
	c = box(tm_ring);
	row_layout(c, LV_FLEX_ALIGN_CENTER, 24);
	lv_obj_align(c, LV_ALIGN_BOTTOM_MID, 0, -40);
	pill_button(c, "+1 min", 420, 100, f_title, on_tm_add, NULL);
	b = pill_button(c, "Arrêter", 260, 100, f_title, on_tm_stop, NULL);
	solid(b, ORANGE, 0xffffff);

	timer_tick(NULL);
	lv_timer_create(timer_tick, 250, NULL);
}

/* ---- the clock ------------------------------------------------------------------------------ */


/* ---- the device ----------------------------------------------------------------------------
 * In Réglages, Appareil: the clock's serial number, which the dashboard knows it
 * by, its version, pairing with the dashboard (a code to type there) and updates, which the
 * clock only looks for when asked: Rechercher here, or from the dashboard. All of it goes
 * through clock-agent, which publishes its state in /run/clock/agent, agent-pair and
 * agent-update (key=value lines). */
#define AGENT		"/usr/local/bin/clock-agent"
static char agent_file[256], agent_pair_file[256], agent_update_file[256], notice_file[256],
	wifi_file[256], wifi_ap_file[256];
static lv_obj_t *dev_serial, *dev_version, *dev_pair_text, *dev_code, *dev_pair_btn,
	*dev_upd_text, *dev_upd_btn, *dev_wifi_text, *dev_wifi_btn;
static char dev_pair_state[32], dev_upd_state[32], dev_upd_version[64];

/* key's value in a key=value file ("" if none) */
static void kv_get(const char *path, const char *key, char *out, size_t len)
{
	char line[600];
	size_t k = strlen(key);
	FILE *f = fopen(path, "r");

	*out = 0;
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (!strncmp(line, key, k) && line[k] == '=') {
			snprintf(out, len, "%s", line + k + 1);
			break;
		}
	}
	fclose(f);
}

static void agent_run(const char *what, const char *arg)
{
	const char *bin = AGENT;

#ifdef SIM
	if (!(bin = getenv("SIM_AGENT")))
		return;
#endif
	if (fork() == 0) {
		execl(bin, bin, what, arg, (char *)NULL);
		_exit(127);
	}
}

static bool dev_shown(void);

static void set_button(lv_obj_t *b, const char *t, bool on)
{
	set_text_if(lv_obj_get_child(b, 0), t);
	lv_obj_set_clickable(b, on);
	lv_obj_set_style_opa(b, on ? LV_OPA_COVER : 110, 0);
}

static bool dev_busy(void)
{
	return !strcmp(dev_pair_state, "code") || !strcmp(dev_pair_state, "searching") ||
	       !strcmp(dev_upd_state, "checking") || !strcmp(dev_upd_state, "downloading") ||
	       !strcmp(dev_upd_state, "installing") || !strcmp(dev_upd_state, "rebooting");
}

static lv_obj_t *dev_usb, *dev_usb_text, *dev_usb_ask;
static struct timespec dev_usb_time;
static uint32_t dev_usb_asked;
static void dev_usb_show(const char *mode);

/* ---- the clock's own Wi-Fi, and the QR code to join it ----
 * Lost its network, or asked to change it, the clock opens a Wi-Fi of its own (clock-agent's hotspot:
 * /run/clock/wifi-ap). A phone's camera joins it from the code, and the page to choose the new network
 * pops up there by itself, as a hotel's does; what to type is beside it, in case it doesn't. */
#define QR_IDLE_MS	(5 * 60000)
#define QR_WAIT_MS	30000
static lv_obj_t *dev_qr_sheet, *dev_qr, *dev_qr_type;
static char dev_qr_says[160], wifi_ap_err[256];
static uint32_t dev_wifi_asked, dev_qr_since;	/* the clock's own Wi-Fi, asked for; the code, shown */
static bool dev_wifi_failed;			/* it couldn't, just now */

static void wifi_qr_hide(void)
{
	lv_obj_set_hidden(dev_qr_sheet, true);
}

/* the code, if the clock's own Wi-Fi is on */
static bool wifi_qr_show(void)
{
	char ssid[64], pass[32], says[160], t[200];

	kv_get(wifi_ap_file, "ssid", ssid, sizeof(ssid));
	kv_get(wifi_ap_file, "pass", pass, sizeof(pass));
	if (!*ssid)
		return false;
	/* letters, digits and "-" only (hotspot.go): nothing to escape */
	snprintf(says, sizeof(says), "WIFI:T:WPA;S:%s;P:%s;;", ssid, pass);
	if (strcmp(says, dev_qr_says)) {
		snprintf(dev_qr_says, sizeof(dev_qr_says), "%s", says);
		lv_qrcode_update(dev_qr, says, strlen(says));
	}
	snprintf(t, sizeof(t), "Sinon, à la main :\nWi-Fi %s\nMot de passe %s\nPage 192.168.4.1", ssid, pass);
	set_text_if(dev_qr_type, t);
	dev_qr_since = tick_ms();
	lv_obj_set_hidden(dev_qr_sheet, false);
	lv_obj_move_foreground(dev_qr_sheet);
	return true;
}

/* The Wi-Fi's line: the network and address, or the clock's own */
static void update_device_wifi(void)
{
	char ssid[128], ip[64], ap_ssid[64], why[200], out[300];

	kv_get(wifi_ap_file, "ssid", ap_ssid, sizeof(ap_ssid));
	if (*ap_ssid) {
		if (dev_wifi_asked)
			wifi_qr_show();
		dev_wifi_asked = 0;
		snprintf(out, sizeof(out), "En attente d'un téléphone sur %s", ap_ssid);
		set_button(dev_wifi_btn, "QR code", true);
		/* the phone is in hand, not the clock: the code stays for a while */
		if (!lv_obj_is_hidden(dev_qr_sheet) && tick_ms() - dev_qr_since < QR_IDLE_MS)
			lv_display_trigger_activity(lv_display_get_default());
	} else {
		wifi_qr_hide();				/* connected, or closed */
		kv_get(wifi_file, "ssid", ssid, sizeof(ssid));
		kv_get(wifi_file, "ip", ip, sizeof(ip));
		kv_get(wifi_ap_err, "message", why, sizeof(why));
		if (dev_wifi_asked && (*why || tick_ms() - dev_wifi_asked > QR_WAIT_MS)) {
			dev_wifi_failed = true;
			dev_wifi_asked = 0;
		}
		if (dev_wifi_asked)
			snprintf(out, sizeof(out), "L'horloge ouvre son propre Wi-Fi…");
		else if (*why && (dev_wifi_failed || !*ssid))	/* an old one is no news once connected */
			snprintf(out, sizeof(out), "Pas marché : %s", why);
		else if (*ssid)
			snprintf(out, sizeof(out), "%s%s%s", ssid, *ip ? " · " : "", ip);
		else
			snprintf(out, sizeof(out), "Pas connecté");
		if (dev_wifi_asked)
			set_button(dev_wifi_btn, "Patiente…", false);
		else
			set_button(dev_wifi_btn, *ssid ? "Changer" : "Connecter", true);
	}
	set_text_if(dev_wifi_text, out);
}

/* What the USB port does, from clock-usb: mode= what's chosen, state= what it does */
static void update_device_usb(void)
{
	char mode[16], state[16];
	const char *say;

	/* just chosen here: what's shown stays until clock-usb has written its answer */
	if (file_changed(usb_file, &dev_usb_time))
		dev_usb_asked = 0;
	else if (dev_usb_asked && tick_ms() - dev_usb_asked < 3000)
		return;
	kv_get(usb_file, "mode", mode, sizeof(mode));
	kv_get(usb_file, "state", state, sizeof(state));
	lv_obj_set_hidden(dev_usb, !*state);
	if (!strcmp(state, "charger"))
		say = "Donne du courant à un téléphone. Jamais d'ordinateur dessus !";
	else if (!strcmp(state, "unsure"))
		say = "Devrait donner du courant. Jamais d'ordinateur dessus !";
	else if (!strcmp(state, "files"))
		say = "Branche un PC : il voit les fichiers.";
	else if (!strcmp(state, "wait"))
		say = "Débranche l'ordinateur, puis redémarre l'horloge.";
	else if (!strcmp(state, "starting"))
		say = !strcmp(mode, "files") ? "Préparation des fichiers…" : "Vérification : pas d'ordinateur branché ?";
	else if (!strcmp(state, "failed"))
		say = "Chargeur n'a pas marché : revenu à PC.";
	else if (!strcmp(state, "nofiles"))
		say = "L'envoi de fichiers n'a pas marché : revenu à PC.";
	else
		say = "Pour relier l'horloge à un ordinateur";
	set_text_if(dev_usb_text, say);
	dev_usb_show(mode);
}

static void update_device(lv_timer_t *t)
{
	char serial[64], ver[64], name[128], paired[8], code[16], msg[300], out[400], v[64];

	(void)t;
	if (!dev_shown())
		return;
	kv_get(agent_file, "serial", serial, sizeof(serial));
	kv_get(agent_file, "version", ver, sizeof(ver));
	kv_get(agent_file, "name", name, sizeof(name));
	kv_get(agent_file, "paired", paired, sizeof(paired));
	set_text_if(dev_serial, *serial ? serial : "…");
	set_text_if(dev_version, *ver ? ver : "—");
	update_device_wifi();
	update_device_usb();

	/* pairing */
	kv_get(agent_pair_file, "state", dev_pair_state, sizeof(dev_pair_state));
	kv_get(agent_pair_file, "message", msg, sizeof(msg));
	kv_get(agent_pair_file, "code", code, sizeof(code));
	if (!strcmp(dev_pair_state, "code") && strlen(code) == 6) {
		snprintf(out, sizeof(out), "%.3s %.3s", code, code + 3);
		set_text_if(dev_code, out);
		set_text_if(dev_pair_text, "Tape ce code sur sa page Associer.");
	} else {
		set_text_if(dev_code, "");
		if (!strcmp(dev_pair_state, "searching"))
			snprintf(out, sizeof(out), "Recherche du tableau de bord…");
		else if (!strcmp(dev_pair_state, "error"))
			snprintf(out, sizeof(out), "%s", *msg ? msg : "Erreur");
		else if (*paired == '1')
			snprintf(out, sizeof(out), "Associée%s%s", *name ? " : " : "", name);
		else
			snprintf(out, sizeof(out), "Ouvre-le, puis touche Associer.");
		set_text_if(dev_pair_text, out);
	}
	lv_obj_set_hidden(dev_code, !*lv_label_get_text(dev_code));
	if (!strcmp(dev_pair_state, "code") || !strcmp(dev_pair_state, "searching"))
		set_button(dev_pair_btn, "Annuler", true);
	else
		set_button(dev_pair_btn, *paired == '1' ? "Réassocier" : "Associer", true);

	/* updates */
	kv_get(agent_update_file, "state", dev_upd_state, sizeof(dev_upd_state));
	kv_get(agent_update_file, "version", dev_upd_version, sizeof(dev_upd_version));
	kv_get(agent_update_file, "message", msg, sizeof(msg));
	snprintf(v, sizeof(v), "%s", dev_upd_version);
	if (!strcmp(dev_upd_state, "checking"))
		snprintf(out, sizeof(out), "Recherche…");
	else if (!strcmp(dev_upd_state, "none"))
		snprintf(out, sizeof(out), "À jour.");
	else if (!strcmp(dev_upd_state, "available"))
		snprintf(out, sizeof(out), "Version %s disponible.", v);
	else if (!strcmp(dev_upd_state, "downloading"))
		snprintf(out, sizeof(out), "Téléchargement de la version %s…", v);
	else if (!strcmp(dev_upd_state, "installing"))
		snprintf(out, sizeof(out), "Installation de la version %s…", v);
	else if (!strcmp(dev_upd_state, "done"))
		snprintf(out, sizeof(out), "Version %s installée.", v);
	else if (!strcmp(dev_upd_state, "rolledback"))
		snprintf(out, sizeof(out), "%s", *msg ? msg : "Ancienne version remise.");
	else if (!strcmp(dev_upd_state, "rebooting"))
		snprintf(out, sizeof(out), "Redémarrage pour vérifier la version %s…", v);
	else if (!strcmp(dev_upd_state, "checking-boot"))
		snprintf(out, sizeof(out), "Vérification du démarrage de la version %s…", v);
	else if (!strcmp(dev_upd_state, "error"))
		snprintf(out, sizeof(out), "%s", *msg ? msg : "Erreur");
	else
		snprintf(out, sizeof(out), "Seulement quand tu le demandes.");
	set_text_if(dev_upd_text, out);
	if (*paired != '1')
		set_button(dev_upd_btn, "Rechercher", false);
	else if (!strcmp(dev_upd_state, "available"))
		set_button(dev_upd_btn, "Installer", true);
	else if (dev_busy() && strcmp(dev_pair_state, "code") && strcmp(dev_pair_state, "searching"))
		set_button(dev_upd_btn, "Patiente…", false);
	else
		set_button(dev_upd_btn, "Rechercher", true);
}

/* leaving its page: the code to pair with goes too */
static void dev_leave(void)
{
	lv_obj_set_hidden(dev_usb_ask, true);
	wifi_qr_hide();
	dev_wifi_asked = 0;
	dev_wifi_failed = false;
	if (!strcmp(dev_pair_state, "code") || !strcmp(dev_pair_state, "searching")) {
		agent_run("pair", "cancel");
		dev_pair_state[0] = 0;
	}
}

static void on_dev_pair(lv_event_t *e)
{
	(void)e;
	if (!strcmp(dev_pair_state, "code") || !strcmp(dev_pair_state, "searching")) {
		agent_run("pair", "cancel");
	} else {
		agent_run("pair", NULL);
		snprintf(dev_pair_state, sizeof(dev_pair_state), "searching");
		set_text_if(dev_pair_text, "Recherche du tableau de bord…");
		set_button(dev_pair_btn, "Annuler", true);
	}
}

static void on_dev_wifi(lv_event_t *e)
{
	(void)e;
	if (wifi_qr_show())
		return;
	unlink(wifi_ap_err);
	dev_wifi_failed = false;
	agent_run("hotspot", "on");
	dev_wifi_asked = tick_ms();
	update_device_wifi();
}

static void on_dev_update(lv_event_t *e)
{
	(void)e;
	agent_run("update", !strcmp(dev_upd_state, "available") ? "install" : "check");
	set_button(dev_upd_btn, "Patiente…", false);
}

/* ---- a message from the dashboard ------------------------------------------------------------
 * /run/clock/notice (text=, until=, from clock-agent): a glass banner at the top, over
 * everything, until then or a tap. "Wi-Fi perdu" (hotspot.go) leads to the QR code. */
#define NOTICE_LOST	"Wi-Fi perdu"
static lv_obj_t *notice, *notice_text;
static struct timespec notice_time;
static time_t notice_until;

static void open_wifi_qr(void);

static void on_notice_tap(lv_event_t *e)
{
	bool lost = !strncmp(lv_label_get_text(notice_text), NOTICE_LOST, strlen(NOTICE_LOST));

	(void)e;
	unlink(notice_file);
	lv_obj_set_hidden(notice, true);
	if (lost && lv_obj_is_hidden(alarm_panel))	/* never over an alarm that rings */
		open_wifi_qr();
}

static void update_notice(lv_timer_t *t)
{
	char v[600];

	(void)t;
	if (file_changed(notice_file, &notice_time)) {
		kv_get(notice_file, "until", v, sizeof(v));
		notice_until = atol(v);
		kv_get(notice_file, "text", v, sizeof(v));
		set_text_if(notice_text, v);
		if (*v && notice_until > now_s())
			lv_obj_set_hidden(notice, false);
	}
	if (!lv_obj_is_hidden(notice) && (now_s() >= notice_until || access(notice_file, F_OK)))
		lv_obj_set_hidden(notice, true);
}

static void create_notice(void)
{
	notice = box(lv_layer_top());
	lv_obj_set_width(notice, SCREEN_W - 120);
	glass(notice, 30, false);
	lens_frost(notice);			/* over any view */
	lv_obj_set_style_pad_hor(notice, 30, 0);
	lv_obj_set_style_pad_ver(notice, 16, 0);
	lv_obj_set_clickable(notice, true);
	lv_obj_add_event_cb(notice, on_notice_tap, LV_EVENT_CLICKED, NULL);
	notice_text = text(notice, f_body_b, LV_OPA_COVER);
	lv_obj_set_width(notice_text, lv_pct(100));
	lv_label_set_long_mode(notice_text, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(notice_text, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(notice, LV_ALIGN_TOP_MID, 0, 22);
	lv_obj_set_hidden(notice, true);
	update_notice(NULL);
	lv_timer_create(update_notice, 1000, NULL);
}

/* ---- the morning's summary ------------------------------------------------------------------
 * Once the alarm is stopped (Arrêter, or the bell while it's snoozed; not for a nap): good
 * morning, the day in a sentence, and eight tiles, over the living weather. OK, or a swipe, puts
 * it away; it goes by itself after SUM_IDLE_MS without a touch. Also from Réglages. */
#define SUM_IDLE_MS	(5 * 60000)
enum { SUM_TEMP, SUM_RAIN, SUM_SUN, SUM_WIND, SUM_TOMORROW, SUM_AIR, SUM_MOON, SUM_NEXT, N_SUM };
static lv_obj_t *sum_sky, *sum_hello, *sum_date, *sum_time, *sum_say;
static lv_obj_t *sum_row[3], *sum_tile[N_SUM], *sum_ic[N_SUM], *sum_cap[N_SUM], *sum_v[N_SUM], *sum_d[N_SUM];

/* French public holidays: the days until the next one, today included */
static int next_holiday(const struct tm *now, const char **name)
{
	static const struct { int month, day; const char *name; } fixed[] = {
		{ 1, 1, "Jour de l'An" }, { 5, 1, "Fête du Travail" }, { 5, 8, "Victoire de 1945" },
		{ 7, 14, "Fête nationale" }, { 8, 15, "Assomption" }, { 11, 1, "Toussaint" },
		{ 11, 11, "Armistice" }, { 12, 25, "Noël" },
	};
	static const struct { int after; const char *name; } easter[] = {
		{ 1, "Lundi de Pâques" }, { 39, "Ascension" }, { 50, "Lundi de Pentecôte" },
	};
	struct tm noon = *now;
	int best = 1000;
	time_t t0;

	noon.tm_hour = 12;
	noon.tm_min = noon.tm_sec = 0;
	noon.tm_isdst = -1;
	t0 = mktime(&noon);
	for (int y = now->tm_year + 1900; y <= now->tm_year + 1901; y++) {
		/* Easter (Meeus) */
		int a = y % 19, b = y / 100, c = y % 100, d = b / 4, e = b % 4, f = (b + 8) / 25;
		int g = (b - f + 1) / 3, h = (19 * a + b - d - g + 15) % 30, i = c / 4, k = c % 4;
		int l = (32 + 2 * e + 2 * i - h - k) % 7, m = (a + 11 * h + 22 * l) / 451;
		int month = (h + l - 7 * m + 114) / 31, day = (h + l - 7 * m + 114) % 31 + 1;

		for (int n = 0; n < 11; n++) {
			struct tm at = { .tm_year = y - 1900, .tm_hour = 12, .tm_isdst = -1 };
			int days;

			at.tm_mon = n < 8 ? fixed[n].month - 1 : month - 1;
			at.tm_mday = n < 8 ? fixed[n].day : day + easter[n - 8].after;
			days = (int)lround(difftime(mktime(&at), t0) / 86400);
			if (days >= 0 && days < best) {
				best = days;
				*name = n < 8 ? fixed[n].name : easter[n - 8].name;
			}
		}
	}
	return best;
}

static const char *moon_name(float p)
{
	return p < 0.03f || p > 0.97f ? "Nouvelle lune" : p < 0.22f ? "Premier croissant" :
	       p < 0.28f ? "Premier quartier" : p < 0.47f ? "Gibbeuse croissante" :
	       p < 0.53f ? "Pleine lune" : p < 0.72f ? "Gibbeuse décroissante" :
	       p < 0.78f ? "Dernier quartier" : "Dernier croissant";
}

/* "le ciel est couvert", for the condition now */
static const char *sky_words(void)
{
	static const struct { const char *condition, *say; } w[] = {
		{ "sunny", "le soleil brille" }, { "clear-night", "le ciel est dégagé" },
		{ "partlycloudy", "il y a quelques nuages" }, { "partlycloudy-night", "il y a quelques nuages" },
		{ "cloudy", "le ciel est couvert" }, { "fog", "il y a du brouillard" },
		{ "rainy", "il pleut" }, { "pouring", "il pleut fort" }, { "snowy", "il neige" },
		{ "snowy-rainy", "il tombe de la neige fondue" }, { "hail", "il grêle" },
		{ "lightning", "l'orage gronde" }, { "lightning-rainy", "il y a de l'orage" },
		{ "windy", "il y a du vent" }, { "windy-variant", "il y a du vent" },
	};

	for (int i = 0; i < (int)(sizeof(w) / sizeof(w[0])); i++)
		if (!strcmp(wx.condition, w[i].condition))
			return w[i].say;
	return NULL;
}

/* the day in a sentence or two, as one would say it, with a word of advice */
static void day_words(char *out, size_t n, int hour)
{
	const char *sky = sky_words(), *bye = hour >= 17 ? "Bonne soirée !" : "Bonne journée !";
	char say[48], color[16], what[96], high[16];
	int len = 0, vig = vigilance(color, sizeof(color), what, sizeof(what)), temp = atoi(wx.temp);

	if (!strncmp(wx.temp, "−", 3))
		temp = -atoi(wx.temp + 3);
	out[0] = 0;
	if (sky && *wx.temp) {
		len = snprintf(out, n, "Il fait %s et %s", wx.temp, sky);
		if (*today.high && atoi(today.high) > temp && hour < 15) {
			fmt_deg(high, sizeof(high), today.high);
			len += snprintf(out + len, n - len, ", jusqu'à %s dans la journée", high);
		}
		len += snprintf(out + len, n - len, ". ");
	}
	if (vig >= 3)
		snprintf(out + len, n - len, "Attention, vigilance météo : %s.", what);
	else if (rain_say(say, sizeof(say), true))
		snprintf(out + len, n - len, "%s : %s.", say,
			 !strcmp(today.kind, "snow") ? "attention sur la route" : "prends un parapluie");
	else if (atoi(today.rain_prob) >= 50)
		snprintf(out + len, n - len, "Risque de pluie aujourd'hui : prends un parapluie.");
	else if (*wx.temp && temp <= 0)
		snprintf(out + len, n - len, "Il gèle : attention au verglas.");
	else if (atoi(today.gusts) >= 70)
		snprintf(out + len, n - len, "Vent fort, avec des rafales à %s km/h.", today.gusts);
	else if (atoi(today.high) >= 30)
		snprintf(out + len, n - len, "Il va faire chaud : pense à boire.");
	else if (today.ok)
		snprintf(out + len, n - len, "Pas de pluie en vue. %s", bye);
	else
		snprintf(out + len, n - len, "%s", bye);
}

/* a tile, or nothing without a value */
static void sum_set(int i, const char *value, const char *detail)
{
	lv_obj_set_hidden(sum_tile[i], !*value);
	set_text_if(sum_v[i], value);
	set_text_if(sum_d[i], detail);
}

static void fill_summary(void)
{
	time_t now = now_s();
	struct tm tm;
	char b[320], v[64], *f[4], *p;
	const char *name = "";
	float moon = moon_phase(now), through;
	int l, i, days;

	update_weather(NULL);
	localtime_r(&now, &tm);
	lv_label_set_text(sum_hello, tm.tm_hour < 12 ? "Bonjour" : tm.tm_hour < 18 ? "Bon après-midi" : "Bonsoir");
	strftime(v, sizeof(v), "%V", &tm);
	snprintf(b, sizeof(b), "%s %d%s %s · sem. %d", jours[tm.tm_wday], tm.tm_mday,
		 tm.tm_mday == 1 ? "er" : "", mois[tm.tm_mon], atoi(v));
	set_text_if(sum_date, b);
	day_words(b, sizeof(b), tm.tm_hour);
	set_text_if(sum_say, b);

	/* outside */
	b[0] = 0;
	if (*today.feels) {
		fmt_deg(v, sizeof(v), today.feels);
		snprintf(b, sizeof(b), "Ressenti %s", v);
	}
	sum_set(SUM_TEMP, wx.temp, b);
	if (*wx.condition)
		set_weather_icon(sum_ic[SUM_TEMP], wx.condition, 22);
	/* the rain */
	b[0] = 0;
	if (*today.rain_prob)
		snprintf(b, sizeof(b), "%s %% · %s mm", today.rain_prob, *today.rain_mm ? today.rain_mm : "0");
	for (p = b; *p; p++)
		if (*p == '.')
			*p = ',';
	set_text_if(sum_cap[SUM_RAIN], *face_data.rain_word ? face_data.rain_word : "Pluie");
	sum_set(SUM_RAIN, *face_data.rain_word ? face_data.rain : !today.ok ? "" :
			  atoi(today.rain_prob) >= 50 ? "Possible" : "Pas prévue", b);
	/* the sun */
	i = daytime(&through) || through < 0 ? today.sunset : today.sunrise;
	set_text_if(sum_cap[SUM_SUN], i == today.sunset ? "Coucher" : "Lever");
	b[0] = v[0] = 0;
	if (today.sunrise >= 0 && today.sunset >= 0) {
		long d = today.daylight_diff;

		snprintf(v, sizeof(v), "%02d:%02d", i / 60, i % 60);
		snprintf(b, sizeof(b), "%ld h %02ld de jour", today.daylight / 3600, today.daylight / 60 % 60);
		if (labs(d) >= 30)		/* with yesterday */
			snprintf(b, sizeof(b), "%ld h %02ld (%s%ld min)", today.daylight / 3600,
				 today.daylight / 60 % 60, d < 0 ? "−" : "+", (labs(d) + 30) / 60);
	}
	sum_set(SUM_SUN, v, b);
	/* the wind */
	v[0] = b[0] = 0;
	if (*today.wind) {
		snprintf(v, sizeof(v), "%s km/h", today.wind);
		if (*today.gusts)
			snprintf(b, sizeof(b), "Rafales %s km/h", today.gusts);
	}
	sum_set(SUM_WIND, v, b);
	/* tomorrow: condition|text|high|low */
	snprintf(b, sizeof(b), "%s", today.tomorrow);
	for (i = 0, p = b; i < 4; i++) {
		f[i] = p;
		p += strcspn(p, "|");
		if (*p)
			*p++ = 0;
	}
	v[0] = 0;
	if (*f[2] && *f[3]) {
		char hi[16], lo[16];

		fmt_deg(hi, sizeof(hi), f[2]);
		fmt_deg(lo, sizeof(lo), f[3]);
		snprintf(v, sizeof(v), "%s / %s", hi, lo);
		set_weather_icon(sum_ic[SUM_TOMORROW], f[0], 22);
	}
	sum_set(SUM_TOMORROW, v, f[1]);
	sum_set(SUM_AIR, face_data.air, face_data.air_detail);
	/* the moon */
	snprintf(v, sizeof(v), "%.0f %%", 50 * (1 - cosf(2 * 3.14159265f * moon)));
	sum_set(SUM_MOON, v, moon_name(moon));
	/* a warning, or the next holiday */
	l = vigilance(v, sizeof(v), b, sizeof(b));
	if (l >= 2) {
		set_icon_if(sum_ic[SUM_NEXT], icon_get(IC_ALERT, 22));
		set_text_if(sum_cap[SUM_NEXT], "Vigilance");
	} else {
		days = next_holiday(&tm, &name);
		set_icon_if(sum_ic[SUM_NEXT], icon_get(IC_CALENDAR, 22));
		set_text_if(sum_cap[SUM_NEXT], "Jour férié");
		if (days < 2)
			snprintf(v, sizeof(v), "%s", days ? "Demain" : "Aujourd'hui");
		else
			snprintf(v, sizeof(v), "%d jours", days);
		snprintf(b, sizeof(b), "%s", name);
	}
	ic_tint(sum_ic[SUM_NEXT], l >= 2 ? vig_colors[l] : 0);
	sum_set(SUM_NEXT, v, b);
}

static void update_summary(lv_timer_t *t);

static void close_summary(void)
{
	if (sky_on == sum_sky)
		sky_play(NULL);
	lv_obj_set_hidden(sum, true);
}

static void open_summary(void)
{
	int16_t top[N_SUM][3];
	int n = 0;

	cc_close_now();
	if (tab == TAB_WEATHER || tab == TAB_ALARMS)	/* the first has the sky */
		go_to(TAB_CLOCK, false);
	fill_summary();
	lv_obj_set_hidden(sum, false);
	lv_obj_move_foreground(sum);
	lv_obj_update_layout(sum);
	for (int i = 0; i < N_SUM; i++) {
		lv_area_t a;

		if (lv_obj_is_hidden(sum_tile[i]))
			continue;
		lv_obj_get_coords(sum_tile[i], &a);
		top[n][0] = a.x1 + 24;
		top[n][1] = a.x2 - 24;
		top[n++][2] = a.y1;
	}
	lv_obj_set_hidden(sum_sky, true);
	if (sky_ready((const int16_t (*)[3])top, n)) {
		lv_image_set_src(sum_sky, &sky_dsc);
		lv_obj_set_hidden(sum_sky, false);
		sky_play(sum_sky);
	}
	update_summary(NULL);
	rise(sum_row, 3);
}

static void update_summary(lv_timer_t *t)
{
	char hm[16];

	if (lv_obj_is_hidden(sum))
		return;
	if (t && lv_display_get_inactive_time(NULL) > SUM_IDLE_MS) {
		close_summary();
		return;
	}
	fmt_clock(hm, sizeof(hm), now_s());
	set_text_if(sum_time, hm);
}

static void on_summary_done(lv_event_t *e)
{
	(void)e;
	close_summary();
}

static void on_summary_gesture(lv_event_t *e)
{
	(void)e;
	lv_indev_wait_release(lv_indev_active());
	close_summary();
}

static void create_summary(lv_obj_t *scr)
{
	static const enum icon_id ic[N_SUM] = { IC_SUN, IC_UMBRELLA, IC_SUNSET, IC_WIND, IC_CLOUD_SUN, IC_LEAF,
						IC_MOON, IC_CALENDAR };
	static const char *const cap[N_SUM] = { "Dehors", "Pluie", "Coucher", "Vent", "Demain", "Air",
						"Lune", "Jour férié" };
	lv_obj_t *row = NULL;

	sum = panel(scr);
	sum_sky = sky_image(sum);
	lv_obj_add_event_cb(sum, on_summary_gesture, LV_EVENT_GESTURE, NULL);
	lv_obj_add_event_cb(sum, on_sky_press, LV_EVENT_PRESSED, NULL);
	sum_time = text(sum, f_time_m, LV_OPA_COVER);
	lv_obj_set_style_text_letter_space(sum_time, -2, 0);
	lv_obj_set_pos(sum_time, 34, top_at(f_time_m, 77));
	sum_hello = text(sum, f_title, LV_OPA_COVER);
	lv_obj_set_pos(sum_hello, 212, top_at(f_title, 54));
	sum_date = text(sum, f_pill, 230);
	lv_obj_set_pos(sum_date, 213, top_at(f_pill, 82));
	lv_obj_set_pos(pill_button(sum, "OK", 140, HEAD_H, f_body_b, on_summary_done, NULL), SCREEN_W - EDGE - 140, 18);
	row = sum_row[0] = box(sum);		/* on glass: the sun may be right behind */
	lv_obj_set_pos(row, EDGE, 98);
	lv_obj_set_size(row, PAGE_W, 82);
	glass(row, 26, false);
	sum_say = text(row, f_body, LV_OPA_COVER);
	lv_obj_set_width(sum_say, PAGE_W - 48);
	lv_label_set_long_mode(sum_say, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_align(sum_say, LV_ALIGN_LEFT_MID, 24, 0);
	for (int i = 0; i < N_SUM; i++) {
		if (i % 4 == 0) {
			row = sum_row[1 + i / 4] = box(sum);
			lv_obj_set_pos(row, EDGE, i ? 334 : 192);
			lv_obj_set_size(row, PAGE_W, 130);
			row_layout(row, LV_FLEX_ALIGN_START, 12);
		}
		sum_tile[i] = info_tile(row, ic[i], cap[i], &sum_ic[i], &sum_cap[i], &sum_v[i], &sum_d[i]);
		lv_obj_set_height(sum_tile[i], 130);
		lv_obj_set_flex_grow(sum_tile[i], 1);
		lv_obj_set_style_pad_hor(sum_tile[i], 13, 0);
	}
	lv_timer_create(update_summary, 1000, NULL);
}

/* ---- the control centre -------------------------------------------------------------------- */

/* Swiped down from any page: a glass card with the brightness and the volume, and the tabs' bar under
 * it. A tap outside it or a swipe up closes it. */
static lv_obj_t *cc, *cc_card, *cc_bright, *cc_auto, *cc_vol, *cc_vol_icon, *cc_vol_value,
	*cc_status;
static bool cc_auto_on = true;
static int bright_prev;			/* the slider's last value, to tell a raise */
static lv_obj_t *al_vol, *al_vol_icon, *al_vol_value;	/* the ringing alarm's bar */
static lv_obj_t *st_vol, *st_vol_v;			/* Réglages' */
static int cc_vol_sent = -1;
static uint32_t cc_vol_at;
static lv_timer_t *cc_vol_timer;

#define CC_Y		16
#define CC_ROW		88	/* a slider: thick, to be found in the dark */
#define CC_H		(24 + CC_ROW + 18 + CC_ROW + 18 + 26 + 18)
#define CC_DIM		120	/* how dark the clock gets behind it */

static bool cc_is_open(void)
{
	return cc && !lv_obj_is_hidden(cc);
}

/* percent (1-100) <-> backlight (1-255), squared so the low end has room */
static int pct_to_led(int p)
{
	int v = (int)(255.0 * p * p / 10000 + 0.5);

	return v < 1 ? 1 : v > 255 ? 255 : v;
}

static int led_to_pct(int v)
{
	int p = 0;

	while (p < 100 && pct_to_led(p + 1) <= v)
		p++;
	return p < 1 ? 1 : p;
}

/* "auto" or the percent, for autobright; written whole so it never reads half a file */
static void save_brightness(void)
{
	char tmp[300];
	FILE *f;

	snprintf(tmp, sizeof(tmp), "%s.new", brightness_file);
	if (!(f = fopen(tmp, "w")))
		return;
	if (cc_auto_on)
		fprintf(f, "auto\n");
	else
		fprintf(f, "%d\n", (int)lv_slider_get_value(cc_bright));
	if (fclose(f) == 0)
		rename(tmp, brightness_file);
}

static void load_brightness(void)
{
	FILE *f = fopen(brightness_file, "r");
	int p = 0, led = 128;

	cc_auto_on = true;
	if (f) {
		if (fscanf(f, "%d", &p) == 1 && p >= 1 && p <= 100)
			cc_auto_on = false;
		fclose(f);
	}
	if (cc_auto_on) {		/* the slider shows where autobright has it */
		if ((f = fopen(BACKLIGHT, "r"))) {
			if (fscanf(f, "%d", &led) != 1)
				led = 128;
			fclose(f);
		}
		p = led_to_pct(led);
	}
	lv_slider_set_value(cc_bright, p, LV_ANIM_OFF);
	bright_prev = p;
}

static void show_auto(void)
{
	lv_obj_t *l = lv_obj_get_child(cc_auto, 0);

	/* on: solid white with dark text, like iOS's selected buttons; off: glass */
	lv_obj_set_style_bg_main_opa(cc_auto, cc_auto_on ? LV_OPA_COVER : 0, 0);
	lv_obj_set_style_bg_grad_opa(cc_auto, cc_auto_on ? LV_OPA_COVER : 0, 0);
	glass_fill(cc_auto, cc_auto_on);
	lv_obj_set_style_bg_color(cc_auto, lv_color_white(), 0);
	lv_obj_set_style_bg_grad_color(cc_auto, lv_color_white(), 0);
	lv_obj_set_style_text_color(l, cc_auto_on ? lv_color_hex(0x1c1c1e) : lv_color_white(), 0);
}

static void on_bright(lv_event_t *e)
{
	int v = lv_slider_get_value(cc_bright);

	(void)e;
	dawn_release();			/* the slider wins over the dawn */
	if (cc_auto_on) {
		cc_auto_on = false;
		show_auto();
	}
	save_brightness();
	/* brighter by hand: the day picture comes back (night_held_off) */
	if (v > bright_prev && night) {
		night_held_off = true;
		update_night(NULL);
	}
	bright_prev = v;
}

/* Back to automatic brightness, when it was set by hand at least min_age_s ago (the room went
 * dark, the night screen came on: a slider left up from the day doesn't stay all night) */
static void brightness_auto(int min_age_s)
{
	struct stat st;
	FILE *f;
	int p;

	if (stat(brightness_file, &st) || time(NULL) - st.st_mtime < min_age_s)
		return;
	if (!(f = fopen(brightness_file, "r")))
		return;
	p = fscanf(f, "%d", &p) == 1 ? p : 0;
	fclose(f);
	if (p < 1 || p > 100)
		return;				/* already auto */
	cc_auto_on = true;
	if (cc_auto)
		show_auto();
	save_brightness();
	night_held_off = false;
	fprintf(stderr, "clockface: brightness back to auto\n");
}

static void on_auto(lv_event_t *e)
{
	(void)e;
	dawn_release();
	cc_auto_on = !cc_auto_on;
	show_auto();
	save_brightness();
	/* back to auto: the night picture again, if the room is dark (a raise by hand held it
	 * off) */
	if (cc_auto_on && night_held_off) {
		night_held_off = false;
		update_night(NULL);
	}
}

/* The one volume, on its three bars: the control centre's, Réglages' and the ringing alarm's */
static void vol_bars(int level)
{
	lv_obj_t *const bars[] = { cc_vol, al_vol, st_vol }, *const values[] = { cc_vol_value, al_vol_value, st_vol_v };
	const void *ic = icon_get(level == 0 ? IC_MUTE : level < VOLUME_MAX / 2 ? IC_VOLUME_LOW : IC_VOLUME, 34);
	char v[16];

	snprintf(v, sizeof(v), "%d", level);
	for (int i = 0; i < 3; i++) {
		if (!bars[i])
			continue;
		lv_slider_set_value(bars[i], level, LV_ANIM_OFF);
		set_text_if(values[i], v);
	}
	set_icon_if(cc_vol_icon, ic);
	if (al_vol_icon)
		set_icon_if(al_vol_icon, ic);
}

/* a finger is on one of them, or has just left it: what it sent may still be on its way */
static bool vol_held(void)
{
	return (cc_vol && lv_slider_is_dragged(cc_vol)) || (al_vol && lv_slider_is_dragged(al_vol)) ||
	       (st_vol && lv_slider_is_dragged(st_vol)) || (cc_vol_at && tick_ms() - cc_vol_at < 500);
}

static void send_volume(int level)
{
	char v[16];

	if (level == cc_vol_sent)
		return;
	cc_vol_sent = level;
	cc_vol_at = tick_ms();
	snprintf(v, sizeof(v), "%d", level);
	if (fork() == 0) {
		execl(VOLUME_CTL, VOLUME_CTL, "set", v, (char *)NULL);
		_exit(127);
	}
}

/* while dragging, at most every 150 ms (each step goes over i2c); the last one on release */
static void on_vol(lv_event_t *e)
{
	int level = lv_slider_get_value(lv_event_get_target_obj(e));

	vol_bars(level);
	if (lv_event_get_code(e) == LV_EVENT_RELEASED || tick_ms() - cc_vol_at >= 150)
		send_volume(level);
	else
		lv_timer_reset(cc_vol_timer), lv_timer_resume(cc_vol_timer);
}

static void vol_catch_up(lv_timer_t *t)
{
	lv_timer_pause(t);
	send_volume(lv_slider_get_value(cc_vol));
}

static void load_volume(void)
{
	FILE *f = fopen(volume_file, "r");
	int level = 50;

	if (f) {
		if (fscanf(f, "%d", &level) != 1)
			level = 50;
		fclose(f);
	}
	cc_vol_sent = LV_CLAMP(0, level, VOLUME_MAX);
	vol_bars(cc_vol_sent);
}

/* Bluetooth and Wi-Fi, from clock-bt-trust's /run/clock/status */
static void update_status(lv_timer_t *t)
{
	char line[128], bt[128] = "", wifi[128] = "", out[320];
	bool have = false;
	FILE *f;

	if (t && !cc_is_open())
		return;
	if ((f = fopen(status_file, "r"))) {
		have = true;
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\n")] = 0;
			if (!strncmp(line, "bt=", 3))
				snprintf(bt, sizeof(bt), "%s", line + 3);
			else if (!strncmp(line, "wifi=", 5))
				snprintf(wifi, sizeof(wifi), "%s", line + 5);
		}
		fclose(f);
	}
	snprintf(out, sizeof(out), "Bluetooth : %s%s   ·   Wi-Fi : %s",
		 !have ? "démarrage…" :
		 !strcmp(bt, "visible") ? "visible, « Smart Clock »" :
		 !strcmp(bt, "on") ? "masqué" :
		 !strncmp(bt, "connected:", 10) ? "connecté à " : "pas encore prêt",
		 !strncmp(bt, "connected:", 10) ? bt + 10 : "",
		 *wifi ? wifi : have ? "pas connecté" : "…");
	set_text_if(cc_status, out);
}

/* the card's y, and the clock behind dimming with it */
static void cc_y(void *var, int32_t y)
{
	(void)var;
	lv_obj_set_y(cc_card, y);
	lv_obj_set_style_bg_opa(cc, (lv_opa_t)(CC_DIM * (y + CC_H) / (CC_Y + CC_H)), 0);
}

static void cc_gone(lv_anim_t *a)
{
	(void)a;
	lv_obj_set_hidden(cc, true);
	lv_obj_move_to_index(bar, bar_index);	/* under what opens from the pages again */
	bar_update(true);
}

static void cc_slide(int32_t to, bool hide_after)
{
	motion(cc_card, cc_y, lv_obj_get_style_y(cc_card, LV_PART_MAIN), to, lag > 1 ? 1 : SLIDE_MS, 0, path_ios,
	       hide_after ? cc_gone : NULL);
}

static void open_cc(void)
{
	load_brightness();
	show_auto();
	load_volume();
	update_status(NULL);
	cc_y(NULL, -CC_H);
	lv_obj_set_hidden(cc, false);
	lv_obj_move_foreground(cc);
	lv_obj_move_foreground(bar);		/* still there to be used */
	bar_peek = false;
	bar_update(true);
	cc_slide(CC_Y, false);
}

static void close_cc(void)
{
	if (cc_is_open())
		cc_slide(-CC_H, true);
}

static void cc_close_now(void)
{
	if (!cc_is_open())
		return;
	lv_anim_delete(cc_card, cc_y);
	lv_obj_set_hidden(cc, true);
	lv_obj_move_to_index(bar, bar_index);
	bar_update(false);
}

static void on_cc_outside(lv_event_t *e)
{
	(void)e;
	close_cc();
}

static void on_cc_gesture(lv_event_t *e)
{
	lv_indev_t *indev = lv_indev_active();

	(void)e;
	if (lv_indev_get_gesture_dir(indev) != LV_DIR_TOP)
		return;
	lv_indev_wait_release(indev);
	close_cc();
}

/* a thick slider, filled in white, without a knob */
static lv_obj_t *cc_slider(lv_obj_t *parent, int32_t min, int32_t max, lv_event_cb_t cb)
{
	lv_obj_t *s = lv_slider_create(parent);

	lv_obj_remove_style_all(s);
	lv_obj_set_flex_grow(s, 1);
	lv_obj_set_height(s, CC_ROW);
	lv_slider_set_range(s, min, max);
	lv_obj_set_style_radius(s, 28, 0);
	lv_obj_set_style_bg_color(s, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(s, 46, 0);
	lv_obj_set_style_radius(s, 28, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s, 235, LV_PART_INDICATOR);
	lv_obj_set_ext_click_area(s, 10);
	lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
	lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, NULL);
	return s;
}

static lv_obj_t *cc_row(lv_obj_t *parent)
{
	lv_obj_t *r = box(parent);

	lv_obj_set_width(r, lv_pct(100));
	row_layout(r, LV_FLEX_ALIGN_START, 18);
	return r;
}

static void create_cc(lv_obj_t *scr)
{
	lv_obj_t *r, *l;

	cc = box(scr);
	lv_obj_set_size(cc, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(cc, lv_color_black(), 0);
	lv_obj_set_clickable(cc, true);
	lv_obj_set_gesture_bubble(cc, false);
	lv_obj_add_event_cb(cc, on_cc_outside, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(cc, on_cc_gesture, LV_EVENT_GESTURE, NULL);
	lv_obj_set_hidden(cc, true);

	cc_card = box(cc);
	lv_obj_set_size(cc_card, PAGE_W, CC_H);
	lv_obj_set_x(cc_card, EDGE);
	glass(cc_card, 34, false);
	lens_frost(cc_card);			/* over the clock */
	lv_obj_remove_style(cc_card, &st_glass_pressed, LV_STATE_PRESSED);
	lv_obj_set_clickable(cc_card, true);	/* a tap on it isn't a tap outside */
	lv_obj_set_style_pad_all(cc_card, 24, 0);
	lv_obj_set_flex_flow(cc_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(cc_card, 18, 0);

	r = cc_row(cc_card);
	icon(r, IC_SUN, 34, LV_OPA_COVER);
	cc_bright = cc_slider(r, 1, 100, on_bright);
	cc_auto = box(r);
	lv_obj_set_size(cc_auto, 124, CC_ROW);
	glass(cc_auto, 28, false);
	lv_obj_set_style_blur_radius(cc_auto, 0, 0);
	lv_obj_set_clickable(cc_auto, true);
	lv_obj_add_event_cb(cc_auto, on_auto, LV_EVENT_CLICKED, NULL);
	l = text(cc_auto, f_body_b, LV_OPA_COVER);
	lv_label_set_text(l, "Auto");
	lv_obj_center(l);

	r = cc_row(cc_card);
	cc_vol_icon = icon(r, IC_VOLUME, 34, LV_OPA_COVER);
	cc_vol = cc_slider(r, 0, VOLUME_MAX, on_vol);
	cc_vol_value = text(r, f_title, LV_OPA_COVER);
	lv_obj_set_width(cc_vol_value, 124);
	lv_obj_set_style_text_align(cc_vol_value, LV_TEXT_ALIGN_CENTER, 0);
	cc_vol_timer = lv_timer_create(vol_catch_up, 150, NULL);
	lv_timer_pause(cc_vol_timer);

	cc_status = text(cc_card, f_pill, 210);
	lv_obj_set_width(cc_status, lv_pct(100));
	lv_obj_set_style_text_align(cc_status, LV_TEXT_ALIGN_CENTER, 0);
	one_line(cc_status);
	lv_timer_create(update_status, 2000, NULL);
}

/* the ringing alarm's bar, as wide as its buttons and between them and the time: big, for a hand
 * that's barely awake */
static void create_ring_volume(void)
{
	lv_obj_t *r = cc_row(alarm_panel);

	lv_obj_set_pos(r, 48, 238);
	lv_obj_set_width(r, SCREEN_W - 96);
	al_vol_icon = icon(r, IC_VOLUME, 34, LV_OPA_COVER);
	al_vol = cc_slider(r, 0, VOLUME_MAX, on_vol);
	lv_obj_set_gesture_bubble(al_vol, false);	/* nor a swipe for what's under */
	lv_obj_set_height(al_vol, 68);
	lv_obj_set_style_radius(al_vol, 24, 0);
	lv_obj_set_style_radius(al_vol, 24, LV_PART_INDICATOR);
	al_vol_value = text(r, f_title, LV_OPA_COVER);
	lv_obj_set_width(al_vol_value, 60);
	lv_obj_set_style_text_align(al_vol_value, LV_TEXT_ALIGN_RIGHT, 0);
	load_volume();
}

static void on_pill_tap(lv_event_t *e)
{
	(void)e;
	choose_tab(TAB_WEATHER);
}

/* the weather and the alarm: a pill, or a card with two lines beside a dial; a tap on either goes
 * to its page */
static void make_pill(lv_obj_t *parent, struct pill *p, const struct face_info *info)
{
	lv_obj_t *o = p->box = box(parent);

	p->card = info->pill == PILL_CARD;
	glass(o, p->card ? 28 : 32, false);
	lv_obj_remove_style(o, &st_glass_pressed, LV_STATE_PRESSED);
	row_layout(o, p->card ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, 12);
	lv_obj_set_clickable(o, true);
	lv_obj_add_event_cb(o, on_pill_tap, LV_EVENT_SHORT_CLICKED, NULL);
	if (p->card) {
		lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW_WRAP);
		lv_obj_set_width(o, info->w);
		lv_obj_set_style_pad_hor(o, 22, 0);
		lv_obj_set_style_pad_ver(o, 20, 0);
		lv_obj_set_style_pad_row(o, 14, 0);
		lv_obj_align(o, LV_ALIGN_BOTTOM_LEFT, info->x, info->y - SCREEN_H);
	} else {
		lv_obj_set_height(o, 64);
		lv_obj_set_style_pad_hor(o, 26, 0);
		lv_obj_align(o, LV_ALIGN_TOP_MID, 0, info->y);
	}
	p->icon = lv_image_create(o);
	p->temp = text(o, f_body_b, LV_OPA_COVER);
	p->cond = text(o, f_body, 204);
	if (p->card) {
		lv_obj_set_flex_grow(p->cond, 1);
		one_line(p->cond);
	}
	p->vig = icon(o, IC_ALERT, 24, LV_OPA_COVER);
	lv_obj_set_style_margin_left(p->vig, -2, 0);
	lv_obj_set_hidden(p->vig, true);
	p->div = box(o);
	lv_obj_set_size(p->div, 1, 26);
	lv_obj_set_style_bg_color(p->div, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(p->div, 82, 0);
	lv_obj_set_style_margin_hor(p->div, 8, 0);
	p->al = box(o);
	if (p->card)
		lv_obj_set_width(p->al, lv_pct(100));
	row_layout(p->al, LV_FLEX_ALIGN_START, p->card ? 14 : 10);
	if (p->card)
		lv_obj_set_style_pad_left(p->al, 2, 0);
	lv_obj_set_clickable(p->al, true);
	lv_obj_set_ext_click_area(p->al, 20);
	lv_obj_add_event_cb(p->al, on_bell_tap, LV_EVENT_CLICKED, NULL);
	p->al_icon = icon(p->al, IC_BELL, 24, LV_OPA_COVER);
	p->al_text = text(p->al, f_body_b, LV_OPA_COVER);
	lv_label_set_text(p->al_text, "Aucun réveil");
}

/* the face chosen, in place of the one before */
static void set_face(enum face_id id)
{
	if (face) {
		lv_obj_delete(face);
		lv_obj_delete(pill.box);
		face = NULL;
		home_layout_done = NULL;
	}
	face_id = id;
	face = face_create(home, id, on_bell_tap);
	lv_obj_move_background(face);
	make_pill(home, &pill, &faces[id]);
	lv_obj_move_foreground(mini);		/* over the pill's shadow */
	if (bar_shade)
		lv_obj_move_foreground(bar_shade);
	al_pill_refresh();
	update_weather(NULL);
	home_layout();
}

static void create_home(lv_obj_t *scr)
{
	home = new_page(scr);
	lv_obj_set_hidden(home, false);
	create_mini(home);
	set_face(face_id);
}

/* ---- the settings ---------------------------------------------------------------------------
 * A page of big tiles, each with what it's set to; a tap opens its section, over the whole screen:
 * the arrow back, and its rows grouped in cards, wide and high enough for a finger. Only the faces
 * and the backgrounds scroll. Every change shows at once and is kept (save_choices). The sections
 * are plain dark surfaces, no glass: quick to draw. */
#define ST_CARD		0x1c1c1e
#define ST_FILL		0x2c2c2e
#define ST_LINE		0x38383a
#define ST_GREY		0x98989f
#define ST_BLUE		0x0a84ff
#define ST_ORANGE	0xff9f0a
#define ST_W		PAGE_W		/* the cards' width */
enum { SEC_FACE, SEC_BACK, SEC_SHOW, SEC_WEATHER, SEC_MORNING, SEC_NIGHT, SEC_DEVICE, N_SECS };
static const struct {
	const char *name;
	enum icon_id icon;
	uint32_t colour;
} secs[N_SECS] = {
	{ "Cadran", IC_FACE, 0xff9f0a }, { "Fond d'écran", IC_CLOUD_SUN, 0x32ade6 },
	{ "Écran et son", IC_SUN, ST_BLUE }, { "Météo", IC_RAIN, 0x30b0c7 }, { "Réveil", IC_SUNSET, 0xff6482 },
	{ "Nuit", IC_BED, 0x5e5ce6 }, { "Appareil", IC_DEVICE, 0x8e8e93 },
};
static lv_obj_t *st_pane[N_SECS], *st_title, *st_tile_v[N_SECS], *st_tile_pv;
static int st_sec;

struct seg {				/* a segmented control: its thumb glides to the one chosen */
	lv_obj_t *b[3], *thumb;
	int n, w, sel;
};
static struct seg seg_glass, seg_icons, seg_dawn, seg_light, seg_usb;
static lv_obj_t *st_snooze_v;
static lv_obj_t *st_afar, *st_mic, *st_stars, *st_auto, *st_bright, *st_sky, *st_rain, *st_summary, *st_dawn, *st_night, *st_time_l[2];
static int st_from = 22 * 60, st_to = 7 * 60;	/* the night's hours, kept while it's off */

static const uint32_t colours[] = { 0, 0xffffff, 0xff453a, 0xff9f0a, 0xffd60a, 0x30d158, 0x64d2ff, 0x3d9bff,
				    0xbf5af2, 0xff6f91 };
#define N_COLOURS	(int)(sizeof(colours) / sizeof(colours[0]))
static lv_obj_t *st_colour[N_COLOURS], *st_colours;

/* the previews: each face drawn once, whole, on a screen of its own nobody sees, then made small;
 * and the backgrounds. One at a time, while the section shows (and the chosen face, on its tile). */
#define PV_W		242
#define PV_H		145
#define PV_R		20		/* their corners */
#define TH_W		178
#define TH_H		107
#define TH_R		18
static struct {
	uint32_t *px;
	lv_image_dsc_t dsc;
	lv_obj_t *cell, *img;
	int drawn;			/* pv_serial when it was */
} pv[N_FACES], th[N_BGS];
static int pv_serial = 1, pv_now;
static lv_display_t *pv_disp;
static uint32_t *pv_buf;
static lv_timer_t *pv_timer;

/* smaller: each pixel the average of what it covers; with round, see-through corners */
static void shrink(uint32_t *out, int w, int h, const uint32_t *in, int in_w, int in_h, int radius)
{
	/* in 1/w and 1/h of a source pixel: whole numbers */
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			uint32_t r = 0, g = 0, b = 0, all = 0;
			float dx = LV_MAX(radius - x - 0.5f, x + 0.5f - (w - radius));
			float dy = LV_MAX(radius - y - 0.5f, y + 0.5f - (h - radius)), a = 1;
			int x1 = x * in_w, x2 = x1 + in_w, y1 = y * in_h, y2 = y1 + in_h;

			for (int j = y1 / h; j * h < y2; j++) {
				uint32_t wy = (LV_MIN(y2, (j + 1) * h) - LV_MAX(y1, j * h)) * 16 / h;
				const uint32_t *p = in + (size_t)j * in_w;

				for (int i = x1 / w; i * w < x2; i++) {
					uint32_t k = wy * ((LV_MIN(x2, (i + 1) * w) - LV_MAX(x1, i * w)) * 16 / w);

					r += ((p[i] >> 16) & 255) * k;
					g += ((p[i] >> 8) & 255) * k;
					b += (p[i] & 255) * k;
					all += k;
				}
			}
			if (dx > 0 && dy > 0)
				a = LV_CLAMP(0.0f, radius + 0.5f - sqrtf(dx * dx + dy * dy), 1.0f);
			out[y * w + x] = (uint32_t)(a * 255 + 0.5f) << 24 | r / all << 16 | g / all << 8 | b / all;
		}
}

static void pv_flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
	if (lv_area_get_width(a) == SCREEN_W && lv_area_get_height(a) == SCREEN_H)
		shrink(pv[pv_now].px, PV_W, PV_H, (uint32_t *)px, SCREEN_W, SCREEN_H, PV_R);
	lv_display_flush_ready(d);
}

static void draw_preview(int id)
{
	lv_obj_t *scr, *f;
	struct pill p;
	time_t now = now_s();
	struct tm tm;

	if (!pv_disp) {
		if (!(pv_disp = lv_display_create(SCREEN_W, SCREEN_H)))
			return;
		lv_display_set_color_format(pv_disp, LV_COLOR_FORMAT_XRGB8888);
		lv_display_set_buffers(pv_disp, pv_buf, NULL, SCREEN_W * SCREEN_H * 4,
				       LV_DISPLAY_RENDER_MODE_PARTIAL);
		lv_display_set_flush_cb(pv_disp, pv_flush);
		lens_init(pv_disp);
	} else {
		lv_display_enable_invalidation(pv_disp, true);
	}
	scr = lv_display_get_screen_active(pv_disp);
	lv_obj_set_scrollable(scr, false);
	lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_image_src(scr, &home_dsc[home_cur], 0);
	f = face_create(scr, id, NULL);
	if (faces[id].pill != PILL_NONE) {
		make_pill(scr, &p, &faces[id]);
		if (*wx.condition)
			set_weather_icon(p.icon, wx.condition, 28);
		lv_label_set_text(p.temp, wx.temp);
		lv_label_set_text(p.cond, wx.cond);
		lv_label_set_text(p.al_text, face_data.alarm);
		lv_obj_set_hidden(p.div, p.card || !*wx.condition);
	}
	/* at the time of every watch in a shop window */
	localtime_r(&now, &tm);
	tm.tm_hour = 10;
	tm.tm_min = 9;
	tm.tm_sec = 36;
	face_data.dim = false;
	face_data.colour = face_colour;
	face_data.h12 = time_12h;
	face_update(f, mktime(&tm), &face_data);
	pv_now = id;
	lv_obj_invalidate(scr);
	lv_refr_now(pv_disp);
	lv_display_enable_invalidation(pv_disp, false);	/* emptied, it isn't worth drawing */
	lv_obj_clean(scr);
}

/* the backgrounds: 0 the picture, 1 by the time (a strip of each), 2-5 the four */
static void draw_thumb(int b)
{
	if (b == 0) {
		if (wallpaper)
			gfx_wallpaper(pv_buf, wallpaper);
		else
			memset(pv_buf, 0, SCREEN_W * SCREEN_H * 4);
		shrink(th[0].px, TH_W, TH_H, pv_buf, SCREEN_W, SCREEN_H, TH_R);
	} else if (b == 1) {
		for (int y = 0; y < TH_H; y++)
			for (int x = 0; x < TH_W; x++) {
				/* the first and the last have the corners */
				th[1].px[y * TH_W + x] = th[2 + x * 4 / TH_W].px[y * TH_W + x];
			}
	} else {
		gfx_home_bg(pv_buf, TH_W, TH_H, b - 2);	/* that small, it takes no time */
		shrink(th[b].px, TH_W, TH_H, pv_buf, TH_W, TH_H, TH_R);
	}
}

static void on_pv_timer(lv_timer_t *t)
{
	static const uint8_t first[] = { 0, 2, 3, 4, 5, 1 };	/* 1 is made of the four before it */

	bool open = !lv_obj_is_hidden(st_sub);

	if (tab != TAB_SETTINGS || (open && st_sec != SEC_FACE && st_sec != SEC_BACK)) {
		lv_timer_pause(t);
		return;
	}
	if (moving_views())			/* later: nothing slows a page that slides */
		return;
	if (!pv_buf && !(pv_buf = malloc(SCREEN_W * SCREEN_H * 4)))
		return;
	if (open && st_sec == SEC_BACK) {
		for (int k = 0; k < N_BGS; k++) {
			int i = k < (int)sizeof(first) ? first[k] : k;

			if (th[i].drawn)
				continue;
			draw_thumb(i);
			th[i].drawn = 1;
			lv_obj_invalidate(th[i].img);
			return;
		}
	} else {
		/* the chosen one first, then (they're in a section) from the top */
		for (int k = -1; k < (open ? N_FACES : 0); k++) {
			int i = k < 0 ? (int)face_id : k;

			if (pv[i].drawn == pv_serial)
				continue;
			/* the colour changed, and it has none: it's still right */
			draw_preview(i);
			pv[i].drawn = pv_serial;
			lv_obj_invalidate(pv[i].img);
			if (i == (int)face_id)
				lv_obj_invalidate(st_tile_pv);
			return;
		}
	}
	lv_timer_pause(t);
}

/* something the previews show has changed */
static void previews_stale(void)
{
	pv_serial++;
	if (pv_timer)
		lv_timer_resume(pv_timer);
}

/* ---- its pieces ---- */

#define ST_ROW		76		/* a row's height: a finger's, on this screen */
#define ST_ROW_2	88		/* with a word under its label */

static lv_obj_t *st_card(lv_obj_t *pane)
{
	lv_obj_t *c = box(pane);

	lv_obj_set_width(c, ST_W);
	lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_radius(c, 26, 0);
	lv_obj_set_style_bg_color(c, lv_color_hex(ST_CARD), 0);
	lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
	return c;
}

/* a row: its label (and a word under it), what the caller adds to its right; a line above it
 * unless it's the card's first */
static lv_obj_t *st_row(lv_obj_t *card, const char *label, const char *hint)
{
	lv_obj_t *r, *col, *l;

	if (lv_obj_get_child_count(card)) {
		lv_obj_t *line = box(card);

		lv_obj_set_size(line, ST_W - 26, 1);
		lv_obj_set_style_margin_left(line, 26, 0);
		lv_obj_set_style_bg_color(line, lv_color_hex(ST_LINE), 0);
		lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
	}
	r = box(card);
	lv_obj_set_size(r, ST_W, hint ? ST_ROW_2 : ST_ROW);
	lv_obj_set_style_pad_left(r, 26, 0);
	lv_obj_set_style_pad_right(r, 22, 0);
	row_layout(r, LV_FLEX_ALIGN_START, 14);
	col = box(r);
	lv_obj_set_flex_grow(col, 1);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(col, 2, 0);
	l = text(col, ui_font(REGULAR, 24), LV_OPA_COVER);
	lv_label_set_text(l, label);
	if (hint) {
		l = text(col, f_small, LV_OPA_COVER);
		lv_obj_set_style_text_color(l, lv_color_hex(ST_GREY), 0);
		lv_label_set_text(l, hint);
	}
	return r;
}

static lv_obj_t *st_switch(lv_obj_t *row, lv_event_cb_t cb, void *data)
{
	lv_obj_t *sw = alarm_switch(row);

	lv_obj_set_size(sw, 86, 52);
	lv_obj_set_style_anim_duration(sw, 220, 0);
	lv_obj_set_style_bg_color(sw, lv_color_hex(0x39393d), 0);
	lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
	lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, data);
	return sw;
}

/* a button in a row: a word */
static lv_obj_t *st_button(lv_obj_t *row, const char *t, lv_event_cb_t cb)
{
	static const lv_style_prop_t props[] = { LV_STYLE_BG_COLOR, 0 };
	static lv_style_transition_dsc_t back;
	lv_obj_t *b = box(row), *l;

	/* lit at once, then it goes out slowly */
	lv_style_transition_dsc_init(&back, props, lv_anim_path_ease_out, 260, 0, NULL);
	lv_obj_set_style_transition(b, &back, 0);
	lv_obj_set_height(b, 58);
	lv_obj_set_style_min_width(b, 120, 0);
	lv_obj_set_style_pad_hor(b, 24, 0);
	row_layout(b, LV_FLEX_ALIGN_CENTER, 0);
	lv_obj_set_style_radius(b, 29, 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(0x3a3a3c), 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(0x5a5a5e), LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_clickable(b, true);
	lv_obj_set_ext_click_area(b, 10);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
	l = text(b, ui_font(BOLD, 20), LV_OPA_COVER);
	lv_label_set_text(l, t);
	return b;
}

static void seg_make(struct seg *s, lv_obj_t *row, const char *const *names, int n, int w, lv_event_cb_t cb)
{
	lv_obj_t *o = box(row), *l;

	lv_obj_set_size(o, w * n + 8, 60);
	lv_obj_set_style_radius(o, 18, 0);
	lv_obj_set_style_bg_color(o, lv_color_hex(ST_FILL), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	s->n = n;
	s->w = w;
	s->sel = -1;
	s->thumb = box(o);
	lv_obj_set_pos(s->thumb, 4, 4);
	lv_obj_set_size(s->thumb, w, 52);
	lv_obj_set_style_radius(s->thumb, 14, 0);
	lv_obj_set_style_bg_color(s->thumb, lv_color_hex(0x636366), 0);
	lv_obj_set_style_bg_opa(s->thumb, LV_OPA_COVER, 0);
	for (int i = 0; i < n; i++) {
		s->b[i] = box(o);
		lv_obj_set_pos(s->b[i], 4 + i * w, 4);
		lv_obj_set_size(s->b[i], w, 52);
		lv_obj_set_clickable(s->b[i], true);
		lv_obj_set_ext_click_area(s->b[i], 10);
		lv_obj_add_event_cb(s->b[i], cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		l = text(s->b[i], ui_font(BOLD, 20), LV_OPA_COVER);
		lv_label_set_text(l, names[i]);
		lv_obj_center(l);
	}
}

static void seg_show(struct seg *s, int sel)
{
	int was = s->sel;

	if (sel == was)
		return;
	s->sel = sel;
	lv_obj_set_hidden(s->thumb, sel < 0);
	if (sel >= 0)
		glide_x(s->thumb, 4 + sel * s->w, was >= 0 && !lv_obj_is_hidden(st_sub));
}

static void outline(lv_obj_t *o, bool on, int32_t radius)
{
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_outline_color(o, lv_color_hex(ST_BLUE), 0);
	lv_obj_set_style_outline_pad(o, 3, 0);
	lv_obj_set_style_outline_width(o, on ? 3 : 0, 0);
}

/* ---- what they show ---- */

/* the tiles: what each section is set to */
static void st_tiles(void)
{
	char b[160], v[128];

	set_text_if(st_tile_v[SEC_FACE], faces[face_id].name);
	lv_image_set_src(st_tile_pv, &pv[face_id].dsc);
	set_text_if(st_tile_v[SEC_BACK], bg_name(bg_get()));
	if (cc_auto_on)
		snprintf(b, sizeof(b), "Auto · son %d", (int)lv_slider_get_value(cc_vol));
	else
		snprintf(b, sizeof(b), "%d %% · son %d", (int)lv_slider_get_value(cc_bright),
			 (int)lv_slider_get_value(cc_vol));
	set_text_if(st_tile_v[SEC_SHOW], b);
	set_text_if(st_tile_v[SEC_WEATHER], show_sky ? "Fond animé" : "Fond simple");
	if (dawn_min > 0)
		snprintf(b, sizeof(b), "Aube %d min", dawn_min);
	else
		snprintf(b, sizeof(b), show_summary ? "Bilan" : "Sans aube");
	set_text_if(st_tile_v[SEC_MORNING], b);
	if (ns_from == ns_to)
		snprintf(b, sizeof(b), "Écran normal");
	else if (show_stars)
		snprintf(b, sizeof(b), "Ciel étoilé");
	else
		snprintf(b, sizeof(b), "%02d:%02d – %02d:%02d", ns_from / 60, ns_from % 60, ns_to / 60, ns_to % 60);
	set_text_if(st_tile_v[SEC_NIGHT], b);
	kv_get(agent_update_file, "state", v, sizeof(v));
	if (!strcmp(v, "available")) {
		snprintf(b, sizeof(b), "Mise à jour !");
	} else {
		kv_get(wifi_file, "ssid", v, sizeof(v));
		snprintf(b, sizeof(b), "%s", *v ? v : "Sans Wi-Fi");
	}
	set_text_if(st_tile_v[SEC_DEVICE], b);
}

static void st_fill(void)
{
	char b[32];
	int i;

	for (i = 0; i < N_FACES; i++)
		outline(pv[i].cell, i == (int)face_id, PV_R);
	for (i = 0; i < N_COLOURS; i++)
		outline(st_colour[i], colours[i] == face_colour, LV_RADIUS_CIRCLE);
	lv_obj_set_style_opa(st_colours, faces[face_id].colour ? LV_OPA_COVER : 90, 0);
	for (i = 0; i < N_BGS; i++)
		outline(th[i].img, i == bg_get() && (i || wallpaper), TH_R);
	seg_show(&seg_glass, glass_liquid ? 0 : 1);
	seg_show(&seg_icons, icon_style == STYLE_HA ? 1 : 0);
	lv_obj_set_state(st_auto, LV_STATE_CHECKED, cc_auto_on);
	lv_obj_set_state(st_sky, LV_STATE_CHECKED, show_sky);
	lv_obj_set_state(st_rain, LV_STATE_CHECKED, show_rain);
	lv_obj_set_state(st_summary, LV_STATE_CHECKED, show_summary);
	lv_obj_set_state(st_dawn, LV_STATE_CHECKED, dawn_min > 0);
	for (i = N_DAWN - 1; i >= 0 && dawn_lengths[i] != dawn_len; i--)
		;
	seg_show(&seg_dawn, i);
	snprintf(b, sizeof(b), "%d min", snooze_min);
	set_text_if(st_snooze_v, b);
	lv_obj_set_style_opa(lv_obj_get_parent(seg_dawn.b[0]), dawn_min > 0 ? LV_OPA_COVER : 110, 0);
	if (ns_from != ns_to) {
		st_from = ns_from;
		st_to = ns_to;
	}
	lv_obj_set_state(st_night, LV_STATE_CHECKED, ns_from != ns_to);
	for (i = 0; i < 2; i++) {
		int m = i ? st_to : st_from;

		snprintf(b, sizeof(b), "%02d:%02d", m / 60, m % 60);
		set_text_if(st_time_l[i], b);
	}
	lv_obj_set_style_opa(lv_obj_get_parent(st_time_l[0]), ns_from != ns_to ? LV_OPA_COVER : 110, 0);
	lv_obj_set_state(st_stars, LV_STATE_CHECKED, show_stars);
	lv_obj_set_state(st_afar, LV_STATE_CHECKED, afar_ok);
	lv_obj_set_state(st_mic, LV_STATE_CHECKED, mic_ok);
	seg_show(&seg_light, star_light);
	lv_obj_set_style_opa(lv_obj_get_parent(st_stars), ns_from != ns_to ? LV_OPA_COVER : 110, 0);
	lv_obj_set_style_opa(lv_obj_get_parent(seg_light.b[0]), ns_from != ns_to && show_stars ? LV_OPA_COVER : 110, 0);
	st_tiles();
}

/* the two sliders follow the control centre's */
static void st_levels(void)
{
	load_brightness();
	show_auto();
	load_volume();
	lv_slider_set_value(st_bright, lv_slider_get_value(cc_bright), LV_ANIM_OFF);
}

static bool dev_shown(void)
{
	return !lv_obj_is_hidden(st_sub) && st_sec == SEC_DEVICE;
}

/* a section, over the tiles */
static void st_open(int sec)
{
	st_sec = sec;
	for (int i = 0; i < N_SECS; i++)
		lv_obj_set_hidden(st_pane[i], i != sec);
	lv_label_set_text(st_title, secs[sec].name);
	lv_obj_scroll_to_y(st_pane[sec], 0, LV_ANIM_OFF);
	st_levels();
	st_fill();
	push(st_sub);
	update_device(NULL);
	lv_timer_resume(pv_timer);
}

/* the page comes in */
static void settings_in(void)
{
	static char seen[96];
	char now[96];

	load_alarms();
	if (lv_timer_get_paused(snooze_timer))
		load_snooze();
	if (dawn_min > 0)
		dawn_len = dawn_min;
	st_levels();
	/* the previews again, if what's behind them or in their pill isn't the same */
	snprintf(now, sizeof(now), "%d %d %d %.24s %.40s", home_cur, glass_liquid, (int)icon_style, wx.temp, wx.cond);
	if (strcmp(now, seen)) {
		strcpy(seen, now);
		pv_serial++;
	}
	st_from_clock = false;
	st_fill();
	lv_timer_resume(pv_timer);
}

/* the section away, at once */
static void settings_out(void)
{
	if (!st_sub || lv_obj_is_hidden(st_sub))
		return;
	if (st_sec == SEC_DEVICE)
		dev_leave();
	pop_now(st_sub);
}

/* a section, from somewhere else than its tile */
static void open_section(int sec, bool from_clock)
{
	from_clock &= tab == TAB_CLOCK;
	go_to(TAB_SETTINGS, false);
	st_from_clock = from_clock;
	if (from_clock)
		lv_obj_set_hidden(bar, true);	/* until it's there */
	st_open(sec);
}

/* its Wi-Fi is lost: straight to the code that joins the clock's own */
static void open_wifi_qr(void)
{
	open_section(SEC_DEVICE, false);
	wifi_qr_show();
}

/* the tiles say what's true while they show */
static void check_tiles(lv_timer_t *t)
{
	(void)t;
	if (tab == TAB_SETTINGS && lv_obj_is_hidden(st_sub) && !moving_views())
		st_tiles();
}

/* ---- what a tap does ---- */

static void on_st_back(lv_event_t *e)
{
	(void)e;
	if (st_from_clock) {			/* the clock, under it */
		go_to(TAB_CLOCK, false);
		st_from_clock = true;
		lv_obj_set_hidden(st_sub, false);
		pop(st_sub);
		return;
	}
	if (st_sec == SEC_DEVICE)
		dev_leave();
	st_tiles();
	pop(st_sub);
}

static void on_st_tile(lv_event_t *e)
{
	st_open((int)(intptr_t)lv_event_get_user_data(e));
}

static void on_st_face(lv_event_t *e)
{
	set_face((enum face_id)(intptr_t)lv_event_get_user_data(e));
	save_choices();
	st_fill();
}

static void apply_colour(void)
{
	for (int i = 0; i < N_FACES; i++)	/* only those that show it */
		if (!faces[i].colour && pv[i].drawn == pv_serial)
			pv[i].drawn++;
	previews_stale();
	update_face(NULL);
}

static void apply_background(void)
{
	time_t now = now_s();
	struct tm tm;

	localtime_r(&now, &tm);
	cur_moment = moment_at(tm.tm_hour);
	paint_background(true);
	previews_stale();
}

static void apply_glass(void)
{
	glass_styles((bg_wallpaper && wallpaper) || (night && wallpaper_night) ? MOMENT_NUIT : cur_moment);
	lv_obj_invalidate(lv_screen_active());
	previews_stale();
}

static void apply_icons(void)
{
	update_weather(NULL);
	previews_stale();
}

static void on_st_colour(lv_event_t *e)
{
	uint32_t c = colours[(intptr_t)lv_event_get_user_data(e)];

	if (c == face_colour)
		return;
	face_colour = c;
	apply_colour();
	save_choices();
	st_fill();
}

static void on_st_bg(lv_event_t *e)
{
	int b = (int)(intptr_t)lv_event_get_user_data(e);

	if (b == bg_get())
		return;
	bg_set(b);
	apply_background();
	save_choices();
	st_fill();
}

static void on_st_glass(lv_event_t *e)
{
	glass_liquid = lv_event_get_user_data(e) == NULL;
	apply_glass();
	save_choices();
	st_fill();
}

static void on_st_icons(lv_event_t *e)
{
	icon_style = lv_event_get_user_data(e) ? STYLE_HA : STYLE_LINE;
	apply_icons();
	save_choices();
	st_fill();
}

/* a switch, for one of our own settings */
static void on_st_flag(lv_event_t *e)
{
	bool *flag = lv_event_get_user_data(e);

	*flag = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
	update_weather(NULL);
	save_choices();
	st_tiles();
}

static void on_st_bright(lv_event_t *e)
{
	(void)e;
	lv_slider_set_value(cc_bright, lv_slider_get_value(st_bright), LV_ANIM_OFF);
	on_bright(NULL);
	lv_obj_set_state(st_auto, LV_STATE_CHECKED, cc_auto_on);
}

static void on_st_auto(lv_event_t *e)
{
	if (lv_obj_has_state(st_auto, LV_STATE_CHECKED) != cc_auto_on)
		on_auto(e);
}

static void on_st_dawn(lv_event_t *e)
{
	(void)e;
	dawn_min = lv_obj_has_state(st_dawn, LV_STATE_CHECKED) ? dawn_len : 0;
	save_dawn();
	st_fill();
}

static void on_st_dawn_len(lv_event_t *e)
{
	dawn_len = dawn_lengths[(intptr_t)lv_event_get_user_data(e)];
	dawn_min = dawn_len;		/* choosing a length turns it on */
	save_dawn();
	st_fill();
}

/* − and +: a step a tap, or one after the other while the finger stays; saved once it's over */
static void on_st_snooze(lv_event_t *e)
{
	char b[32];

	snooze_step(lv_event_get_user_data(e) != NULL);
	snprintf(b, sizeof(b), "%d min", snooze_min);
	set_text_if(st_snooze_v, b);
	lv_timer_reset(snooze_timer);
	lv_timer_resume(snooze_timer);
}

static void on_st_night(lv_event_t *e)
{
	(void)e;
	if (lv_obj_has_state(st_night, LV_STATE_CHECKED)) {
		ns_from = st_from;
		ns_to = st_to;
	} else {
		ns_from = ns_to = 0;
	}
	save_choices();
	st_fill();
}

/* the night's hours, by half an hour: data is 0 or 1 (from, to), and 2 for later */
static void on_st_step(lv_event_t *e)
{
	int what = (int)(intptr_t)lv_event_get_user_data(e);
	int *m = what & 1 ? &st_to : &st_from, other = what & 1 ? st_from : st_to;

	do
		*m = ((*m / 30 + (what & 2 ? 1 : 47)) % 48) * 30;
	while (*m == other);			/* the same: that's no night at all */
	ns_from = st_from;
	ns_to = st_to;
	save_choices();
	st_fill();
}

static void stars_peek(void);

static void on_st_stars(lv_event_t *e)
{
	(void)e;
	show_stars = lv_obj_has_state(st_stars, LV_STATE_CHECKED);
	save_choices();
	st_fill();
}

static void on_st_afar(lv_event_t *e)
{
	(void)e;
	afar_ok = lv_obj_has_state(st_afar, LV_STATE_CHECKED);
	save_choices();
}

static void on_st_mic(lv_event_t *e)
{
	(void)e;
	mic_ok = lv_obj_has_state(st_mic, LV_STATE_CHECKED);
	save_choices();
}

static void on_st_light(lv_event_t *e)
{
	star_light = (int)(intptr_t)lv_event_get_user_data(e);
	save_choices();
	st_fill();
}

static void on_st_see_stars(lv_event_t *e)
{
	(void)e;
	stars_peek();
}

static void on_st_summary(lv_event_t *e)
{
	(void)e;
	open_summary();
}

/* ---- the sections ---- */

static lv_obj_t *st_slider(lv_obj_t *card, enum icon_id id, int min, int max, lv_event_cb_t cb)
{
	lv_obj_t *r = st_row(card, "", NULL), *s;

	lv_obj_set_height(r, 104);
	lv_obj_delete(lv_obj_get_child(r, 0));
	icon(r, id, 32, LV_OPA_COVER);
	s = cc_slider(r, min, max, cb);
	lv_obj_set_height(s, 68);
	lv_obj_set_style_radius(s, 22, 0);
	lv_obj_set_style_radius(s, 22, LV_PART_INDICATOR);
	lv_obj_set_gesture_bubble(s, false);	/* dragged to the right, it isn't a swipe back */
	return s;
}

static void st_faces(lv_obj_t *pane)
{
	lv_obj_t *c, *r, *l;
	int i;

	c = st_card(pane);
	r = st_colours = box(c);
	lv_obj_set_size(r, ST_W, 84);
	lv_obj_set_style_pad_hor(r, 20, 0);
	row_layout(r, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);
	for (i = 0; i < N_COLOURS; i++) {
		lv_obj_t *o = st_colour[i] = box(r);

		lv_obj_set_size(o, 50, 50);
		lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
		lv_obj_set_style_bg_color(o, lv_color_hex(i ? colours[i] : 0xff5a7d), 0);
		if (!i) {			/* the face's own */
			lv_obj_set_style_bg_grad_color(o, lv_color_hex(0x4aa3ff), 0);
			lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_HOR, 0);
		}
		lv_obj_set_clickable(o, true);
		lv_obj_set_ext_click_area(o, 12);
		lv_obj_add_event_cb(o, on_st_colour, LV_EVENT_CLICKED, (void *)(intptr_t)i);
	}
	r = box(pane);
	lv_obj_set_width(r, ST_W);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(r, 14, 0);
	lv_obj_set_style_pad_top(r, 6, 0);
	for (i = 0; i < N_FACES; i++) {
		lv_obj_t *o = box(r);

		lv_obj_set_size(o, PV_W, PV_H + 40);
		lv_obj_set_clickable(o, true);
		lv_obj_add_event_cb(o, on_st_face, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		pv[i].cell = box(o);
		lv_obj_set_size(pv[i].cell, PV_W, PV_H);
		lv_obj_set_style_bg_color(pv[i].cell, lv_color_hex(0x101012), 0);
		lv_obj_set_style_bg_opa(pv[i].cell, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(pv[i].cell, PV_R, 0);
		pv[i].img = lv_image_create(pv[i].cell);
		if ((pv[i].px = calloc(PV_W * PV_H, 4))) {
			dsc_init(&pv[i].dsc, pv[i].px);
			pv[i].dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
			pv[i].dsc.header.w = PV_W;
			pv[i].dsc.header.h = PV_H;
			pv[i].dsc.header.stride = PV_W * 4;
			pv[i].dsc.data_size = PV_W * PV_H * 4;
			lv_image_set_src(pv[i].img, &pv[i].dsc);
		}
		l = text(o, ui_font(REGULAR, 20), 235);
		lv_label_set_text(l, faces[i].name);
		lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -4);
	}
}

static void st_backs(lv_obj_t *pane)
{
	static const char *const glasses[] = { "Liquide", "Dépoli" };
	lv_obj_t *r, *l;

	seg_make(&seg_glass, st_row(st_card(pane), "Verre", NULL), glasses, 2, 140, on_st_glass);
	r = box(pane);
	lv_obj_set_width(r, ST_W);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_column(r, (ST_W - 4 * TH_W) / 3, 0);
	lv_obj_set_style_pad_row(r, 12, 0);
	lv_obj_set_style_pad_top(r, 6, 0);
	for (int i = 0; i < N_BGS; i++) {
		lv_obj_t *o = box(r);

		lv_obj_set_size(o, TH_W, TH_H + 38);
		lv_obj_set_clickable(o, true);
		lv_obj_add_event_cb(o, on_st_bg, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		th[i].img = lv_image_create(o);
		if ((th[i].px = calloc(TH_W * TH_H, 4))) {
			dsc_init(&th[i].dsc, th[i].px);
			th[i].dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
			th[i].dsc.header.w = TH_W;
			th[i].dsc.header.h = TH_H;
			th[i].dsc.header.stride = TH_W * 4;
			th[i].dsc.data_size = TH_W * TH_H * 4;
			lv_image_set_src(th[i].img, &th[i].dsc);
		}
		l = text(o, ui_font(REGULAR, 20), 235);
		lv_label_set_text(l, bg_name(i));
		lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -4);
		lv_obj_set_hidden(o, !i && !wallpaper);
	}
}

/* − or + */
static lv_obj_t *st_less_more(lv_obj_t *r, bool more)
{
	lv_obj_t *b = box(r), *l;

	lv_obj_set_size(b, 72, 58);
	lv_obj_set_style_radius(b, 18, 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(0x3a3a3c), 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(0x5a5a5e), LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_clickable(b, true);
	lv_obj_set_ext_click_area(b, 6);
	l = text(b, f_title, LV_OPA_COVER);
	lv_label_set_text(l, more ? "+" : "−");
	lv_obj_align(l, LV_ALIGN_CENTER, 0, -2);
	return b;
}

/* what's between them */
static lv_obj_t *st_between(lv_obj_t *r, int w)
{
	lv_obj_t *l = text(r, ui_font(BOLD, 24), LV_OPA_COVER);

	lv_obj_set_width(l, w);
	lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	return l;
}

/* one of the night's two hours: earlier, the hour, later */
static void st_step(lv_obj_t *r, int which)
{
	lv_obj_add_event_cb(st_less_more(r, false), on_st_step, LV_EVENT_CLICKED, (void *)(intptr_t)which);
	st_time_l[which] = st_between(r, 78);
	lv_obj_add_event_cb(st_less_more(r, true), on_st_step, LV_EVENT_CLICKED, (void *)(intptr_t)(which | 2));
}

/* how long Répéter waits */
static void st_snooze(lv_obj_t *r)
{
	for (int more = 0; more < 2; more++) {
		lv_obj_t *b = st_less_more(r, more);

		lv_obj_add_event_cb(b, on_st_snooze, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)more);
		lv_obj_add_event_cb(b, on_st_snooze, LV_EVENT_LONG_PRESSED_REPEAT, (void *)(intptr_t)more);
		if (!more)
			st_snooze_v = st_between(r, 90);
	}
	snooze_timer = lv_timer_create(save_snooze, 500, NULL);
	lv_timer_pause(snooze_timer);
}

/* a row of the device's: its label, what it is, and a button */
static lv_obj_t *st_dev(lv_obj_t *card, const char *label, lv_obj_t **what)
{
	lv_obj_t *r = st_row(card, label, " "), *col = lv_obj_get_child(r, 0);

	*what = lv_obj_get_child(col, 1);
	lv_obj_set_width(*what, lv_pct(100));
	lv_label_set_long_mode(*what, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_height(r, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_ver(r, 15, 0);
	return r;
}

/* ---- the USB port: for a computer, to send it files, or to charge a phone ----
 * As a charger it gives 5 V, as a computer's port does: one on the other can harm the computer's.
 * So Chargeur is asked twice, and clock-usb doesn't switch when it sees a computer. */
static const char *const usb_modes[] = { "pc", "files", "charger" };

static void usb_command(const char *mode)
{
	dev_usb_asked = tick_ms();
	if (fork() == 0) {
		execl(USB_CTL, USB_CTL, mode, (char *)NULL);
		_exit(127);
	}
}

static void dev_usb_show(const char *mode)
{
	int i = 2;

	while (i > 0 && strcmp(mode, usb_modes[i]))
		i--;
	seg_show(&seg_usb, i);
}

static void on_st_usb(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);

	if (i == seg_usb.sel)
		return;
	if (!strcmp(usb_modes[i], "charger")) {
		lv_obj_set_hidden(dev_usb_ask, false);
		lv_obj_move_foreground(dev_usb_ask);
		return;
	}
	dev_usb_show(usb_modes[i]);
	if (!strcmp(usb_modes[i], "files"))
		set_text_if(dev_usb_text, "Préparation des fichiers…");
	usb_command(usb_modes[i]);
}

/* the warning's two buttons */
static void on_usb_answer(lv_event_t *e)
{
	lv_obj_set_hidden(dev_usb_ask, true);
	if (!lv_event_get_user_data(e))
		return;
	dev_usb_show("charger");
	set_text_if(dev_usb_text, "Vérification : pas d'ordinateur branché ?");
	usb_command("charger");
}

static void create_usb_ask(void)
{
	lv_obj_t *card, *l, *r, *b;

	dev_usb_ask = box(st_sub);
	lv_obj_set_size(dev_usb_ask, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(dev_usb_ask, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(dev_usb_ask, 170, 0);
	lv_obj_set_clickable(dev_usb_ask, true);	/* nothing under it is touched */
	lv_obj_set_gesture_bubble(dev_usb_ask, false);
	lv_obj_set_hidden(dev_usb_ask, true);

	card = box(dev_usb_ask);
	lv_obj_set_size(card, 600, 316);
	lv_obj_center(card);
	lv_obj_set_style_radius(card, 32, 0);
	lv_obj_set_style_bg_color(card, lv_color_hex(ST_FILL), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_all(card, 26, 0);
	l = text(card, f_title, LV_OPA_COVER);
	lv_label_set_text(l, "Passer en chargeur ?");
	l = text(card, ui_font(REGULAR, 22), 225);
	lv_obj_set_pos(l, 0, 44);
	lv_label_set_text(l, "Le port rechargera un téléphone.");
	l = text(card, ui_font(BOLD, 22), LV_OPA_COVER);
	lv_obj_set_style_text_color(l, lv_color_hex(ORANGE), 0);
	lv_obj_set_pos(l, 0, 84);
	lv_obj_set_width(l, 548);
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
	lv_label_set_text(l, "Ne branche jamais un ordinateur dessus, même éteint : ça pourrait abîmer son port.");
	r = box(card);
	lv_obj_set_size(r, 548, 76);
	lv_obj_align(r, LV_ALIGN_BOTTOM_MID, 0, 0);
	row_layout(r, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);
	for (int yes = 0; yes < 2; yes++) {
		b = pill_button(r, yes ? "Passer en chargeur" : "Annuler", yes ? 316 : 216, 76, f_body_b, on_usb_answer,
				(void *)(intptr_t)yes);
		solid(b, yes ? ST_BLUE : 0x48484a, 0xffffff);
		lv_obj_set_style_shadow_width(b, 0, 0);
	}
}

static void on_qr_button(lv_event_t *e)
{
	wifi_qr_hide();
	if (lv_event_get_user_data(e))
		return;
	agent_run("hotspot", "off");
	set_button(dev_wifi_btn, "Patiente…", false);
}

static void create_wifi_qr(void)
{
	static const char *const steps[] = {
		"1.  Vise-le avec l'appareil photo du téléphone, puis accepte de rejoindre le Wi-Fi.",
		"2.  Une page s'ouvre : choisis ton Wi-Fi et tape son mot de passe.",
	};
	lv_obj_t *card, *l, *b;

	dev_qr_sheet = box(st_sub);
	lv_obj_set_size(dev_qr_sheet, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(dev_qr_sheet, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(dev_qr_sheet, LV_OPA_COVER, 0);
	lv_obj_set_clickable(dev_qr_sheet, true);	/* nothing under it is touched */
	lv_obj_set_gesture_bubble(dev_qr_sheet, false);
	lv_obj_set_hidden(dev_qr_sheet, true);

	/* black on white, with a margin: phones want both */
	card = box(dev_qr_sheet);
	lv_obj_set_size(card, 368, 368);
	lv_obj_align(card, LV_ALIGN_LEFT_MID, 24, 0);
	lv_obj_set_style_radius(card, 28, 0);
	lv_obj_set_style_bg_color(card, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	dev_qr = lv_qrcode_create(card);
	lv_qrcode_set_size(dev_qr, 29 * 10);
	lv_obj_center(dev_qr);

	l = text(dev_qr_sheet, f_title, LV_OPA_COVER);
	lv_obj_set_pos(l, 416, 54);
	lv_label_set_text(l, "Scanne ce code");
	for (int i = 0; i < 2; i++) {
		l = text(dev_qr_sheet, ui_font(REGULAR, 22), 235);
		lv_obj_set_pos(l, 416, 104 + i * 94);
		lv_obj_set_width(l, 360);
		lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
		lv_label_set_text(l, steps[i]);
	}
	dev_qr_type = text(dev_qr_sheet, ui_font(REGULAR, 18), 150);
	lv_obj_set_pos(dev_qr_type, 416, 280);
	lv_obj_set_width(dev_qr_type, 360);
	lv_label_set_long_mode(dev_qr_type, LV_LABEL_LONG_MODE_WRAP);
	for (int ok = 0; ok < 2; ok++) {
		b = pill_button(dev_qr_sheet, ok ? "OK" : "Arrêter", 172, 64, f_body_b, on_qr_button, (void *)(intptr_t)ok);
		lv_obj_set_pos(b, ok ? 604 : 416, 386);
		solid(b, ok ? ST_BLUE : 0x48484a, 0xffffff);
		lv_obj_set_style_shadow_width(b, 0, 0);
	}
}

static void st_device(lv_obj_t *pane)
{
	static const char *const ports[] = { "PC", "Fichiers", "Chargeur" };	/* usb_modes */
	lv_obj_t *c = st_card(pane), *r;

	/* the Wi-Fi: where it's connected, and the clock's own Wi-Fi to change it from a phone */
	r = st_dev(c, "Wi-Fi", &dev_wifi_text);
	dev_wifi_btn = st_button(r, "Changer", on_dev_wifi);
	r = st_dev(c, "Tableau de bord", &dev_pair_text);
	dev_code = text(r, ui_font(BOLD, 34), LV_OPA_COVER);
	lv_obj_set_style_text_letter_space(dev_code, 3, 0);
	dev_pair_btn = st_button(r, "Associer", on_dev_pair);
	r = st_dev(c, "Mises à jour", &dev_upd_text);
	dev_upd_btn = st_button(r, "Rechercher", on_dev_update);

	dev_usb = st_card(pane);
	r = st_dev(dev_usb, "Port USB", &dev_usb_text);
	seg_make(&seg_usb, r, ports, 3, 108, on_st_usb);
	lv_obj_set_hidden(dev_usb, true);
	create_usb_ask();
	create_wifi_qr();

	c = st_card(pane);
	st_afar = st_switch(st_row(c, "Contrôle à distance", "L'écran se touche aussi depuis le tableau de bord"),
			    on_st_afar, NULL);
	st_mic = st_switch(st_row(c, "Écoute du micro", "Le tableau de bord peut entendre la pièce"), on_st_mic, NULL);

	r = st_row(st_card(pane), "Version", NULL);
	lv_obj_delete(lv_obj_get_child(r, 0));
	lv_label_set_text(text(r, ui_font(REGULAR, 20), 150), "Version");
	dev_version = text(r, ui_font(REGULAR, 20), LV_OPA_COVER);
	lv_obj_set_flex_grow(dev_version, 1);
	lv_label_set_text(text(r, ui_font(REGULAR, 20), 150), "N° de série");
	dev_serial = text(r, ui_font(REGULAR, 20), LV_OPA_COVER);
	lv_timer_create(update_device, 500, NULL);
}

/* the page: eight places, the face's tile taking two, with its picture */
static void st_page(lv_obj_t *scr)
{
	int w = (PAGE_W - 3 * 12) / 4, h = (PAGE_H - 12) / 2, at = 0;

	st = new_page(scr);
	for (int i = 0; i < N_SECS; i++) {
		lv_obj_t *o = box(st), *t, *l;

		lv_obj_set_pos(o, EDGE + at % 4 * (w + 12), PAGE_Y + at / 4 * (h + 12));
		lv_obj_set_size(o, i == SEC_FACE ? 2 * w + 12 : w, h);
		at += i == SEC_FACE ? 2 : 1;
		glass(o, 30, false);
		lv_obj_set_clickable(o, true);
		lv_obj_add_event_cb(o, on_st_tile, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		t = box(o);
		lv_obj_set_pos(t, 18, 18);
		lv_obj_set_size(t, 54, 54);
		lv_obj_set_style_radius(t, 15, 0);
		lv_obj_set_style_bg_color(t, lv_color_hex(secs[i].colour), 0);
		lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
		lv_obj_center(icon(t, secs[i].icon, 34, LV_OPA_COVER));
		l = text(o, f_body_b, LV_OPA_COVER);
		lv_label_set_text(l, secs[i].name);
		lv_obj_set_pos(l, 18, top_at(f_body_b, h - 47));
		l = st_tile_v[i] = text(o, f_small, 215);
		lv_obj_set_width(l, (i == SEC_FACE ? 2 * w + 12 - PV_W - 14 : w) - 18 - 10);
		one_line(l);
		lv_obj_set_pos(l, 18, top_at(f_small, h - 20));
		if (i == SEC_FACE) {
			st_tile_pv = lv_image_create(o);
			lv_obj_set_size(st_tile_pv, PV_W, PV_H);
			lv_obj_align(st_tile_pv, LV_ALIGN_RIGHT_MID, -16, 0);
		}
	}
}

static void create_settings_app(lv_obj_t *scr)
{
	static const char *const icons[] = { "Lignes", "Couleur" };
	static const char *const lengths[] = { "15 min", "30 min", "45 min" };
	static const char *const lights[] = { "Faible", "Moyenne", "Forte" };
	lv_obj_t *l, *o, *c, *r;
	int i;

	pv_timer = lv_timer_create(on_pv_timer, 30, NULL);
	lv_timer_pause(pv_timer);
	st_page(scr);

	st_sub = box(scr);
	lv_obj_set_size(st_sub, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(st_sub, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(st_sub, LV_OPA_COVER, 0);
	lv_obj_set_clickable(st_sub, true);
	lv_obj_set_gesture_bubble(st_sub, false);
	lv_obj_set_hidden(st_sub, true);
	for (i = 0; i < N_SECS; i++) {
		o = st_pane[i] = box(st_sub);
		lv_obj_set_pos(o, 0, HEAD_END - 6);
		lv_obj_set_size(o, SCREEN_W, SCREEN_H - HEAD_END + 6);
		lv_obj_set_overflow_visible(o, false);
		lv_obj_set_scrollable(o, true);
		lv_obj_set_scroll_dir(o, LV_DIR_VER);
		lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_OFF);
		lv_obj_set_clickable(o, true);
		lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_left(o, EDGE, 0);
		lv_obj_set_style_pad_top(o, 6, 0);
		lv_obj_set_style_pad_bottom(o, 16, 0);
		lv_obj_set_style_pad_row(o, 14, 0);
	}
	st_title = head(st_sub, "Réglages", on_st_back);
	o = lv_obj_get_child(st_sub, N_SECS);		/* its arrow: no glass here */
	solid(o, ST_FILL, 0xffffff);
	lv_obj_set_style_shadow_width(o, 0, 0);

	st_faces(st_pane[SEC_FACE]);
	st_backs(st_pane[SEC_BACK]);

	c = st_card(st_pane[SEC_SHOW]);
	st_bright = st_slider(c, IC_SUN, 1, 100, on_st_bright);
	st_auto = st_switch(st_row(c, "Luminosité automatique", "Selon la lumière de la pièce"), on_st_auto, NULL);
	c = st_card(st_pane[SEC_SHOW]);
	st_vol = st_slider(c, IC_VOLUME, 0, VOLUME_MAX, on_vol);
	st_vol_v = text(lv_obj_get_parent(st_vol), ui_font(BOLD, 24), LV_OPA_COVER);
	lv_obj_set_width(st_vol_v, 56);
	lv_obj_set_style_text_align(st_vol_v, LV_TEXT_ALIGN_RIGHT, 0);
	o = text(c, f_small, LV_OPA_COVER);
	lv_obj_set_style_text_color(o, lv_color_hex(ST_GREY), 0);
	lv_obj_set_style_margin_left(o, 26, 0);
	lv_obj_set_style_margin_top(o, -6, 0);
	lv_obj_set_style_margin_bottom(o, 16, 0);
	lv_label_set_text(o, "Le même volume pour la musique et les réveils");

	c = st_card(st_pane[SEC_WEATHER]);
	st_sky = st_switch(st_row(c, "Fond animé", "Soleil, gouttes, neige… derrière les prévisions"), on_st_flag,
			   &show_sky);
	st_rain = st_switch(st_row(c, "Annonce de la pluie", "« Pluie dans 20 min », à la place du temps qu'il fait"),
			    on_st_flag, &show_rain);
	seg_make(&seg_icons, st_row(c, "Icônes", NULL), icons, 2, 140, on_st_icons);

	c = st_card(st_pane[SEC_MORNING]);
	st_dawn = st_switch(st_row(c, "Simulateur d'aube", "L'écran s'éclaire peu à peu avant le réveil"), on_st_dawn,
			    NULL);
	seg_make(&seg_dawn, st_row(c, "Durée", NULL), lengths, N_DAWN, 120, on_st_dawn_len);
	c = st_card(st_pane[SEC_MORNING]);
	r = st_row(c, "Bilan du matin", "La météo et la journée, après « Arrêter »");
	st_button(r, "Voir", on_st_summary);
	st_summary = st_switch(r, on_st_flag, &show_summary);
	st_snooze(st_row(st_card(st_pane[SEC_MORNING]), "Répéter", "Le réveil sonne de nouveau après"));

	c = st_card(st_pane[SEC_NIGHT]);
	st_night = st_switch(st_row(c, "Écran de nuit", "Noir, avec seulement l'heure"), on_st_night, NULL);
	r = st_row(c, "", NULL);
	lv_obj_delete(lv_obj_get_child(r, 0));
	row_layout(r, LV_FLEX_ALIGN_START, 8);
	l = text(r, ui_font(REGULAR, 24), LV_OPA_COVER);
	lv_label_set_text(l, "De");
	lv_obj_set_flex_grow(l, 1);
	st_step(r, 0);
	l = text(r, ui_font(REGULAR, 24), LV_OPA_COVER);
	lv_label_set_text(l, "à");
	lv_obj_set_flex_grow(l, 1);
	lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	st_step(r, 1);
	c = st_card(st_pane[SEC_NIGHT]);
	r = st_row(c, "Ciel étoilé", "Le vrai ciel au-dessus de toi, à la place du noir");
	st_button(r, "Voir", on_st_see_stars);
	st_stars = st_switch(r, on_st_stars, NULL);
	seg_make(&seg_light, st_row(c, "Lumière du ciel", NULL), lights, N_LIGHTS, 124, on_st_light);

	st_device(st_pane[SEC_DEVICE]);
	lv_timer_create(check_tiles, 1000, NULL);
}

/* ---- the dashboard's side of the settings --------------------------------------------------- */

/*
 * look_file, for clock-agent: what's in use (as in choices_file, but all of it), whether there's
 * a picture for the background, the colours offered, the backgrounds: key|name, and the faces:
 * key|name|1 if it takes a colour|1 if the background shows behind it.
 */
static void publish_look(void)
{
	char tmp[300];
	FILE *f;
	int i;

	snprintf(tmp, sizeof(tmp), "%s.new", look_file);
	if (!(f = fopen(tmp, "w")))
		return;
	fprintf(f, "face=%s\ncolour=", faces[face_id].key);
	if (face_colour)
		fprintf(f, "%06x", (unsigned)face_colour);
	fprintf(f, "\nbackground=%s\nglass=%s\nicons=%s\n", bg_key(bg_get()), glass_liquid ? "liquid" : "frosted",
		icon_style == STYLE_HA ? "ha" : "line");
	if (ns_from == ns_to)
		fprintf(f, "night=off\n");
	else
		fprintf(f, "night=%02d:%02d-%02d:%02d\n", ns_from / 60, ns_from % 60, ns_to / 60, ns_to % 60);
	fprintf(f, "sky=%d\nrain=%d\nsummary=%d\nstars=%d\nstarlight=%s\nremote=%d\nmic=%d\npicture=%d\ncolours=",
		show_sky, show_rain, show_summary, show_stars, star_light_keys[star_light], afar_ok, mic_ok,
		wallpaper != NULL);
	for (i = 1; i < N_COLOURS; i++)
		fprintf(f, "%s%06x", i > 1 ? "," : "", (unsigned)colours[i]);
	fprintf(f, "\nbackgrounds=");
	for (i = 0; i < N_BGS; i++)
		fprintf(f, "%s%s|%s", i ? ";" : "", bg_key(i), bg_name(i));
	fprintf(f, "\nfaces=");
	for (i = 0; i < N_FACES; i++)
		fprintf(f, "%s%s|%s|%d|%d", i ? ";" : "", faces[i].key, faces[i].name, faces[i].colour, faces[i].back);
	fprintf(f, "\n");
	if (fclose(f) == 0)
		rename(tmp, look_file);
}

static void ns_again(void);

/* choices_file written by someone else: apply what's different, at once */
static void watch_choices(lv_timer_t *t)
{
	enum face_id was_face = face_id;
	uint32_t was_colour = face_colour;
	int was_bg = bg_get(), was_icons = icon_style;
	bool was_liquid = glass_liquid, was_rain = show_rain, was_stars = show_stars;
	int was_light = star_light;
	struct stat s;

	(void)t;
	memset(&s, 0, sizeof(s));
	stat(choices_file, &s);
	if (s.st_ino == choices_st.st_ino && s.st_size == choices_st.st_size &&
	    s.st_mtim.tv_sec == choices_st.st_mtim.tv_sec && s.st_mtim.tv_nsec == choices_st.st_mtim.tv_nsec)
		return;
	load_choices();
	if (bg_get() != was_bg)
		apply_background();
	if (glass_liquid != was_liquid)
		apply_glass();
	if ((int)icon_style != was_icons || show_rain != was_rain)
		apply_icons();
	if (face_id != was_face)
		set_face(face_id);
	if (face_colour != was_colour)
		apply_colour();
	if (show_stars != was_stars || star_light != was_light)
		ns_again();
	if (tab == TAB_SETTINGS)
		st_fill();
	publish_look();
}

static void init_paths(void)
{
	const char *run = "/run/clock", *var = "/var/lib/clock", *etc = "/etc/clock";

#ifdef SIM
	if (getenv("SIM_RUN"))
		run = var = etc = getenv("SIM_RUN");
	if (getenv("SIM_FONTS"))
		snprintf(font_dir, sizeof(font_dir), "%s", getenv("SIM_FONTS"));
	if (getenv("SIM_TIME"))
		sim_now = atol(getenv("SIM_TIME"));
#endif
	snprintf(weather_file, sizeof(weather_file), "%s/weather", run);
	snprintf(forecast_file, sizeof(forecast_file), "%s/forecast", run);
	snprintf(media_file, sizeof(media_file), "%s/media", run);
	snprintf(alarm_file, sizeof(alarm_file), "%s/alarm", run);
	snprintf(alarm_next_file, sizeof(alarm_next_file), "%s/alarm-next", run);
	snprintf(volume_file, sizeof(volume_file), "%s/volume", run);
	snprintf(status_file, sizeof(status_file), "%s/status", run);
	snprintf(dawn_file, sizeof(dawn_file), "%s/dawn", run);
	snprintf(air_file, sizeof(air_file), "%s/air", run);
	snprintf(vigilance_file, sizeof(vigilance_file), "%s/vigilance", run);
	snprintf(timer_file, sizeof(timer_file), "%s/timer", run);
	snprintf(nap_file, sizeof(nap_file), "%s/nap", run);
	snprintf(usb_file, sizeof(usb_file), "%s/usb", run);
	snprintf(nightscreen_file, sizeof(nightscreen_file), "%s/nightscreen", run);
	snprintf(wake_dir, sizeof(wake_dir), "/usr/local/share/clock/wake");
#ifdef SIM
	if (getenv("SIM_RUN"))
		snprintf(wake_dir, sizeof(wake_dir), "%s/wake", getenv("SIM_RUN"));
#endif
	snprintf(alarms_file, sizeof(alarms_file), "%s/alarms", var);
	snprintf(choices_file, sizeof(choices_file), "%s/face", var);
	snprintf(look_file, sizeof(look_file), "%s/look", run);
	snprintf(today_file, sizeof(today_file), "%s/today", run);
	snprintf(radios_file, sizeof(radios_file), "%s/radios.conf", etc);
	snprintf(place_file, sizeof(place_file), "%s/weather.conf", etc);
	snprintf(orbit_file, sizeof(orbit_file), "%s/iss.tle", var);
	snprintf(brightness_file, sizeof(brightness_file), "%s/brightness", var);
	snprintf(conf_file, sizeof(conf_file), "%s/clockface.conf", etc);
	snprintf(wallpaper_file, sizeof(wallpaper_file), "%s/wallpaper.ppm", etc);
	snprintf(night_file, sizeof(night_file), "%s/wallpaper-night.ppm", etc);
	snprintf(light_file, sizeof(light_file), "%s/light", run);
	snprintf(touch_file, sizeof(touch_file), "%s/touch", run);
	snprintf(agent_file, sizeof(agent_file), "%s/agent", run);
	snprintf(agent_pair_file, sizeof(agent_pair_file), "%s/agent-pair", run);
	snprintf(agent_update_file, sizeof(agent_update_file), "%s/agent-update", run);
	snprintf(notice_file, sizeof(notice_file), "%s/notice", run);
	snprintf(wifi_file, sizeof(wifi_file), "%s/wifi", run);
	snprintf(wifi_ap_file, sizeof(wifi_ap_file), "%s/wifi-ap", run);
	snprintf(wifi_ap_err, sizeof(wifi_ap_err), "%s/wifi-ap.error", run);
}

/* ---- the update card ------------------------------------------------------------------------ */

/*
 * While the agent installs an update (its file, /run/clock/agent-update): a glass card over
 * everything, on a dimmed screen, with the version, the step and a bar. The agent writes
 * progress=0-100 (the download 0-60, the install 60-97, done 100); an older agent doesn't, and
 * then each step has its own place on the bar. "Mise à jour terminée" stays a few seconds; so
 * does a failure, if this face saw the update under way. Touches stop at the card meanwhile.
 * The face itself restarts near the end when the update brings a new one: the new face picks
 * the card up from the file.
 */
#define UPD_DONE_MS	5000
#define UPD_FAIL_MS	8000
static lv_obj_t *upd_panel, *upd_version, *upd_step, *upd_pct, *upd_bar;
static bool upd_seen;			/* this face saw an update under way */
static uint32_t upd_until;		/* the result stays until then */
static char upd_last[32];

static bool upd_busy(const char *st)
{
	return !strcmp(st, "downloading") || !strcmp(st, "installing") ||
	       !strcmp(st, "rebooting") || !strcmp(st, "checking-boot");
}

static void update_card(lv_timer_t *t)
{
	char st[32], ver[64], prog[16], msg[200], line[256];
	const char *step = "";
	int p = -1;
	bool show = false, result = false;

	(void)t;
	kv_get(agent_update_file, "state", st, sizeof(st));
	kv_get(agent_update_file, "version", ver, sizeof(ver));
	kv_get(agent_update_file, "progress", prog, sizeof(prog));
	kv_get(agent_update_file, "message", msg, sizeof(msg));
	if (*prog)
		p = atoi(prog);
#ifdef SIM
	upd_seen = true;			/* a drawing of any state */
#endif
	if (!strcmp(st, "downloading")) {
		step = "Téléchargement…";
		if (p < 0)
			p = 10;
	} else if (!strcmp(st, "installing")) {
		step = "Installation…";
		if (p < 0)
			p = 75;
	} else if (!strcmp(st, "rebooting")) {
		step = "Redémarrage de l'horloge…";
		p = 100;
	} else if (!strcmp(st, "checking-boot")) {
		step = "Vérification du démarrage…";
		p = 100;
	} else if (!strcmp(st, "done")) {
		step = "Mise à jour terminée";
		p = 100;
		result = true;
	} else if (!strcmp(st, "error") || !strcmp(st, "rolledback")) {
		step = *msg ? msg : !strcmp(st, "error") ? "La mise à jour a échoué" :
						"Ancienne version remise";
		result = true;
	}
	if (upd_busy(st)) {
		upd_seen = true;
		show = true;
	} else if (result && upd_seen) {
		if (strcmp(st, upd_last))	/* it just ended: keep it a while */
			upd_until = tick_ms() + (!strcmp(st, "done") ? UPD_DONE_MS : UPD_FAIL_MS);
		show = (int32_t)(upd_until - tick_ms()) > 0;
#ifdef SIM
		show = true;
#endif
		if (!show)
			upd_seen = false;
	}
	snprintf(upd_last, sizeof(upd_last), "%s", st);
	if (!strcmp(alarm_state, "ringing"))	/* Répéter / Arrêter must stay reachable */
		show = false;

	if (!show) {
		if (!lv_obj_is_hidden(upd_panel))
			lv_obj_set_hidden(upd_panel, true);
		return;
	}
	if (p > 100)
		p = 100;
	snprintf(line, sizeof(line), *ver ? "Version %s" : "", ver);
	set_text_if(upd_version, line);
	lv_obj_set_hidden(upd_version, !*ver);
	set_text_if(upd_step, step);
	snprintf(line, sizeof(line), p >= 0 ? "%d %%" : "", p);
	set_text_if(upd_pct, line);
	lv_obj_set_hidden(upd_bar, p < 0);
	if (p >= 0 && lv_bar_get_value(upd_bar) != p)
		lv_bar_set_value(upd_bar, p, lv_obj_is_hidden(upd_panel) ? LV_ANIM_OFF : LV_ANIM_ON);
	if (lv_obj_is_hidden(upd_panel)) {
		cc_close_now();
		lv_obj_set_hidden(upd_panel, false);
		lv_obj_move_foreground(upd_panel);
	}
}

static void create_update_card(void)
{
	lv_obj_t *card, *row;

	upd_panel = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(upd_panel);
	lv_obj_set_size(upd_panel, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(upd_panel, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(upd_panel, 110, 0);		/* the screen, dimmed */
	lv_obj_set_clickable(upd_panel, true);			/* touches stop here */

	card = box(upd_panel);
	lv_obj_set_width(card, 520);
	glass(card, 34, false);
	lens_frost(card);			/* over any view */
	lv_obj_set_style_pad_hor(card, 36, 0);
	lv_obj_set_style_pad_top(card, 30, 0);
	lv_obj_set_style_pad_bottom(card, 32, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(card, 10, 0);
	lv_obj_center(card);

	lv_label_set_text(text(card, f_title, LV_OPA_COVER), "Mise à jour");
	upd_version = text(card, f_pill, 190);
	upd_bar = lv_bar_create(card);
	lv_obj_remove_style_all(upd_bar);
	lv_obj_set_size(upd_bar, lv_pct(100), 10);
	lv_obj_set_style_margin_top(upd_bar, 14, 0);
	lv_bar_set_range(upd_bar, 0, 100);
	lv_obj_set_style_radius(upd_bar, 5, 0);
	lv_obj_set_style_bg_color(upd_bar, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(upd_bar, 61, 0);
	lv_obj_set_style_radius(upd_bar, 5, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(upd_bar, lv_color_white(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(upd_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_anim_duration(upd_bar, 400, 0);

	row = box(card);
	lv_obj_set_width(row, lv_pct(100));
	row_layout(row, LV_FLEX_ALIGN_SPACE_BETWEEN, 12);
	upd_step = text(row, f_body, 230);
	lv_obj_set_flex_grow(upd_step, 1);
	lv_label_set_long_mode(upd_step, LV_LABEL_LONG_MODE_WRAP);
	upd_pct = text(row, f_body_b, LV_OPA_COVER);

	lv_obj_set_hidden(upd_panel, true);
	update_card(NULL);
	lv_timer_create(update_card, 300, NULL);
}

/* ---- the night screen ---------------------------------------------------------------------- */

/*
 * Between NIGHT_SCREEN's hours, once nobody has touched the screen for NIGHT_SCREEN_TOUCH_S
 * seconds: black, with only the time, above everything. /run/clock/nightscreen (rewritten
 * every second, so it goes stale if the face stops) tells autobright to keep the backlight
 * very low. A touch puts it away at once, and that touch does nothing else. The dawn and a
 * ringing alarm always win: their own views need the light; once an alarm has rung, the
 * night is over and the night screen waits for its hours to come round again.
 *
 * With "Ciel étoilé" on (Réglages), it's the sky over the clock instead (below): the time is
 * smaller, in the corner, and the backlight a few times that of the black screen, as chosen; the
 * time's own grey makes up for most of it. There a finger that slides turns the window, and only a
 * tap puts it away.
 */
static lv_obj_t *ns_time;
static bool ns_hold;			/* touched, but to look around: it stays */
static bool ns_peek;			/* asked for in Réglages, at any hour */

static bool ns_hours(time_t now)
{
	struct tm tm;
	int m;

	if (ns_from == ns_to)
		return false;
	localtime_r(&now, &tm);
	m = tm.tm_hour * 60 + tm.tm_min;
	return ns_from < ns_to ? m >= ns_from && m < ns_to : m >= ns_from || m < ns_to;
}

/* in the second half of NIGHT_SCREEN's hours (closer to its end than its start) */
static bool ns_late(time_t now)
{
	struct tm tm;
	int m, since, len;

	localtime_r(&now, &tm);
	m = tm.tm_hour * 60 + tm.tm_min;
	len = (ns_to - ns_from + 1440) % 1440;
	since = (m - ns_from + 1440) % 1440;
	return since * 2 >= len;
}

static void ns_flag(int times)		/* NIGHT_CURVE's light, that many times; 0: not the night's */
{
	char tmp[310];
	FILE *f;

	if (!times) {
		unlink(nightscreen_file);
		return;
	}
	snprintf(tmp, sizeof(tmp), "%s.new", nightscreen_file);
	if ((f = fopen(tmp, "w"))) {
		fprintf(f, "%d\n", times);
		if (fclose(f) == 0)
			rename(tmp, nightscreen_file);
	}
}

/* ---- the sky over the clock ---- */

#define NV_SOUTH	180.0f		/* where the window looks when left alone: the planets, the Moon */
#define NV_HIGH		42.0f		/* and how high: the horizon is at its foot */
#define NV_TURN_S	0.9f		/* how gently it turns towards the station, and back */
#define NV_ALONE_S	120		/* turned by hand: it stays there that long */
#define NV_LABELS	48

static lv_obj_t *nv, *nv_img, *nv_time, *nv_note, *nv_label[NV_LABELS];
static uint32_t *nv_px;
static lv_image_dsc_t nv_dsc;
static lv_timer_t *nv_timer;
static struct {
	float az, alt;			/* where it looks */
	bool turns;			/* on its way to look elsewhere */
	uint32_t at;			/* when it was last drawn */
	time_t by_hand;			/* when a finger last turned it */
	bool shown;			/* drawn since it came up */
} view = { .az = NV_SOUTH, .alt = NV_HIGH };
static const int16_t nv_keep[4] = { 14, 366, 272, 470 };	/* the time's corner */

static const lv_font_t *nv_font(enum stars_kind k)
{
	return k == STAR_STATION || k == STAR_PLANET ? ui_font(BOLD, 17) : k == STAR_MOON ? ui_font(REGULAR, 17) :
	       k == STAR_STAR ? ui_font(REGULAR, 16) : ui_font(BOLD, 14);
}

static int nv_width(const char *t, enum stars_kind k)
{
	lv_point_t size;

	lv_text_get_size(&size, t, nv_font(k), k == STAR_FIGURE, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	return size.x;
}

/* the place and the station's orbit, when their files have changed */
static void nv_files(void)
{
	static struct timespec place_was, orbit_was;
	struct stat st;
	char v[32], line[2][100] = { "", "" }, l[100];
	FILE *f;

	if (stat(place_file, &st) == 0 && (st.st_mtim.tv_sec != place_was.tv_sec || st.st_mtim.tv_nsec != place_was.tv_nsec)) {
		double at[2];
		bool good = true;

		place_was = st.st_mtim;
		for (int i = 0; i < 2; i++) {
			char *end, *from = v;

			kv_get(place_file, i ? "LONGITUDE" : "LATITUDE", v, sizeof(v));
			from += *v == '"' || *v == '\'';
			at[i] = strtod(from, &end);
			good &= end != from && fabs(at[i]) <= (i ? 180 : 90);
		}
		if (good)
			stars_place(at[0], at[1]);
	}
	if (stat(orbit_file, &st)) {
		memset(&orbit_was, 0, sizeof(orbit_was));
		stars_orbit(NULL, NULL);
	} else if ((st.st_mtim.tv_sec != orbit_was.tv_sec || st.st_mtim.tv_nsec != orbit_was.tv_nsec) &&
		   (f = fopen(orbit_file, "r"))) {
		orbit_was = st.st_mtim;
		while (fgets(l, sizeof(l), f)) {
			l[strcspn(l, "\r\n")] = 0;
			if ((l[0] == '1' || l[0] == '2') && l[1] == ' ')
				strcpy(line[l[0] - '1'], l);
		}
		fclose(f);
		stars_orbit(line[0], line[1]);
	}
}

static double now_exact(void)
{
	struct timespec ts;

#ifdef SIM
	return now_s();
#endif
	clock_gettime(CLOCK_REALTIME, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* where the window should look by itself: to the south, or at the station: where it's at its highest,
 * and following it out to both ends of its way */
static void nv_aim(const struct stars_station *s)
{
	float az = NV_SOUTH, alt = NV_HIGH, by, up, k = (tick_ms() - view.at) / 1000.0f;

	if (s->up && s->top_alt > 10) {
		float off = remainderf(s->az - s->top_az, 360), wide = off * cosf(s->alt * (float)M_PI / 180);

		az = s->top_az + (wide > 38 ? wide - 38 : wide < -38 ? wide + 38 : 0);
		alt = LV_CLAMP(NV_HIGH, s->top_alt - 25, 60);
	}
	by = remainderf(az - view.az, 360);
	up = alt - view.alt;
	view.turns = view.shown && fabsf(by) + fabsf(up) > 0.4f;
	k = view.turns ? 1 - expf(-LV_MIN(k, 0.4f) / NV_TURN_S) : 1;
	view.az = remainderf(view.az + by * k, 360);
	view.alt += up * k;
}

static void nv_draw(void)
{
	static const uint32_t colours[STAR_KINDS] = { 0x96f5d0, 0xffd696, 0xe2e0d8, 0xc4cce0, 0x7088be, 0x787c88 };
	struct stars_label l[NV_LABELS];
	struct stars_station s;
	double t = now_exact();
	char b[64] = "", hm[16];
	int n;

	stars_station(t, &s);
	if (!view.by_hand || labs((long)(now_s() - view.by_hand)) > NV_ALONE_S) {
		view.by_hand = 0;
		nv_aim(&s);
	}
	view.shown = true;
	view.at = tick_ms();
	stars_look(view.az, view.alt);
	stars_draw(nv_px, t, nv_keep);
	n = stars_labels(l, NV_LABELS, nv_width);
	for (int i = 0; i < NV_LABELS; i++) {
		const lv_font_t *f;

		lv_obj_set_hidden(nv_label[i], i >= n);
		if (i >= n)
			continue;
		f = nv_font(l[i].kind);
		set_text_if(nv_label[i], l[i].text);
		lv_obj_set_style_text_font(nv_label[i], f, 0);
		lv_obj_set_style_text_color(nv_label[i], lv_color_hex(colours[l[i].kind]), 0);
		lv_obj_set_style_text_letter_space(nv_label[i], l[i].kind == STAR_FIGURE, 0);
		/* its middle to the middle of the capitals, 0.73 of the font's size */
		lv_obj_set_pos(nv_label[i], l[i].x, top_at(f, l[i].y + (l[i].kind == STAR_FIGURE ? 5 : 6)));
	}
	if (s.up && s.sets - t >= 60)
		snprintf(b, sizeof(b), "Station spatiale, encore %d min", (int)((s.sets - t) / 60));
	else if (s.up)
		snprintf(b, sizeof(b), "Station spatiale");
	else if (s.next) {
		fmt_clock(hm, sizeof(hm), (time_t)s.next);
		snprintf(b, sizeof(b), "Station spatiale à %s", hm);
	}
	set_text_if(nv_note, b);
	lv_obj_invalidate(nv_img);
}

/* Again as often as it takes: turning, the station passing, or only the sky's own slow way. As for
 * the living weather, never more than half of a core. */
static void nv_tick(lv_timer_t *t)
{
	uint32_t t0 = tick_ms(), took;
	struct stars_station s;

	if (lv_obj_is_hidden(ns_panel) || lv_obj_is_hidden(nv)) {
		lv_timer_pause(t);
		return;
	}
	nv_files();
	nv_draw();
	lv_refr_now(lv_display_get_default());
	took = tick_ms() - t0;
	stars_station(now_exact(), &s);
	lv_timer_set_period(t, view.turns ? LV_CLAMP(SKY_MIN_MS, took * 2, SKY_MAX_MS) : s.up ? LV_MAX(500, took * 4) : 5000);
}

/* the night screen comes up: black, or the sky */
static void nv_show(void)
{
	/* the backlight times 2 or 5: a grey that looks about as bright as the black screen's */
	static const uint32_t greys[N_LIGHTS] = { 0xb4b4b4, 0x909090, 0x6c6c6c };
	bool sky = (show_stars || ns_peek) && (nv_px || (nv_px = malloc(SCREEN_W * SCREEN_H * 4)));

	lv_obj_set_hidden(ns_time, sky);
	lv_obj_set_hidden(nv, !sky);
	if (!sky)
		return;
	for (int i = 0; i < 3; i++)
		lv_obj_set_style_text_color(lv_obj_get_child(nv_time, i), lv_color_hex(greys[star_light]), 0);
	if (!nv_dsc.data) {
		dsc_init(&nv_dsc, nv_px);
		lv_image_set_src(nv_img, &nv_dsc);
	}
	view.shown = false;
	view.by_hand = 0;
	nv_files();
	nv_draw();
	lv_timer_set_period(nv_timer, 1000);
	lv_timer_resume(nv_timer);
}

/* chosen from the dashboard while the night screen is there */
static void ns_again(void)
{
	if (!lv_obj_is_hidden(ns_panel))
		nv_show();
}

static bool nv_on(void)
{
	return !lv_obj_is_hidden(ns_panel) && !lv_obj_is_hidden(nv);
}

/* a finger slides: the sky goes with it */
static void nv_drag(int dx, int dy)
{
	float near_top = cosf(view.alt * (float)M_PI / 180);

	view.turns = false;
	view.az = remainderf(view.az - dx * STARS_PER_PX / LV_MAX(near_top, 0.35f), 360);
	view.alt = LV_CLAMP(20, view.alt + dy * STARS_PER_PX, 88);
	view.by_hand = now_s();
	lv_timer_set_period(nv_timer, SKY_MIN_MS);
	lv_timer_resume(nv_timer);
}

static void create_night_sky(lv_obj_t *parent)
{
	lv_obj_t *l;

	nv = box(parent);
	lv_obj_set_size(nv, SCREEN_W, SCREEN_H);
	nv_img = lv_image_create(nv);
	lv_obj_set_size(nv_img, SCREEN_W, SCREEN_H);
	for (int i = 0; i < NV_LABELS; i++) {
		nv_label[i] = text(nv, ui_font(REGULAR, 17), LV_OPA_COVER);
		lv_obj_set_hidden(nv_label[i], true);
	}
	nv_time = big_time_create(nv, ui_font(THIN, 100), 100);
	lv_obj_set_pos(nv_time, 22, top_at(ui_font(THIN, 100), 438));
	nv_note = l = text(nv, f_small, LV_OPA_COVER);
	lv_obj_set_style_text_color(l, lv_color_hex(0x7fae9c), 0);
	lv_obj_set_pos(l, 26, top_at(f_small, 464));
	lv_obj_set_hidden(nv, true);
	nv_timer = lv_timer_create(nv_tick, 1000, NULL);
	lv_timer_pause(nv_timer);
}

static void update_nightscreen(lv_timer_t *t)
{
	static bool woken;		/* an alarm rang: the night is over until its hours end */
	time_t now = now_s();
	uint32_t alone = lv_display_get_inactive_time(NULL);
	bool idle = alone >= (uint32_t)ns_touch_s * 1000;
	bool hours = ns_hours(now), on;

	(void)t;
	if (idle)
		ns_hold = false;		/* it stays by itself again */
	if (alone > 60000)
		ns_peek = false;
#ifdef SIM
	if (getenv("SIM_NIGHTSCREEN") && *getenv("SIM_NIGHTSCREEN"))	/* as if untouched long enough */
		idle = *getenv("SIM_NIGHTSCREEN") == '1';
#endif
	if (!hours)
		woken = false;
	else if (!strcmp(alarm_state, "ringing") && ns_late(now))
		woken = true;	/* the morning's alarm; one in the evening (a test) doesn't end it */
	on = (((idle || ns_hold) && hours && !woken) || ns_peek) && strcmp(alarm_state, "ringing") &&
	     strcmp(tm_state, "ringing") &&
	     strcmp(alarm_state, "snoozed") && lv_obj_is_hidden(dawn_panel) &&
	     lv_obj_is_hidden(upd_panel);		/* an update shows its card instead */
	if (on) {
		struct tm tm;
		char hm[16];

		localtime_r(&now, &tm);
		strftime(hm, sizeof(hm), time_12h ? "%-I:%M" : "%H:%M", &tm);
		big_time_set(ns_time, hm);
		big_time_set(nv_time, hm);
		if (lv_obj_is_hidden(ns_panel)) {
			if (!ns_peek)
				brightness_auto(0);	/* the night: auto again tomorrow */
			nv_show();
			lv_obj_set_hidden(ns_panel, false);
			lv_obj_move_foreground(ns_panel);	/* above a notice too */
		}
	} else if (!lv_obj_is_hidden(ns_panel)) {
		lv_obj_set_hidden(ns_panel, true);
		ns_hold = ns_peek = false;
	}
	/* only looked at, in a lit room: with the light it has */
	ns_flag(!on || (ns_peek && !hours && !night) ? 0 : nv_on() ? star_lights[star_light] : 1);
}

/* the sky, now, from Réglages */
static void stars_peek(void)
{
	ns_peek = true;
	update_nightscreen(NULL);
}

/* a touch: the normal screen, at once (the touch restarted the inactivity count); on the sky, once
 * it's known not to be a slide */
static void on_ns_touch(lv_event_t *e)
{
	static lv_point_t from, last;
	static bool slides;
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;

	if (nv_on() && code != LV_EVENT_PRESS_LOST) {	/* lifted too: a quick slide may only show then */
		lv_indev_get_point(lv_indev_active(), &p);
		if (code == LV_EVENT_PRESSED) {
			from = last = p;
			slides = false;
			ns_hold = true;
		} else if (slides || abs(p.x - from.x) + abs(p.y - from.y) > 14) {
			slides = true;
			if (p.x != last.x || p.y != last.y)
				nv_drag(p.x - last.x, p.y - last.y);
			last = p;
		}
		if (code != LV_EVENT_RELEASED || slides)
			return;
	} else if (code != LV_EVENT_PRESSED)
		return;
	lv_obj_set_hidden(ns_panel, true);
	ns_hold = ns_peek = false;
	ns_flag(0);
}

static void create_nightscreen(void)
{
	ns_panel = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(ns_panel);
	lv_obj_set_size(ns_panel, SCREEN_W, SCREEN_H);
	lv_obj_set_style_bg_color(ns_panel, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(ns_panel, LV_OPA_COVER, 0);
	lv_obj_set_clickable(ns_panel, true);		/* the touch stops here */
	for (int i = 0; i < 4; i++)
		lv_obj_add_event_cb(ns_panel, on_ns_touch, (lv_event_code_t[]){ LV_EVENT_PRESSED, LV_EVENT_PRESSING,
				    LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST }[i], NULL);
	ns_time = big_time_create(ns_panel, f_time, 190);
	for (int i = 0; i < 3; i++)			/* softer than the day's white */
		lv_obj_set_style_text_color(lv_obj_get_child(ns_time, i), lv_color_hex(0xb4b4b4), 0);
	lv_obj_center(ns_time);
	create_night_sky(ns_panel);
	lv_obj_set_hidden(ns_panel, true);
	update_nightscreen(NULL);
	lv_timer_create(update_nightscreen, 1000, NULL);
}

/* ---- used from the dashboard ------------------------------------------------------------------
 * touch_file (/run/clock/touch), a pipe: clock-agent writes there what the finger does on the
 * dashboard's picture of the screen ("x y down" lines), and "-" when + or - is pressed there. It's
 * one more finger on the glass. Meanwhile a sign shows at the top, over everything: its words, then
 * only a blue dot, above the pages. Réglages, Appareil turns all of it off.
 * "m", every second: the microphones are listened to from there (never by default: Appareil too). The
 * sign says so as long as it lasts, with an orange dot, whatever the settings: clock-agent sends no
 * sound that this pipe didn't take word of. */
#define AFAR_LOST_MS	1500	/* no word of a finger that's down: the page is closed, or the Wi-Fi lost */
#define AFAR_LATE	4	/* more places than that waiting: the finger skips some */
#define SIGN_Y		2
#define SIGN_H		36
#define SIGN_W_SMALL	30	/* around the dot, black: it shows on any background, above the pages */
#define SIGN_H_SMALL	13
#define SIGN_DOT	8
#define SIGN_WORDS_MS	3000
#define SIGN_MS		8000	/* after the last touch */

#define MIC_MS		2500	/* clock-agent says it every second, while the microphones are listened to */

static lv_obj_t *sign, *sign_dot, *sign_text;
static lv_timer_t *sign_timer;		/* paused: no sign, or it's leaving */
static uint32_t sign_from, mic_last;
static uint32_t sign_last = -SIGN_MS - 1;	/* the last touch */
static int32_t sign_w, sign_ws[2];	/* with its words: these, or the microphones' */
static bool sign_small, sign_mic;

static void sign_y(void *var, int32_t y)
{
	lv_obj_set_y(var, y);
}

/* from its words, 0, to the dot, 256 */
static void sign_shape(void *var, int32_t t)
{
	(void)var;
	lv_obj_set_size(sign, sign_w + (SIGN_W_SMALL - sign_w) * t / 256, SIGN_H + (SIGN_H_SMALL - SIGN_H) * t / 256);
	lv_obj_set_x(sign_dot, 15 + ((SIGN_W_SMALL - SIGN_DOT) / 2 - 15) * t / 256);
	lv_obj_set_style_opa(sign_text, LV_MAX(0, 255 - 2 * t), 0);
	lv_obj_set_hidden(sign_text, t >= 128);
}

static void sign_gone(lv_anim_t *a)
{
	(void)a;
	lv_obj_set_hidden(sign, true);
}

static void sign_says(bool mic)
{
	sign_mic = mic;
	sign_w = sign_ws[mic];
	lv_label_set_text(sign_text, mic ? "Micro écouté" : "Contrôle à distance");
	lv_obj_set_style_bg_color(sign_dot, lv_color_hex(mic ? ST_ORANGE : ST_BLUE), 0);
}

static void on_sign_timer(lv_timer_t *t)
{
	uint32_t now = tick_ms();
	bool small;

	if (sign_mic && now - mic_last > MIC_MS && now - sign_last <= SIGN_MS)
		sign_says(false);		/* not listened to any more, but still used */
	if (sign_mic ? now - mic_last > MIC_MS : now - sign_last > SIGN_MS) {
		lv_timer_pause(t);
		if (lag > 1)
			sign_gone(NULL);
		else
			motion(sign, sign_y, SIGN_Y, -SIGN_H, 260, 0, lv_anim_path_ease_in, sign_gone);
		return;
	}
	/* what comes there is worth more than its words; the microphones' come back after */
	small = !lv_obj_is_hidden(vol_panel) || !lv_obj_is_hidden(notice) ||
		(!sign_mic && (sign_small || now - sign_from > SIGN_WORDS_MS));
	if (small == sign_small)
		return;
	sign_small = small;
	if (lag > 1) {
		lv_anim_delete(&sign, sign_shape);
		sign_shape(NULL, small ? 256 : 0);
	} else {
		motion(&sign, sign_shape, small ? 0 : 256, small ? 256 : 0, 340, 0, path_ios, NULL);
	}
}

static void sign_open(bool mic, bool words)
{
	sign_says(mic);
	sign_from = tick_ms();
	sign_small = !words;
	lv_anim_delete(&sign, sign_shape);
	sign_shape(NULL, words ? 0 : 256);
	lv_obj_set_hidden(sign, false);
	if (lag > 1)
		sign_y(sign, SIGN_Y);
	else
		motion(sign, sign_y, -SIGN_H, SIGN_Y, 340, 0, path_ios, NULL);
	lv_timer_resume(sign_timer);
}

/* someone uses the clock from the dashboard: words, unless something else says it (the volume's bar) */
static void sign_show(bool words)
{
	sign_last = tick_ms();
	if (lv_timer_get_paused(sign_timer))
		sign_open(false, words);
}

/* someone listens to its microphones, from the dashboard: said as long as it lasts */
static void sign_heard(void)
{
	mic_last = tick_ms();
	if (!sign_mic || lv_timer_get_paused(sign_timer))
		sign_open(true, true);
}

#ifndef WEB
static struct {
	int fd;
	int x[64], y[64], down[64], n;	/* heard, and yet to be done; the oldest first */
	int at_x, at_y;
	bool on;			/* where the finger is, and whether it's down */
	uint32_t heard;
} afar = { .fd = -1 };

/* what clock-agent wrote: whole lines at a time, as they're shorter than what a pipe takes at once */
static void afar_hear(void)
{
	char buf[1025], *line, *next, end;
	int x, y, down;
	ssize_t n;

	while ((n = read(afar.fd, buf, sizeof(buf) - 1)) > 0) {
		buf[n] = 0;
		for (line = buf; *line; line = next) {
			next = strchr(line, '\n');
			next = next ? next + 1 : line + strlen(line);
			if (*line == 'm') {
				sign_heard();
			} else if (!afar_ok) {
				continue;
			} else if (*line == '-') {
				sign_show(false);
			} else if (sscanf(line, "%d %d %d%c", &x, &y, &down, &end) == 4 && end == '\n' && x >= 0 &&
				   x < SCREEN_W && y >= 0 && y < SCREEN_H && (down == 0 || down == 1) &&
				   afar.n < (int)(sizeof(afar.x) / sizeof(afar.x[0]))) {
				afar.x[afar.n] = x;
				afar.y[afar.n] = y;
				afar.down[afar.n++] = down;
				afar.heard = tick_ms();
				sign_show(true);
			}
		}
	}
}

static void afar_next(void)
{
	afar.n--;
	memmove(afar.x, afar.x + 1, afar.n * sizeof(afar.x[0]));
	memmove(afar.y, afar.y + 1, afar.n * sizeof(afar.y[0]));
	memmove(afar.down, afar.down + 1, afar.n * sizeof(afar.down[0]));
}

/* The page sends the finger's places as fast as LVGL reads them, and the network brings them by
 * bunches: one at a time, so that what slides under it slides evenly. When it's late it skips
 * places, but never where the finger comes down or goes up. */
static void afar_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
	static bool was;

	afar_hear();
	while (afar.n > AFAR_LATE && afar.down[0] == afar.on && afar.down[1] == afar.on)
		afar_next();
	if (afar.n) {
		afar.at_x = afar.x[0];
		afar.at_y = afar.y[0];
		afar.on = afar.down[0];
		afar_next();
	} else if (afar.on && (tick_ms() - afar.heard > AFAR_LOST_MS || !afar_ok)) {
		afar.on = false;
		lv_indev_wait_release(indev);	/* lifted, but it's no tap */
	}
	data->point.x = afar.at_x;
	data->point.y = afar.at_y;
	data->state = touched(&was, afar.on);
}
#endif

static void create_afar(void)
{
	sign = box(lv_layer_sys());		/* above the night screen too; touches go through it */
	lv_obj_set_align(sign, LV_ALIGN_TOP_MID);
	lv_obj_set_style_radius(sign, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(sign, lv_color_hex(0x101012), 0);
	lv_obj_set_style_bg_opa(sign, LV_OPA_COVER, 0);
	sign_dot = box(sign);
	lv_obj_set_size(sign_dot, SIGN_DOT, SIGN_DOT);
	lv_obj_set_align(sign_dot, LV_ALIGN_LEFT_MID);
	lv_obj_set_style_radius(sign_dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(sign_dot, lv_color_hex(ST_BLUE), 0);
	lv_obj_set_style_bg_opa(sign_dot, LV_OPA_COVER, 0);
	sign_text = text(sign, f_small, LV_OPA_COVER);
	lv_obj_align(sign_text, LV_ALIGN_LEFT_MID, 15 + SIGN_DOT + 9, 0);
	for (int i = 0; i < 2; i++) {
		sign_says(i);
		lv_obj_update_layout(sign);
		sign_ws[i] = 15 + SIGN_DOT + 9 + lv_obj_get_width(sign_text) + 18;
	}
	lv_obj_set_hidden(sign, true);
	sign_timer = lv_timer_create(on_sign_timer, 100, NULL);
	lv_timer_pause(sign_timer);
#ifndef WEB
	unlink(touch_file);
	if (mkfifo(touch_file, 0600) == 0 && (afar.fd = open(touch_file, O_RDWR | O_NONBLOCK | O_CLOEXEC)) >= 0) {
		lv_indev_t *finger = lv_indev_create();

		lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(finger, afar_read_cb);
	}
#endif
}

#ifdef SIM
/* a finger, for the tests */
static lv_point_t sim_at;
static bool sim_down;

static void sim_touch_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
	static bool was;

	(void)indev;
	data->point = sim_at;
	data->state = touched(&was, sim_down);
}

static void sim_wait(uint32_t ms)
{
	uint32_t end = tick_ms() + ms;

	while (tick_ms() < end) {
		lv_timer_handler();
		usleep(2000);
	}
}

/* SIM_TOUCH="400,300 100,200>600,200 100,200~600,200 400,200!": taps, swipes from one point to another,
 * ones so quick that the finger is only seen again where it lifts, and a finger that stays; SIM_TOUCH_MS:
 * how long after each before the next (500). "=2000": only wait, that long, for a finger from afar */
static void sim_touch(const char *todo)
{
	static lv_indev_t *finger;
	int x1, y1, x2, y2, n, more, after = getenv("SIM_TOUCH_MS") ? atoi(getenv("SIM_TOUCH_MS")) : 500;

	if (!finger) {
		finger = lv_indev_create();
		lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(finger, sim_touch_cb);
	}
	if (sscanf(todo, " =%d", &n) == 1) {
		sim_wait(n);
		return;
	}
	for (; sscanf(todo, " %d,%d%n", &x1, &y1, &n) == 2; todo += n) {
		sim_at.x = x1;
		sim_at.y = y1;
		sim_down = true;
		sim_wait(80);
		if (sscanf(todo + n, ">%d,%d%n", &x2, &y2, &more) == 2) {
			for (int k = 1; k <= 8; k++) {
				sim_at.x = x1 + (x2 - x1) * k / 8;
				sim_at.y = y1 + (y2 - y1) * k / 8;
				sim_wait(35);
			}
			n += more;
		} else if (sscanf(todo + n, "~%d,%d%n", &x2, &y2, &more) == 2) {
			sim_at.x = x2;
			sim_at.y = y2;
			n += more;
		} else if (todo[n] == '!') {
			sim_wait(700);
			n++;
		}
		sim_down = false;
		sim_wait(after);
	}
	if (after < 500)
		sim_wait(700);
}

/* every text on the screen, one a line (SIM_TEXTS) */
static void sim_texts(lv_obj_t *o)
{
	if (lv_obj_is_hidden(o))
		return;
	if (lv_obj_check_type(o, &lv_label_class) && *lv_label_get_text(o) && lv_obj_is_visible(o))
		printf("text: %s\n", lv_label_get_text(o));
	if (o == dev_qr && lv_obj_is_visible(o))
		printf("text: qr %s\n", dev_qr_says);
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
		sim_texts(lv_obj_get_child(o, i));
}

/* what a motion costs: 25 pictures of it, twice (the first time, glass is worked out) */
static void sim_motion(const char *name, void (*step)(void *, int32_t), int32_t from, int32_t to)
{
	double all = 0, most = 0, first = 0;

	for (int k = 0; k < 2; k++) {
		all = most = 0;
		sim_flushed = 0;
		for (int i = 0; i < 25; i++) {
			struct timespec t0, t1;
			double ms;

			clock_gettime(CLOCK_MONOTONIC, &t0);
			step(NULL, from + (to - from) * i / 24);
			lv_refr_now(NULL);
			clock_gettime(CLOCK_MONOTONIC, &t1);
			ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
			all += ms;
			most = LV_MAX(most, ms);
		}
		if (!k)
			first = most;
	}
	printf("%-20s %5.2f ms a picture, %5.2f at most (%5.2f the first time), %.2f screens each\n", name, all / 25,
	       most, first, sim_flushed / 25.0 / (SCREEN_W * SCREEN_H));
}

static void sim_ring_volume(void *var, int32_t v)
{
	(void)var;
	vol_bars(v);
}

static void sim_volume_y(void *var, int32_t y)
{
	(void)var;
	vol_y(vol_panel, y);
}

static void sim_bench(void)
{
	static const char *const names[N_TABS] = { "alarms", "clock", "weather", "music", "timer", "settings" };
	char name[64];

	for (int t = 0; t < N_TABS; t++) {
		if (t == TAB_CLOCK)
			continue;
		struct timespec t0, t1, t2;

		go_to(TAB_CLOCK, false);
		lv_refr_now(NULL);
		clock_gettime(CLOCK_MONOTONIC, &t0);
		go_to(t, true);
		lv_anim_delete(page, slide_x);
		slide_x(NULL, SCREEN_W / 4);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		lv_refr_now(NULL);
		clock_gettime(CLOCK_MONOTONIC, &t2);
		printf("%s, the first time: %.2f ms to get ready, %.2f its first picture\n", names[t],
		       (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6,
		       (t2.tv_sec - t1.tv_sec) * 1e3 + (t2.tv_nsec - t1.tv_nsec) / 1e6);
		snprintf(name, sizeof(name), "clock to %s", names[t]);
		sim_motion(name, slide_x, t > TAB_CLOCK ? SCREEN_W : -SCREEN_W, 0);
		slide_done(NULL);
	}
	go_to(TAB_TIMER, false);
	go_to(TAB_SETTINGS, true);
	lv_anim_delete(page, slide_x);
	sim_motion("timer to settings", slide_x, SCREEN_W, 0);
	slide_done(NULL);
	st_open(SEC_FACE);
	for (int i = 0; i < N_FACES + N_BGS; i++)
		on_pv_timer(pv_timer);
	lv_anim_delete(&mover, push_x);
	sim_motion("the faces open", push_x, SCREEN_W, 0);
	push_done(NULL);
	go_to(TAB_ALARMS, false);
	edit_alarm(0);
	lv_anim_delete(&mover, push_x);
	sim_motion("an alarm opens", push_x, SCREEN_W, 0);
	push_done(NULL);
	go_to(TAB_CLOCK, false);
	bar_peek = true;
	bar_update(false);
	sim_motion("the tabs' bar", bar_y, SCREEN_H, BAR_Y);
	bar_peek = false;
	open_cc();
	lv_anim_delete(cc_card, cc_y);
	sim_motion("the control centre", cc_y, -CC_H, CC_Y);
	cc_close_now();
	show_volume(60);
	lv_anim_delete(vol_panel, NULL);
	sim_motion("the volume", sim_volume_y, -80, VOL_Y);
	vol_gone(NULL);
	lv_obj_set_hidden(alarm_panel, false);
	lv_obj_move_foreground(alarm_panel);
	sim_motion("the ringing alarm's volume", sim_ring_volume, 100, 0);
	lv_obj_set_hidden(alarm_panel, true);
}

/* Show SIM_VIEW, draw the screen and write it to SIM_OUT as a PPM */
static void sim_run(void)
{
	const char *view = getenv("SIM_VIEW") ? getenv("SIM_VIEW") : "home";
	const char *out = getenv("SIM_OUT") ? getenv("SIM_OUT") : "clockface.ppm";
	FILE *f;
	int i;

	if (!strcmp(view, "forecast"))
		go_to(TAB_WEATHER, true);
	else if (!strcmp(view, "home-bar"))	/* the clock, touched */
		on_tap(NULL);
	else if (!strcmp(view, "alarms"))
		go_to(TAB_ALARMS, true);
	else if (!strcmp(view, "alarms-swipe")) {	/* half way in */
		go_to(TAB_ALARMS, true);
		lv_anim_delete(page, slide_x);
		slide_x(NULL, -SCREEN_W * 45 / 100);
	}
	else if (!strcmp(view, "editor")) {
		go_to(TAB_ALARMS, false);
		edit_alarm(0);
	} else if (!strcmp(view, "days")) {
		go_to(TAB_ALARMS, false);
		edit_alarm(0);
		open_days_pick(NULL);
	} else if (!strcmp(view, "sound")) {	/* SIM_SOUND_CAT: another category */
		go_to(TAB_ALARMS, false);
		edit_alarm(0);
		open_sound_pick(NULL);
		if (getenv("SIM_SOUND_CAT") && *getenv("SIM_SOUND_CAT"))
			show_sound_cat(atoi(getenv("SIM_SOUND_CAT")));
	} else if (!strcmp(view, "timer"))
		go_to(TAB_TIMER, true);
	else if (!strcmp(view, "nap")) {
		tm_tab_cur = 1;
		go_to(TAB_TIMER, true);
	} else if (!strcmp(view, "volume"))
		show_volume(60);
	else if (!strcmp(view, "home-music"))
		on_cover_tap(NULL);
	else if (!strcmp(view, "cc"))
		open_cc();
	else if (!strcmp(view, "summary"))
		open_summary();
	else if (!strncmp(view, "settings", 8)) {	/* the page; settings-0 to 6: a section; SIM_SCROLL */
		if (view[8])
			open_section(atoi(view + 9), false);
		else
			go_to(TAB_SETTINGS, false);
		settle();
		if (view[8] && getenv("SIM_SCROLL"))
			lv_obj_scroll_to_y(st_pane[st_sec], atoi(getenv("SIM_SCROLL")), LV_ANIM_OFF);
		for (i = 0; i < N_FACES + N_BGS; i++)
			on_pv_timer(pv_timer);
	}
	/* SIM_BRIGHT_AUTO: the slider raised by hand, then Auto again; the night picture each time */
	if (getenv("SIM_BRIGHT_AUTO")) {
		open_cc();
		fprintf(stderr, "night %d", night);
		lv_slider_set_value(cc_bright, lv_slider_get_value(cc_bright) + 30, LV_ANIM_OFF);
		on_bright(NULL);
		fprintf(stderr, ", raised %d", night);
		on_auto(NULL);
		fprintf(stderr, ", auto %d\n", night);
	}
	/* SIM_SWAP_NIGHT: day <-> night after the first frame, to see the fade (with SIM_WAIT_MS) */
	if (getenv("SIM_SWAP_NIGHT")) {
		lv_refr_now(NULL);
		night = !night;
		paint_background(true);
	}
	if (getenv("SIM_SLOW_MS"))
		sim_slow = atoi(getenv("SIM_SLOW_MS"));
	/* SIM_WAIT_MS: stop that long into the animations (default: let them finish) */
	{
		uint32_t end = tick_ms() + (getenv("SIM_WAIT_MS") ? atoi(getenv("SIM_WAIT_MS")) : 2000);

		for (i = 0; i < 4 || (lv_anim_count_running() && tick_ms() < end); i++) {
			lv_timer_handler();
			usleep(5000);
		}
	}
	if (getenv("SIM_TOUCH"))
		sim_touch(getenv("SIM_TOUCH"));
	if (getenv("SIM_TEXTS")) {	/* of the top view: the screen's last child that covers it, or the night's */
		lv_obj_t *scr = lv_screen_active(), *top = NULL;

		for (uint32_t k = 0; k < lv_obj_get_child_count(scr); k++) {
			lv_obj_t *c = lv_obj_get_child(scr, k);

			if (!lv_obj_is_hidden(c) && lv_obj_get_width(c) == SCREEN_W && lv_obj_get_child_count(c))
				top = c;
		}
		if (!lv_obj_is_hidden(ns_panel))
			top = ns_panel;
		if (top)
			sim_texts(top);
		sim_texts(lv_layer_sys());	/* over everything */
	}
	/* SIM_PAGE_X: the view's page part-way in, at that x (the clock beside it) */
	if (getenv("SIM_PAGE_X")) {
		tab_was = TAB_CLOCK;
		lv_obj_set_hidden(home, false);
		slide_x(NULL, atoi(getenv("SIM_PAGE_X")));
	}
	/* SIM_BENCH: how long a picture of each motion takes to draw */
	if (getenv("SIM_BENCH"))
		sim_bench();
	lv_obj_invalidate(lv_screen_active());
	lv_refr_now(NULL);
	/* SIM_LENS_STATS: a whole screen's redraw, and the glass rim's part of it */
	if (getenv("SIM_LENS_STATS")) {
		struct timespec t0, t1;
		double before = lens_ms();

		clock_gettime(CLOCK_MONOTONIC, &t0);
		for (i = 0; i < 10; i++) {
			lv_obj_invalidate(lv_screen_active());
			lv_refr_now(NULL);
		}
		clock_gettime(CLOCK_MONOTONIC, &t1);
		fprintf(stderr, "redraw %.2f ms, rim %.2f ms\n",
			((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 10,
			(lens_ms() - before) / 10);
	}
	/* SIM_SKY_STATS: a picture of the living weather, over 40 in a row (the median) */
	if (getenv("SIM_SKY_STATS") && sky_on) {
		double ms[40], sky = 0, glass = lens_ms();

		for (i = 0; i < 40; i++) {
			struct timespec t0, t1, t2;

			clock_gettime(CLOCK_MONOTONIC, &t0);
			sky_step(0.1f);
			sky_draw(sky_px);
			clock_gettime(CLOCK_MONOTONIC, &t1);
			lv_obj_invalidate(sky_on);
			lv_refr_now(NULL);
			clock_gettime(CLOCK_MONOTONIC, &t2);
			sky += (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
			ms[i] = (t2.tv_sec - t0.tv_sec) * 1e3 + (t2.tv_nsec - t0.tv_nsec) / 1e6;
			for (int k = i; k > 0 && ms[k] < ms[k - 1]; k--) {
				double m = ms[k];

				ms[k] = ms[k - 1];
				ms[k - 1] = m;
			}
		}
		fprintf(stderr, "a picture of the weather %.2f ms (the scene %.2f, the glass %.2f)\n", ms[20], sky / 40,
			(lens_ms() - glass) / 40);
	}
	/* and of the night sky: worked out, then on the screen */
	if (getenv("SIM_SKY_STATS") && nv_on()) {
		double draw = 0, all = 0;

		for (i = 0; i < 40; i++) {
			struct timespec t0, t1, t2;

			clock_gettime(CLOCK_MONOTONIC, &t0);
			nv_draw();
			clock_gettime(CLOCK_MONOTONIC, &t1);
			lv_refr_now(NULL);
			clock_gettime(CLOCK_MONOTONIC, &t2);
			draw += (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
			all += (t2.tv_sec - t0.tv_sec) * 1e3 + (t2.tv_nsec - t0.tv_nsec) / 1e6;
		}
		fprintf(stderr, "a picture of the night sky %.2f ms (the sky %.2f)\n", all / 40, draw / 40);
	}
	/* SIM_LIGHT_STATS: the same redraw when the light on the glass has moved */
	if (getenv("SIM_LIGHT_STATS")) {
		uint32_t t0 = tick_ms();

		for (i = 0; i < 20; i++) {
			lens_light(i & 1 ? 0.3f : -0.3f, 1);
			lv_obj_invalidate(lv_screen_active());
			lv_refr_now(NULL);
		}
		fprintf(stderr, "redraw with a new light %.2f ms\n", (tick_ms() - t0) / 20.0);
	}
	/* SIM_PIECES: redraw the screen piece by piece: it must come out the same, as on the clock
	 * only what changed is redrawn (tests/test-glass.sh) */
	if (getenv("SIM_PIECES")) {
		static uint32_t whole[SCREEN_W * SCREEN_H];
		int off = 0, most = 0;

		memcpy(whole, sim_fb, sizeof(whole));
		for (int y = 0; y < SCREEN_H; y += 23)
			for (int x = 0; x < SCREEN_W; x += 61) {
				lv_area_t a = { x, y, LV_MIN(x + 60, SCREEN_W - 1),
						LV_MIN(y + 22, SCREEN_H - 1) };

				lv_obj_invalidate_area(lv_screen_active(), &a);
				lv_refr_now(NULL);
			}
		for (i = 0; i < SCREEN_W * SCREEN_H; i++)
			for (int k = 0; k < 24; k += 8) {
				int d = abs((int)((whole[i] >> k) & 255) - (int)((sim_fb[i] >> k) & 255));

				off += d > 0;
				most = LV_MAX(most, d);
			}
		printf("pieces: %d values differ, by %d at most\n", off, most);
	}
	if (!(f = fopen(out, "wb"))) {
		perror(out);
		exit(1);
	}
	fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
	for (i = 0; i < SCREEN_W * SCREEN_H; i++) {
		uint8_t px[3] = { sim_fb[i] >> 16, sim_fb[i] >> 8, sim_fb[i] };

		fwrite(px, 1, 3, f);
	}
	fclose(f);
	/* SIM_IDLE_MS: keep running that long with nothing changing, and say how much was redrawn
	 * (on the clock, each redraw goes straight to the visible screen) */
	if (getenv("SIM_IDLE_MS")) {
		uint32_t end = tick_ms() + atoi(getenv("SIM_IDLE_MS"));
		clock_t cpu = clock();

		sim_flushed = 0;
		while (tick_ms() < end) {
			lv_timer_handler();
			usleep(5000);
		}
		printf("redrawn while idle: %lu pixels (%.1f screens), %.1f ms of processor a second\n", sim_flushed,
		       sim_flushed / (double)(SCREEN_W * SCREEN_H),
		       (clock() - cpu) * 1000.0 / CLOCKS_PER_SEC * 1000 / atoi(getenv("SIM_IDLE_MS")));
	}
}
#endif

/* ---- input ------------------------------------------------------------------------------- */

#ifdef WEB
static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
	static bool was;

	(void)indev;
	if (web_afar && afar_ok)
		sign_show(true);
	web_afar = false;
	if (web_mic)
		sign_heard();
	data->point.x = web_x;
	data->point.y = web_y;
	data->state = touched(&was, web_down || web_tapped);
	web_tapped = false;
}
#elif !defined(SIM)
static int touch_fd = -1;
static int touch_x, touch_y, touch_down, touch_tapped;

/*
 * Touch: the FT6336U driver (mtk-tpd) sends multitouch positions and BTN_TOUCH. A quick tap
 * can press and release between two reads, so a press is latched until it's been reported.
 */
static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
	static bool was;
	struct input_event ev[16];
	ssize_t n;
	int i, sx, sy;

	(void)indev;
	while ((n = read(touch_fd, ev, sizeof(ev))) > 0) {
		for (i = 0; i < n / (ssize_t)sizeof(ev[0]); i++) {
			if (ev[i].type == EV_ABS && ev[i].code == ABS_MT_POSITION_X)
				touch_x = ev[i].value;
			else if (ev[i].type == EV_ABS && ev[i].code == ABS_MT_POSITION_Y)
				touch_y = ev[i].value;
			else if (ev[i].type == EV_KEY && ev[i].code == BTN_TOUCH) {
				touch_down = ev[i].value;
				if (touch_down)
					touch_tapped = 1;
			}
		}
	}
	/* panel (x, y) is screen (y, 479 - x), as for the display */
	sx = touch_y;
	sy = SCREEN_H - 1 - touch_x;
	data->point.x = sx < 0 ? 0 : sx >= SCREEN_W ? SCREEN_W - 1 : sx;
	data->point.y = sy < 0 ? 0 : sy >= SCREEN_H ? SCREEN_H - 1 : sy;
	data->state = touched(&was, touch_down || touch_tapped);
	touch_tapped = 0;
}

#endif

int main(int argc, char **argv)
{
	static uint32_t draw_buf[2][SCREEN_W * DRAW_LINES];
	lv_display_t *disp;
	lv_obj_t *scr;
	int opt, i;

	while ((opt = getopt(argc, argv, "f:")) != -1) {
		if (opt == 'f') {
			snprintf(font_dir, sizeof(font_dir), "%s", optarg);
		} else {
			fprintf(stderr, "usage: clockface [-f font-dir]\n");
			return 2;
		}
	}

	init_paths();
#ifdef SIM
	if (getenv("SIM_BACKS")) {	/* a folder: every background there, small, for the dashboard's page */
		static uint32_t px[240 * 144];

		for (int b = 0; b < N_BACKS; b++) {
			char path[300];
			FILE *f;

			snprintf(path, sizeof(path), "%s/%s.ppm", getenv("SIM_BACKS"), backs[b].key);
			if (!(f = fopen(path, "wb"))) {
				perror(path);
				return 1;
			}
			gfx_home_bg(px, 240, 144, b);
			fprintf(f, "P6\n240 144\n255\n");
			for (int i = 0; i < 240 * 144; i++)
				fwrite((uint8_t[]){ px[i] >> 16, px[i] >> 8, px[i] }, 1, 3, f);
			fclose(f);
		}
		return 0;
	}
	if (getenv("SIM_FB")) {
		int fd = open(getenv("SIM_FB"), O_RDWR | O_CREAT, 0644);

		if (fd < 0 || ftruncate(fd, sizeof(sim_fb)) ||
		    (sim_panel = mmap(NULL, sizeof(sim_fb), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) {
			perror(getenv("SIM_FB"));
			return 1;
		}
	}
#endif
	load_conf();
	conf_was.bg = bg_get();
	conf_was.liquid = glass_liquid;
	conf_was.icons = icon_style;
	conf_was.from = ns_from;
	conf_was.to = ns_to;
	load_choices();
#ifdef SIM
	if (getenv("SIM_GLASS"))	/* liquid or frosted */
		glass_liquid = strcmp(getenv("SIM_GLASS"), "frosted") != 0;
#endif
	signal(SIGCHLD, SIG_IGN);	/* media and alarm commands: no zombies */
#if !defined(SIM) && !defined(WEB)
	fb_fd = open("/dev/fb0", O_RDWR);
	if (fb_fd < 0 || ioctl(fb_fd, FBIOGET_VSCREENINFO, &var) ||
	    ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix)) {
		perror("/dev/fb0");
		return 1;
	}
	if (var.bits_per_pixel != 32 || var.xres != SCREEN_H || var.yres != SCREEN_W) {
		fprintf(stderr, "clockface: expected a 480x800 32 bpp framebuffer\n");
		return 1;
	}
	fb = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
	if (fb == MAP_FAILED) {
		perror("mmap /dev/fb0");
		return 1;
	}
#endif
	for (i = 0; i < 2; i++) {
		home_px[i] = malloc(SCREEN_W * SCREEN_H * 4);
		music_px[i] = malloc(SCREEN_W * SCREEN_H * 4);
		if (!home_px[i] || !music_px[i])
			return 1;
		dsc_init(&home_dsc[i], home_px[i]);
		dsc_init(&music_dsc[i], music_px[i]);
		thumb_dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
		thumb_dsc[i].header.cf = LV_COLOR_FORMAT_ARGB8888;
		thumb_dsc[i].header.w = thumb_dsc[i].header.h = THUMB;
		thumb_dsc[i].header.stride = THUMB * 4;
		thumb_dsc[i].data = (const uint8_t *)thumb_px[i];
		thumb_dsc[i].data_size = sizeof(thumb_px[i]);
	}
	if (!(cover_rgb = malloc(COVER_SIZE * COVER_SIZE * 3)))
		return 1;
	if (access(wallpaper_file, F_OK) == 0) {
		wallpaper = malloc(SCREEN_W * SCREEN_H * 3);
		if (wallpaper && gfx_load_image(wallpaper_file, SCREEN_W, SCREEN_H, wallpaper)) {
			fprintf(stderr, "clockface: can't read the wallpaper %s\n", wallpaper_file);
			free(wallpaper);
			wallpaper = NULL;	/* the background follows the time of day */
		}
	}
	if (*night_file && access(night_file, F_OK) == 0) {
		wallpaper_night = malloc(SCREEN_W * SCREEN_H * 3);
		if (wallpaper_night &&
		    gfx_load_image(night_file, SCREEN_W, SCREEN_H, wallpaper_night)) {
			fprintf(stderr, "clockface: can't read the night wallpaper %s\n", night_file);
			free(wallpaper_night);
			wallpaper_night = NULL;
		}
	}

	lv_init();
	lv_tick_set_cb(tick_ms);
	init_ha_icons();
	disp = lv_display_create(SCREEN_W, SCREEN_H);
	lens_init(disp);
	lv_display_set_color_format(disp, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_buffers(disp, draw_buf[0], draw_buf[1], sizeof(draw_buf[0]),
			       LV_DISPLAY_RENDER_MODE_PARTIAL);
	lv_display_set_flush_cb(disp, flush_cb);

	f_time = ui_font(THIN, 190);
	f_time_m = ui_font(THIN, 64);
	f_title = ui_font(BOLD, 30);
	f_body_b = ui_font(BOLD, 22);
	f_pill_b = ui_font(BOLD, 19);
	f_date = ui_font(REGULAR, 26);
	f_body = ui_font(REGULAR, 22);
	f_pill = ui_font(REGULAR, 19);
	f_small = ui_font(REGULAR, 18);		/* nothing smaller: the screen is 4 inches wide */

	glass_styles(MOMENT_NUIT);
	scr = lv_screen_active();
	lv_obj_set_scrollable(scr, false);
	lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	home_users[n_home_users++] = scr;

	bg_fade = box(scr);		/* first: under everything */
	lv_obj_set_size(bg_fade, SCREEN_W, SCREEN_H);
	lv_obj_set_hidden(bg_fade, true);
	fc_sky = sky_image(scr);
	create_home(scr);
	create_forecast(scr);
	create_now_playing(scr);
	create_bar(scr);
	create_volume(scr);
	create_cc(scr);
	create_alarm_views(scr);
	create_timer(scr);
	create_settings_app(scr);
	create_summary(scr);
	create_notice();
	/* over the backgrounds: the pages, then the bar, then all that covers them */
	page[TAB_ALARMS] = al_list;
	page[TAB_CLOCK] = home;
	page[TAB_WEATHER] = forecast_panel;
	page[TAB_MUSIC] = np_panel;
	page[TAB_TIMER] = tm_panel;
	page[TAB_SETTINGS] = st;
	bar_index = lv_obj_get_index(fc_sky) + 1 + N_TABS;
	for (i = 0; i < N_TABS; i++)
		lv_obj_move_to_index(page[i], bar_index - N_TABS + i);
	lv_obj_move_to_index(bar, bar_index);
	/* a swipe, a tap beside everything, a finger that stays */
	lv_obj_add_event_cb(scr, on_swipe, LV_EVENT_GESTURE, NULL);
	lv_obj_add_event_cb(scr, on_tap, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_add_event_cb(scr, on_hold, LV_EVENT_LONG_PRESSED, NULL);

	update_night(NULL);
	lv_timer_create(update_night, 2000, NULL);
	update_time(NULL);		/* also draws the background for the time of day */
	lv_timer_create(update_time, 1000, NULL);
	lv_timer_create(update_face, 100, NULL);	/* on the second, and only then */
	update_weather(NULL);
	lv_timer_create(update_weather, 5000, NULL);
	set_cover("");
	update_media(NULL);
	lv_timer_create(update_media, 500, NULL);
	create_update_card();		/* above everything */
	create_nightscreen();		/* last: it reads the alarm's state and the update card */
	create_afar();
	publish_look();
	lv_timer_create(watch_choices, 500, NULL);

#ifdef SIM
	sim_run();
	return 0;
#elif defined(WEB)
	{
		lv_indev_t *touch = lv_indev_create();

		lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(touch, touch_read_cb);
	}
	return 0;			/* web/web.c goes on from here, a frame at a time */
#else
	touch_fd = open(TOUCH_DEV, O_RDONLY | O_NONBLOCK);
	if (touch_fd >= 0) {
		lv_indev_t *touch = lv_indev_create();

		lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(touch, touch_read_cb);
	} else {
		perror(TOUCH_DEV);
	}

	for (;;) {
		uint32_t idle = lv_timer_handler();

		usleep((idle > 100 ? 100 : idle) * 1000);
	}
#endif
}
