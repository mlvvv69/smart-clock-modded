/*
 * sky: see sky.h.
 *
 * Everything soft (the sky's colours, the sun and its rays, clouds, fog, lights out of focus) is
 * worked out on a grid of one point every 4 pixels, in 8.8 fixed point, and brought up to the
 * screen's size with a little ordered noise, so that slow gradients show no steps. What's sharp
 * (drops, streaks, flakes, stars, the moon) is drawn over it, pixel by pixel. A frame is a few
 * operations per pixel: there's no GPU.
 */
#include "sky.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"

#define W	GFX_W
#define H	GFX_H
#define STEP	4
#define LW	(W / STEP + 1)
#define LH	(H / STEP + 1)
#define TW	256			/* the clouds' texture, which repeats */
#define TH	128

static uint16_t base[LH][LW][3];	/* what doesn't move */
static uint16_t lo[LH][LW][3];		/* this frame's */
static uint8_t cover[LH][LW];		/* how much the clouds hide */
static uint8_t (*dens)[TW], (*lit)[TW];	/* the clouds: how thick, how lit from above */

static enum sky_kind kind = SKY_CLOUDY;
static bool night, ready;
static float day_at, moon_at;
static float now_t;			/* seconds since it was set */
static float pulse;			/* the sun flaring after a touch */

/* ---- chance ------------------------------------------------------------------------------- */

static uint32_t seed = 0x1234567;

static uint32_t rnd(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed;
}

static float rndf(float a, float b)
{
	return a + (b - a) * (rnd() & 0xffff) / 65535.0f;
}

static float smooth(float a, float b, float x)
{
	x = (x - a) / (b - a);
	x = x < 0 ? 0 : x > 1 ? 1 : x;
	return x * x * (3 - 2 * x);
}

static int clampi(int v, int a, int b)
{
	return v < a ? a : v > b ? b : v;
}

/* ---- the clouds' texture -------------------------------------------------------------------- */

static bool make_clouds(void)
{
	float *f, top = 0, low = 9;
	uint32_t keep = seed;

	if (dens)
		return true;
	dens = malloc(TW * TH);
	lit = malloc(TW * TH);
	f = calloc(TW * TH, sizeof(*f));
	if (!dens || !lit || !f) {
		free(dens);
		free(lit);
		free(f);
		dens = lit = NULL;
		return false;
	}
	seed = 0x51a7c3;
	for (int o = 0; o < 5; o++) {
		int gw = 6 << o, gh = 5 << o;
		float amp = 1.0f / (1 << o), *g = malloc(gw * gh * sizeof(*g));

		if (!g)
			break;
		for (int i = 0; i < gw * gh; i++)
			g[i] = rndf(0, 1);
		for (int y = 0; y < TH; y++) {
			float v = (float)y * gh / TH;
			int y0 = (int)v, y1 = (y0 + 1) % gh;
			float fy = v - y0;

			fy = fy * fy * (3 - 2 * fy);
			for (int x = 0; x < TW; x++) {
				float u = (float)x * gw / TW;
				int x0 = (int)u, x1 = (x0 + 1) % gw;
				float fx = u - x0;

				fx = fx * fx * (3 - 2 * fx);
				float a = g[y0 * gw + x0] * (1 - fx) + g[y0 * gw + x1] * fx;
				float b = g[y1 * gw + x0] * (1 - fx) + g[y1 * gw + x1] * fx;
				float n = a * (1 - fy) + b * fy;

				/* rounded tops: billows, but for the largest shapes */
				f[y * TW + x] += amp * (o ? 1 - fabsf(2 * n - 1) * 1.1f : n * 1.5f);
			}
		}
		free(g);
	}
	for (int i = 0; i < TW * TH; i++) {
		top = f[i] > top ? f[i] : top;
		low = f[i] < low ? f[i] : low;
	}
	for (int i = 0; i < TW * TH; i++)
		dens[i / TW][i % TW] = (uint8_t)((f[i] - low) / (top - low) * 255);
	/* the light comes from above: a slope that thins upwards is lit */
	for (int y = 0; y < TH; y++)
		for (int x = 0; x < TW; x++) {
			int d = dens[y][x];
			int up = (dens[(y + TH - 3) % TH][x] + dens[(y + TH - 6) % TH][(x + 2) % TW]) / 2;

			lit[y][x] = clampi(150 + (d - up) * 5 / 2 - (d - 128) / 3, 0, 255);
		}
	free(f);
	seed = keep;
	return true;
}

struct rgb { float r, g, b; };

