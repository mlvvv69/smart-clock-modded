/*
 * faces: see faces.h. The texts are LVGL labels; hands, rings and curves are drawn here, straight
 * into the picture LVGL is making, from their distance to each pixel: smooth at any angle, and
 * only over the pixels that are drawn again.
 */
#include "faces.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glass.h"

#define W	800
#define H	480
#define PI	3.14159265f

const struct face_info faces[N_FACES] = {
	[FACE_LIQUID]	  = { "liquide",    "Liquide",	  false, true,  PILL_ROW,  0, 297, 0 },
	[FACE_BOLD]	  = { "titan",	    "Titan",	  true,  true,  PILL_ROW,  0, 376, 0 },
	[FACE_FLOAT]	  = { "flottant",   "Flottant",	  true,  false, PILL_ROW,  0, 390, 0 },
	[FACE_GLASS]	  = { "verre",	    "Aiguilles",  true,  true,  PILL_CARD, 482, 446, 290 },
	[FACE_CALIFORNIA] = { "californie", "Californie", true,  false, PILL_CARD, 482, 446, 290 },
	[FACE_SOLAR]	  = { "solaire",    "Solaire",	  false, false, PILL_ROW,  0, 392, 0 },
	[FACE_RINGS]	  = { "anneaux",    "Anneaux",	  false, false, PILL_CARD, 470, 446, 302 },
	[FACE_MODULAR]	  = { "modulaire",  "Modulaire",  true,  true,  PILL_NONE, 0, 0, 0 },
	[FACE_CALENDAR]	  = { "calendrier", "Calendrier", true,  true,  PILL_CARD, 36, 446, 330 },
	[FACE_WORLD]	  = { "monde",	    "Monde",	  true,  false, PILL_ROW,  0, 396, 0 },
	[FACE_WORDS]	  = { "mots",	    "En lettres", true,  false, PILL_ROW,  0, 384, 0 },
	[FACE_FLIP]	  = { "volets",	    "Volets",	  false, false, PILL_ROW,  0, 392, 0 },
};

#define N_CITIES	4
#define N_LABELS	24

struct face {
	enum face_id id;
	lv_obj_t *root;
	lv_obj_t *art;			/* what's drawn by hand */
	lv_obj_t *l[N_LABELS], *ic[4];
	struct face_data d;
	struct tm tm;
	time_t now;
	struct tm city[N_CITIES];
	int last_s;			/* the second shown, -1: none yet */
};

static uint32_t colour_or(const struct face *f, uint32_t own)
{
	return f->d.colour ? f->d.colour : own;
}

static uint32_t mixc(uint32_t a, uint32_t b, float t)
{
	uint32_t out = 0;

	for (int k = 0; k < 24; k += 8) {
		int x = (a >> k) & 255, y = (b >> k) & 255;

		out |= (uint32_t)(x + (y - x) * t + 0.5f) << k;
	}
	return out;
}

/* ---- drawing by hand ------------------------------------------------------------------------ */

struct paint {
	uint32_t *fb;			/* so that fb[y * stride + x] is the screen's (x, y) */
	int32_t stride;
	lv_area_t clip;
};

static bool paint_begin(struct paint *p, lv_event_t *e)
{
	lv_layer_t *layer = lv_event_get_layer(e);

	if (!lens_layer(layer))
		return false;
	p->stride = layer->draw_buf->header.stride / 4;
	p->fb = (uint32_t *)layer->draw_buf->data - (ptrdiff_t)layer->buf_area.y1 * p->stride - layer->buf_area.x1;
	p->clip = layer->_clip_area;
	return true;
}

static inline void put(uint32_t *d, uint32_t c, float a)
{
	uint32_t k = (uint32_t)(a * 256), o = *d;

	*d = 0xff000000u | ((((o & 0xff00ff) * (256 - k) + (c & 0xff00ff) * k) >> 8) & 0xff00ff) |
	     ((((o & 0xff00) * (256 - k) + (c & 0xff00) * k) >> 8) & 0xff00);
}

/* a stroke with round ends, r1 thick (half of it) at one end, r2 at the other; soft: how far its
 * edge fades (1: sharp) */
static void stroke_soft(const struct paint *p, float x1, float y1, float x2, float y2, float r1, float r2,
			uint32_t c, float opa, float soft)
{
	float r = fmaxf(r1, r2) + soft, dx = x2 - x1, dy = y2 - y1, len2 = dx * dx + dy * dy;
	int32_t ax = LV_MAX((int32_t)floorf(fminf(x1, x2) - r), p->clip.x1);
	int32_t bx = LV_MIN((int32_t)ceilf(fmaxf(x1, x2) + r), p->clip.x2);
	int32_t ay = LV_MAX((int32_t)floorf(fminf(y1, y2) - r), p->clip.y1);
	int32_t by = LV_MIN((int32_t)ceilf(fmaxf(y1, y2) + r), p->clip.y2);

	for (int32_t y = ay; y <= by; y++) {
		uint32_t *d = p->fb + (ptrdiff_t)y * p->stride;
		float py = y + 0.5f - y1;

		for (int32_t x = ax; x <= bx; x++) {
			float px = x + 0.5f - x1, t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;

			t = t < 0 ? 0 : t > 1 ? 1 : t;
			float ex = px - t * dx, ey = py - t * dy, rr = r1 + (r2 - r1) * t + soft / 2;
			float d2 = ex * ex + ey * ey;

			if (d2 >= rr * rr)
				continue;
			float a = (rr - sqrtf(d2)) / soft;

			put(&d[x], c, (a > 1 ? 1 : a) * opa);
		}
	}
}

static void stroke(const struct paint *p, float x1, float y1, float x2, float y2, float w, uint32_t c, float opa)
{
	stroke_soft(p, x1, y1, x2, y2, w / 2, w / 2, c, opa, 1);
}

static void disc(const struct paint *p, float x, float y, float r, uint32_t c, float opa)
{
	stroke_soft(p, x, y, x, y, r, r, c, opa, 1);
}

