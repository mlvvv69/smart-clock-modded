/*
 * Liquid Glass, for the clock face's glass panels.
 *
 * LVGL only draws a panel's shadow; the glass itself is made here, from what's behind it:
 *   - before LVGL draws the panel (LV_EVENT_DRAW_MAIN_BEGIN), what's behind it is kept;
 *   - after (LV_EVENT_DRAW_MAIN_END, before its text and icons are drawn on top), it's put back
 *     as seen through the glass.
 *
 * The glass is clear: its flat middle shows exactly what's behind, neither blurred nor tinted.
 * What makes it glass is its rounded rim, which is worked out as a real one:
 *   - it bends the light (Snell's law through a rounded bevel, for an index of 1.5), so what's
 *     behind is magnified next to the rim, and turned over at the very edge; red a little less
 *     than blue, for a faint colour fringe;
 *   - it catches the light: a fine bright line where it faces it, a fainter one across, and the
 *     light it gathers inside the far edge. That light takes the colour of what's behind. It
 *     comes from where lens_light() says: the clock face moves it with the time, as the sun;
 *   - the parts that turn away from the light are slightly darker, which gives the thickness.
 *
 * Two things keep the white text readable:
 *   - the glass darkens where it must, like photochromic glasses: softly around a text that has
 *     something brighter than the rest behind it, and all over on a very light picture. It
 *     multiplies red, green and blue alike, so the colours stay; elsewhere it does nothing;
 *   - a panel shown over text (lens_frost: the control centre, the volume...) is frosted: the
 *     same blur all over, up to and including the rim.
 *
 * The rim's geometry (where each pixel reads from, how bright) only depends on the panel's size,
 * its corner radius and the light: it's worked out once per panel into a table, so a redraw is
 * only copies, lookups and blends.
 *
 * The display draws only what changed (partial refresh). A change that cuts through a panel's
 * rim would leave part of the rim reading from outside what's being drawn, so such a change
 * is widened to the whole panel (LV_EVENT_INVALIDATE_AREA).
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "glass.h"
#include "src/misc/lv_area_private.h"
#include "src/misc/lv_text_private.h"

#define BEVEL_MAX	28	/* the rim's width, at most (and never more than the corner radius) */
#define INDEX		1.5f	/* the glass's refractive index */
#define CELL		8	/* the frosting and the brightness map work on squares this big */
#define HALO		26	/* how far around a text the glass darkens */
#define MAX_TEXTS	12	/* in one panel */

struct rim_px {
	int16_t x;		/* from the panel's left */
	int16_t dx, dy;		/* where it reads, in 1/16 px from the pixel */
	uint8_t cover;		/* antialiasing: 255 inside, less across the edge */
	uint8_t light;		/* the light it catches */
	uint8_t shade;		/* how much darker it is */
};

struct row {			/* one row of the panel */
	uint32_t first, n;	/* its rim pixels */
	int16_t x1, x2;		/* the flat middle, between them (none: x1 > x2) */
};

struct lens {
	lv_obj_t *o;
	bool frost;
	int32_t w, h, r;	/* the table's: rebuilt when they change */
	int light;		/* the light's, too */
	int32_t reach;		/* how far in the rim's pixels read */
	bool lit;		/* drawn with a finger on it */
	uint8_t glow;		/* what's left of that light, once the finger's gone */
	int bright;		/* how bright it is behind, 0-255 (-1: not known yet) */
	uint8_t *map;		/* and in each CELL x CELL square, with its neighbours */
	int32_t map_w, map_h;
	lv_area_t map_of;	/* the part of the panel it's of, from the panel's top left, */
	lv_point_t map_at;	/* when the panel was there */
	int map_serial;		/* which measure it is */
	uint16_t *dim;		/* how much light gets through near the texts, by pixel; kept while the */
	uint8_t *dim_rows;	/* map and the texts are the same (behind them, a picture may move); */
	int dim_serial, dim_n;	/* and in which rows there's any */
	int32_t dim_w, dim_h;
	lv_area_t dim_texts[MAX_TEXTS];
	struct rim_px *px;
	struct row *rows;
};

#define GLOW	40		/* a touch's light, out of 256 */

static struct lens *lenses;
static int n_lenses, cap_lenses;
static bool enabled = true;
static bool moving;		/* the picture behind is an animation */
static double spent_ms;

static float light_x = -0.55f, light_y = -0.83f, light_power = 1;
static int light_serial;

/* what's behind the panel being drawn */
static uint32_t *back;
static size_t back_cap;
static lv_area_t back_area;
static struct lens *back_lens;

static struct lens *find(lv_obj_t *o)
{
	for (int i = 0; i < n_lenses; i++)
		if (lenses[i].o == o)
			return &lenses[i];
	return NULL;
}

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* ---- the rim ------------------------------------------------------------------------------ */

/* How far in a pixel reads, t pixels from the edge of a rim b wide. The rim's profile is a
 * quarter of a squircle (flat on the inside, so there's no seam where the middle starts); the
 * ray comes straight down, bends towards the normal and crosses the glass's thickness. */
static float bend(float t, float b)
{
	float s = LV_CLAMP(0.004f, t / b, 1), q = 1 - s;
	float in = 1 - q * q * q * q;
	float height = powf(in, 0.25f);
	float slope = q * q * q * powf(in, -0.75f) * 0.8f;
	float a = atanf(slope);

	return tanf(a - asinf(sinf(a) / INDEX)) * b * (0.8f * height + 0.6f);
}