static struct rgb mixc(struct rgb a, struct rgb b, float t)
{
	return (struct rgb){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

/* a layer of clouds */
struct layer {
	bool on;
	float speed;			/* grid points a second */
	int dy, xs, ys;			/* where in the texture; how stretched, in 1/256 */
	uint8_t alpha[256];		/* how opaque, by thickness */
	uint16_t col[256][3];		/* the colour, by light */
	uint16_t mask[LH];		/* by height, 0-256 */
};
static struct layer layers[2];

static void set_layer(int i, float from, float to, float most, struct rgb dark, struct rgb bright,
		      float speed, int dy, int xs, int ys, float y0, float y1)
{
	struct layer *l = &layers[i];

	l->on = true;
	l->speed = speed;
	l->dy = dy;
	l->xs = xs;
	l->ys = ys;
	for (int v = 0; v < 256; v++) {
		struct rgb c = mixc(dark, bright, smooth(20, 235, v));

		l->alpha[v] = (uint8_t)(smooth(from, to, v) * most * 255);
		l->col[v][0] = (uint16_t)(c.r * 256);
		l->col[v][1] = (uint16_t)(c.g * 256);
		l->col[v][2] = (uint16_t)(c.b * 256);
	}
	for (int y = 0; y < LH; y++)		/* full down to y0, gone at y1 (both 0-1) */
		l->mask[y] = (uint16_t)(256 * (1 - smooth(y0, y1, (float)y / (LH - 1))));
}

static void draw_layer(const struct layer *l)
{
	int32_t off = (int32_t)fmodf(now_t * l->speed * 256, TW * 256.0f);

	for (int y = 0; y < LH; y++) {
		uint32_t m = l->mask[y], v8 = y * l->ys + l->dy * 256, fy = v8 & 255;
		const uint8_t *d1 = dens[(v8 >> 8) % TH], *d2 = dens[((v8 >> 8) + 1) % TH];
		const uint8_t *g1 = lit[(v8 >> 8) % TH], *g2 = lit[((v8 >> 8) + 1) % TH];
		uint8_t d[TW], g[TW];
		uint16_t *p = lo[y][0];
		uint32_t u = off;

		if (!m)
			continue;
		for (int i = 0; i < TW; i++) {
			d[i] = (d1[i] * (256 - fy) + d2[i] * fy) >> 8;
			g[i] = (g1[i] * (256 - fy) + g2[i] * fy) >> 8;
		}
		for (int x = 0; x < LW; x++, p += 3, u += l->xs) {
			uint32_t i = (u >> 8) & (TW - 1), j = (i + 1) & (TW - 1), f = u & 255;
			uint32_t v = (d[i] * (256 - f) + d[j] * f) >> 8;
			uint32_t a = l->alpha[v] * m >> 8;

			if (!a)
				continue;
			const uint16_t *c = l->col[(g[i] * (256 - f) + g[j] * f) >> 8];

			for (int k = 0; k < 3; k++)
				p[k] += ((int32_t)(c[k] - p[k]) * (int32_t)a) / 256;
			cover[y][x] = cover[y][x] + ((255 - cover[y][x]) * a >> 8);
		}
	}
}

/* ---- the sun -------------------------------------------------------------------------------- */

static float sun_x, sun_y;
static struct rgb sun_col;
static uint16_t ray_a[LH][LW];		/* each point's direction from the sun, 0-1023 */
static uint8_t ray_f[LH][LW];		/* how strong the rays are there */

static void add(uint16_t *p, float r, float g, float b)
{
	float v[3] = { r, g, b };

	for (int k = 0; k < 3; k++)
		p[k] = (uint16_t)clampi(p[k] + (int)(v[k] * 256), 0, 255 * 256);
}

static void place_sun(float x, float y, struct rgb c, float glow)
{
	sun_x = x;
	sun_y = y;
	sun_col = c;
	for (int j = 0; j < LH; j++)
		for (int i = 0; i < LW; i++) {
			float dx = i * STEP - x, dy = j * STEP - y, d = sqrtf(dx * dx + dy * dy);
			/* the disc, bright enough to be white, a halo round it, and the sky lit wide */
			float disc = 1 - smooth(20, 54, d);
			float halo = expf(-d / 46) * 1.25f, wide = expf(-d / 190) * 0.46f * glow;
			float k = halo + wide;

			add(base[j][i], (disc * 1.2f + k * c.r / 255) * 255, (disc * 1.2f + k * c.g / 255) * 255,
			    (disc * 1.15f + k * c.b / 255) * 255);
			ray_a[j][i] = (uint16_t)((atan2f(dy, dx) / (2 * (float)M_PI) + 1) * 1024) & 1023;
			ray_f[j][i] = (uint8_t)(255 * smooth(30, 90, d) * expf(-d / 260));
		}
}

/* soft beams, turning slowly, each at its own pace; and the light itself breathes a little */
static void draw_rays(void)
{
	static uint16_t ray[1024];
	float power = 62 + 10 * sinf(now_t * 0.7f) + 90 * pulse;

	for (int i = 0; i < 1024; i++) {
		float a = i * 2 * (float)M_PI / 1024;
		float v = 0.5f + 0.5f * sinf(a * 7 + now_t * 0.11f);
		float w = 0.5f + 0.5f * sinf(a * 11 - now_t * 0.17f + 1.7f);
		float x = 0.5f + 0.5f * sinf(a * 17 + now_t * 0.07f + 4.1f);

		ray[i] = (uint16_t)(power * (0.55f * v * v * w + 0.45f * w * x * x) * 256 / 255);
	}
	uint32_t cr = (uint32_t)sun_col.r, cg = (uint32_t)sun_col.g, cb = (uint32_t)sun_col.b;

	for (int y = 0; y < LH; y++) {
		uint16_t *p = lo[y][0];

		for (int x = 0; x < LW; x++, p += 3) {
			uint32_t v = ray[ray_a[y][x]] * ray_f[y][x] >> 8;	/* 0-256, about */

			if (!v)
				continue;
			uint32_t r = p[0] + v * cr, g = p[1] + v * cg, b = p[2] + v * cb;

			p[0] = r > 65280 ? 65280 : r;
			p[1] = g > 65280 ? 65280 : g;
			p[2] = b > 65280 ? 65280 : b;
		}
	}
}

/* a disc of light, sharp enough to look out of focus rather than foggy */
static void bokeh(float x, float y, float r, struct rgb c, float a)
{
	for (int j = 0; j < LH; j++)
		for (int i = 0; i < LW; i++) {
			float dx = i * STEP - x, dy = j * STEP - y, d = sqrtf(dx * dx + dy * dy) / r;

			if (d < 1.15f) {
				float k = a * (1 - smooth(0.86f, 1.1f, d)) * (0.72f + 0.28f * d);

				add(base[j][i], c.r * k, c.g * k, c.b * k);
			}
		}
}

/* ---- the grid to the screen ----------------------------------------------------------------- */

static const uint16_t bayer[4][4] = {
	{ 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 },
};

static void bring_up(uint32_t *px)
{
	static int32_t row[LW * 3];

	for (int y = 0; y < H; y++) {
		int j = y / STEP, fy = y % STEP;
		const uint16_t *a = lo[j][0], *b = lo[j + 1][0];
		uint32_t *d = px + y * W;
		int32_t n[4];

		for (int i = 0; i < 4; i++)
			n[i] = bayer[y & 3][i] * 256 + 128;
		for (int i = 0; i < LW * 3; i++)
			row[i] = a[i] * (STEP - fy) + b[i] * fy;
		for (int i = 0; i < (LW - 1) * 3; i += 3, d += 4) {
			const int32_t *p = &row[i];
			int32_t r = p[0] * 4, g = p[1] * 4, u = p[2] * 4;
			int32_t dr = p[3] - p[0], dg = p[4] - p[1], du = p[5] - p[2];

			for (int k = 0; k < 4; k++)
				d[k] = 0xff000000u | (uint32_t)((r + dr * k + n[k]) >> 12) << 16 |
				       (uint32_t)((g + dg * k + n[k]) >> 12) << 8 |
				       (uint32_t)((u + du * k + n[k]) >> 12);
		}
	}
}

static inline uint32_t blend(uint32_t a, uint32_t b, uint32_t k)	/* k of b, 0-256 */
{
	return 0xff000000u | ((((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8) & 0xff00ff) |
	       ((((a & 0xff00) * (256 - k) + (b & 0xff00) * k) >> 8) & 0xff00);
}

static inline void dot(uint32_t *px, int x, int y, uint32_t c, uint32_t k)
{
	if (x >= 0 && x < W && y >= 0 && y < H && k)
		px[y * W + x] = blend(px[y * W + x], c, k > 256 ? 256 : k);
}

/* ---- the rain ------------------------------------------------------------------------------- */

/* A drop on the glass, by its size: a lens, which turns what's behind upside down */
#define R_MAX		17
struct sprite {
	int w, h;
	uint8_t *a;			/* how much of the pixel it covers */
	int8_t *dx, *dy;		/* where it looks, in grid points from its middle */
	uint8_t *mul, *add;		/* darker at its rim, a glint */
};
static struct sprite drops[R_MAX + 1][3];	/* two shapes at rest, and one that runs */

static void make_drop(struct sprite *s, int r, int shape)
{
	float ry = r * (shape == 2 ? 1.35f : 1.08f), lean = shape == 1 ? 0.13f : -0.08f;
	int hw = r + 2, hh = (int)ry + 2, n;

	s->w = hw * 2 + 1;
	s->h = hh * 2 + 1;
	n = s->w * s->h;
	s->a = calloc(n, 5);
	if (!s->a)
		return;
	s->dx = (int8_t *)s->a + n;
	s->dy = s->dx + n;
	s->mul = s->a + 3 * n;
	s->add = s->a + 4 * n;
	for (int y = -hh; y <= hh; y++)
		for (int x = -hw; x <= hw; x++) {
			int i = (y + hh) * s->w + x + hw;
			float v = y / ry, wide = 1;

			if (shape == 2 && v < 0)	/* a tail, thinner at the top */
				wide = 1 - 0.55f * powf(-v > 1 ? 1 : -v, 1.4f);
			else if (shape < 2)		/* at rest, not quite round */
				wide = 1 + lean * v + 0.05f * sinf(v * 5 + shape);
			float u = x / (r * wide), d = sqrtf(u * u + v * v);
			float edge = (1 - d) * r * (wide < 0.7f ? 0.7f : wide);

			if (edge <= -0.5f)
				continue;
			float z = d < 1 ? sqrtf(1 - d * d) : 0, bent = (1 - 0.55f * z) * (r > 6 ? 26 : 18);
			float gx = u + 0.34f, gy = v + 0.42f, glint = expf(-(gx * gx + gy * gy) * 26);
			/* the light gathered at the bottom */
			float low = smooth(0.35f, 0.8f, v) * (1 - smooth(0.82f, 1, d));

			s->a[i] = (uint8_t)(255 * (edge >= 0.5f ? 1 : edge + 0.5f));
			s->dx[i] = (int8_t)(-u * bent);
			s->dy[i] = (int8_t)(-v * bent);
			s->mul[i] = (uint8_t)(255 * (0.98f - 0.52f * powf(d > 1 ? 1 : d, 5) * (v < 0.3f ? 1 : 0.6f)));
			s->add[i] = (uint8_t)clampi((int)(225 * glint * (r > 3 ? 1 : 0.6f) + 34 * low + 8), 0, 255);
		}
}

static void draw_drop(uint32_t *px, const struct sprite *s, int cx, int cy)
{
	if (!s->a)
		return;
	int x0 = cx - s->w / 2, y0 = cy - s->h / 2, gx = cx / STEP, gy = cy / STEP;

	for (int y = 0; y < s->h; y++) {
		if (y0 + y < 0 || y0 + y >= H)
			continue;
		for (int x = 0, i = y * s->w; x < s->w; x++, i++) {
			uint32_t a = s->a[i];

			if (!a || x0 + x < 0 || x0 + x >= W)
				continue;
			const uint16_t *c = lo[clampi(gy + s->dy[i], 0, LH - 1)][clampi(gx + s->dx[i], 0, LW - 1)];
			uint32_t m = s->mul[i], g = s->add[i], inv = 256 - g;
			uint32_t r = ((c[0] * m >> 16) * inv >> 8) + g;
			uint32_t e = ((c[1] * m >> 16) * inv >> 8) + g, b = ((c[2] * m >> 16) * inv >> 8) + g;
			uint32_t *p = &px[(y0 + y) * W + x0 + x];

			*p = blend(*p, r << 16 | e << 8 | b, a + (a >> 7));
		}
	}
}

#define MAX_DROPS	300
#define MAX_RUN		12
static struct { float x, y, r, grow; uint8_t shape; } rest[MAX_DROPS];
static struct { float x, y, r, v, want, until, left; } run[MAX_RUN];
static int n_drops, n_run, n_streaks;
#define MAX_STREAKS	110
static struct { float x, y, v; uint8_t len, a; } streaks[MAX_STREAKS];

static void new_rest(int i, float x, float y, float r, bool grown)
{
	rest[i].x = x;
	rest[i].y = y;
	rest[i].r = r;
	rest[i].grow = grown ? 1 : 0;
	rest[i].shape = rnd() & 1;
}

static float drop_size(void)		/* mostly small ones */
{
	float v = rndf(0, 1);

	return 2.2f + 2.6f * rndf(0, 1) + 11 * v * v * v;
}

static void new_run(int i, bool start)
{
	run[i].x = rndf(10, W - 10);
	run[i].y = start ? rndf(-200, H) : rndf(-60, -20);
	run[i].r = rndf(7, 12);
	run[i].v = 0;
	run[i].want = rndf(20, 130);
	run[i].until = rndf(0.3f, 1.6f);
	run[i].left = 12;
}

static void set_rain(int drops_n, int run_n, int streaks_n)
{
	for (int r = 1; r <= R_MAX; r++)
		for (int s = 0; s < 3; s++)
			if (!drops[r][s].a)
				make_drop(&drops[r][s], r, s);
	n_drops = drops_n;
	n_run = run_n;
	n_streaks = streaks_n;
	for (int i = 0; i < n_drops; i++)
		new_rest(i, rndf(0, W), rndf(0, H), drop_size(), true);
	for (int i = 0; i < n_run; i++)
		new_run(i, true);
	for (int i = 0; i < n_streaks; i++) {
		streaks[i].x = rndf(-40, W + 40);
		streaks[i].y = rndf(-80, H);
		streaks[i].v = rndf(900, 1500);
		streaks[i].len = (uint8_t)rndf(26, 74);
		streaks[i].a = (uint8_t)rndf(20, 62);
	}
}

static void step_rain(float dt)
{
	for (int i = 0; i < n_streaks; i++) {
		streaks[i].y += streaks[i].v * dt;
		streaks[i].x -= streaks[i].v * dt * 0.12f;
		if (streaks[i].y > H) {
			streaks[i].y = rndf(-120, -40);
			streaks[i].x = rndf(0, W + 80);
		}
	}
	for (int i = 0; i < n_drops; i++)
		if (rest[i].grow < 1)
			rest[i].grow += dt * 2.5f;
	/* now and then one dries, and one lands somewhere else */
	if (n_drops && rndf(0, 1) < dt * 5)
		new_rest(rnd() % n_drops, rndf(0, W), rndf(0, H), drop_size(), false);
	for (int i = 0; i < n_run; i++) {
		float y = run[i].y;

		/* it stops, starts again, faster or slower */
		if ((run[i].until -= dt) < 0) {
			run[i].want = rndf(0, 1) < 0.28f ? rndf(0, 12) : rndf(50, 260) * run[i].r / 10;
			run[i].until = rndf(0.25f, 1.5f);
		}
		run[i].v += (run[i].want - run[i].v) * (dt * 5 > 1 ? 1 : dt * 5);
		run[i].y += run[i].v * dt;
		run[i].x += sinf(run[i].y * 0.045f + i * 2) * run[i].v * dt * 0.10f;
		/* it takes the drops in its way, and leaves small ones behind */
		for (int k = 0; k < n_drops; k++) {
			float dx = rest[k].x - run[i].x;

			if (rest[k].y > y - 4 && rest[k].y < run[i].y + run[i].r && fabsf(dx) < run[i].r + rest[k].r * 0.6f) {
				run[i].r = fminf(run[i].r + rest[k].r * 0.10f, 14);
				new_rest(k, rndf(0, W), rndf(0, H), drop_size(), false);
			}
		}
		if ((run[i].left -= run[i].y - y) < 0 && n_drops) {
			new_rest(rnd() % n_drops, run[i].x + rndf(-2, 2), run[i].y - run[i].r * 1.6f,
				 rndf(1.6f, 3.4f), true);
			run[i].r = fmaxf(run[i].r - 0.12f, 5);
			run[i].left = rndf(9, 30);
		}
		if (run[i].y > H + 30)
			new_run(i, false);
	}
}

static void draw_rain(uint32_t *px)
{
	uint32_t c = night ? 0x9fb4cf : 0xd6e4f0;

	for (int i = 0; i < n_streaks; i++) {
		int len = streaks[i].len, y0 = (int)streaks[i].y;

		for (int k = (y0 < 0 ? -y0 : 0); k < len && y0 + k < H; k++) {
			int32_t x16 = (int32_t)((streaks[i].x - k * 0.12f) * 256);
			uint32_t a = streaks[i].a * (k + 1) / len;	/* it fades upwards */

			dot(px, x16 >> 8, y0 + k, c, a * (256 - (x16 & 255)) >> 8);
			dot(px, (x16 >> 8) + 1, y0 + k, c, a * (x16 & 255) >> 8);
		}
	}
	for (int i = 0; i < n_drops; i++) {
		float r = rest[i].r * (rest[i].grow < 1 ? smooth(0, 1, rest[i].grow) : 1);

		draw_drop(px, &drops[clampi((int)(r + 0.5f), 1, R_MAX)][rest[i].shape], (int)rest[i].x, (int)rest[i].y);
	}
	for (int i = 0; i < n_run; i++)
		draw_drop(px, &drops[clampi((int)(run[i].r + 0.5f), 1, R_MAX)][run[i].v > 25 ? 2 : 0],
			  (int)run[i].x, (int)run[i].y);
}

/* ---- the storm ------------------------------------------------------------------------------ */

static float flash, next_flash, again;
static float bolt_x[H];
static int bolt_end;

static void strike(float x)
{
	float at = x, lean = rndf(-0.5f, 0.5f);

	bolt_end = (int)rndf(280, 460);
	for (int y = 0; y < bolt_end; ) {	/* pieces of straight lines, broken */
		int len = (int)rndf(9, 34);
		float dx = rndf(-1.5f, 1.5f) + lean;

		for (int k = 0; k < len && y < bolt_end; k++, y++)
			bolt_x[y] = at += dx;
	}
	flash = 1;
	again = rndf(0, 1) < 0.6f ? rndf(0.12f, 0.25f) : 0;
	next_flash = rndf(4, 9);
}

static void step_storm(float dt)
{
	flash -= dt * 2.6f * (flash > 0.5f ? 2 : 1);
	if (flash < 0)
		flash = 0;
	if (again > 0 && (again -= dt) <= 0)	/* a second flash, right after */
		flash = 0.8f;
	if ((next_flash -= dt) < 0)
		strike(rndf(120, W - 120));
}

static void light_storm(void)		/* the clouds lit from inside */
{
	int32_t cx = (int32_t)(bolt_x[0] / STEP);

	if (flash < 0.02f)
		return;
	for (int y = 0; y < LH; y++) {
		uint16_t *p = lo[y][0];

		for (int x = 0; x < LW; x++, p += 3) {
			int32_t d = abs(x - cx) + y / 2;
			uint32_t v = (uint32_t)(flash * 120 * 40 / (40 + d)) * (110 + cover[y][x]) >> 8;

			p[0] = (uint16_t)clampi(p[0] + v * 175, 0, 65280);
			p[1] = (uint16_t)clampi(p[1] + v * 185, 0, 65280);
			p[2] = (uint16_t)clampi(p[2] + v * 256, 0, 65280);
		}
	}
}

static void draw_bolt(uint32_t *px)
{
	if (flash < 0.3f)
		return;
	for (int y = 0; y < bolt_end; y++) {
		float thin = 1 - 0.65f * y / bolt_end;

		for (int k = -13; k <= 13; k++) {
			float d = fabsf(k + (int)bolt_x[y] - bolt_x[y]);
			float core = 1 - smooth(1.3f * thin, 2.4f * thin, d), halo = 0.42f * expf(-d / 4.5f) * thin;

			dot(px, (int)bolt_x[y] + k, y, 0xa9b4ff, (uint32_t)(256 * halo * flash));
			dot(px, (int)bolt_x[y] + k, y, 0xffffff, (uint32_t)(256 * core * fminf(1, flash * 1.3f)));
		}
	}
}

/* ---- the snow ------------------------------------------------------------------------------- */

#define MAX_FLAKES	150
#define FLAKE_R		9
static struct { float x, y, r, v, sway, push; } flakes[MAX_FLAKES];
static uint8_t flake_px[FLAKE_R][2 * FLAKE_R + 1][2 * FLAKE_R + 1];
static int n_flakes;
#define MAX_LEDGES	12
static struct { int16_t x1, x2, y; } ledges[MAX_LEDGES];
static int n_ledges;
static float settled[MAX_LEDGES][W];	/* how deep the snow is on each, by column */

static void settle_again(void)		/* a little, already */
{
	memset(settled, 0, sizeof(settled));
	for (int i = 0; i < n_ledges; i++)
		for (int x = ledges[i].x1; x <= ledges[i].x2; x++) {
			float in = fminf(x - ledges[i].x1, ledges[i].x2 - x);

			settled[i][x] = (3.2f + 1.3f * sinf(x * 0.071f + i) + 0.8f * sinf(x * 0.19f + 2 * i)) *
				     smooth(4, 40, in);
		}
}

static void set_snow(int n)
{
	n_flakes = n;
	for (int r = 1; r < FLAKE_R; r++)
		for (int y = -FLAKE_R; y <= FLAKE_R; y++)
			for (int x = -FLAKE_R; x <= FLAKE_R; x++) {
				float d = sqrtf(x * x + y * y);

				flake_px[r][y + FLAKE_R][x + FLAKE_R] = (uint8_t)(255 * (1 - smooth(r * 0.45f, r + 0.6f, d)));
			}
	for (int i = 0; i < n; i++) {
		float z = rndf(0, 1);		/* how near */

		flakes[i].r = 1.3f + 6.2f * z * z;
		flakes[i].x = rndf(0, W);
		flakes[i].y = rndf(0, H);
		flakes[i].v = 26 + 70 * z;
		flakes[i].sway = rndf(0, 6.28f);
		flakes[i].push = 0;
	}
	settle_again();
}

static void step_snow(float dt)
{
	for (int i = 0; i < n_flakes; i++) {
		float y = flakes[i].y;

		flakes[i].sway += dt * (0.8f + flakes[i].r * 0.1f);
		flakes[i].y += flakes[i].v * dt;
		flakes[i].x += (sinf(flakes[i].sway) * 14 + 8 + flakes[i].push) * dt;
		flakes[i].push -= flakes[i].push * fminf(1, dt * 1.5f);
		if (flakes[i].r < 4)		/* the near ones fall in front */
			for (int k = 0; k < n_ledges; k++)
				if (y < ledges[k].y && flakes[i].y >= ledges[k].y && flakes[i].x > ledges[k].x1 + 14 &&
				    flakes[i].x < ledges[k].x2 - 14) {
					for (int d = -7; d <= 7; d++) {
						int x = (int)flakes[i].x + d;
						float *s = &settled[k][clampi(x, 0, W - 1)];

						if (*s < 8 * smooth(4, 40, fminf(x - ledges[k].x1, ledges[k].x2 - x)))
							*s += 0.5f * (1 - abs(d) / 8.0f);
					}
					flakes[i].y = H + 20;
				}
		if (flakes[i].y > H + 10) {
			flakes[i].y = -10;
			flakes[i].x = rndf(-30, W);
		}
		if (flakes[i].x > W + 10)
			flakes[i].x -= W + 20;
		else if (flakes[i].x < -10)
			flakes[i].x += W + 20;
	}
}

static void draw_snow(uint32_t *px)
{
	uint32_t white = night ? 0xc8d4e8 : 0xffffff;

	for (int i = 0; i < n_ledges; i++)
		for (int x = ledges[i].x1; x <= ledges[i].x2; x++) {
			int h = (int)settled[i][x];
			uint32_t part = (uint32_t)((settled[i][x] - h) * 256);

			for (int k = 0; k < h; k++)
				dot(px, x, ledges[i].y - 1 - k, k ? white : 0xdbe6f2, 250);
			dot(px, x, ledges[i].y - 1 - h, white, part);
		}
	for (int i = 0; i < n_flakes; i++) {
		int r = clampi((int)(flakes[i].r + 0.5f), 1, FLAKE_R - 1);
		int x0 = (int)flakes[i].x, y0 = (int)flakes[i].y;
		uint32_t a = r > 5 ? 96 : r > 3 ? 165 : 235;	/* the near ones are out of focus */

		for (int y = -r - 1; y <= r + 1; y++)
			for (int x = -r - 1; x <= r + 1; x++)
				dot(px, x0 + x, y0 + y, white, flake_px[r][y + FLAKE_R][x + FLAKE_R] * a >> 8);
	}
}

/* ---- the night ------------------------------------------------------------------------------ */

#define N_STARS		220
#define MOON_R		44
static struct { int16_t x, y; uint8_t size, a; float speed, phase; uint32_t c; } stars[N_STARS];
static uint32_t moon_px[2 * MOON_R + 3][2 * MOON_R + 3];
static uint8_t moon_a[2 * MOON_R + 3][2 * MOON_R + 3];
static int moon_x, moon_y;
static bool moon_up;
static struct { float x, y, vx, vy, t; } shooting;

static void set_stars(void)
{
	static const uint32_t tints[] = { 0xffffff, 0xffffff, 0xdfe9ff, 0xfff0dc, 0xcfdcff };

	for (int i = 0; i < N_STARS; i++) {
		float v = rndf(0, 1);

		stars[i].x = (int16_t)rndf(0, W);
		stars[i].y = (int16_t)(H * powf(rndf(0, 1), 1.3f));
		stars[i].size = v > 0.93f ? 3 : v > 0.62f ? 2 : 1;
		stars[i].a = (uint8_t)rndf(90, 235);
		stars[i].speed = rndf(0.6f, 2.6f);
		stars[i].phase = rndf(0, 6.28f);
		stars[i].c = tints[rnd() % 5];
	}
	shooting.t = -rndf(3, 6);
}

/* The moon as it is tonight: lit from the right while it grows (north of the tropics) */
static void set_moon(int x, int y, float phase)
{
	static const float seas[][4] = {	/* x, y, radius, depth */
		{ -0.32f, -0.30f, 0.34f, 0.20f }, { 0.24f, -0.34f, 0.24f, 0.17f }, { 0.36f, -0.02f, 0.24f, 0.16f },
		{ -0.46f, 0.14f, 0.30f, 0.16f }, { 0.02f, 0.06f, 0.18f, 0.08f }, { -0.14f, 0.46f, 0.20f, 0.10f },
		{ 0.18f, 0.70f, 0.09f, -0.13f }, { -0.60f, -0.02f, 0.05f, -0.10f },
	};
	float side = cosf(2 * (float)M_PI * phase);	/* the terminator: 1 new, -1 full */

	moon_x = x;
	moon_y = y;
	moon_up = true;
	for (int j = 0; j < 2 * MOON_R + 3; j++)
		for (int i = 0; i < 2 * MOON_R + 3; i++) {
			float u = (i - MOON_R - 1) / (float)MOON_R, v = (j - MOON_R - 1) / (float)MOON_R;
			float d = sqrtf(u * u + v * v), in = (1 - d) * MOON_R + 0.5f;

			moon_a[j][i] = 0;
			if (in <= 0)
				continue;
			float limb = sqrtf(fmaxf(0, 1 - v * v)), w = phase < 0.5f ? u : -u;
			/* lit past the terminator's ellipse, softly */
			float light = smooth(-0.09f, 0.09f, w - side * limb);
			float s = 0.97f - 0.16f * d * d * d;

			for (int k = 0; k < (int)(sizeof(seas) / sizeof(seas[0])); k++) {
				float dx = u - seas[k][0], dy = v - seas[k][1];

				s -= seas[k][3] * (1 - smooth(seas[k][2] * 0.5f, seas[k][2] * 1.15f, sqrtf(dx * dx + dy * dy)));
			}
			float b = 255 * s * (0.10f + 0.90f * light);

			moon_px[j][i] = (uint32_t)clampi((int)(b * 1.0f), 0, 255) << 16 |
					(uint32_t)clampi((int)(b * 0.985f), 0, 255) << 8 |
					(uint32_t)clampi((int)(b * 0.93f + 6 * (1 - light)), 0, 255);
			moon_a[j][i] = (uint8_t)(255 * fminf(in, 1) * (0.55f + 0.45f * light));
		}
	/* its light around */
	float bright = 0.5f - 0.5f * side;

	for (int j = 0; j < LH; j++)
		for (int i = 0; i < LW; i++) {
			float dx = i * STEP - x, dy = j * STEP - y, d = sqrtf(dx * dx + dy * dy);
			float k = (0.36f * expf(-d / 62) + 0.17f * expf(-d / 210)) * (0.25f + 0.75f * bright);

			add(base[j][i], 190 * k, 205 * k, 255 * k);
		}
}

static uint32_t open_at(int x, int y)	/* how much of the sky shows there, 0-256 */
{
	return 256 - cover[clampi((y + 2) / STEP, 0, LH - 1)][clampi((x + 2) / STEP, 0, LW - 1)];
}

static void draw_night(uint32_t *px)
{
	for (int i = 0; i < N_STARS; i++) {
		int x = stars[i].x, y = stars[i].y;
		float tw = 0.62f + 0.38f * sinf(now_t * stars[i].speed + stars[i].phase);
		uint32_t a = (uint32_t)(stars[i].a * tw) * open_at(x, y) >> 8;

		if (moon_up && (x - moon_x) * (x - moon_x) + (y - moon_y) * (y - moon_y) < (MOON_R + 6) * (MOON_R + 6))
			continue;
		dot(px, x, y, stars[i].c, a);
		if (stars[i].size > 1) {
			dot(px, x + 1, y, stars[i].c, a);
			dot(px, x, y + 1, stars[i].c, a);
			dot(px, x + 1, y + 1, stars[i].c, a);
		}
		if (stars[i].size > 2)		/* the brightest ones sparkle */
			for (int k = 1; k < 5; k++) {
				uint32_t b = a / (k * 2);

				dot(px, x - k, y, stars[i].c, b);
				dot(px, x + 1 + k, y, stars[i].c, b);
				dot(px, x, y - k, stars[i].c, b);
				dot(px, x, y + 1 + k, stars[i].c, b);
			}
	}
	if (moon_up)
		for (int j = 0; j < 2 * MOON_R + 3; j++)
			for (int i = 0; i < 2 * MOON_R + 3; i++)
				if (moon_a[j][i]) {
					int x = moon_x + i - MOON_R - 1, y = moon_y + j - MOON_R - 1;
					/* between the grid's points: the clouds pass smoothly */
					int gx = x >= 0 ? x / STEP : 0, gy = y >= 0 ? y / STEP : 0, fx = x & 3, fy = y & 3;

					if (gx >= LW - 1 || gy >= LH - 1)
						continue;
					uint32_t c = (cover[gy][gx] * (4 - fx) + cover[gy][gx + 1] * fx) * (4 - fy) +
						     (cover[gy + 1][gx] * (4 - fx) + cover[gy + 1][gx + 1] * fx) * fy;

					dot(px, x, y, moon_px[j][i], (moon_a[j][i] + 1) * (4096 - c) >> 12);
				}
	if (shooting.t > 0)
		for (int k = 0; k < 90; k++) {
			float f = k / 90.0f, fade = fminf(1, (0.7f - shooting.t) * 5) * fminf(1, shooting.t * 4);
			int x = (int)(shooting.x - shooting.vx * f * 0.16f), y = (int)(shooting.y - shooting.vy * f * 0.16f);

			dot(px, x, y, 0xffffff, (uint32_t)(230 * (1 - f) * fade) * open_at(x, y) >> 8);
			dot(px, x, y + 1, 0xffffff, (uint32_t)(110 * (1 - f) * fade) * open_at(x, y) >> 8);
		}
}

static void step_night(float dt)
{
	if (shooting.t <= 0) {
		if ((shooting.t += dt) >= 0) {
			shooting.x = rndf(W * 0.3f, W);
			shooting.y = rndf(0, 60);
			shooting.vx = -rndf(420, 620);
			shooting.vy = rndf(140, 260);
			shooting.t = 0.7f;
		}
		return;
	}
	shooting.x += shooting.vx * dt;
	shooting.y += shooting.vy * dt;
	if ((shooting.t -= dt) <= 0)
		shooting.t = -rndf(7, 16);
}

/* ---- the scenes ----------------------------------------------------------------------------- */

static void gradient(struct rgb top, struct rgb mid, struct rgb low)
{
	for (int y = 0; y < LH; y++) {
		float t = (float)y / (LH - 1);
		struct rgb c = t < 0.5f ? mixc(top, mid, t * 2) : mixc(mid, low, t * 2 - 1);

		for (int x = 0; x < LW; x++) {
			base[y][x][0] = (uint16_t)(c.r * 256);
			base[y][x][1] = (uint16_t)(c.g * 256);
			base[y][x][2] = (uint16_t)(c.b * 256);
		}
	}
}

#define C(r, g, b)	((struct rgb){ r, g, b })

static void scene_clear(bool clouds, float wind)
{
	/* warm near the sunrise and the sunset */
	float warm = 1 - smooth(0.02f, 0.17f, fminf(day_at, 1 - day_at));

	gradient(mixc(C(16, 82, 178), C(44, 58, 128), warm), mixc(C(44, 126, 214), C(190, 104, 112), warm),
		 mixc(C(110, 178, 232), C(250, 170, 98), warm));
	place_sun(560 + 150 * day_at, 96 - 34 * sinf(day_at * (float)M_PI), mixc(C(255, 232, 176), C(255, 170, 92), warm),
		  1 + 0.4f * warm);
	/* the lens's reflections, across from the sun */
	for (int i = 0; i < 6; i++) {
		static const struct { float at, r, a; struct rgb c; } g[] = {
			{ 0.46f, 17, 0.10f, { 255, 236, 200 } }, { 0.66f, 34, 0.055f, { 170, 220, 255 } },
			{ 1.04f, 11, 0.12f, { 255, 214, 170 } }, { 1.22f, 52, 0.045f, { 190, 255, 226 } },
			{ 1.46f, 24, 0.07f, { 255, 190, 200 } }, { 1.74f, 74, 0.04f, { 200, 214, 255 } },
		};

		bokeh(sun_x + (300 - sun_x) * g[i].at, sun_y + (268 - sun_y) * g[i].at, g[i].r, g[i].c,
		      clouds ? g[i].a * 0.6f : g[i].a);
	}
	if (!clouds)
		return;
	set_layer(0, 118, 176, 0.96f, mixc(C(126, 150, 182), C(132, 92, 116), warm),
		  mixc(C(255, 255, 255), C(255, 214, 176), warm), 2.2f * wind, 20, 200, 232, 0.55f, 1.15f);
	set_layer(1, 150, 215, 0.55f, mixc(C(170, 194, 220), C(170, 110, 120), warm),
		  mixc(C(255, 255, 255), C(255, 190, 150), warm), 4.2f * wind, 84, 130, 190, 0.35f, 0.9f);
}

static void scene_night(bool clouds, float wind)
{
	gradient(C(4, 8, 24), C(13, 24, 62), C(34, 52, 104));
	set_stars();
	set_moon(650, 78, moon_at);
	if (clouds) {
		set_layer(0, 122, 190, 0.90f, C(18, 24, 48), C(92, 104, 142), 2.2f * wind, 20, 200, 232, 0.6f, 1.2f);
		set_layer(1, 150, 220, 0.5f, C(24, 30, 58), C(110, 122, 160), 4.0f * wind, 84, 130, 190, 0.4f, 1.0f);
	}
}

static void scene_rain(bool pour, bool storm)
{
	static const struct { float x, y, r, a; struct rgb c; } lights[] = {
		{ 66, 402, 30, 1, { 255, 168, 84 } }, { 104, 420, 22, .7f, { 255, 140, 70 } },
		{ 176, 446, 19, .9f, { 255, 92, 72 } }, { 205, 441, 15, .6f, { 255, 92, 72 } },
		{ 286, 396, 16, .8f, { 255, 206, 136 } }, { 352, 436, 30, .8f, { 110, 188, 255 } },
		{ 392, 418, 18, .5f, { 160, 210, 255 } }, { 470, 404, 21, 1, { 255, 178, 96 } },
		{ 556, 448, 26, .8f, { 255, 132, 74 } }, { 618, 398, 14, .7f, { 176, 214, 255 } },
		{ 700, 424, 32, .9f, { 255, 196, 118 } }, { 744, 442, 20, .7f, { 255, 170, 90 } },
		{ 24, 366, 13, .6f, { 150, 200, 255 } }, { 782, 380, 16, .8f, { 255, 116, 88 } },
	};

	if (storm)
		gradient(night ? C(9, 10, 24) : C(26, 29, 50), night ? C(20, 22, 44) : C(50, 55, 84),
			 night ? C(32, 34, 58) : C(76, 80, 108));
	else if (night)
		gradient(C(10, 15, 27), C(22, 31, 49), C(36, 46, 66));
	else if (pour)
		gradient(C(34, 47, 64), C(58, 76, 96), C(82, 101, 120));
	else
		gradient(C(46, 64, 86), C(76, 98, 122), C(104, 126, 148));
	for (size_t i = 0; i < sizeof(lights) / sizeof(lights[0]); i++)	/* the street, out of focus */
		bokeh(lights[i].x, lights[i].y, lights[i].r, lights[i].c,
		      lights[i].a * (night ? 0.34f : 0.13f));
	if (night)
		set_layer(0, 70, 190, 0.85f, C(8, 11, 20), C(50, 60, 84), storm ? 5 : 2.4f, 10, 170, 200, 0.18f, 0.72f);
	else
		set_layer(0, 70, 190, 0.85f, storm ? C(24, 26, 44) : C(46, 58, 76), storm ? C(92, 98, 130) : C(140, 158, 178),
			  storm ? 5 : 2.4f, 10, 170, 200, 0.18f, 0.72f);
	set_rain(pour || storm ? 300 : 230, pour || storm ? 11 : 8, pour || storm ? 105 : 60);
}

static void build(void)
{
	seed = 0x2bad5eed;
	memset(layers, 0, sizeof(layers));
	memset(&shooting, 0, sizeof(shooting));
	n_drops = n_run = n_streaks = n_flakes = 0;
	moon_up = false;
	flash = again = pulse = 0;
	next_flash = 1.2f;
	now_t = 0;
	switch (kind) {
	case SKY_CLEAR:
	case SKY_PARTLY:
	case SKY_WIND:
		if (night)
			scene_night(kind != SKY_CLEAR, kind == SKY_WIND ? 4 : 1);
		else
			scene_clear(kind != SKY_CLEAR, kind == SKY_WIND ? 4 : 1);
		break;
	case SKY_CLOUDY:
		if (night) {
			gradient(C(14, 19, 34), C(28, 36, 56), C(44, 54, 76));
			set_layer(0, 60, 200, 0.92f, C(20, 25, 40), C(82, 94, 120), 1.6f, 40, 150, 200, 0.7f, 1.4f);
			set_layer(1, 120, 220, 0.6f, C(16, 20, 34), C(96, 108, 134), 3.0f, 90, 100, 150, 0.5f, 1.3f);
		} else {
			gradient(C(78, 104, 136), C(110, 136, 166), C(140, 164, 188));
			set_layer(0, 60, 200, 0.92f, C(74, 90, 112), C(198, 210, 222), 1.6f, 40, 150, 200, 0.7f, 1.4f);
			set_layer(1, 120, 220, 0.62f, C(84, 100, 122), C(224, 232, 240), 3.0f, 90, 100, 150, 0.5f, 1.3f);
		}
		break;
	case SKY_FOG:
		if (night)
			gradient(C(24, 29, 40), C(46, 53, 66), C(38, 44, 56));
		else
			gradient(C(98, 112, 128), C(138, 150, 162), C(118, 130, 142));
		set_layer(0, 30, 210, 0.75f, night ? C(30, 36, 48) : C(104, 117, 132), night ? C(92, 101, 117) : C(205, 212, 219),
			  3.4f, 0, 74, 62, 1.5f, 2);
		set_layer(1, 70, 230, 0.6f, night ? C(40, 47, 60) : C(130, 142, 154), night ? C(98, 107, 122) : C(212, 219, 226),
			  -5.0f, 64, 50, 44, 1.5f, 2);
		break;
	case SKY_SNOW:
		if (night) {
			gradient(C(18, 26, 48), C(36, 48, 76), C(66, 80, 110));
			set_layer(0, 70, 210, 0.8f, C(22, 29, 50), C(84, 98, 128), 1.4f, 30, 160, 200, 0.2f, 0.85f);
		} else {
			gradient(C(66, 88, 116), C(102, 126, 154), C(146, 168, 190));
			set_layer(0, 70, 210, 0.8f, C(82, 102, 128), C(186, 202, 218), 1.4f, 30, 160, 200, 0.2f, 0.85f);
		}
		set_snow(MAX_FLAKES);
		break;
	default:
		scene_rain(kind == SKY_POUR, kind == SKY_THUNDER);
	}
}

/* ---- what the clock face calls ---------------------------------------------------------------- */

enum sky_kind sky_for(const char *c)
{
	static const struct { const char *name; enum sky_kind k; } names[] = {
		{ "sunny", SKY_CLEAR }, { "clear", SKY_CLEAR }, { "partlycloudy", SKY_PARTLY }, { "windy", SKY_WIND },
		{ "fog", SKY_FOG }, { "rainy", SKY_RAIN }, { "snowy-rainy", SKY_SNOW }, { "snowy", SKY_SNOW },
		{ "pouring", SKY_POUR }, { "hail", SKY_POUR }, { "lightning", SKY_THUNDER },
	};

	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (!strncmp(c, names[i].name, strlen(names[i].name)))
			return names[i].k;
	return SKY_CLOUDY;
}

void sky_set(enum sky_kind k, bool n, float sun, float moon)
{
	sun = sun < 0 ? 0 : sun > 1 ? 1 : sun;
	/* the sun and the moon move slowly: only when it shows */
	if (ready && k == kind && n == night && fabsf(sun - day_at) < 0.03f && fabsf(moon - moon_at) < 0.02f)
		return;
	if (!make_clouds())
		return;
	kind = k;
	night = n;
	day_at = sun;
	moon_at = moon;
	build();
	ready = true;
}

void sky_ledges(const int16_t (*l)[3], int n)
{
	n_ledges = n < MAX_LEDGES ? n : MAX_LEDGES;
	for (int i = 0; i < n_ledges; i++) {
		ledges[i].x1 = (int16_t)clampi(l[i][0], 0, W - 1);
		ledges[i].x2 = (int16_t)clampi(l[i][1], 0, W - 1);
		ledges[i].y = l[i][2];
	}
	settle_again();
}

void sky_step(float dt)
{
	if (!ready)
		return;
	dt = dt < 0 ? 0 : dt > 0.25f ? 0.25f : dt;
	now_t += dt;
	pulse -= dt * 0.9f;
	if (pulse < 0)
		pulse = 0;
	step_rain(dt);
	step_snow(dt);
	if (kind == SKY_THUNDER)
		step_storm(dt);
	if (moon_up)
		step_night(dt);
}

void sky_touch(int x, int y)
{
	if (n_run) {			/* a big drop, that runs from there */
		int k = 0;

		for (int i = 1; i < n_run; i++)
			if (run[i].y > run[k].y)
				k = i;
		run[k].x = x;
		run[k].y = y;
		run[k].r = 14;
		run[k].v = 0;
		run[k].want = 160;
		run[k].until = 1;
	}
	if (kind == SKY_THUNDER)
		strike(x);
	for (int i = 0; i < n_flakes; i++) {
		float dx = flakes[i].x - x, dy = flakes[i].y - y, d = sqrtf(dx * dx + dy * dy);

		if (d < 170)
			flakes[i].push += (dx < 0 ? -1 : 1) * 260 * (1 - d / 170);
	}
	pulse = 1;
	if (moon_up && shooting.t < -0.1f)
		shooting.t = -0.01f;
}

void sky_draw(uint32_t *px)
{
	bool sun = !night && (kind == SKY_CLEAR || kind == SKY_PARTLY || kind == SKY_WIND);

	if (!ready)
		return;
	memcpy(lo, base, sizeof(lo));
	memset(cover, 0, sizeof(cover));
	if (sun)
		draw_rays();
	for (int i = 0; i < 2; i++)
		if (layers[i].on)
			draw_layer(&layers[i]);
	if (kind == SKY_THUNDER)
		light_storm();
	bring_up(px);
	if (moon_up)
		draw_night(px);
	if (kind == SKY_THUNDER)
		draw_bolt(px);
	if (n_streaks || n_drops)
		draw_rain(px);
	if (n_flakes)
		draw_snow(px);
}