/* part of a ring (clockwise from the top, 0-1), with round ends; from c1 to c2 along it */
static void ring(const struct paint *p, float cx, float cy, float r, float w, float part, uint32_t c1, uint32_t c2,
		 float opa)
{
	float out = r + w / 2 + 1, in = r - w / 2 - 1, sx, sy;
	int32_t ax = LV_MAX((int32_t)(cx - out), p->clip.x1), bx = LV_MIN((int32_t)(cx + out) + 1, p->clip.x2);
	int32_t ay = LV_MAX((int32_t)(cy - out), p->clip.y1), by = LV_MIN((int32_t)(cy + out) + 1, p->clip.y2);

	sx = cx + r * sinf(2 * PI * part);
	sy = cy - r * cosf(2 * PI * part);
	for (int32_t y = ay; y <= by; y++) {
		uint32_t *d = p->fb + (ptrdiff_t)y * p->stride;
		float py = y + 0.5f - cy;

		for (int32_t x = ax; x <= bx; x++) {
			float px = x + 0.5f - cx, d2 = px * px + py * py;

			if (d2 > out * out || d2 < in * in)
				continue;
			float at = part >= 1 ? 0 : atan2f(px, -py) / (2 * PI), a;

			if (at < 0)
				at += 1;
			if (at <= part || part >= 1) {
				a = w / 2 + 0.5f - fabsf(sqrtf(d2) - r);
			} else {		/* the round ends */
				float ex = x + 0.5f - sx, ey = y + 0.5f - sy, tx = px, ty = py + r;
				float e = fminf(ex * ex + ey * ey, tx * tx + ty * ty);

				a = w / 2 + 0.5f - sqrtf(e);
				at = ex * ex + ey * ey < tx * tx + ty * ty ? part : 0;
			}
			if (a > 0)
				put(&d[x], c1 == c2 ? c1 : mixc(c1, c2, part > 0 ? at / part : 0), (a > 1 ? 1 : a) * opa);
		}
	}
}

/* a hand of a clock, from the middle: turn 0-1, clockwise from the top; tail: behind it */
static void hand(const struct paint *p, float cx, float cy, float turn, float len, float tail, float w, uint32_t c)
{
	float s = sinf(2 * PI * turn), k = cosf(2 * PI * turn);

	stroke(p, cx - s * tail, cy + k * tail, cx + s * len, cy - k * len, w, c, 1);
}

static void hand_shadow(const struct paint *p, float cx, float cy, float turn, float len, float w)
{
	float s = sinf(2 * PI * turn), k = cosf(2 * PI * turn);

	stroke_soft(p, cx + 2, cy + 5, cx + 2 + s * len, cy + 5 - k * len, w / 2, w / 2, 0x000000, 0.30f, 9);
}

/* the box round a hand's sweep, to draw again */
static void hand_area(lv_obj_t *o, float cx, float cy, float turn, float len, float tail, float w)
{
	float s = sinf(2 * PI * turn), k = cosf(2 * PI * turn);
	float x1 = cx - s * tail, y1 = cy + k * tail, x2 = cx + s * len, y2 = cy - k * len;
	lv_area_t a = { (int32_t)(fminf(x1, x2) - w - 1), (int32_t)(fminf(y1, y2) - w - 1),
			(int32_t)(fmaxf(x1, x2) + w + 1), (int32_t)(fmaxf(y1, y2) + w + 1) }, c;

	lv_obj_get_coords(o, &c);
	lv_area_move(&a, c.x1, c.y1);
	lv_obj_invalidate_area(o, &a);
}

static void words(lv_event_t *e, const char *t, const lv_font_t *f, uint32_t c, lv_opa_t opa, int32_t cx,
		  int32_t baseline)			/* a text centred at cx */
{
	lv_draw_label_dsc_t d;
	lv_area_t a = { cx - 100, top_at(f, baseline), cx + 100, 0 };

	a.y2 = a.y1 + lv_font_get_line_height(f);
	lv_draw_label_dsc_init(&d);
	d.text = t;
	d.text_local = 1;
	d.font = f;
	d.color = lv_color_hex(c);
	d.opa = opa;
	d.align = LV_TEXT_ALIGN_CENTER;
	lv_draw_label(lv_event_get_layer(e), &d, &a);
}

/* ---- pieces the faces share ----------------------------------------------------------------- */

static lv_obj_t *art(struct face *f, lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, lv_event_cb_t draw)
{
	lv_obj_t *o = box(parent);

	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, f);
	return o;
}

static void black(struct face *f, uint32_t c)
{
	lv_obj_set_style_bg_color(f->root, lv_color_hex(c), 0);
	lv_obj_set_style_bg_opa(f->root, LV_OPA_COVER, 0);
}

static lv_obj_t *at(lv_obj_t *l, int32_t x, int32_t baseline)
{
	lv_obj_set_pos(l, x, top_at(lv_obj_get_style_text_font(l, 0), baseline));
	return l;
}

static void colour(lv_obj_t *l, uint32_t c)
{
	lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
}

static void fmt_hm(char *out, size_t n, const struct face *f)
{
	unsigned h = f->tm.tm_hour % 24u;

	snprintf(out, n, f->d.h12 ? "%u:%02u" : "%02u:%02u", !f->d.h12 ? h : h % 12 ? h % 12 : 12, f->tm.tm_min % 100u);
}

/* "mardi 22 décembre" */
static void fmt_date(char *out, size_t n, const struct tm *tm)
{
	snprintf(out, n, tm->tm_mday == 1 ? "%s %der %s" : "%s %d %s", jours[tm->tm_wday], tm->tm_mday, mois[tm->tm_mon]);
}

/* in capitals, accents included */
static void upper(char *s)
{
	for (; *s; s++)
		if (*s >= 'a' && *s <= 'z')
			*s -= 32;
		else if ((unsigned char)*s == 0xc3 && (unsigned char)s[1] >= 0xa0)
			*++s -= 32;
}

/* to the right of a dial: the day, large, between its name and the month */
static void date_column(struct face *f, int32_t x)
{
	f->l[20] = at(text(f->root, ui_font(BOLD, 24), LV_OPA_COVER), x + 4, 70);
	f->l[21] = at(text(f->root, ui_font(THIN, 150), LV_OPA_COVER), x - 4, 196);
	lv_obj_set_style_text_letter_space(f->l[21], -5, 0);
	f->l[22] = at(text(f->root, ui_font(REGULAR, 26), 204), x + 4, 246);
}

static void date_column_set(struct face *f, uint32_t own)
{
	char b[32];

	snprintf(b, sizeof(b), "%s", jours[f->tm.tm_wday]);
	upper(b);
	set_text_if(f->l[20], b);
	colour(f->l[20], colour_or(f, own));
	snprintf(b, sizeof(b), "%d", f->tm.tm_mday);
	set_text_if(f->l[21], b);
	set_text_if(f->l[22], mois[f->tm.tm_mon]);
}

/* ---- Liquide: the time, large and thin, on the background ------------------------------------- */

static void liquid_make(struct face *f)
{
	f->l[0] = big_time_create(f->root, ui_font(THIN, 190), 190);
	lv_obj_align(f->l[0], LV_ALIGN_TOP_MID, 0, top_at(ui_font(THIN, 190), 209));
	f->l[1] = text(f->root, ui_font(REGULAR, 26), 204);
	lv_obj_align(f->l[1], LV_ALIGN_TOP_MID, 0, top_at(ui_font(REGULAR, 26), 262));
}

static void liquid_set(struct face *f)
{
	char b[64];

	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[1], b);
	for (int i = 0; i < 3; i++)
		lv_obj_set_style_text_opa(lv_obj_get_child(f->l[0], i), f->d.dim ? 209 : 247, 0);
	lv_obj_set_style_text_opa(f->l[1], f->d.dim ? 158 : 204, 0);
}

