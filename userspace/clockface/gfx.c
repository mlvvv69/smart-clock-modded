/*
 * gfx: backgrounds and covers for the clock face, computed once per change (see gfx.h).
 *
 * The home backgrounds and the music screen follow the design's CSS (docs/superpowers/specs/
 * 2026-12-13-liquid-glass-gen1-design.md): CSS gradients become per-pixel colour maths, CSS
 * blurs become a blur of a small copy that's scaled up, box shadows become a signed distance
 * to the rounded rectangle passed through erfc. Everything is dithered down to 8 bits so the
 * slow gradients don't band.
 */
#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "src/libs/tjpgd/tjpgd.h"	/* LVGL's copy of TJpgDec */

typedef struct {
	float r, g, b;
} col;

static col hexcol(uint32_t h)
{
	col c = { ((h >> 16) & 255) / 255.f, ((h >> 8) & 255) / 255.f, (h & 255) / 255.f };

	return c;
}

static inline col unpack(uint32_t p)
{
	return hexcol(p);
}

/* b over a with alpha t */
static inline col mix(col a, col b, float t)
{
	col c = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };

	return c;
}

static inline col scale(col a, float k)
{
	col c = { a.r * k, a.g * k, a.b * k };

	return c;
}

static inline float clampf(float v, float lo, float hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

static const uint8_t bayer[4][4] = {
	{ 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 },
};

/* to 8 bits per channel with ordered dithering */
static inline uint32_t pack(col c, int x, int y)
{
	float d = (bayer[y & 3][x & 3] + 0.5f) / 16.f;
	int r = (int)(clampf(c.r, 0, 1) * 255.f + d);
	int g = (int)(clampf(c.g, 0, 1) * 255.f + d);
	int b = (int)(clampf(c.b, 0, 1) * 255.f + d);

	return 0xff000000u | (uint32_t)(r > 255 ? 255 : r) << 16 |
	       (uint32_t)(g > 255 ? 255 : g) << 8 | (uint32_t)(b > 255 ? 255 : b);
}

/* ---- home backgrounds ---------------------------------------------------------------------- */

const struct back backs[N_BACKS] = {
	[MOMENT_AUBE] = { "dawn", "Aube", 0, false, { 0x3b3a9c, 0x7a4f9c, 0xa85c86 }, { 0, .62f, 1 }, 3,
			  { 0xffaa82, .85f, 90, 70, 50, 118, .70f },
			  { 0xa898ff, 1, 80, 70, 0, -5, .60f }, 0xff9f7a, 0x8c7bff },
	[MOMENT_JOUR] = { "day", "Jour", 0x08246e, false, { 0x2b7fd9, 0x1d56c4 }, { 0, 1 }, 2,
			  { 0x9fdcff, 1, 60, 55, 100, -5, .70f },
			  { 0x1f4fbf, 1, 90, 90, 0, 110, .65f }, 0x57b6ff, 0x7cc8ff },
	[MOMENT_SOIR] = { "evening", "Soir", 0, false, { 0x22164d, 0x391c62, 0x55225f }, { 0, .55f, 1 }, 3,
			  { 0xff8a4c, 1, 110, 90, 8, 118, .58f },
			  { 0xd1457f, 1, 90, 80, 96, 108, .62f }, 0xff7a59, 0x6a4cff },
	[MOMENT_NUIT] = { "night", "Nuit", 0, false, { 0x060a1b, 0x0a1230 }, { 0, 1 }, 2,
			  { 0x1f3a7a, 1, 90, 70, 88, -8, .62f },
			  { 0x152c60, 1, 80, 70, 4, 108, .60f }, 0x24418f, 0x3a2d7d },
	[BACK_BOREALE] = { "boreal", "Boréale", 0, true, { 0x06162c, 0x0a2c44, 0x10294f }, { 0, .55f, 1 }, 3,
			  { 0x2fe3a4, .80f, 95, 75, 70, -12, .64f },
			  { 0x7d4dff, .95f, 90, 80, 0, 110, .64f }, 0x6a45e0, 0x17b394 },
	[BACK_OCEAN] = { "ocean", "Océan", 0, false, { 0x0d4a78, 0x07335f, 0x052447 }, { 0, .55f, 1 }, 3,
			  { 0x35bfe6, .90f, 80, 65, 96, -6, .66f },
			  { 0x0f6f9e, 1, 95, 80, 4, 112, .62f }, 0x1587b5, 0x46cbe6 },
	[BACK_LAGON] = { "lagoon", "Lagon", 0x043c4c, true, { 0x0f94a8, 0x0a7895, 0x0a5a84 }, { 0, .50f, 1 }, 3,
			  { 0x9df5e2, .90f, 62, 55, 0, -5, .70f },
			  { 0x0b4f82, 1, 90, 90, 100, 110, .65f }, 0x2cc9b6, 0x6fe5d6 },
	[BACK_FORET] = { "forest", "Forêt", 0, false, { 0x0f3f33, 0x12493a, 0x0d3a30 }, { 0, .50f, 1 }, 3,
			  { 0xc6e070, .75f, 80, 62, 98, -8, .64f },
			  { 0x0a2a3a, 1, 95, 85, 96, 112, .62f }, 0x2f8f58, 0x86c766 },
	[BACK_LAVANDE] = { "lavender", "Lavande", 0x2a2070, true, { 0x5546ad, 0x6d59b8, 0x7f62b0 }, { 0, .55f, 1 }, 3,
			  { 0xdccbff, .75f, 70, 60, 2, -6, .68f },
			  { 0x3f5bc4, 1, 90, 85, 4, 110, .64f }, 0xc79bf0, 0xb9a4ff },
	[BACK_ROSE] = { "rose", "Rose", 0x5a1250, false, { 0x8a3a86, 0xa84684, 0xb0527c }, { 0, .55f, 1 }, 3,
			  { 0xffc0d4, .80f, 70, 60, 100, -6, .68f },
			  { 0x5f3aa8, 1, 90, 85, 0, 112, .62f }, 0xe2719f, 0xff9fc2 },
	[BACK_CORAIL] = { "coral", "Corail", 0x5c1030, true, { 0x9c3468, 0xb9445c, 0xc25a48 }, { 0, .55f, 1 }, 3,
			  { 0xffc58a, .85f, 95, 70, 50, 120, .68f },
			  { 0xff86a6, .85f, 75, 65, 0, -6, .62f }, 0xff9a68, 0xff7391 },
	[BACK_DUNE] = { "dune", "Dune", 0, false, { 0x4a2f3a, 0x774a3a, 0x94602f }, { 0, .55f, 1 }, 3,
			  { 0xffd08a, .85f, 100, 72, 40, 120, .66f },
			  { 0xb0686a, .90f, 80, 70, 98, -6, .62f }, 0xe3a14e, 0xc98a72 },
	[BACK_BRAISE] = { "ember", "Braise", 0, true, { 0x1c0a16, 0x3f0f1b, 0x5e1a16 }, { 0, .55f, 1 }, 3,
			  { 0xff7e2e, 1, 110, 85, 60, 122, .62f },
			  { 0xb3204f, .80f, 85, 72, 4, -8, .62f }, 0xff5a2c, 0x8f1f4a },
	[BACK_CERISE] = { "cherry", "Cerise", 0, false, { 0x3a0f45, 0x6a1547, 0x80203f }, { 0, .55f, 1 }, 3,
			  { 0xff5a7d, .90f, 95, 80, 6, 118, .62f },
			  { 0x6a35c8, .95f, 85, 75, 98, -8, .64f }, 0xff4a6e, 0x9a45dc },
	[BACK_COSMOS] = { "cosmos", "Cosmos", 0, false, { 0x090a22, 0x150f3c, 0x20124a }, { 0, .55f, 1 }, 3,
			  { 0xf056ac, .75f, 75, 65, 96, 114, .62f },
			  { 0x2f6dff, .85f, 80, 70, 2, -8, .62f }, 0x4a2ccc, 0xb03c9c },
	[BACK_GRAPHITE] = { "graphite", "Graphite", 0, true, { 0x33363e, 0x22242a, 0x17181d }, { 0, .55f, 1 }, 3,
			  { 0x98a2b3, .75f, 80, 65, 2, -8, .66f },
			  { 0x4a5262, 1, 90, 80, 0, 112, .62f }, 0x5a6478, 0x8b95a8 },
};

static col linear_at(const struct back *m, float t)
{
	int i;

	for (i = 1; i < m->n - 1 && t > m->pos[i]; i++)
		;
	return mix(hexcol(m->lin[i - 1]), hexcol(m->lin[i]),
		   clampf((t - m->pos[i - 1]) / (m->pos[i] - m->pos[i - 1]), 0, 1));
}

static inline col radial_over(col c, const struct radial *r, col rc, float x, float y)
{
	float dx = (x - r->cx * (GFX_W / 100.f)) / (r->rx * (GFX_W / 100.f));
	float dy = (y - r->cy * (GFX_H / 100.f)) / (r->ry * (GFX_H / 100.f));
	float t = sqrtf(dx * dx + dy * dy);

	return t >= r->stop ? c : mix(c, rc, r->alpha * (1 - t / r->stop));
}

/* a circle of radius R under CSS filter: blur(50px), at distance d from its centre */
static inline float orb(float d, float R)
{
	return 0.5f * erfcf((d - R) / (50.f * 1.41421356f));
}

void gfx_home_bg(uint32_t *out, int w, int h, enum moment mo)
{
	const struct back *m = &backs[mo];
	col top = hexcol(m->top.color), under = hexcol(m->under.color);
	col oa = hexcol(m->orb_a), ob = hexcol(m->orb_b);
	int x, y;

	for (y = 0; y < h; y++) {
		float fy = (y + 0.5f) * GFX_H / h;
		col base = linear_at(m, fy / GFX_H);

		for (x = 0; x < w; x++) {
			float fx = (x + 0.5f) * GFX_W / w;
			col c = radial_over(base, &m->under, under, fx, fy);

			c = radial_over(c, &m->top, top, fx, fy);
			/* orbs: left -90, top 250, 380 px, 75%; right -70, top -90, 320 px, 70% */
			if (m->flip)
				fx = GFX_W - fx;
			c = mix(c, oa, 0.75f * orb(hypotf(fx - 100, fy - 440), 190));
			c = mix(c, ob, 0.70f * orb(hypotf(fx - 710, fy - 70), 160));
			out[y * w + x] = pack(c, x, y);
		}
	}
}

/* ---- covers ------------------------------------------------------------------------------- */

struct jpeg_src {
	FILE *f;
	uint8_t *bgr;		/* full image, 3 bytes per pixel: B, G, R from LVGL's TJpgDec */
	unsigned w;
};

static size_t jpeg_in(JDEC *jd, uint8_t *buf, size_t len)
{
	struct jpeg_src *src = jd->device;

	if (!buf)
		return fseek(src->f, (long)len, SEEK_CUR) ? 0 : len;
	return fread(buf, 1, len, src->f);
}

static int jpeg_out(JDEC *jd, void *bitmap, JRECT *r)
{
	struct jpeg_src *src = jd->device;
	unsigned w = r->right - r->left + 1, y;

	for (y = r->top; y <= r->bottom; y++)
		memcpy(src->bgr + ((size_t)y * src->w + r->left) * 3,
		       (uint8_t *)bitmap + (size_t)(y - r->top) * w * 3, w * 3);
	return 1;
}

/* TJpgDec handles baseline JPEGs only; bt-media hands over PPMs, ha-media JPEGs */
static uint8_t *load_jpeg(FILE *f, int *w, int *h)
{
	static uint8_t pool[16384];
	struct jpeg_src src = { f, NULL, 0 };
	JDEC jd;
	size_t i, n;

	if (jd_prepare(&jd, jpeg_in, pool, sizeof(pool), &src) != JDR_OK)
		return NULL;
	src.w = jd.width;
	n = (size_t)jd.width * jd.height;
	if (!(src.bgr = malloc(n * 3)))
		return NULL;
	if (jd_decomp(&jd, jpeg_out, 0) != JDR_OK) {
		free(src.bgr);
		return NULL;
	}
	for (i = 0; i < n; i++) {	/* to R, G, B */
		uint8_t t = src.bgr[i * 3];

		src.bgr[i * 3] = src.bgr[i * 3 + 2];
		src.bgr[i * 3 + 2] = t;
	}
	*w = jd.width;
	*h = jd.height;
	return src.bgr;
}

static int ppm_int(FILE *f)
{
	int c, v = 0;

	do {
		c = getc(f);
		if (c == '#')
			while ((c = getc(f)) != '\n' && c != EOF)
				;
	} while (c == ' ' || c == '\t' || c == '\n' || c == '\r');
	if (c < '0' || c > '9')
		return -1;
	while (c >= '0' && c <= '9' && v < 100000) {
		v = v * 10 + c - '0';
		c = getc(f);
	}
	return v;	/* the one whitespace after the number is gone too */
}

static uint8_t *load_ppm(FILE *f, int *w, int *h)
{
	uint8_t *rgb;
	size_t n;

	*w = ppm_int(f);
	*h = ppm_int(f);
	if (*w <= 0 || *h <= 0 || *w > 4096 || *h > 4096 || ppm_int(f) != 255)
		return NULL;
	n = (size_t)*w * *h * 3;
	if (!(rgb = malloc(n)))
		return NULL;
	if (fread(rgb, 1, n, f) != n) {
		free(rgb);
		return NULL;
	}
	return rgb;
}

/* the cw x ch rectangle at (x0, y0) of src (sw wide), to dw x dh: box filter down, bilinear up */
static void resample(const uint8_t *src, int sw, int x0, int y0, int cw, int ch,
		     uint8_t *dst, int dw, int dh)
{
	int x, y, c;

	if (cw >= dw && ch >= dh) {
		for (y = 0; y < dh; y++) {
			int ya = y0 + y * ch / dh, yb = y0 + (y + 1) * ch / dh;

			if (yb <= ya)
				yb = ya + 1;
			for (x = 0; x < dw; x++) {
				int xa = x0 + x * cw / dw, xb = x0 + (x + 1) * cw / dw, xx, yy;
				unsigned s[3] = { 0, 0, 0 }, n;

				if (xb <= xa)
					xb = xa + 1;
				n = (unsigned)(xb - xa) * (yb - ya);
				for (yy = ya; yy < yb; yy++)
					for (xx = xa; xx < xb; xx++)
						for (c = 0; c < 3; c++)
							s[c] += src[((size_t)yy * sw + xx) * 3 + c];
				for (c = 0; c < 3; c++)
					dst[((size_t)y * dw + x) * 3 + c] = s[c] / n;
			}
		}
		return;
	}
	for (y = 0; y < dh; y++) {
		float fy = clampf((y + 0.5f) * ch / dh - 0.5f, 0, ch - 1);
		int ya = (int)fy, yb = ya + 1 < ch ? ya + 1 : ya;
		float ty = fy - ya;

		for (x = 0; x < dw; x++) {
			float fx = clampf((x + 0.5f) * cw / dw - 0.5f, 0, cw - 1);
			int xa = (int)fx, xb = xa + 1 < cw ? xa + 1 : xa;
			float tx = fx - xa;

			for (c = 0; c < 3; c++) {
#define P(xx, yy) src[((size_t)(y0 + (yy)) * sw + x0 + (xx)) * 3 + c]
				float v = (P(xa, ya) * (1 - tx) + P(xb, ya) * tx) * (1 - ty) +
					  (P(xa, yb) * (1 - tx) + P(xb, yb) * tx) * ty;
#undef P
				dst[((size_t)y * dw + x) * 3 + c] = (uint8_t)(v + 0.5f);
			}
		}
	}
}

int gfx_load_image(const char *path, int w, int h, uint8_t *rgb)
{
	FILE *f = fopen(path, "rb");
	uint8_t *img = NULL;
	int iw = 0, ih = 0, cw, ch;

	if (!f)
		return -1;
	if (getc(f) == 'P' && getc(f) == '6') {
		img = load_ppm(f, &iw, &ih);
	} else {
		rewind(f);
		img = load_jpeg(f, &iw, &ih);
	}
	fclose(f);
	if (!img)
		return -1;
	/* the largest w:h rectangle in the middle */
	if ((long)iw * h > (long)ih * w) {
		ch = ih;
		cw = (int)((long)ih * w / h);
	} else {
		cw = iw;
		ch = (int)((long)iw * h / w);
	}
	if (cw < 1 || ch < 1) {
		free(img);
		return -1;
	}
	resample(img, iw, (iw - cw) / 2, (ih - ch) / 2, cw, ch, rgb, w, h);
	free(img);
	return 0;
}

int gfx_load_cover(const char *path, int size, uint8_t *rgb)
{
	return gfx_load_image(path, size, size, rgb);
}

void gfx_wallpaper(uint32_t *out, const uint8_t *rgb)
{
	size_t i;

	for (i = 0; i < (size_t)GFX_W * GFX_H; i++, rgb += 3)
		out[i] = 0xff000000u | (uint32_t)rgb[0] << 16 | (uint32_t)rgb[1] << 8 | rgb[2];
}

uint32_t gfx_cover_tint(const uint8_t *rgb, int size)
{
	double sr = 0, sg = 0, sb = 0, sw = 0;
	float r, g, b, mx, mn, s, v;
	int i;

	/* the average colour, leaning towards the vivid pixels */
	for (i = 0; i < size * size; i += 3) {
		const uint8_t *p = rgb + (size_t)i * 3;
		float w;

		r = p[0] / 255.f;
		g = p[1] / 255.f;
		b = p[2] / 255.f;
		mx = fmaxf(r, fmaxf(g, b));
		mn = fminf(r, fminf(g, b));
		w = (mx > 0 ? (mx - mn) / mx : 0) * mx + 0.03f;
		sr += r * w;
		sg += g * w;
		sb += b * w;
		sw += w;
	}
	r = sr / sw;
	g = sg / sw;
	b = sb / sw;
	/* keep the hue; saturation at most 0.62, value at least 0.95 */
	mx = fmaxf(r, fmaxf(g, b));
	mn = fminf(r, fminf(g, b));
	s = mx > 0 ? (mx - mn) / mx : 0;
	v = fmaxf(mx, 0.95f);
	s = fminf(s, 0.62f);
	{
		float k[3] = { r, g, b }, out[3];

		for (i = 0; i < 3; i++) {
			float shape = mx - mn > 1e-4f ? (k[i] - mn) / (mx - mn) : 0;

			out[i] = v * (1 - s) + shape * v * s;
		}
		return (uint32_t)(out[0] * 255 + 0.5f) << 16 | (uint32_t)(out[1] * 255 + 0.5f) << 8 |
		       (uint32_t)(out[2] * 255 + 0.5f);
	}
}

/* signed distance to a rounded square (negative inside) */
static inline float sdf_rsquare(float px, float py, float cx, float cy, float half, float r)
{
	float qx = fabsf(px - cx) - (half - r), qy = fabsf(py - cy) - (half - r);
	float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;

	return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
}

/* CSS box-shadow blur B is a Gaussian of sigma B / 2 */
static inline float shadow(float d, float sigma)
{
	return 0.5f * erfcf(d / (sigma * 1.41421356f));
}

#define GW	50	/* the blurred backdrop is worked out on a 16 px grid */
#define GH	30

/* The cover stretched over the screen as in the design (inset -90 px, scale 1.2), blurred
 * (64 px), saturate(160%), brightness(0.6), on the 16 px grid */
static void backdrop(const uint8_t *rgb, col low[GH][GW])
{
	static col tmp[GH][GW];
	float k[25], ks = 0;
	int i, j, t;

	for (j = 0; j < GH; j++) {
		for (i = 0; i < GW; i++) {
			float u0 = 0.5f + (i * 16.f - 400) / 1176.f, u1 = u0 + 16.f / 1176.f;
			float v0 = 0.5f + (j * 16.f - 240) / 792.f, v1 = v0 + 16.f / 792.f;
			int xa = (int)(u0 * COVER_SIZE), xb = (int)(u1 * COVER_SIZE);
			int ya = (int)(v0 * COVER_SIZE), yb = (int)(v1 * COVER_SIZE), x, y;
			float s[3] = { 0, 0, 0 };
			int n = 0;

			if (xb <= xa)
				xb = xa + 1;
			if (yb <= ya)
				yb = ya + 1;
			for (y = ya; y < yb; y++)
				for (x = xa; x < xb; x++, n++)
					for (t = 0; t < 3; t++)
						s[t] += rgb[((size_t)y * COVER_SIZE + x) * 3 + t];
			low[j][i].r = s[0] / n / 255.f;
			low[j][i].g = s[1] / n / 255.f;
			low[j][i].b = s[2] / n / 255.f;
		}
	}
	/* Gaussian, sigma 64 px = 4 cells, edges clamped */
	for (t = 0; t < 25; t++)
		ks += k[t] = expf(-(t - 12) * (t - 12) / 32.f);
	for (j = 0; j < GH; j++) {
		for (i = 0; i < GW; i++) {
			col s = { 0, 0, 0 };

			for (t = 0; t < 25; t++) {
				int ii = i + t - 12;

				ii = ii < 0 ? 0 : ii >= GW ? GW - 1 : ii;
				s.r += low[j][ii].r * k[t];
				s.g += low[j][ii].g * k[t];
				s.b += low[j][ii].b * k[t];
			}
			tmp[j][i] = scale(s, 1 / ks);
		}
	}
	for (j = 0; j < GH; j++) {
		for (i = 0; i < GW; i++) {
			col s = { 0, 0, 0 }, c;
			float sat = 1.6f;

			for (t = 0; t < 25; t++) {
				int jj = j + t - 12;

				jj = jj < 0 ? 0 : jj >= GH ? GH - 1 : jj;
				s.r += tmp[jj][i].r * k[t];
				s.g += tmp[jj][i].g * k[t];
				s.b += tmp[jj][i].b * k[t];
			}
			s = scale(s, 1 / ks);
			/* CSS saturate() matrix, then brightness() */
			c.r = (.213f + .787f * sat) * s.r + (.715f - .715f * sat) * s.g + (.072f - .072f * sat) * s.b;
			c.g = (.213f - .213f * sat) * s.r + (.715f + .285f * sat) * s.g + (.072f - .072f * sat) * s.b;
			c.b = (.213f - .213f * sat) * s.r + (.715f - .715f * sat) * s.g + (.072f + .928f * sat) * s.b;
			c.r = clampf(c.r, 0, 1) * 0.6f;
			c.g = clampf(c.g, 0, 1) * 0.6f;
			c.b = clampf(c.b, 0, 1) * 0.6f;
			low[j][i] = c;
		}
	}
}

void gfx_music_bg(uint32_t *out, const uint8_t *rgb, uint32_t tint, const uint32_t *home_bg)
{
	static col low[GH][GW];
	const float cx = COVER_X + COVER_SIZE / 2.f, cy = COVER_Y + COVER_SIZE / 2.f;
	const float half = COVER_SIZE / 2.f;
	col tc = hexcol(tint), white = { 1, 1, 1 }, black = { 0, 0, 0 };
	int x, y;

	if (rgb)
		backdrop(rgb, low);
	for (y = 0; y < GFX_H; y++) {
		float fy = y + 0.5f, gy = clampf((y - 8) / 16.f, 0, GH - 1);
		int ja = (int)gy, jb = ja + 1 < GH ? ja + 1 : ja;
		float ty = gy - ja;

		for (x = 0; x < GFX_W; x++) {
			float fx = x + 0.5f;
			col c;

			if (rgb) {
				float gx = clampf((x - 8) / 16.f, 0, GW - 1);
				int ia = (int)gx, ib = ia + 1 < GW ? ia + 1 : ia;
				float tx = gx - ia;

				c = mix(mix(low[ja][ia], low[ja][ib], tx), mix(low[jb][ia], low[jb][ib], tx), ty);
			} else {
				c = scale(unpack(home_bg[y * GFX_W + x]), 0.55f);
			}
			/* linear-gradient(90deg, rgba(0,0,0,0.06), rgba(0,0,0,0.34)) */
			c = scale(c, 1 - (0.06f + 0.28f * x / (GFX_W - 1)));

			if (x < COVER_X + COVER_SIZE + 160) {
				float d = sdf_rsquare(fx, fy, cx, cy, half, COVER_RADIUS);
				float ds = sdf_rsquare(fx, fy - 24, cx, cy, half, COVER_RADIUS);
				float c0 = clampf(0.5f - d, 0, 1);

				/* box-shadow: 0 24px 60px rgba(0,0,0,.45), 0 0 90px rgba(tint,.28) */
				if (rgb)
					c = mix(c, tc, 0.28f * shadow(d, 45));
				c = mix(c, black, (rgb ? 0.45f : 0.30f) * shadow(ds, 30));
				if (c0 > 0) {
					float c1 = clampf(0.5f - (d + 1), 0, 1);
					float cs = clampf(0.5f - sdf_rsquare(fx, fy - 1, cx, cy, half, COVER_RADIUS), 0, 1);
					float t = ((fx - cx) * 0.6428f + (fy - cy) * 0.7660f) / 608.7f + 0.5f;
					col p;

					if (rgb) {
						int ix = x - COVER_X, iy = y - COVER_Y;
						const uint8_t *s;

						ix = ix < 0 ? 0 : ix >= COVER_SIZE ? COVER_SIZE - 1 : ix;
						iy = iy < 0 ? 0 : iy >= COVER_SIZE ? COVER_SIZE - 1 : iy;
						s = rgb + ((size_t)iy * COVER_SIZE + ix) * 3;
						p.r = s[0] / 255.f;
						p.g = s[1] / 255.f;
						p.b = s[2] / 255.f;
					} else {	/* an empty glass square */
						p = mix(c, white, 0.22f - 0.12f * (fy - COVER_Y) / COVER_SIZE);
					}
					/* gloss: linear-gradient(140deg, rgba(255,255,255,.22), transparent 36%) */
					if (t < 0.36f)
						p = mix(p, white, 0.22f * (1 - t / 0.36f));
					/* the rim (inset 1px, .26 and .14) and the top edge's highlight (.5) */
					p = mix(p, white, 0.36f * clampf((c0 - c1) / c0, 0, 1));
					p = mix(p, white, 0.5f * clampf((c0 - cs) / c0, 0, 1));
					c = mix(c, p, c0);
				}
			}
			out[y * GFX_W + x] = pack(c, x, y);
		}
	}
}

void gfx_thumb(uint32_t *out, int size, int radius, const uint8_t *rgb, int rgb_size)
{
	uint8_t *small = malloc((size_t)size * size * 3);
	col white = { 1, 1, 1 };
	int x, y;

	if (!small)
		return;
	resample(rgb, rgb_size, 0, 0, rgb_size, rgb_size, small, size, size);
	for (y = 0; y < size; y++) {
		for (x = 0; x < size; x++) {
			float d = sdf_rsquare(x + 0.5f, y + 0.5f, size / 2.f, size / 2.f, size / 2.f, radius);
			float a = clampf(0.5f - d, 0, 1), band = a - clampf(0.5f - (d + 1), 0, 1);
			const uint8_t *s = small + ((size_t)y * size + x) * 3;
			col c = { s[0] / 255.f, s[1] / 255.f, s[2] / 255.f };

			if (a > 0)	/* inset 0 0 0 1px rgba(255,255,255,.25) */
				c = mix(c, white, 0.25f * clampf(band / a, 0, 1));
			out[y * size + x] = (uint32_t)(a * 255 + 0.5f) << 24 |
					    (pack(c, x, y) & 0x00ffffffu);
		}
	}
	free(small);
}