static uint8_t to8(float v)
{
	return v <= 0 ? 0 : v >= 1 ? 255 : (uint8_t)lroundf(v * 255);
}

/* what depends only on the depth from the edge, every 1/8 px: the light moves every quarter of an
 * hour, so the tables are made again then, and this keeps that quick */
#define DEPTHS		(BEVEL_MAX * 8 + 1)

struct depth {
	float bend, line, soft, caustic, shade;
};

static const struct depth *depths(int32_t b)
{
	static struct depth d[DEPTHS];
	static int32_t made;

	if (made != b) {
		for (int i = 0; i <= b * 8; i++) {
			float t = i / 8.0f;
			float e = (t - 0.9f) / 0.8f, c = (t - 0.40f * b) / (0.17f * b);

			d[i].bend = bend(t, b);
			d[i].line = expf(-e * e);		/* the fine line along the edge */
			d[i].soft = expf(-t / (0.22f * b));	/* the bevel's slope, lit softly */
			d[i].caustic = expf(-c * c);	/* the light gathered inside the far edge */
			d[i].shade = expf(-t / (0.16f * b));
		}
		made = b;
	}
	return d;
}

/* the table for a w x h panel with corner radius r */
static void build(struct lens *L, int32_t w, int32_t h, int32_t r)
{
	int32_t b = LV_CLAMP(6, r, BEVEL_MAX);
	uint32_t n = 0, cap = 0;
	struct rim_px *px = NULL;
	const struct depth *at = depths(b);

	free(L->px);
	free(L->rows);
	L->px = NULL;
	L->rows = NULL;
	L->w = w;
	L->h = h;
	L->r = r;
	L->light = light_serial;
	L->reach = b * 2;
	if (w < 4 || h < 4 || !(L->rows = calloc(h, sizeof(*L->rows))))
		return;
	float cx = w / 2.0f, cy = h / 2.0f, hx = cx - r, hy = cy - r;
	for (int y = 0; y < h; y++) {
		float py = y + 0.5f - cy, qy = fabsf(py) - hy;
		struct row *row = &L->rows[y];

		row->first = n;
		row->x1 = w;
		row->x2 = -1;
		for (int x = 0; x < w; x++) {
			float pxx = x + 0.5f - cx, qx = fabsf(pxx) - hx, d, nx, ny;

			/* signed distance to the rounded edge (negative inside) and its normal */
			if (qx > 0 && qy > 0) {
				float l = sqrtf(qx * qx + qy * qy);

				d = l - r;
				nx = qx / l;
				ny = qy / l;
			} else if (qx > qy) {
				d = qx - r; nx = 1; ny = 0;
			} else {
				d = qy - r; nx = 0; ny = 1;
			}
			if (d >= 0.5f)
				continue;
			if (-d >= b) {
				row->x1 = LV_MIN(row->x1, x);
				row->x2 = x;
				continue;
			}
			if (pxx < 0)
				nx = -nx;
			if (py < 0)
				ny = -ny;
			if (n == cap) {
				cap = cap ? cap * 2 : 4096;
				struct rim_px *np = realloc(px, cap * sizeof(*px));

				if (!np) {
					free(px);
					free(L->rows);
					L->rows = NULL;
					return;
				}
				px = np;
			}
			float t = d < 0 ? -d : 0;		/* depth from the edge */
			const struct depth *in = &at[LV_MIN((int)(t * 8 + 0.5f), b * 8)];
			float m = LV_MIN(in->bend, LV_MIN(w, h) / 2.0f - t) * 16;
			float dot = nx * light_x + ny * light_y;
			float facing = dot > 0 ? dot : 0, away = dot < 0 ? -dot : 0;
			float light = in->line * (0.22f + 0.70f * facing * sqrtf(facing) +
						  0.38f * away * away) +
				      in->soft * (0.20f * facing + 0.10f * away) +
				      in->caustic * 0.11f * away * sqrtf(away);
			struct rim_px *p = &px[n++];

			p->x = x;
			p->dx = (int16_t)lroundf(-nx * m);
			p->dy = (int16_t)lroundf(-ny * m);
			p->cover = to8(0.5f - d);
			p->light = to8(light * light_power);
			p->shade = to8(0.20f * in->shade * (1 - 0.8f * fabsf(dot)));
		}
		row->n = n - row->first;
	}
	L->px = px;
}

/* not for solid buttons */
static bool skip(lv_obj_t *o)
{
	return !enabled || lv_obj_get_style_bg_main_opa(o, LV_PART_MAIN) > 200;
}

/* the picture being drawn on, once what's drawn so far is in it; not a layer of its own (an
 * ARGB one, for a fade): there's nothing behind the panel there */
bool lens_layer(lv_layer_t *layer)
{
	lv_draw_buf_t *db = layer ? layer->draw_buf : NULL;

	if (!db || db->header.cf != LV_COLOR_FORMAT_XRGB8888)
		return false;
	while (layer->draw_task_head) {
		lv_draw_dispatch_wait_for_request();
		lv_draw_dispatch();
	}
	return true;
}

static struct lens *ready(lv_obj_t *o)
{
	struct lens *L = find(o);
	lv_area_t a;
	int32_t w, h, r;