/* ---- Titan: as heavy as it gets --------------------------------------------------------------- */

static void bold_make(struct face *f)
{
	f->l[0] = big_time_create(f->root, ui_font(BOLD, 262), 262);
	lv_obj_align(f->l[0], LV_ALIGN_TOP_MID, 0, top_at(ui_font(BOLD, 262), 308));
	f->l[1] = text(f->root, ui_font(BOLD, 28), 224);
	lv_obj_align(f->l[1], LV_ALIGN_TOP_MID, 0, top_at(ui_font(BOLD, 28), 76));
}

static void bold_set(struct face *f)
{
	char b[64];

	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	for (int i = 0; i < 3; i++)
		colour(lv_obj_get_child(f->l[0], i), colour_or(f, 0xffffff));
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[1], b);
}

/* ---- Flottant: huge digits that overlap ------------------------------------------------------- */

static void float_make(struct face *f)
{
	static const int16_t y[] = { 306, 338, 296, 328 };

	black(f, 0x000000);
	for (int i = 0; i < 4; i++) {
		f->l[i] = at(text(f->root, ui_font(BOLD, 372), 226), 0, y[i]);
		lv_obj_set_width(f->l[i], 300);
		lv_obj_set_x(f->l[i], 126 + i * 182 - 150);
		lv_obj_set_style_text_align(f->l[i], LV_TEXT_ALIGN_CENTER, 0);
	}
}

static void float_set(struct face *f)
{
	static const uint32_t own[] = { 0xff6b8b, 0xffb340, 0x3ddc97, 0x5aa9ff };
	char b[16], one[2] = "";

	unsigned h = f->tm.tm_hour % 24u;

	snprintf(b, sizeof(b), "%02u:%02u", !f->d.h12 ? h : h % 12 ? h % 12 : 12, f->tm.tm_min % 100u);
	for (int i = 0; i < 4; i++) {
		one[0] = b[i < 2 ? i : i + 1];
		set_text_if(f->l[i], one);
		colour(f->l[i], !f->d.colour ? own[i] : i & 1 ? mixc(f->d.colour, 0x000000, 0.26f) :
						i ? mixc(f->d.colour, 0xffffff, 0.35f) : f->d.colour);
	}
}

/* ---- Aiguilles: a clock in a disc of glass ------------------------------------------------------ */

#define G_R		212		/* the disc */
#define G_SEC		146		/* short of the glass's rim, so that only the hand is redrawn */

static void glass_draw(lv_event_t *e)
{
	const struct face *f = lv_event_get_user_data(e);
	lv_area_t a;
	struct paint p;

	lv_obj_get_coords(f->art, &a);
	if (!paint_begin(&p, e))
		return;
	float cx = a.x1 + G_R, cy = a.y1 + G_R;
	float h = (f->tm.tm_hour % 12 + f->tm.tm_min / 60.0f) / 12, m = (f->tm.tm_min + f->tm.tm_sec / 60.0f) / 60;

	for (int i = 0; i < 60; i++) {
		float s = sinf(2 * PI * i / 60), k = -cosf(2 * PI * i / 60);
		bool big = i % 5 == 0;
		float r1 = big ? 157 : 174, r2 = 184;

		stroke(&p, cx + s * r1, cy + k * r1, cx + s * r2, cy + k * r2, big ? 6 : 2.6f, 0xffffff, big ? 0.96f : 0.62f);
	}
	hand_shadow(&p, cx, cy, h, 88, 13);
	hand_shadow(&p, cx, cy, m, 140, 13);
	/* as on Apple's: a thin stem, then the hand */
	hand(&p, cx, cy, h, 40, 0, 5, 0xffffff);
	hand(&p, cx, cy, m, 40, 0, 5, 0xffffff);
	stroke(&p, cx + 30 * sinf(2 * PI * h), cy - 30 * cosf(2 * PI * h), cx + 92 * sinf(2 * PI * h),
	       cy - 92 * cosf(2 * PI * h), 13, 0xffffff, 1);
	stroke(&p, cx + 30 * sinf(2 * PI * m), cy - 30 * cosf(2 * PI * m), cx + 146 * sinf(2 * PI * m),
	       cy - 146 * cosf(2 * PI * m), 13, 0xffffff, 1);
	disc(&p, cx, cy, 8, 0xffffff, 1);
	hand(&p, cx, cy, f->tm.tm_sec / 60.0f, G_SEC, 30, 3.4f, colour_or(f, 0xff9f0a));
	disc(&p, cx, cy, 6, colour_or(f, 0xff9f0a), 1);
	disc(&p, cx, cy, 2.4f, 0x1c1c1e, 1);
}

static void glass_make(struct face *f)
{
	lv_obj_t *g = box(f->root);

	lv_obj_set_pos(g, 28, 240 - G_R);
	lv_obj_set_size(g, 2 * G_R, 2 * G_R);
	glass(g, G_R, false);
	f->art = art(f, g, 0, 0, 2 * G_R, 2 * G_R, glass_draw);
	date_column(f, 482);
}

/* the hands that moved, to draw again */
static void hands_moved(struct face *f, float r, float sec, float tail)
{
	if (f->last_s < 0 || f->last_s / 10 != f->tm.tm_sec / 10) {	/* the minute hand: every 10 s */
		lv_area_t a, c;

		lv_obj_get_coords(f->art, &c);
		a.x1 = c.x1 + (int32_t)(r - sec - 3);
		a.y1 = c.y1 + (int32_t)(r - sec - 3);
		a.x2 = c.x1 + (int32_t)(r + sec + 3);
		a.y2 = c.y1 + (int32_t)(r + sec + 3);
		lv_obj_invalidate_area(f->art, &a);
		return;
	}
	hand_area(f->art, r, r, f->last_s / 60.0f, sec, tail, 7);
	hand_area(f->art, r, r, f->tm.tm_sec / 60.0f, sec, tail, 7);
}

static void glass_set(struct face *f)
{
	hands_moved(f, G_R, G_SEC, 30);
	date_column_set(f, 0xffffff);
}

/* ---- Californie: Roman figures above, Arabic below ---------------------------------------------- */

#define C_R		216

static uint32_t dial_colour(const struct face *f)
{
	return f->d.colour ? mixc(f->d.colour, 0xffffff, 0.22f) : 0xf0e6d0;
}

