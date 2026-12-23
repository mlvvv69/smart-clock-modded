/*
 * icons: see icons.h. The path data uses SVG's commands (M L H V C S Q A Z, absolute and
 * relative) plus two of our own: "O cx cy r" for a circle and "R x y w h r" for a rounded
 * rectangle. Several parts make an icon; each is stroked (1.8 px on the 24 px grid, round
 * caps and joins) or filled, and can be scaled and moved to share the grid with another.
 */
#include "icons.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"

struct part {
	const char *d;
	bool fill;
	float scale, tx, ty;	/* scale 0 means 1 */
};

#define CLOUD	"M7 18h10a4 4 0 0 0 .5-7.97A6 6 0 0 0 6.1 11.2 3.5 3.5 0 0 0 7 18z"
#define MOON	"M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"
#define SPEAKER	"M11 5L6 9H3v6h3l5 4V5z"

static const struct part icons[IC_COUNT][4] = {
	[IC_SUN] = { { "O12 12 4" },
		     { "M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2"
		       "M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4" } },
	[IC_MOON] = { { MOON } },
	[IC_CLOUD] = { { CLOUD } },
	[IC_CLOUD_SUN] = { { "O7.5 7.5 2.6" },
			   { "M7.5 2v1.3M2 7.5h1.3M3.6 3.6l.9.9M11.4 3.6l-.9.9M3.6 11.4l.9-.9" },
			   { CLOUD, false, .78f, 5.5f, 5 } },
	[IC_CLOUD_MOON] = { { MOON, false, .55f, 0, 0 }, { CLOUD, false, .78f, 5.5f, 5 } },
	[IC_FOG] = { { "M4 8h16M3 12h18M6 16h12M9 20h6" } },
	[IC_RAIN] = { { CLOUD, false, 1, 0, -3 }, { "M8 17.5l-1.2 3M12 17.5l-1.2 3M16 17.5l-1.2 3" } },
	[IC_POUR] = { { CLOUD, false, 1, 0, -3 },
		      { "M7 17l-1.5 4.5M10.5 17l-1.5 4.5M14 17l-1.5 4.5M17.5 17l-1.5 4.5" } },
	[IC_SNOW] = { { CLOUD, false, 1, 0, -3 }, { "O8 18.5 1.1O12 21 1.1O16 18.5 1.1", true } },
	[IC_SLEET] = { { CLOUD, false, 1, 0, -3 }, { "M8 17.5l-1.2 3M16 17.5l-1.2 3" },
		       { "O12 20 1.1", true } },
	[IC_HAIL] = { { CLOUD, false, 1, 0, -3 }, { "O8 19 1.4O12 21.5 1.4O16 19 1.4", true } },
	[IC_THUNDER] = { { CLOUD, false, 1, 0, -3 }, { "M13 14.5l-3 4.5h4l-3 4.5" } },
	[IC_THUNDER_RAIN] = { { CLOUD, false, 1, 0, -3 }, { "M13 14.5l-3 4.5h4l-3 4.5" },
			      { "M7.5 17.5l-1.2 3M18 17.5l-1.2 3" } },
	[IC_WIND] = { { "M3 8h11a3 3 0 1 0-3-3M3 12h16a3 3 0 1 1-3 3M3 16h7" } },
	[IC_ALERT] = { { "M12 3.5L2.5 20h19z" }, { "M12 10v4.5M12 17.5h.01" } },
	[IC_BELL] = { { "M18 8a6 6 0 0 0-12 0c0 7-3 8-3 8h18s-3-1-3-8" },
		      { "M13.7 20a2 2 0 0 1-3.4 0" } },
	[IC_VOLUME] = { { SPEAKER }, { "M15.5 8.5a5 5 0 0 1 0 7M18.5 5.5a9 9 0 0 1 0 13" } },
	[IC_VOLUME_LOW] = { { SPEAKER }, { "M15.5 8.5a5 5 0 0 1 0 7" } },
	[IC_MUTE] = { { SPEAKER }, { "M16 9.5l5 5M21 9.5l-5 5" } },
	[IC_NOTE] = { { "M9 18V6l10-2v12" }, { "O6.5 18 2.5O16.5 16 2.5" } },
	[IC_PREV] = { { "M11 6.5v11L3 12zM20 6.5v11L12 12z", true } },
	[IC_NEXT] = { { "M13 6.5v11L21 12zM4 6.5v11L12 12z", true } },
	[IC_PLAY] = { { "M8 5.5v13l11-6.5z", true } },
	[IC_DEVICE] = { { "R3 5 18 12 2.5" }, { "M8 20.5h8M12 17v3.5" } },
	[IC_PAUSE] = { { "R6.5 5 4 14 1.2R13.5 5 4 14 1.2", true } },
	[IC_RADIO] = { { "R3 8.5 18 12 2.5" }, { "M7.5 8.5L17 4" }, { "O15.5 14.5 2.3" },
		       { "M6.5 13h3.5M6.5 16h3.5" } },
	[IC_CHEVRON] = { { "M9.5 5.5L16 12l-6.5 6.5" } },
	[IC_TIMER] = { { "O12 13.5 7.5" }, { "M10 2.5h4M12 2.5v3.5M12 13.5V9.5M18.2 6.8l1.3-1.3" } },
	[IC_LEAF] = { { "M19.5 4.5C11 4.5 5 8.5 5 15.5c0 1.4.3 2.7.8 4 8.2 0 13.7-6 13.7-15z" },
		      { "M5.8 19.5C9 15 12 12 15.5 9" } },
	[IC_FLOWER] = { { "O12 5 2.4O15.3 8.3 2.4O12 11.6 2.4O8.7 8.3 2.4" },
			{ "O12 8.3 1.2", true }, { "M12 14v7.5M12 18.5c-1.5-1.8-3.5-2.4-5.5-2.2" } },
	[IC_GEAR] = { { "O12 12 6.6O12 12 2.6" },
		      { "M12 2.4v3M12 18.6v3M2.4 12h3M18.6 12h3M5.2 5.2l2.1 2.1M16.7 16.7l2.1 2.1"
			"M5.2 18.8l2.1-2.1M16.7 7.3l2.1-2.1" } },
	[IC_FACE] = { { "O12 12 9" }, { "M12 6.8V12l3.6 2.2" } },
	[IC_SUNSET] = { { "M6.5 17a5.5 5.5 0 0 1 11 0M2.5 17h1.6M19.9 17h1.6M5 9.9l1.1 1.1M19 9.9l-1.1 1.1"
			  "M4.5 21h15M12 2.6v5.4M9.4 5.6L12 8.2l2.6-2.6" } },
	[IC_UMBRELLA] = { { "M3 12.5a9 9 0 0 1 18 0zM12 2.2v1.3M12 12.5v6.3a2.2 2.2 0 0 1-4.4 0" } },
	[IC_CHECK] = { { "M5 12.8l4.6 4.6L19 7.4" } },
	[IC_BED] = { { "M3 19V6M3 15.5h18V19M21 15.5v-2.4a3.4 3.4 0 0 0-3.4-3.4H11v5.8" }, { "O7 11.6 1.9" } },
	[IC_CALENDAR] = { { "R3.5 5 17 15.5 3" }, { "M3.5 10h17M8 2.8v4M16 2.8v4" } },
	[IC_DROP] = { { "M12 3s6.4 6.6 6.4 11.2a6.4 6.4 0 0 1-12.8 0C5.6 9.6 12 3 12 3z" } },
};