	if (!L)
		return NULL;
	lv_obj_get_coords(o, &a);
	w = lv_area_get_width(&a);
	h = lv_area_get_height(&a);
	r = lv_obj_get_style_radius(o, LV_PART_MAIN);
	if (r > LV_MIN(w, h) / 2)
		r = LV_MIN(w, h) / 2;
	if (r < 0)
		r = 0;
	if (w != L->w || h != L->h || r != L->r || L->light != light_serial)
		build(L, w, h, r);
	return L->px ? L : NULL;
}

/* ---- what's behind ------------------------------------------------------------------------ */

static inline int luma(uint32_t c)
{
	return (((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8;
}

/* Blur `back` (w x h): averaged over CELL x CELL squares, two box blurs, and back up, linearly.
 * All integers, and only the last step is per pixel. */
static void frost(int32_t w, int32_t h)
{
	static uint16_t *small, *tmp;
	static size_t cap;
	const int R = 2;			/* the box blurs' radius, in small pixels */
	int32_t sw = (w + CELL - 1) / CELL, sh = (h + CELL - 1) / CELL;
	size_t n = (size_t)sw * sh * 3;

	if (n > cap) {
		free(small);
		free(tmp);
		small = malloc(n * sizeof(*small));
		tmp = malloc(n * sizeof(*tmp));
		cap = small && tmp ? n : 0;
		if (!cap)
			return;
	}
	for (int32_t sy = 0; sy < sh; sy++) {
		int32_t y1 = sy * CELL, y2 = LV_MIN(y1 + CELL, h);

		for (int32_t sx = 0; sx < sw; sx++) {
			int32_t x1 = sx * CELL, x2 = LV_MIN(x1 + CELL, w);
			uint32_t r = 0, g = 0, b = 0, c = (x2 - x1) * (y2 - y1);
			uint16_t *s = &small[(sy * sw + sx) * 3];

			for (int32_t y = y1; y < y2; y++) {
				const uint32_t *p = back + (size_t)y * w;

				for (int32_t x = x1; x < x2; x++) {
					r += (p[x] >> 16) & 255;
					g += (p[x] >> 8) & 255;
					b += p[x] & 255;
				}
			}
			s[0] = r * 256 / c;		/* 8.8, so that slow gradients stay smooth */
			s[1] = g * 256 / c;
			s[2] = b * 256 / c;
		}
	}
	for (int pass = 0; pass < 2; pass++) {
		for (int32_t y = 0; y < sh; y++)
			for (int32_t x = 0; x < sw; x++)
				for (int k = 0; k < 3; k++) {
					uint32_t v = 0;

					for (int i = -R; i <= R; i++)
						v += small[(y * sw + LV_CLAMP(0, x + i, sw - 1)) * 3 + k];
					tmp[(y * sw + x) * 3 + k] = v / (2 * R + 1);
				}
		for (int32_t y = 0; y < sh; y++)
			for (int32_t x = 0; x < sw; x++)
				for (int k = 0; k < 3; k++) {
					uint32_t v = 0;

					for (int i = -R; i <= R; i++)
						v += tmp[(LV_CLAMP(0, y + i, sh - 1) * sw + x) * 3 + k];
					small[(y * sw + x) * 3 + k] = v / (2 * R + 1);
				}
	}
	for (int32_t y = 0; y < h; y++) {
		/* between the middles of the small pixels, in 1/(2 CELL) */
		int32_t fy = LV_MAX(2 * y + 1 - CELL, 0), y1 = fy / (2 * CELL);
		int32_t y2 = LV_MIN(y1 + 1, sh - 1);
		const uint16_t *s1 = &small[(size_t)y1 * sw * 3], *s2 = &small[(size_t)y2 * sw * 3];
		uint32_t *d = back + (size_t)y * w;

		fy %= 2 * CELL;
		for (int32_t x = 0; x < w; ) {
			int32_t fx = LV_MAX(2 * x + 1 - CELL, 0), x1 = fx / (2 * CELL);
			int32_t x2 = LV_MIN(x1 + 1, sw - 1), v[3], step[3];

			fx %= 2 * CELL;
			for (int k = 0; k < 3; k++) {
				int32_t a = s1[x1 * 3 + k] * (2 * CELL - fy) + s2[x1 * 3 + k] * fy;
				int32_t b = s1[x2 * 3 + k] * (2 * CELL - fy) + s2[x2 * 3 + k] * fy;

				step[k] = (b - a) / CELL;
				v[k] = a + (b - a) / (2 * CELL) * fx;
			}
			do {	/* up to the next small pixel's middle */
				d[x] = 0xff000000u | (uint32_t)(v[0] >> 12) << 16 |
				       (uint32_t)(v[1] >> 12) << 8 | (uint32_t)(v[2] >> 12);
				v[0] += step[0];
				v[1] += step[1];
				v[2] += step[2];
				x++;
			} while (x < w && 2 * x + 1 >= CELL && (2 * x + 1 - CELL) / (2 * CELL) == x1);
		}
	}
}

/* How bright it is behind the panel: on average, and around each square (the brightest of it and
 * its neighbours, smoothed). From all of it that shows (it may be half off the screen, sliding):
 * redrawing a smaller part uses the same, so that it matches the rest. */
static void measure(struct lens *L, const lv_area_t *panel, const lv_area_t *part)
{
	int32_t w = lv_area_get_width(part), h = lv_area_get_height(part);
	int32_t mw = (w + CELL - 1) / CELL, mh = (h + CELL - 1) / CELL;
	lv_area_t of = *part;
	uint32_t sum = 0, n = 0;
	uint8_t *m, *t;

	lv_area_move(&of, -panel->x1, -panel->y1);
	if (L->map && L->map_at.x == panel->x1 && L->map_at.y == panel->y1 &&
	    !lv_area_is_in(&L->map_of, &of, 0))
		return;
	m = malloc((size_t)mw * mh * 2);
	if (!m)
		return;
	t = m + (size_t)mw * mh;
	for (int32_t my = 0; my < mh; my++)
		for (int32_t mx = 0; mx < mw; mx++) {
			int top = 0;

			for (int32_t y = my * CELL + 1; y < LV_MIN(my * CELL + CELL, h); y += 2)
				for (int32_t x = mx * CELL + 1; x < LV_MIN(mx * CELL + CELL, w); x += 2, n++) {
					int v = luma(back[(size_t)y * w + x]);

					sum += v;
					top = LV_MAX(top, v);
				}
			t[my * mw + mx] = top;
		}
	for (int pass = 0; pass < 3; pass++) {		/* the brightest around; then the average, twice */
		for (int32_t my = 0; my < mh; my++)
			for (int32_t mx = 0; mx < mw; mx++) {
				int top = 0, all = 0;

				for (int32_t j = -1; j <= 1; j++)
					for (int32_t i = -1; i <= 1; i++) {
						int v = t[LV_CLAMP(0, my + j, mh - 1) * mw +
							  LV_CLAMP(0, mx + i, mw - 1)];

						top = LV_MAX(top, v);
						all += v;
					}
				m[my * mw + mx] = pass ? all / 9 : top;
			}
		memcpy(t, m, (size_t)mw * mh);
	}
	free(L->map);
	L->map = m;
	L->map_w = mw;
	L->map_h = mh;
	L->map_of = of;
	L->map_at.x = panel->x1;
	L->map_at.y = panel->y1;
	L->map_serial++;
	L->bright = n ? sum / n : 0;
}

/* before: keep what's behind the panel */
static void begin_cb(lv_event_t *e)
{
	lv_obj_t *o = lv_event_get_current_target_obj(e);
	lv_layer_t *layer = lv_event_get_layer(e);
	struct lens *L;
	lv_area_t a, whole;
	double t0;

	back_lens = NULL;
	if (skip(o) || !(L = ready(o)))
		return;
	t0 = now_ms();
	if (!lens_layer(layer))
		return;
	lv_obj_get_coords(o, &whole);
	if (!lv_area_intersect(&a, &whole, &layer->_clip_area))
		return;
	int32_t w = lv_area_get_width(&a), h = lv_area_get_height(&a);
	size_t need = (size_t)w * h;
	if (need > back_cap) {
		free(back);
		back = malloc(need * 4);
		back_cap = back ? need : 0;
		if (!back)
			return;
	}
	lv_draw_buf_t *db = layer->draw_buf;
	uint32_t stride = db->header.stride / 4;
	const uint32_t *src = (uint32_t *)db->data + (size_t)(a.y1 - layer->buf_area.y1) * stride +
			      (a.x1 - layer->buf_area.x1);
	for (int32_t y = 0; y < h; y++)
		memcpy(back + (size_t)y * w, src + (size_t)y * stride, (size_t)w * 4);
	measure(L, &whole, &a);
	if (L->frost)
		frost(w, h);
	back_area = a;
	back_lens = L;
	spent_ms += now_ms() - t0;
}

/* a bilinear sample at (x16, y16), in 1/16 px, clamped to what was kept */
static inline uint32_t sample(int32_t x16, int32_t y16, int32_t bw, int32_t bh)
{
	if (x16 < 0) x16 = 0;
	if (y16 < 0) y16 = 0;
	if (x16 > (bw - 1) * 16) x16 = (bw - 1) * 16;
	if (y16 > (bh - 1) * 16) y16 = (bh - 1) * 16;
	int32_t x = x16 >> 4, y = y16 >> 4, fx = x16 & 15, fy = y16 & 15;
	int32_t x1 = x + 1 < bw ? x + 1 : x, y1 = y + 1 < bh ? y + 1 : y;
	uint32_t a = back[y * bw + x], b = back[y * bw + x1];
	uint32_t c = back[y1 * bw + x], d = back[y1 * bw + x1];
	uint32_t wa = (16 - fx) * (16 - fy), wb = fx * (16 - fy), wc = (16 - fx) * fy, wd = fx * fy;
	uint32_t rb = (((a & 0xff00ff) * wa + (b & 0xff00ff) * wb + (c & 0xff00ff) * wc +
			(d & 0xff00ff) * wd) >> 8) & 0xff00ff;
	uint32_t g = (((a & 0xff00) * wa + (b & 0xff00) * wb + (c & 0xff00) * wc +
		       (d & 0xff00) * wd) >> 8) & 0xff00;
	return rb | g;
}

static inline uint32_t nearest(int32_t x16, int32_t y16, int32_t bw, int32_t bh)
{
	return back[(size_t)LV_CLAMP(0, (y16 + 8) >> 4, bh - 1) * bw + LV_CLAMP(0, (x16 + 8) >> 4, bw - 1)];
}

/* ---- the glass ---------------------------------------------------------------------------- */

/* Photochromic: by how much (in 1/256) to multiply something that bright: not at all up to a
 * level; above, only that part of the rest gets through. */
static void tone(uint16_t *t, float level, float through)
{
	for (int y = 0; y < 256; y++)
		t[y] = y <= level ? 256 : (uint16_t)((level + (y - level) * through) * 256 / y);
}

/* A text's size: asked for again at every redraw, and mostly the same ones, so kept by what it
 * depends on. */
static lv_point_t text_size(const char *t, const lv_font_t *font, lv_text_attributes_t *at)
{
	static struct {
		uint64_t key;
		lv_point_t size;
	} kept[256];
	uint64_t key = 0xcbf29ce484222325u;

#define KEY(v)	(key = (key ^ (uint64_t)(v)) * 0x100000001b3u)
	KEY((uintptr_t)font);
	KEY((uint32_t)at->letter_space);
	KEY((uint32_t)at->line_space);
	KEY((uint32_t)at->max_width);
	for (const char *c = t; *c; c++)
		KEY((uint8_t)*c);
#undef KEY
	key |= 1;
	unsigned i = (key >> 40) & 255;

	if (kept[i].key != key) {
		lv_text_get_size_attributes(&kept[i].size, t, font, at);
		kept[i].key = key;
	}
	return kept[i].size;
}

/* where the panel's texts are, on the screen (the texts themselves, not their boxes) */
static int find_texts(lv_obj_t *o, const lv_area_t *within, lv_area_t *out, int n)
{
	uint32_t count = lv_obj_get_child_count(o);

	for (uint32_t i = 0; i < count && n < MAX_TEXTS; i++) {
		lv_obj_t *c = lv_obj_get_child(o, i);
		lv_area_t a;

		if (lv_obj_is_hidden(c) || find(c))	/* a glass button sees to its own */
			continue;
		lv_obj_get_coords(c, &a);
		if (!lv_area_intersect(&a, &a, within))
			continue;
		if (lv_obj_has_class(c, &lv_label_class)) {	/* a wheel's too */
			const char *t = lv_label_get_text(c);
			lv_text_attributes_t at = { 0 };
			lv_text_align_t al = lv_obj_get_style_text_align(c, LV_PART_MAIN);
			lv_point_t size;
			int32_t w = lv_area_get_width(&a), h = lv_area_get_height(&a);

			if (!t || !*t)
				continue;
			at.letter_space = lv_obj_get_style_text_letter_space(c, LV_PART_MAIN);
			at.line_space = lv_obj_get_style_text_line_space(c, LV_PART_MAIN);
			at.max_width = w;
			size = text_size(t, lv_obj_get_style_text_font(c, LV_PART_MAIN), &at);
			size.x = LV_MIN(size.x, w);
			size.y = LV_MIN(size.y, h);
			if (al == LV_TEXT_ALIGN_CENTER)
				a.x1 += (w - size.x) / 2;
			else if (al == LV_TEXT_ALIGN_RIGHT)
				a.x1 += w - size.x;
			a.x2 = a.x1 + size.x - 1;
			/* the line's height leaves room above and below the letters */
			a.y2 = a.y1 + size.y - 1 - size.y / 8;
			a.y1 += size.y / 6;
			out[n++] = a;
		} else if (lv_obj_check_type(c, &lv_image_class)) {
			out[n++] = a;
		} else {
			n = find_texts(c, &a, out, n);
		}
	}
	return n;
}

/* the brightest square around a text */
static int brightest(const struct lens *L, const lv_area_t *a, const lv_area_t *t)
{
	int32_t x0 = a->x1 + L->map_of.x1, y0 = a->y1 + L->map_of.y1;
	int32_t x1 = LV_CLAMP(0, (t->x1 - HALO - x0) / CELL, L->map_w - 1);
	int32_t x2 = LV_CLAMP(0, (t->x2 + HALO - x0) / CELL + 1, L->map_w - 1);
	int32_t y1 = LV_CLAMP(0, (t->y1 - HALO - y0) / CELL, L->map_h - 1);
	int32_t y2 = LV_CLAMP(0, (t->y2 + HALO - y0) / CELL + 1, L->map_h - 1);
	int top = 0;

	for (int32_t y = y1; y <= y2; y++)
		for (int32_t x = x1; x <= x2; x++)
			top = LV_MAX(top, L->map[y * L->map_w + x]);
	return top;
}

/* How much light gets through along a row of the screen, x1 to x2 (in 1/256): less near a text,
 * where something bright is behind. False: all of it. */
static bool shade_row(const struct lens *L, const lv_area_t *a, const lv_area_t *texts, int n,
		      const uint16_t *dim, int32_t y, int32_t x1, int32_t x2, uint16_t *out)
{
	bool any = false;

	for (int i = 0; i < n; i++) {
		const lv_area_t *t = &texts[i];
		int32_t dy = y < t->y1 ? t->y1 - y : y > t->y2 ? y - t->y2 : 0;
		int32_t from = LV_MAX(t->x1 - HALO + 1, x1), to = LV_MIN(t->x2 + HALO - 1, x2);

		if (dy >= HALO || from > to)
			continue;
		if (!any) {
			for (int32_t x = x1; x <= x2; x++)
				out[x - x1] = 0;
			any = true;
		}
		for (int32_t x = from; x <= to; x++) {		/* first, how near: 0-256 */
			int32_t dx = x < t->x1 ? t->x1 - x : x > t->x2 ? x - t->x2 : 0;
			int32_t d = dx * dx + dy * dy;

			if (d < HALO * HALO) {
				int32_t k = 256 - d * 256 / (HALO * HALO);

				k = k * k >> 8;
				if (k > out[x - x1])
					out[x - x1] = k;
			}
		}
	}
	if (!any)
		return false;
	/* then how bright around there, between the squares' middles */
	int32_t fy = LV_MAX(2 * (y - a->y1 - L->map_of.y1) + 1 - CELL, 0), m1 = LV_MIN(fy / (2 * CELL), L->map_h - 1);
	int32_t m2 = LV_MIN(m1 + 1, L->map_h - 1);
	const uint8_t *r1 = &L->map[m1 * L->map_w], *r2 = &L->map[m2 * L->map_w];

	fy %= 2 * CELL;
	for (int32_t x = x1; x <= x2; x++) {
		uint32_t k = out[x - x1];

		if (!k) {
			out[x - x1] = 256;
			continue;
		}
		int32_t fx = LV_MAX(2 * (x - a->x1 - L->map_of.x1) + 1 - CELL, 0);
		int32_t c1 = LV_MIN(fx / (2 * CELL), L->map_w - 1), c2 = LV_MIN(c1 + 1, L->map_w - 1);

		fx %= 2 * CELL;
		int32_t v = ((r1[c1] * (2 * CELL - fx) + r1[c2] * fx) * (2 * CELL - fy) +
			     (r2[c1] * (2 * CELL - fx) + r2[c2] * fx) * fy) / (4 * CELL * CELL);

		out[x - x1] = 256 - (k * (256 - dim[v]) >> 8);
	}
	return true;
}

/* the same for the whole panel, kept; false: not to be had */
static bool keep_shade(struct lens *L, const lv_area_t *a, const lv_area_t *texts, int n, const uint16_t *near,
		       bool make)
{
	int32_t w = lv_area_get_width(a), h = lv_area_get_height(a);

	if (L->dim && L->dim_serial == L->map_serial && L->dim_w == w && L->dim_h == h && L->dim_n == n &&
	    !memcmp(L->dim_texts, texts, n * sizeof(*texts)))
		return true;
	if (!make)
		return false;
	free(L->dim);
	L->dim = malloc((size_t)w * h * 2 + h);
	if (!L->dim)
		return false;
	L->dim_rows = (uint8_t *)(L->dim + (size_t)w * h);
	for (int32_t y = 0; y < h; y++)
		L->dim_rows[y] = shade_row(L, a, texts, n, near, a->y1 + y, a->x1, a->x2, L->dim + (size_t)y * w);
	L->dim_serial = L->map_serial;
	L->dim_n = n;
	L->dim_w = w;
	L->dim_h = h;
	memcpy(L->dim_texts, texts, n * sizeof(*texts));
	return true;
}

static inline uint32_t scale(uint32_t c, uint32_t m)
{
	return (((c & 0xff00ff) * m >> 8) & 0xff00ff) | (((c & 0xff00) * m >> 8) & 0xff00);
}

static inline uint32_t mix(uint32_t a, uint32_t b, uint32_t k)	/* k of b, in 1/256 */
{
	return ((((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8) & 0xff00ff) |
	       ((((a & 0xff00) * (256 - k) + (b & 0xff00) * k) >> 8) & 0xff00);
}

/* rows of them: loops the compiler turns into vectors */
__attribute__((optimize("O3"))) static void scale_row(uint32_t *restrict d, const uint32_t *restrict s, int32_t n,
						      uint32_t m)
{
	for (int32_t i = 0; i < n; i++)
		d[i] = 0xff000000u | scale(s[i], m);
}

__attribute__((optimize("O3"))) static void scale_row_by(uint32_t *restrict d, const uint16_t *restrict m, int32_t n)
{
	for (int32_t i = 0; i < n; i++)
		d[i] = 0xff000000u | scale(d[i], m[i]);
}

/* the light the rim catches over a colour: half white, half that colour at its brightest */
static inline uint32_t glint(uint32_t c)
{
	int32_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
	int32_t top = LV_MAX(LV_MAX(r, g), b);
	static uint16_t inv[256];

	if (!inv[1])
		for (int i = 0; i < 256; i++)
			inv[i] = 127 * 256 / LV_MAX(i, 24);
	r = 128 + (r * inv[top] >> 8) + (top < 24 ? 127 - 127 * top / 24 : 0);
	g = 128 + (g * inv[top] >> 8) + (top < 24 ? 127 - 127 * top / 24 : 0);
	b = 128 + (b * inv[top] >> 8) + (top < 24 ? 127 - 127 * top / 24 : 0);
	return (uint32_t)LV_MIN(r, 255) << 16 | (uint32_t)LV_MIN(g, 255) << 8 | (uint32_t)LV_MIN(b, 255);
}

/* after LVGL's shadow: the glass */
static void end_cb(lv_event_t *e)
{
	lv_obj_t *o = lv_event_get_current_target_obj(e);
	lv_layer_t *layer = lv_event_get_layer(e);
	struct lens *L = back_lens;
	uint16_t near[256], *row_dim;
	lv_area_t a, clip, texts[MAX_TEXTS];
	uint32_t through;
	int n_texts;
	double t0;

	back_lens = NULL;
	if (!L || L->o != o)
		return;
	t0 = now_ms();
	if (!lens_layer(layer) || !lv_area_intersect(&clip, &layer->_clip_area, &back_area))
		return;
	if (!L->map || !(row_dim = malloc(lv_area_get_width(&clip) * sizeof(*row_dim))))
		return;
	lv_obj_get_coords(o, &a);
	lv_draw_buf_t *db = layer->draw_buf;
	uint32_t stride = db->header.stride / 4, *fb = (uint32_t *)db->data;
	int32_t bw = lv_area_get_width(&back_area), bh = lv_area_get_height(&back_area);
	uint32_t opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);
	bool pressed = lv_obj_has_state(o, LV_STATE_PRESSED) &&
		       lv_obj_get_style_bg_main_opa(o, LV_PART_MAIN) > 0;
	uint32_t lift = pressed ? GLOW : L->glow;	/* a touch lights the glass up */

	L->lit = pressed;
	opa += opa >> 7;			/* 0-256 */
	/* all over, for a light picture only: that starts at an average of 130 */
	through = 256 - 100 * LV_CLAMP(0, L->bright - 130, 90) / 90;
	/* around the texts: whatever is brighter than the rest */
	int level = LV_CLAMP(80, L->bright + 40, 255);
	tone(near, level, 0.4f);
	n_texts = find_texts(o, &a, texts, 0);
	for (int i = 0; i < n_texts; )
		if (brightest(L, &a, &texts[i]) <= level)
			texts[i] = texts[--n_texts];	/* nothing to darken there */
		else
			i++;
	bool kept = n_texts && keep_shade(L, &a, texts, n_texts, near, lv_area_is_in(&a, &clip, 0));
	for (int32_t y = clip.y1; y <= clip.y2; y++) {
		const struct row *row = &L->rows[y - a.y1];
		const uint16_t *dimmed = row_dim;
		uint32_t *dst = fb + (size_t)(y - layer->buf_area.y1) * stride - layer->buf_area.x1;
		const uint32_t *src = back + (size_t)(y - back_area.y1) * bw - back_area.x1;
		int32_t x1 = LV_MAX(a.x1 + row->x1, clip.x1), x2 = LV_MIN(a.x1 + row->x2, clip.x2);
		bool shaded;

		if (kept) {
			shaded = L->dim_rows[y - a.y1];
			dimmed = L->dim + (size_t)(y - a.y1) * lv_area_get_width(&a) + (clip.x1 - a.x1);
		} else {
			shaded = shade_row(L, &a, texts, n_texts, near, y, clip.x1, clip.x2, row_dim);
		}
		/* the flat middle: what's behind, as it is, or darker */
		if (!lift && opa == 256 && x1 <= x2) {
			if (through < 256)
				scale_row(dst + x1, src + x1, x2 - x1 + 1, through);
			else
				memcpy(dst + x1, src + x1, (size_t)(x2 - x1 + 1) * 4);
			if (shaded)
				scale_row_by(dst + x1, dimmed + (x1 - clip.x1), x2 - x1 + 1);
			x1 = x2 + 1;
		}
		for (int32_t x = x1; x <= x2; x++) {
			uint32_t c = src[x];

			if (through < 256)
				c = scale(c, through);
			if (shaded)
				c = scale(c, dimmed[x - clip.x1]);
			if (lift)
				c = mix(c, 0xffffff, lift);
			dst[x] = 0xff000000u | (opa < 256 ? mix(dst[x], c, opa) : c);
		}
		/* the rim */
		int32_t by16 = (y - back_area.y1) * 16;
		for (const struct rim_px *p = &L->px[row->first], *end = p + row->n; p < end; p++) {
			int32_t x = a.x1 + p->x, bx16 = (x - back_area.x1) * 16;

			if (x < clip.x1 || x > clip.x2)
				continue;
			uint32_t c = sample(bx16 + p->dx, by16 + p->dy, bw, bh);
			if (p->dx > 31 || p->dx < -31 || p->dy > 31 || p->dy < -31) {
				/* bent enough for the colours to part */
				int32_t rx = p->dx - (p->dx >> 3), ry = p->dy - (p->dy >> 3);
				int32_t vx = p->dx + (p->dx >> 3), vy = p->dy + (p->dy >> 3);

				if (moving)	/* the nearest pixel will do */
					c = (nearest(bx16 + rx, by16 + ry, bw, bh) & 0xff0000) | (c & 0xff00) |
					    (nearest(bx16 + vx, by16 + vy, bw, bh) & 0xff);
				else
					c = (sample(bx16 + rx, by16 + ry, bw, bh) & 0xff0000) | (c & 0xff00) |
					    (sample(bx16 + vx, by16 + vy, bw, bh) & 0xff);
			}
			uint32_t light = glint(c), k = p->light + lift;

			c = scale(c, through * (256 - p->shade) >> 8);
			if (shaded)
				c = scale(c, dimmed[x - clip.x1]);
			c = mix(c, light, LV_MIN(k, 256));
			dst[x] = 0xff000000u | mix(dst[x], c, (p->cover + (p->cover >> 7)) * opa >> 8);
		}
	}
	free(row_dim);
	spent_ms += now_ms() - t0;
}

/* the finger's gone: the light goes out, softly */
static void glow_cb(void *var, int32_t v)
{
	struct lens *L = find(var);

	if (!L)
		return;
	L->glow = v;
	lv_obj_invalidate(var);
}

static void released_cb(lv_event_t *e)
{
	lv_obj_t *o = lv_event_get_current_target_obj(e);
	struct lens *L = find(o);
	lv_anim_t a;

	if (!L || !L->lit || skip(o))
		return;
	lv_anim_init(&a);
	lv_anim_set_var(&a, o);
	lv_anim_set_exec_cb(&a, glow_cb);
	lv_anim_set_values(&a, GLOW, 0);
	lv_anim_set_duration(&a, 260);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);
}

static void delete_cb(lv_event_t *e)
{
	struct lens *L = find(lv_event_get_current_target_obj(e));

	if (!L)
		return;
	if (back_lens == L)
		back_lens = NULL;
	free(L->px);
	free(L->rows);
	free(L->map);
	free(L->dim);
	*L = lenses[--n_lenses];
	if (back_lens == &lenses[n_lenses])
		back_lens = L;
}

/* A change that cuts through a panel's rim: the whole panel */
static void invalidate_cb(lv_event_t *e)
{
	lv_area_t *area = lv_event_get_param(e);

	if (!enabled || !area)
		return;
	/* LVGL also sends this event to ask how many lines it may draw at once, with a made-up area
	 * one pixel wide (get_max_row): widened, it would cut the drawing, and the glass, in bands */
	if (area->x1 == 0 && area->x2 == 0 && area->y1 == 0)
		return;
	/* a text that changes in a panel: the darker glass around it, too */
	lv_area_t asked = *area;
	for (int i = 0; i < n_lenses; i++) {
		lv_area_t a, halo = asked;

		lv_obj_get_coords(lenses[i].o, &a);
		if (!lv_area_intersect(&halo, &asked, &a) || lv_area_is_in(&a, &asked, 0) ||
		    skip(lenses[i].o) || !lv_obj_is_visible(lenses[i].o))
			continue;
		lv_area_increase(&halo, HALO, HALO);
		lv_area_intersect(&halo, &halo, &a);
		lv_area_join(area, area, &halo);
	}
	for (int pass = 0; pass < 3; pass++) {
		bool grown = false;

		for (int i = 0; i < n_lenses; i++) {
			struct lens *L = &lenses[i];
			lv_area_t a, core, tmp;

			lv_obj_get_coords(L->o, &a);
			if (!lv_area_intersect(&tmp, area, &a) || lv_area_is_in(&a, area, 0))
				continue;
			core = a;
			lv_area_increase(&core, -L->reach, -L->reach);
			if (!L->frost && lv_area_get_width(&core) > 0 && lv_area_get_height(&core) > 0 &&
			    lv_area_is_in(area, &core, 0))
				continue;	/* inside, away from the rim */
			if (skip(L->o) || !lv_obj_is_visible(L->o))
				continue;
			lv_area_join(area, area, &a);
			grown = true;
		}
		if (!grown)
			break;
	}
	/* within the screen, as LVGL gave it */
	lv_display_t *d = lv_event_get_current_target(e);
	lv_area_t scr = { 0, 0, lv_display_get_horizontal_resolution(d) - 1,
			  lv_display_get_vertical_resolution(d) - 1 };
	lv_area_intersect(area, area, &scr);
}

void lens_init(lv_display_t *disp)
{
	lv_display_add_event_cb(disp, invalidate_cb, LV_EVENT_INVALIDATE_AREA, NULL);
}

void lens_attach(lv_obj_t *o)
{
	if (find(o))
		return;
	if (n_lenses == cap_lenses) {
		int cap = cap_lenses ? cap_lenses * 2 : 64;
		struct lens *nl = realloc(lenses, cap * sizeof(*nl));

		if (!nl)
			return;
		lenses = nl;
		cap_lenses = cap;
	}
	memset(&lenses[n_lenses], 0, sizeof(lenses[0]));
	lenses[n_lenses].bright = -1;
	lenses[n_lenses++].o = o;
	lv_obj_add_event_cb(o, begin_cb, LV_EVENT_DRAW_MAIN_BEGIN, NULL);
	lv_obj_add_event_cb(o, end_cb, LV_EVENT_DRAW_MAIN_END, NULL);
	lv_obj_add_event_cb(o, released_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(o, released_cb, LV_EVENT_PRESS_LOST, NULL);
	lv_obj_add_event_cb(o, delete_cb, LV_EVENT_DELETE, NULL);
}

void lens_frost(lv_obj_t *o)
{
	struct lens *L = find(o);

	if (L)
		L->frost = true;
}

bool lens_light(float angle, float power)
{
	float x = sinf(angle), y = -cosf(angle);

	if (fabsf(x - light_x) < 0.01f && fabsf(y - light_y) < 0.01f &&
	    fabsf(power - light_power) < 0.01f)
		return false;
	light_x = x;
	light_y = y;
	light_power = power;
	light_serial++;
	return true;
}

void lens_enable(bool on)
{
	enabled = on;
}

/* over an animation: a little less finely, for more pictures a second */
void lens_moving(bool on)
{
	moving = on;
}

/* the picture behind has changed: how bright it is has to be measured again */
void lens_forget(void)
{
	for (int i = 0; i < n_lenses; i++) {
		free(lenses[i].map);
		lenses[i].map = NULL;
	}
}

double lens_ms(void)
{
	return spent_ms;
}