static void california_draw(lv_event_t *e)
{
	static const char *const fig[] = { "", "I", "II", "", "4", "5", "", "7", "8", "", "X", "XI" };
	const struct face *f = lv_event_get_user_data(e);
	const lv_font_t *font = ui_font(BOLD, 44);
	const uint32_t inkc = 0x1a1a1c;
	uint32_t dial = dial_colour(f);
	lv_area_t a;
	struct paint p;

	lv_obj_get_coords(f->art, &a);
	if (!paint_begin(&p, e))
		return;
	float cx = a.x1 + C_R, cy = a.y1 + C_R;
	float h = (f->tm.tm_hour % 12 + f->tm.tm_min / 60.0f) / 12, m = (f->tm.tm_min + f->tm.tm_sec / 60.0f) / 60;

	disc(&p, cx, cy, C_R - 1, mixc(dial, 0x000000, 0.18f), 1);
	disc(&p, cx, cy, C_R - 5, dial, 1);
	for (int i = 0; i < 60; i++) {
		float s = sinf(2 * PI * i / 60), k = -cosf(2 * PI * i / 60);
		bool big = i % 5 == 0;

		stroke(&p, cx + s * (big ? 188 : 194), cy + k * (big ? 188 : 194), cx + s * 202, cy + k * 202,
		       big ? 5 : 2.2f, inkc, big ? 1 : 0.6f);
	}
	stroke_soft(&p, cx - 15, cy - 172, cx + 15, cy - 172, 5, 5, inkc, 1, 1);	/* the triangle at 12 */
	for (int i = 0; i < 24; i++)
		stroke(&p, cx - 15 + i * 0.62f, cy - 172 + i, cx + 15 - i * 0.62f, cy - 172 + i, 3, inkc, 1);
	stroke(&p, cx + 142, cy, cx + 172, cy, 13, inkc, 1);
	stroke(&p, cx - 142, cy, cx - 172, cy, 13, inkc, 1);
	stroke(&p, cx, cy + 142, cx, cy + 172, 13, inkc, 1);
	for (int i = 0; i < 12; i++)
		if (*fig[i])
			words(e, fig[i], font, inkc, LV_OPA_COVER, (int32_t)(cx + 154 * sinf(2 * PI * i / 12)),
			      (int32_t)(cy - 154 * cosf(2 * PI * i / 12)) + 16);
	if (!paint_begin(&p, e))		/* the figures are drawn: the hands over them */
		return;
	hand_shadow(&p, cx, cy, h, 100, 15);
	hand_shadow(&p, cx, cy, m, 160, 12);
	hand(&p, cx, cy, h, 104, 0, 15, inkc);
	hand(&p, cx, cy, m, 166, 0, 12, inkc);
	stroke(&p, cx + 34 * sinf(2 * PI * h), cy - 34 * cosf(2 * PI * h), cx + 98 * sinf(2 * PI * h),
	       cy - 98 * cosf(2 * PI * h), 6, dial, 1);
	stroke(&p, cx + 34 * sinf(2 * PI * m), cy - 34 * cosf(2 * PI * m), cx + 160 * sinf(2 * PI * m),
	       cy - 160 * cosf(2 * PI * m), 4.4f, dial, 1);
	hand(&p, cx, cy, f->tm.tm_sec / 60.0f, 182, 40, 3.2f, 0xe5342c);
	disc(&p, cx, cy, 10, inkc, 1);
	disc(&p, cx, cy, 5, 0xe5342c, 1);
}

static void california_make(struct face *f)
{
	black(f, 0x000000);
	f->art = art(f, f->root, 26, 240 - C_R, 2 * C_R, 2 * C_R, california_draw);
	date_column(f, 482);
}

static void california_set(struct face *f)
{
	hands_moved(f, C_R, 182, 40);
	date_column_set(f, 0xe8c98a);
}

/* ---- Solaire: where the sun is, over the day ------------------------------------------------------ */

#define SOL_Y		256		/* the middle of its path */
#define SOL_H		88

static void sun_times(const struct face *f, float *rise, float *set)
{
	if (f->d.sunrise >= 0 && f->d.sunset > f->d.sunrise) {
		*rise = f->d.sunrise;
		*set = f->d.sunset;
	} else {			/* about right for France */
		float half = 60 * (6 + 1.95f * sinf(2 * PI * (f->tm.tm_yday - 80) / 365));
		float noon = f->tm.tm_isdst > 0 ? 825 : 765;

		*rise = noon - half;
		*set = noon + half;
	}
}

/* its height at that minute, 1 at noon, 0 on the horizon */
static float sun_height(float min, float rise, float set)
{
	float noon = (rise + set) / 2, edge = cosf(2 * PI * (set - noon) / 1440);

	return (cosf(2 * PI * (min - noon) / 1440) - edge) / (1 - edge);
}

static float solar_y(float min, float rise, float set)
{
	return SOL_Y - SOL_H * cosf(2 * PI * (min - (rise + set) / 2) / 1440);
}

static void solar_draw(lv_event_t *e)
{
	const struct face *f = lv_event_get_user_data(e);
	lv_area_t a;
	struct paint p;
	float rise, set, px = 0, py = 0, now = f->tm.tm_hour * 60 + f->tm.tm_min;

	lv_obj_get_coords(f->art, &a);
	if (!paint_begin(&p, e))
		return;
	sun_times(f, &rise, &set);
	float up = sun_height(now, rise, set);

	for (int i = 0; i <= 120; i++) {	/* the day's path; what's past is brighter */
		float min = i * 12, h = sun_height(min, rise, set), x = a.x1 + 40 + i * 6, y = a.y1 + solar_y(min, rise, set);

		if (i)
			stroke(&p, px, py, x, y, h > 0 ? 5 : 3.4f, h > 0 ? 0xffd98a : 0x9db4ff,
			       (min <= now ? 0.95f : 0.38f) * (h > 0 ? 1 : 0.62f));
		px = x;
		py = y;
	}
	py = a.y1 + solar_y(rise, rise, set);
	stroke(&p, a.x1 + 40, py, a.x1 + 760, py, 1.6f, 0xffffff, 0.34f);
	px = a.x1 + 40 + now / 2;
	py = a.y1 + solar_y(now, rise, set);
	if (up > 0) {
		stroke_soft(&p, px, py, px, py, 14, 14, 0xffc24a, 0.55f, 58);
		disc(&p, px, py, 17, 0xfff3d0, 1);
	} else {
		stroke_soft(&p, px, py, px, py, 6, 6, 0xa9bcff, 0.35f, 40);
		disc(&p, px, py, 13, 0x0d1330, 1);
		ring(&p, px, py, 13, 3, 1, 0xdfe6ff, 0xdfe6ff, 1);
	}
}