static const char *skip(const char *s)
{
	while (*s == ' ' || *s == ',' || *s == '\t' || *s == '\n')
		s++;
	return s;
}

/* read n numbers; false if the path data ends early */
static bool nums(const char **s, float *v, int n)
{
	char *end;
	int i;

	for (i = 0; i < n; i++) {
		*s = skip(*s);
		v[i] = strtof(*s, &end);
		if (end == *s)
			return false;
		*s = end;
	}
	return true;
}

/* Append SVG path data to an LVGL path; (x, y) on the grid goes to ((x * ps + tx) * k, ...) */
static void build(lv_vector_path_t *path, const char *d, float ps, float tx, float ty, float k)
{
	float x = 0, y = 0, sx = 0, sy = 0, lx = 0, ly = 0, v[7];
	char cmd = 0, prev = 0;
	const char *s = d;

#define PT(px, py) { ((px) * ps + tx) * k, ((py) * ps + ty) * k }
	for (;;) {
		bool rel;

		s = skip(s);
		if (!*s)
			break;
		if (isalpha((unsigned char)*s))
			cmd = *s++;
		rel = islower((unsigned char)cmd) != 0;
		switch (toupper((unsigned char)cmd)) {
		case 'M': {
			if (!nums(&s, v, 2))
				return;
			x = rel ? x + v[0] : v[0];
			y = rel ? y + v[1] : v[1];
			lv_fpoint_t p = PT(x, y);

			lv_vector_path_move_to(path, &p);
			sx = x;
			sy = y;
			cmd = rel ? 'l' : 'L';	/* more pairs are line-tos */
			break;
		}
		case 'L': case 'H': case 'V': {
			char c = toupper((unsigned char)cmd);

			if (!nums(&s, v, c == 'L' ? 2 : 1))
				return;
			if (c == 'L') {
				x = rel ? x + v[0] : v[0];
				y = rel ? y + v[1] : v[1];
			} else if (c == 'H') {
				x = rel ? x + v[0] : v[0];
			} else {
				y = rel ? y + v[0] : v[0];
			}
			lv_fpoint_t p = PT(x, y);

			lv_vector_path_line_to(path, &p);
			break;
		}
		case 'C': case 'S': {
			float x1, y1, x2, y2, ex, ey;

			if (toupper((unsigned char)cmd) == 'C') {
				if (!nums(&s, v, 6))
					return;
				x1 = rel ? x + v[0] : v[0];
				y1 = rel ? y + v[1] : v[1];
				x2 = rel ? x + v[2] : v[2];
				y2 = rel ? y + v[3] : v[3];
				ex = rel ? x + v[4] : v[4];
				ey = rel ? y + v[5] : v[5];
			} else {
				if (!nums(&s, v, 4))
					return;
				/* the first control point mirrors the last curve's */
				x1 = prev && strchr("CcSs", prev) ? 2 * x - lx : x;
				y1 = prev && strchr("CcSs", prev) ? 2 * y - ly : y;
				x2 = rel ? x + v[0] : v[0];
				y2 = rel ? y + v[1] : v[1];
				ex = rel ? x + v[2] : v[2];
				ey = rel ? y + v[3] : v[3];
			}
			lv_fpoint_t p1 = PT(x1, y1), p2 = PT(x2, y2), p3 = PT(ex, ey);

			lv_vector_path_cubic_to(path, &p1, &p2, &p3);
			lx = x2;
			ly = y2;
			x = ex;
			y = ey;
			break;
		}
		case 'Q': {
			if (!nums(&s, v, 4))
				return;
			float qx = rel ? x + v[0] : v[0], qy = rel ? y + v[1] : v[1];

			x = rel ? x + v[2] : v[2];
			y = rel ? y + v[3] : v[3];
			lv_fpoint_t p1 = PT(qx, qy), p2 = PT(x, y);

			lv_vector_path_quad_to(path, &p1, &p2);
			break;
		}
		case 'A': {
			if (!nums(&s, v, 7))
				return;
			x = rel ? x + v[5] : v[5];
			y = rel ? y + v[6] : v[6];
			lv_fpoint_t p = PT(x, y);

			lv_vector_path_arc_to(path, v[0] * ps * k, v[1] * ps * k, v[2], v[3] != 0,
					      v[4] != 0, &p);
			break;
		}
		case 'Z':
			lv_vector_path_close(path);
			x = sx;
			y = sy;
			break;
		case 'O': {	/* our circle: cx cy r */
			if (!nums(&s, v, 3))
				return;
			lv_fpoint_t c = PT(v[0], v[1]);

			lv_vector_path_append_circle(path, &c, v[2] * ps * k, v[2] * ps * k);
			break;
		}
		case 'R':	/* our rounded rectangle: x y w h r */
			if (!nums(&s, v, 5))
				return;
			lv_vector_path_append_rectangle(path, (v[0] * ps + tx) * k, (v[1] * ps + ty) * k,
							v[2] * ps * k, v[3] * ps * k, v[4] * ps * k,
							v[4] * ps * k);
			break;
		default:
			return;		/* not path data we know */
		}
		prev = cmd;
	}
#undef PT
}

static lv_draw_buf_t *render(enum icon_id id, int px)
{
	static lv_obj_t *canvas;
	lv_draw_buf_t *buf = lv_draw_buf_create(px, px, LV_COLOR_FORMAT_ARGB8888, 0);
	float k = px / 24.f;
	lv_layer_t layer;
	int i;

	if (!buf)
		return NULL;
	lv_draw_buf_clear(buf, NULL);
	if (!canvas)
		canvas = lv_canvas_create(lv_obj_create(NULL));	/* off screen */
	lv_canvas_set_draw_buf(canvas, buf);
	lv_canvas_init_layer(canvas, &layer);
	for (i = 0; i < 4 && icons[id][i].d; i++) {
		const struct part *p = &icons[id][i];
		lv_vector_path_t *path = lv_vector_path_create(LV_VECTOR_PATH_QUALITY_HIGH);
		lv_draw_vector_dsc_t *dsc = lv_draw_vector_dsc_create(&layer);

		build(path, p->d, p->scale ? p->scale : 1, p->tx, p->ty, k);
		if (p->fill) {
			lv_draw_vector_dsc_set_fill_color(dsc, lv_color_white());
			lv_draw_vector_dsc_set_fill_opa(dsc, LV_OPA_COVER);
			lv_draw_vector_dsc_set_stroke_opa(dsc, LV_OPA_TRANSP);
		} else {
			lv_draw_vector_dsc_set_fill_opa(dsc, LV_OPA_TRANSP);
			lv_draw_vector_dsc_set_stroke_color(dsc, lv_color_white());
			lv_draw_vector_dsc_set_stroke_opa(dsc, LV_OPA_COVER);
			lv_draw_vector_dsc_set_stroke_width(dsc, 1.8f * k);
			lv_draw_vector_dsc_set_stroke_cap(dsc, LV_VECTOR_STROKE_CAP_ROUND);
			lv_draw_vector_dsc_set_stroke_join(dsc, LV_VECTOR_STROKE_JOIN_ROUND);
		}
		lv_draw_vector_dsc_add_path(dsc, path);
		lv_draw_vector(dsc);
		lv_draw_vector_dsc_delete(dsc);
		lv_vector_path_delete(path);
	}
	lv_canvas_finish_layer(canvas, &layer);
	return buf;
}