static void solar_make(struct face *f)
{
	black(f, 0x000000);
	lv_obj_set_style_bg_grad_dir(f->root, LV_GRAD_DIR_VER, 0);
	f->art = art(f, f->root, 0, 0, W, 380, solar_draw);
	f->l[0] = big_time_create(f->root, ui_font(THIN, 120), 120);
	lv_obj_set_pos(f->l[0], 40, top_at(ui_font(THIN, 120), 120));
	f->l[1] = text(f->root, ui_font(REGULAR, 24), 204);
	lv_obj_set_style_text_align(f->l[1], LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_width(f->l[1], 380);
	at(f->l[1], 380, 62);
	f->l[2] = text(f->root, ui_font(REGULAR, 20), 176);
	lv_obj_set_style_text_align(f->l[2], LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_width(f->l[2], 380);
	at(f->l[2], 380, 94);
	for (int i = 3; i < 5; i++) {
		f->l[i] = text(f->root, ui_font(BOLD, 19), 220);
		lv_obj_set_width(f->l[i], 90);
		lv_obj_set_style_text_align(f->l[i], LV_TEXT_ALIGN_CENTER, 0);
	}
}

static void solar_set(struct face *f)
{
	static const struct { float h; uint32_t top, low; } sky[] = {	/* by the sun's height */
		{ -1.2f, 0x02040f, 0x0e1638 }, { -0.35f, 0x070d28, 0x232a63 }, { -0.06f, 0x1b2150, 0x8a4a66 },
		{ 0.14f, 0x2c4f93, 0xd98350 }, { 0.42f, 0x1a5db0, 0x6aaede }, { 1, 0x1257b4, 0x58aae8 },
	};
	char b[80];
	float rise, set, h;
	int i = 1, left;

	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[1], b);
	sun_times(f, &rise, &set);
	h = sun_height(f->tm.tm_hour * 60 + f->tm.tm_min, rise, set);
	while (i < 5 && h > sky[i].h)
		i++;
	float t = (h - sky[i - 1].h) / (sky[i].h - sky[i - 1].h);

	t = t < 0 ? 0 : t > 1 ? 1 : t;
	lv_obj_set_style_bg_color(f->root, lv_color_hex(mixc(sky[i - 1].top, sky[i].top, t)), 0);
	lv_obj_set_style_bg_grad_color(f->root, lv_color_hex(mixc(sky[i - 1].low, sky[i].low, t)), 0);
	left = (int)(h > 0 ? set : rise) - (f->tm.tm_hour * 60 + f->tm.tm_min);
	if (left < 0)
		left += 1440;
	if (left < 60)
		snprintf(b, sizeof(b), "%s dans %d min", h > 0 ? "coucher" : "lever", left);
	else
		snprintf(b, sizeof(b), "%s dans %d h %02d", h > 0 ? "coucher" : "lever", left / 60, left % 60);
	set_text_if(f->l[2], b);
	for (int k = 0; k < 2; k++) {
		int m = (int)(k ? set : rise);

		snprintf(b, sizeof(b), "%02d:%02d", m / 60 % 24, m % 60);
		set_text_if(f->l[3 + k], f->d.sunrise >= 0 ? b : "");
		at(f->l[3 + k], 40 + m / 2 - 45 + (k ? 44 : -44), (int32_t)solar_y(rise, rise, set) - 12);
	}
	lv_obj_invalidate(f->art);
}

/* ---- Anneaux: the hours, the minutes and the seconds close their rings ------------------------------- */

#define R_C		214
#define R_W		38

static void rings_draw(lv_event_t *e)
{
	static const uint32_t from[] = { 0xe0083f, 0x6fe000, 0x00c2e0 }, to[] = { 0xff5a8a, 0xc6ff3d, 0x5cf6ff };
	const struct face *f = lv_event_get_user_data(e);
	lv_area_t a;
	struct paint p;

	lv_obj_get_coords(f->art, &a);
	if (!paint_begin(&p, e))
		return;
	float cx = a.x1 + R_C, cy = a.y1 + R_C;
	float part[] = { (f->tm.tm_hour % 12 + f->tm.tm_min / 60.0f) / 12, f->tm.tm_min / 60.0f, f->tm.tm_sec / 60.0f };

	for (int i = 0; i < 3; i++) {
		float r = R_C - R_W / 2 - 2 - i * (R_W + 5);

		ring(&p, cx, cy, r, R_W, 1, from[i], from[i], 0.17f);
		ring(&p, cx, cy, r, R_W, part[i] > 0 ? part[i] : 0.0005f, from[i], to[i], 1);
	}
}

static void rings_make(struct face *f)
{
	static const uint32_t c[] = { 0xff5a8a, 0xa4f51f, 0x3be4f5 };
	static const char *const n[] = { "Heures", "Minutes", "Secondes" };

	black(f, 0x000000);
	f->art = art(f, f->root, 24, 240 - R_C, 2 * R_C, 2 * R_C, rings_draw);
	f->l[0] = big_time_create(f->root, ui_font(BOLD, 98), 98);
	lv_obj_set_pos(f->l[0], 470, top_at(ui_font(BOLD, 98), 108));
	f->l[1] = at(text(f->root, ui_font(REGULAR, 24), 204), 476, 150);
	for (int i = 0; i < 3; i++) {
		f->l[2 + i] = at(text(f->root, ui_font(BOLD, 30), LV_OPA_COVER), 476 + i * 98, 224);
		colour(f->l[2 + i], c[i]);
		f->l[5 + i] = at(text(f->root, ui_font(REGULAR, 18), 175), 476 + i * 98, 250);
		lv_label_set_text(f->l[5 + i], n[i]);
	}
}

static void rings_set(struct face *f)
{
	char b[64];
	int v[] = { f->tm.tm_hour, f->tm.tm_min, f->tm.tm_sec };

	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[1], b);
	for (int i = 0; i < 3; i++) {
		snprintf(b, sizeof(b), "%02d", v[i]);
		set_text_if(f->l[2 + i], b);
	}
	if (f->last_s < 0 || f->tm.tm_sec == 0) {
		lv_obj_invalidate(f->art);
	} else {			/* the seconds' ring only */
		lv_area_t a, c;
		int32_t in = 2 * (R_W + 5);

		lv_obj_get_coords(f->art, &c);
		a = c;
		lv_area_increase(&a, -in, -in);
		lv_obj_invalidate_area(f->art, &a);
	}
}

/* ---- Modulaire: everything at once, on plates of glass ------------------------------------------------ */

static lv_obj_t *plate(struct face *f, int32_t x, int32_t y, int32_t w, int32_t h)
{
	lv_obj_t *o = box(f->root);

	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	glass(o, 30, false);
	return o;
}

static void modular_make(struct face *f, lv_event_cb_t on_alarm)
{
	static const enum icon_id ids[] = { IC_BELL, IC_SUNSET, IC_UMBRELLA, IC_LEAF };
	static const char *const cap[] = { "Réveil", "Soleil", "Pluie", "Air" };
	lv_obj_t *o = plate(f, 28, 28, 432, 214);

	f->l[0] = big_time_create(o, ui_font(THIN, 150), 150);
	lv_obj_align(f->l[0], LV_ALIGN_TOP_MID, 0, top_at(ui_font(THIN, 150), 136));
	f->l[1] = text(o, ui_font(REGULAR, 24), 210);
	lv_obj_align(f->l[1], LV_ALIGN_TOP_MID, 0, top_at(ui_font(REGULAR, 24), 184));

	o = plate(f, 474, 28, 298, 214);
	f->ic[0] = lv_image_create(o);
	lv_obj_set_pos(f->ic[0], 210, 26);
	f->l[2] = at(text(o, ui_font(THIN, 84), LV_OPA_COVER), 24, 96);
	f->l[3] = at(text(o, ui_font(BOLD, 22), LV_OPA_COVER), 26, 146);
	lv_obj_set_width(f->l[3], 250);
	one_line(f->l[3]);
	f->l[4] = at(text(o, ui_font(REGULAR, 20), 190), 26, 182);

	for (int i = 0; i < 4; i++) {
		lv_obj_t *l;

		o = plate(f, 28 + i * 189, 256, 177, 196);
		f->l[17 + i] = icon(o, ids[i], 26, LV_OPA_COVER);
		lv_obj_set_pos(f->l[17 + i], 16, 20);
		l = f->l[13 + i] = at(text(o, ui_font(REGULAR, 19), 200), 50, 41);
		lv_label_set_text(l, cap[i]);
		f->l[5 + i] = at(text(o, ui_font(BOLD, 22), LV_OPA_COVER), 16, 104);
		lv_obj_set_width(f->l[5 + i], 150);
		lv_label_set_long_mode(f->l[5 + i], LV_LABEL_LONG_MODE_WRAP);
		f->l[9 + i] = at(text(o, ui_font(REGULAR, 18), 200), 16, 156);
		lv_obj_set_width(f->l[9 + i], 158);
		lv_label_set_long_mode(f->l[9 + i], LV_LABEL_LONG_MODE_WRAP);
		if (!i && on_alarm) {
			lv_obj_set_clickable(o, true);
			lv_obj_add_event_cb(o, on_alarm, LV_EVENT_CLICKED, NULL);
		}
	}
}

/* over one line or two, the texts of a plate keep apart */
static void plate_texts(struct face *f, int i, const char *big, const char *small)
{
	set_text_if(f->l[5 + i], big);
	set_text_if(f->l[9 + i], small);
	lv_obj_update_layout(f->l[5 + i]);
	lv_obj_set_y(f->l[5 + i], 72);
	lv_obj_set_y(f->l[9 + i], 72 + lv_obj_get_height(f->l[5 + i]) + 8);
}

static void modular_set(struct face *f)
{
	const struct face_data *d = &f->d;
	char b[80], s[80];
	int m = f->tm.tm_hour * 60 + f->tm.tm_min;

	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[1], b);
	lv_obj_set_hidden(f->ic[0], !d->weather);
	if (d->weather)
		set_weather_icon(f->ic[0], d->condition, 56);
	set_text_if(f->l[2], d->weather ? d->temp : "—");
	set_text_if(f->l[3], d->weather ? d->cond : "Pas de météo");
	snprintf(b, sizeof(b), "%s à %s", d->low, d->high);
	set_text_if(f->l[4], *d->high ? b : "");
	plate_texts(f, 0, d->alarm, "Touche pour régler");
	if (d->alarm_icon)
		set_icon_if(f->l[17], d->alarm_icon);
	if (d->sunrise >= 0) {
		bool day = m >= d->sunrise && m < d->sunset;
		int next = day ? d->sunset : d->sunrise, other = day ? d->sunrise : d->sunset;

		snprintf(b, sizeof(b), "%02d:%02d", next / 60, next % 60);
		snprintf(s, sizeof(s), "%s\n%s à %02d:%02d", day ? "coucher" : "lever", day ? "lever" : "coucher",
			 other / 60, other % 60);
		plate_texts(f, 1, b, s);
	} else {
		plate_texts(f, 1, "—", "");
	}
	set_text_if(f->l[15], *d->rain_word ? d->rain_word : "Pluie");
	plate_texts(f, 2, *d->rain ? d->rain : "Aucune", *d->rain ? d->rain_detail : "dans les 4 heures");
	plate_texts(f, 3, *d->air ? d->air : "—", d->air_detail);
	for (int i = 0; i < 4; i++)
		ic_tint(f->l[17 + i], d->colour);
}

/* ---- Calendrier: the month -------------------------------------------------------------------------------- */

static void calendar_draw(lv_event_t *e)
{
	static const char *const wd = "LMMJVSD";
	const struct face *f = lv_event_get_user_data(e);
	const lv_font_t *font = ui_font(BOLD, 21), *thin = ui_font(REGULAR, 21), *small = ui_font(BOLD, 18);
	uint32_t c = colour_or(f, 0xff453a);
	struct tm first = f->tm;
	char b[48];
	lv_area_t a;
	struct paint p;
	int days, start, rows;

	lv_obj_get_coords(f->art, &a);
	days = 31 - (first.tm_mon == 1 ? 3 - (first.tm_year % 4 == 0) :
		     first.tm_mon == 3 || first.tm_mon == 5 || first.tm_mon == 8 || first.tm_mon == 10);
	start = (first.tm_wday - (first.tm_mday - 1) % 7 + 7 + 6) % 7;	/* the 1st's column, from Monday */
	rows = (start + days + 6) / 7;
	float step = rows > 5 ? 49 : 56;

	snprintf(b, sizeof(b), "%s %d", mois[first.tm_mon], first.tm_year + 1900);
	upper(b);
	words(e, b, ui_font(BOLD, 20), colour_or(f, 0xffffff), LV_OPA_COVER, a.x1 + 193, a.y1 + 44);
	for (int i = 0; i < 7; i++) {
		b[0] = wd[i];
		b[1] = 0;
		words(e, b, small, 0xffffff, 150, a.x1 + 37 + i * 52, a.y1 + 84);
	}
	if (!paint_begin(&p, e))
		return;
	for (int d = 1; d <= days; d++) {
		int k = start + d - 1, x = a.x1 + 37 + k % 7 * 52, y = a.y1 + 126 + (int)(k / 7 * step);

		snprintf(b, sizeof(b), "%d", d);
		if (d == first.tm_mday) {
			disc(&p, x, y - 7, 22, c, 1);
			words(e, b, font, c == 0xffffff ? 0x1c1c1e : 0xffffff, LV_OPA_COVER, x, y);
		} else {
			words(e, b, d < first.tm_mday ? thin : font, 0xffffff, d < first.tm_mday || k % 7 > 4 ? 140 : 245, x, y);
		}
	}
}

static void calendar_make(struct face *f)
{
	lv_obj_t *o = plate(f, 386, 28, 386, 424);

	f->l[0] = big_time_create(f->root, ui_font(THIN, 136), 136);
	lv_obj_set_pos(f->l[0], 34, top_at(ui_font(THIN, 136), 138));
	f->l[1] = at(text(f->root, ui_font(BOLD, 30), LV_OPA_COVER), 42, 206);
	f->l[2] = at(text(f->root, ui_font(REGULAR, 24), 204), 42, 242);
	f->l[3] = at(text(f->root, ui_font(REGULAR, 19), 175), 42, 276);
	f->art = art(f, o, 0, 0, 386, 424, calendar_draw);
}