const void *icon_get(enum icon_id id, int px)
{
	static struct {
		int px;
		lv_draw_buf_t *buf;
	} cache[IC_COUNT][4];
	int i;

	if (id < 0 || id >= IC_COUNT)
		id = IC_ALERT;
	for (i = 0; i < 4 && cache[id][i].buf; i++)
		if (cache[id][i].px == px)
			return cache[id][i].buf;
	if (i == 4)		/* more sizes than expected: don't cache */
		return render(id, px);
	cache[id][i].px = px;
	cache[id][i].buf = render(id, px);
	return cache[id][i].buf;
}

enum icon_id icon_for_condition(const char *c)
{
	static const struct {
		const char *condition;
		enum icon_id icon;
	} map[] = {
		{ "sunny", IC_SUN }, { "clear-night", IC_MOON }, { "partlycloudy", IC_CLOUD_SUN },
		{ "partlycloudy-night", IC_CLOUD_MOON }, { "cloudy", IC_CLOUD }, { "fog", IC_FOG },
		{ "hail", IC_HAIL }, { "lightning", IC_THUNDER }, { "lightning-rainy", IC_THUNDER_RAIN },
		{ "pouring", IC_POUR }, { "rainy", IC_RAIN }, { "snowy", IC_SNOW },
		{ "snowy-rainy", IC_SLEET }, { "windy", IC_WIND }, { "windy-variant", IC_WIND },
	};
	size_t i;

	for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
		if (!strcmp(c, map[i].condition))
			return map[i].icon;
	return IC_ALERT;
}