static void calendar_set(struct face *f)
{
	char b[64], week[8];

	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	snprintf(b, sizeof(b), "%s", jours[f->tm.tm_wday]);
	b[0] -= 32;
	set_text_if(f->l[1], b);
	colour(f->l[1], colour_or(f, 0xffffff));
	snprintf(b, sizeof(b), f->tm.tm_mday == 1 ? "%der %s" : "%d %s", f->tm.tm_mday, mois[f->tm.tm_mon]);
	set_text_if(f->l[2], b);
	strftime(week, sizeof(week), "%V", &f->tm);
	snprintf(b, sizeof(b), "Semaine %d · jour %d", atoi(week), f->tm.tm_yday + 1);
	set_text_if(f->l[3], b);
	lv_obj_invalidate(f->art);
}

/* ---- Monde: four cities ---------------------------------------------------------------------------------- */

static const struct { const char *name, *tz; } cities[N_CITIES] = {
	{ "Los Angeles", "PST8PDT,M3.2.0,M11.1.0" }, { "New York", "EST5EDT,M3.2.0,M11.1.0" },
	{ "Tokyo", "JST-9" }, { "Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3" },
};

#define M_R		76

static void world_draw(lv_event_t *e)
{
	const struct face *f = lv_event_get_user_data(e);
	const lv_font_t *font = ui_font(BOLD, 17);
	lv_area_t a;
	struct paint p;

	lv_obj_get_coords(f->art, &a);
	for (int c = 0; c < N_CITIES; c++) {
		const struct tm *t = &f->city[c];
		bool day = t->tm_hour >= 6 && t->tm_hour < 18;		/* white by day, dark at night */
		uint32_t inkc = day ? 0x1c1c1e : 0xffffff;
		float cx = a.x1 + 104 + c * 197, cy = a.y1 + M_R + 2;
		float h = (t->tm_hour % 12 + t->tm_min / 60.0f) / 12, m = t->tm_min / 60.0f;

		if (!paint_begin(&p, e))
			return;
		disc(&p, cx, cy, M_R, day ? 0xf6f6f8 : 0x26262a, 1);
		for (int i = 1; i <= 12; i++) {
			char b[4];

			snprintf(b, sizeof(b), "%d", i);
			words(e, b, font, inkc, 235, (int32_t)(cx + 60 * sinf(2 * PI * i / 12)),
			      (int32_t)(cy - 60 * cosf(2 * PI * i / 12)) + 6);
		}
		if (!paint_begin(&p, e))
			return;
		hand(&p, cx, cy, h, 33, 0, 5.4f, inkc);
		hand(&p, cx, cy, m, 50, 0, 4.4f, inkc);
		hand(&p, cx, cy, f->tm.tm_sec / 60.0f, 54, 12, 1.8f, colour_or(f, 0xff9f0a));
		disc(&p, cx, cy, 4, colour_or(f, 0xff9f0a), 1);
	}
}

static void world_make(struct face *f)
{
	black(f, 0x000000);
	f->l[0] = big_time_create(f->root, ui_font(THIN, 104), 104);
	lv_obj_align(f->l[0], LV_ALIGN_TOP_MID, 0, top_at(ui_font(THIN, 104), 98));
	f->l[1] = text(f->root, ui_font(REGULAR, 20), 190);
	lv_obj_align(f->l[1], LV_ALIGN_TOP_MID, 0, top_at(ui_font(REGULAR, 20), 134));
	f->art = art(f, f->root, 0, 156, W, 2 * M_R + 4, world_draw);
	for (int i = 0; i < N_CITIES; i++) {
		for (int k = 0; k < 2; k++) {
			lv_obj_t *l = f->l[2 + 2 * i + k] = text(f->root, ui_font(k ? REGULAR : BOLD, k ? 18 : 20), k ? 185 : 255);

			lv_obj_set_width(l, 190);
			lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
			at(l, 104 + i * 197 - 95, k ? 363 : 339);
		}
		lv_label_set_text(f->l[2 + 2 * i], cities[i].name);
	}
}

/* the time in each city: libc's own rules, one zone at a time */
static void world_times(struct face *f)
{
	const char *tz = getenv("TZ");
	char own[128] = "";

	if (tz)
		snprintf(own, sizeof(own), "%s", tz);
	for (int i = 0; i < N_CITIES; i++) {
		setenv("TZ", cities[i].tz, 1);
		tzset();
		localtime_r(&f->now, &f->city[i]);
	}
	if (tz)
		setenv("TZ", own, 1);
	else
		unsetenv("TZ");
	tzset();
}

static void world_set(struct face *f)
{
	char b[64];

	world_times(f);
	fmt_hm(b, sizeof(b), f);
	big_time_set(f->l[0], b);
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[1], b);
	for (int i = 0; i < N_CITIES; i++) {
		int day = f->city[i].tm_wday - f->tm.tm_wday;
		int off = f->city[i].tm_hour * 60 + f->city[i].tm_min - f->tm.tm_hour * 60 - f->tm.tm_min;

		day = day > 1 ? -1 : day < -1 ? 1 : day;	/* Saturday to Sunday */
		off += day * 1440;
		snprintf(b, sizeof(b), "%s %s%d h", day > 0 ? "Demain," : day < 0 ? "Hier," : "Aujourd'hui,",
			 off < 0 ? "−" : "+", abs(off) / 60);
		set_text_if(f->l[3 + 2 * i], b);
	}
	lv_obj_invalidate(f->art);
}

/* ---- En lettres: as one says it ------------------------------------------------------------------------------ */

static void in_words(char *out, size_t n, int v)	/* 1-59, feminine: hours and minutes are */
{
	static const char *const one[] = { "", "une", "deux", "trois", "quatre", "cinq", "six", "sept", "huit", "neuf",
		"dix", "onze", "douze", "treize", "quatorze", "quinze", "seize", "dix-sept", "dix-huit", "dix-neuf" };
	static const char *const ten[] = { "", "", "vingt", "trente", "quarante", "cinquante" };

	if (v < 20)
		snprintf(out, n, "%s", one[v]);
	else if (v % 10 == 1)
		snprintf(out, n, "%s et une", ten[v / 10]);
	else
		snprintf(out, n, "%s%s%s", ten[v / 10], v % 10 ? "-" : "", one[v % 10]);
}

static void words_make(struct face *f)
{
	black(f, 0x000000);
	f->l[0] = at(text(f->root, ui_font(REGULAR, 34), 150), 56, 88);
	lv_label_set_text(f->l[0], "Il est");
	f->l[1] = at(text(f->root, ui_font(BOLD, 72), LV_OPA_COVER), 52, 176);
	f->l[2] = at(text(f->root, ui_font(BOLD, 72), LV_OPA_COVER), 52, 266);
	f->l[3] = at(text(f->root, ui_font(REGULAR, 24), 170), 56, 330);
	for (int i = 1; i < 3; i++)
		lv_obj_set_style_text_letter_space(f->l[i], -2, 0);
}

static void words_set(struct face *f)
{
	char n[40], b[64];
	int h = f->tm.tm_hour, m = f->tm.tm_min;

	in_words(n, sizeof(n), h);
	snprintf(b, sizeof(b), h == 0 ? "minuit" : h == 12 ? "midi" : h == 1 ? "%s heure" : "%s heures", n);
	set_text_if(f->l[1], b);
	in_words(n, sizeof(n), m);
	set_text_if(f->l[2], m ? n : "pile");
	colour(f->l[2], colour_or(f, 0xff9f0a));
	fmt_date(b, sizeof(b), &f->tm);
	set_text_if(f->l[3], b);
}

/* ---- Volets: two flaps ------------------------------------------------------------------------------------------ */

static void flip_line(lv_event_t *e)		/* the hinge, over the figures */
{
	const struct face *f = lv_event_get_user_data(e);
	lv_area_t a;
	struct paint p;

	lv_obj_get_coords(f->ic[0], &a);
	if (!paint_begin(&p, e))
		return;
	for (int i = 0; i < 2; i++) {
		float x = a.x1 + i * 374, y = a.y1 + 5;

		stroke_soft(&p, x + 2, y, x + 348, y, 2, 2, 0x000000, 1, 1);
		stroke_soft(&p, x + 6, y + 4, x + 344, y + 4, 0.6f, 0.6f, 0xffffff, 0.10f, 2);
		for (int k = 0; k < 2; k++)
			stroke(&p, x + (k ? 344 : 6), y - 13, x + (k ? 344 : 6), y + 13, 9, 0x3a3a3e, 1);
	}
}

static void flip_make(struct face *f)
{
	black(f, 0x000000);
	for (int i = 0; i < 2; i++) {
		lv_obj_t *o = box(f->root);

		lv_obj_set_pos(o, 38 + i * 374, 40);
		lv_obj_set_size(o, 350, 326);
		lv_obj_set_style_radius(o, 34, 0);
		lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
		lv_obj_set_style_bg_color(o, lv_color_hex(0x2c2c30), 0);
		lv_obj_set_style_bg_grad_color(o, lv_color_hex(0x17171a), 0);
		lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
		f->l[i] = text(o, ui_font(BOLD, 262), LV_OPA_COVER);
		colour(f->l[i], 0xf4f4f6);
		lv_obj_set_style_text_letter_space(f->l[i], -8, 0);
		lv_obj_align(f->l[i], LV_ALIGN_TOP_MID, 4, top_at(ui_font(BOLD, 262), 163 + 95));
		f->l[2 + i] = at(text(o, ui_font(BOLD, 19), 165), 26, 37);
	}
	f->ic[0] = art(f, f->root, 38, 198, 724, 12, flip_line);
}

static void flip_set(struct face *f)
{
	char b[64];

	unsigned h = f->tm.tm_hour % 24u;

	snprintf(b, sizeof(b), "%02u", !f->d.h12 ? h : h % 12 ? h % 12 : 12);
	set_text_if(f->l[0], b);
	snprintf(b, sizeof(b), "%02u", f->tm.tm_min % 100u);
	set_text_if(f->l[1], b);
	snprintf(b, sizeof(b), "%s", jours[f->tm.tm_wday]);
	upper(b);
	set_text_if(f->l[2], b);
	snprintf(b, sizeof(b), "%d %s", f->tm.tm_mday, mois[f->tm.tm_mon]);
	upper(b);
	set_text_if(f->l[3], b);
}

/* ---- all of them ------------------------------------------------------------------------------------------------ */

static void on_delete(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

lv_obj_t *face_create(lv_obj_t *parent, enum face_id id, lv_event_cb_t on_alarm)
{
	struct face *f = calloc(1, sizeof(*f));

	if (!f)
		return NULL;
	f->id = id;
	f->last_s = -1;
	f->root = box(parent);
	lv_obj_set_size(f->root, W, H);
	lv_obj_set_user_data(f->root, f);
	lv_obj_add_event_cb(f->root, on_delete, LV_EVENT_DELETE, f);
	switch (id) {
	case FACE_BOLD:		bold_make(f); break;
	case FACE_FLOAT:	float_make(f); break;
	case FACE_GLASS:	glass_make(f); break;
	case FACE_CALIFORNIA:	california_make(f); break;
	case FACE_SOLAR:	solar_make(f); break;
	case FACE_RINGS:	rings_make(f); break;
	case FACE_MODULAR:	modular_make(f, on_alarm); break;
	case FACE_CALENDAR:	calendar_make(f); break;
	case FACE_WORLD:	world_make(f); break;
	case FACE_WORDS:	words_make(f); break;
	case FACE_FLIP:		flip_make(f); break;
	default:		liquid_make(f);
	}
	return f->root;
}

void face_update(lv_obj_t *root, time_t now, const struct face_data *d)
{
	struct face *f = lv_obj_get_user_data(root);
	bool seconds = f->id == FACE_GLASS || f->id == FACE_CALIFORNIA || f->id == FACE_RINGS || f->id == FACE_WORLD;
	bool same = !memcmp(&f->d, d, sizeof(*d)) && f->last_s >= 0;
	struct tm tm;

	localtime_r(&now, &tm);
	if (same && (seconds ? now == f->now : tm.tm_min == f->tm.tm_min && tm.tm_hour == f->tm.tm_hour &&
					       tm.tm_mday == f->tm.tm_mday))
		return;
	if (!same) {
		if (f->last_s >= 0 && f->art && (f->d.colour != d->colour))
			lv_obj_invalidate(f->art);
		if (f->id != FACE_LIQUID)
			lv_obj_set_style_opa(f->root, d->dim ? 214 : LV_OPA_COVER, 0);
	}
	f->d = *d;
	f->tm = tm;
	f->now = now;
	switch (f->id) {
	case FACE_BOLD:		bold_set(f); break;
	case FACE_FLOAT:	float_set(f); break;
	case FACE_GLASS:	glass_set(f); break;
	case FACE_CALIFORNIA:	california_set(f); break;
	case FACE_SOLAR:	solar_set(f); break;
	case FACE_RINGS:	rings_set(f); break;
	case FACE_MODULAR:	modular_set(f); break;
	case FACE_CALENDAR:	calendar_set(f); break;
	case FACE_WORLD:	world_set(f); break;
	case FACE_WORDS:	words_set(f); break;
	case FACE_FLIP:		flip_set(f); break;
	default:		liquid_set(f);
	}
	f->last_s = tm.tm_sec;
}
