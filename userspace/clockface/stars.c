/*
 * stars: see stars.h.
 *
 * Everything is a direction, turned once into the window's own frame (right, up, ahead), then laid
 * flat by the stereographic projection, which keeps the constellations' shapes. The positions come
 * from astro.c, the stars and the figures from stars-data/catalogue.h. The Milky Way is soft: it's
 * worked out every 8 pixels and brought up to the screen's size with a little ordered noise.
 */
#include "stars.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "astro.h"
#include "gfx.h"
#include "stars-data/catalogue.h"

#define W	GFX_W
#define H	GFX_H
#define N(a)	((int)(sizeof(a) / sizeof((a)[0])))
#define RAD	((float)M_PI / 180)
#define SCALE	330.0f			/* pixels a radian, in the middle: STARS_PER_PX is its inverse */
#define CX	(W / 2.0f)
#define CY	(H / 2.0f)
#define MOON_R	15			/* five times too big, to show its phase */
#define TRACK	41			/* the station's way: a point every 15 s, */
#define TRACK_NOW 16			/* 4 minutes behind it, 6 ahead */
#define ORBIT_DAYS 10			/* its elements are good for that long */

struct pt {
	float x, y;
	bool ok;			/* before us, and over the horizon */
};

static double here_lat = 48.8566 * M_PI / 180, here_lon = 2.3522 * M_PI / 180;
static float look_az = 180, look_alt = 42;
static struct sat iss;
static bool have_iss;

/* the picture's: directions of J2000 and of date to the window's frame */
static float from_j2000[3][3], from_date[3][3];
static float horizon_up[3];		/* straight up, in the window's frame */
static struct pt star_at[N(named)], body_at[N_PLANETS], moon_at, iss_at, compass_at[8];
static struct { float x, y; int seen, all; } figure_at[N(con)];

void stars_place(double lat, double lon)
{
	here_lat = lat * M_PI / 180;
	here_lon = lon * M_PI / 180;
}

bool stars_orbit(const char *a, const char *b)
{
	return have_iss = a && b && sat_read(&iss, a, b);
}

void stars_look(float az, float alt)
{
	look_az = az;
	look_alt = alt;
}

/* ---- directions ------------------------------------------------------------------------------- */

static void product(double a[3][3], double b[3][3], double o[3][3])
{
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++)
			o[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
}

static void aim(double jd)
{
	double az = look_az * M_PI / 180, alt = look_alt * M_PI / 180, horizon[3][3], date[3][3], old[3][3], all[3][3];
	double window[3][3] = {			/* from east, north, up to right, up, ahead */
		{ cos(az), -sin(az), 0 },
		{ -sin(az) * sin(alt), -cos(az) * sin(alt), cos(alt) },
		{ sin(az) * cos(alt), cos(az) * cos(alt), sin(alt) },
	};

	astro_horizon(here_lat, astro_gmst(jd) + here_lon, horizon);
	product(window, horizon, date);
	astro_precess(jd, old);
	product(date, old, all);
	for (int i = 0; i < 3; i++) {
		horizon_up[i] = (float)window[i][2];
		for (int j = 0; j < 3; j++) {
			from_date[i][j] = (float)date[i][j];
			from_j2000[i][j] = (float)all[i][j];
		}
	}
}

static void turn(float m[3][3], const float v[3], float o[3])
{
	for (int i = 0; i < 3; i++)
		o[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
}

static void turnd(float m[3][3], const double v[3], float o[3])
{
	double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	float f[3] = { (float)(v[0] / l), (float)(v[1] / l), (float)(v[2] / l) };

	turn(m, f, o);
}

static float height(const float v[3])		/* the sine of its height over the horizon */
{
	return v[0] * horizon_up[0] + v[1] * horizon_up[1] + v[2] * horizon_up[2];
}

static struct pt lay(const float v[3])
{
	struct pt p = { 0 };

	if (v[2] > -0.3f) {
		float k = 2 * SCALE / (1 + v[2]);

		p.x = CX + k * v[0];
		p.y = CY - k * v[1];
		p.ok = height(v) > 0;
	}
	return p;
}

static void unpack(uint16_t ra, int16_t dec, float v[3])
{
	float a = ra * (2 * (float)M_PI / 65536), d = dec * ((float)M_PI / 2 / 32767);

	v[0] = cosf(d) * cosf(a);
	v[1] = cosf(d) * sinf(a);
	v[2] = sinf(d);
}

static bool inside(struct pt p, float margin)
{
	return p.ok && p.x >= margin && p.x < W - margin && p.y >= margin && p.y < H - margin;
}

/* ---- pixels ------------------------------------------------------------------------------------ */

static float smooth(float a, float b, float x)
{
	x = (x - a) / (b - a);
	x = x < 0 ? 0 : x > 1 ? 1 : x;
	return x * x * (3 - 2 * x);
}

struct rgb {
	float r, g, b;
};

static void light(uint32_t *px, int x, int y, struct rgb c, float k)	/* added to what's there */
{
	uint32_t p;
	int r, g, b;

	if (x < 0 || x >= W || y < 0 || y >= H || k <= 0.004f)
		return;
	p = px[y * W + x];
	r = (p >> 16 & 255) + (int)(c.r * k);
	g = (p >> 8 & 255) + (int)(c.g * k);
	b = (p & 255) + (int)(c.b * k);
	px[y * W + x] = 0xff000000u | (uint32_t)(r > 255 ? 255 : r) << 16 | (uint32_t)(g > 255 ? 255 : g) << 8 |
			(uint32_t)(b > 255 ? 255 : b);
}

/* a disc, and its glow when there's one */
static void disc(uint32_t *px, float x, float y, float r, struct rgb c, float k, float glow)
{
	float reach = glow > 0 ? r * 4.5f : r + 1;

	for (int j = (int)floorf(y - reach); j <= (int)ceilf(y + reach); j++)
		for (int i = (int)floorf(x - reach); i <= (int)ceilf(x + reach); i++) {
			float d = sqrtf((i - x) * (i - x) + (j - y) * (j - y)), in = r + 0.5f - d;
			float a = in <= 0 ? 0 : in >= 1 ? k : in * k;

			if (glow > 0 && a < k)
				a = fmaxf(a, glow * expf(-d * d / (r * r * 3.4f)) * (1 - smooth(reach * 0.7f, reach, d)));
			light(px, i, j, c, a);
		}
}

/* a line w pixels wide; dash: that many pixels on and off (0: whole), starting at *along */
static void line(uint32_t *px, struct pt a, struct pt b, float w, struct rgb c, float k, float dash, float *along)
{
	float dx = b.x - a.x, dy = b.y - a.y, len = sqrtf(dx * dx + dy * dy);
	bool flat = fabsf(dx) > fabsf(dy);
	float from = flat ? a.x : a.y, to = flat ? b.x : b.y, slope, tilt;
	int step = to > from ? 1 : -1, most = flat ? W : H;

	if (len < 0.5f)
		return;
	slope = flat ? dy / dx : dx / dy;
	tilt = (flat ? fabsf(dx) : fabsf(dy)) / len;	/* how far across is how far away */
	for (int i = (int)roundf(from); step > 0 ? i < to : i > to; i += step) {
		float mid = (flat ? a.y : a.x) + (i - from) * slope, at = fabsf(i - from) / tilt;

		if (i < 0 || i >= most)
			continue;
		if (dash > 0 && fmodf(at + (along ? *along : 0), 2 * dash) >= dash)
			continue;
		for (int m = (int)floorf(mid - w); m <= (int)ceilf(mid + w); m++) {
			float in = w / 2 + 0.5f - fabsf(m - mid) * tilt;

			if (in > 0)
				light(px, flat ? i : m, flat ? m : i, c, k * (in > 1 ? 1 : in));
		}
	}
	if (along)
		*along += len;
}

/* ---- the Milky Way ------------------------------------------------------------------------------ */

#define STEP	8
#define LW	(W / STEP + 1)
#define LH	(H / STEP + 1)

static float chance(int x, int y, int z)
{
	uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u;

	h = (h ^ (h >> 13)) * 1274126177u;
	return ((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}

static float cloudy(float x, float y, float z)		/* smooth chance, 0-1 */
{
	int i = (int)floorf(x), j = (int)floorf(y), k = (int)floorf(z);
	float u = smooth(0, 1, x - i), v = smooth(0, 1, y - j), w = smooth(0, 1, z - k), s = 0;

	for (int n = 0; n < 8; n++)
		s += chance(i + (n & 1), j + (n >> 1 & 1), k + (n >> 2)) * (n & 1 ? u : 1 - u) * (n & 2 ? v : 1 - v) *
		     (n & 4 ? w : 1 - w);
	return s;
}

/* how bright it is that way, 0-1: brightest towards the galaxy's middle, split there by its dust */
static float milky(const float v[3])			/* J2000 */
{
	static const float pole[3] = { -0.867666f, -0.198076f, 0.455984f }, centre[3] = { -0.054876f, -0.873437f, -0.483835f };
	float b = v[0] * pole[0] + v[1] * pole[1] + v[2] * pole[2];
	float l = v[0] * centre[0] + v[1] * centre[1] + v[2] * centre[2], n, wide, s;

	if (fabsf(b) > 0.42f)
		return 0;
	n = 0.6f * cloudy(v[0] * 6 + 20, v[1] * 6 + 20, v[2] * 6 + 20) +
	    0.4f * cloudy(v[0] * 15 + 40, v[1] * 15 + 40, v[2] * 15 + 40);
	wide = 0.105f + 0.035f * l;
	b += 0.05f * (n - 0.5f);
	s = expf(-b * b / (wide * wide)) * (0.62f + 0.38f * smooth(-0.6f, 1, l)) * (0.45f + 0.9f * n);
	if (l > 0)
		s *= 1 - 0.55f * smooth(0, 0.5f, l) * expf(-(b - 0.015f) * (b - 0.015f) / 0.0011f);
	return s;
}

static void draw_milky(uint32_t *px)
{
	static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
	static uint16_t lo[LH][LW];

	for (int j = 0; j < LH; j++)
		for (int i = 0; i < LW; i++) {
			float x = (i * STEP - CX) / (2 * SCALE), y = (CY - j * STEP) / (2 * SCALE), q = 1 / (1 + x * x + y * y);
			float v[3] = { 2 * x * q, 2 * y * q, 2 * q - 1 }, o[3];

			lo[j][i] = 0;
			if (height(v) < -0.05f)
				continue;
			for (int k = 0; k < 3; k++)	/* back to J2000 */
				o[k] = from_j2000[0][k] * v[0] + from_j2000[1][k] * v[1] + from_j2000[2][k] * v[2];
			lo[j][i] = (uint16_t)(milky(o) * 1023);
		}
	for (int y = 0; y < H; y++) {
		int j = y / STEP, fy = y % STEP;
		const uint16_t *a = lo[j], *b = lo[j + 1 < LH ? j + 1 : j];
		uint32_t *d = px + y * W;

		for (int i = 0; i < LW - 1; i++, d += STEP) {
			int p = a[i] * (STEP - fy) + b[i] * fy, q = a[i + 1] * (STEP - fy) + b[i + 1] * fy;

			if (!(p | q)) {
				for (int k = 0; k < STEP; k++)
					d[k] = 0xff000000u;
				continue;
			}
			for (int k = 0; k < STEP; k++) {
				int s = (p * (STEP - k) + q * k) >> 6;		/* 0-1023 */
				int n = bayer[y & 3][k & 3] * 64 + 32;

				d[k] = 0xff000000u | (uint32_t)((s * 34 + n) >> 10) << 16 | (uint32_t)((s * 39 + n) >> 10) << 8 |
				       (uint32_t)((s * 60 + n) >> 10);
			}
		}
	}
}

/* ---- what's in the sky --------------------------------------------------------------------------- */

/* where there's something already, for the labels: the screen in squares of 8 pixels */
#define CELL	8
static uint8_t taken[H / CELL][W / CELL];
#define FULL	100			/* nothing goes there */

static void take(float x1, float y1, float x2, float y2, int how)
{
	for (int j = (int)fmaxf(0, floorf(y1 / CELL)); j <= (int)floorf(y2 / CELL) && j < H / CELL; j++)
		for (int i = (int)fmaxf(0, floorf(x1 / CELL)); i <= (int)floorf(x2 / CELL) && i < W / CELL; i++)
			taken[j][i] = (uint8_t)(taken[j][i] + how > FULL ? FULL : taken[j][i] + how);
}

static struct rgb tint(int bv50)		/* a star's colour, from B-V * 50 + 25: blue, white, orange */
{
	static const struct rgb c[] = { { 178, 203, 255 }, { 208, 222, 255 }, { 250, 248, 255 }, { 255, 238, 208 },
					{ 255, 216, 168 }, { 255, 190, 132 } };
	float t = (bv50 - 12) / 20.0f;		/* one every 0.4 */
	int i;

	t = t < 0 ? 0 : t > N(c) - 1.001f ? N(c) - 1.001f : t;
	i = (int)t;
	t -= i;
	return (struct rgb){ c[i].r + (c[i + 1].r - c[i].r) * t, c[i].g + (c[i + 1].g - c[i].g) * t,
			     c[i].b + (c[i + 1].b - c[i].b) * t };
}

static float size_of(float mag)
{
	return fmaxf(0.72f, 3.5f - 0.62f * mag);
}

static void draw_figures(uint32_t *px)
{
	const struct rgb blue = { 62, 86, 140 };

	for (int i = 0; i < N(con); i++) {
		bool known = con[i].rank < 3;
		float sx = 0, sy = 0;

		figure_at[i].seen = figure_at[i].all = 0;
		for (int s = con[i].first; s < con[i].first + con[i].n; s++) {
			float a[3], b[3], va[3], vb[3], len, gap;
			struct pt p, q;

			unpack(seg[s].ra1, seg[s].dec1, a);
			unpack(seg[s].ra2, seg[s].dec2, b);
			turn(from_j2000, a, va);
			turn(from_j2000, b, vb);
			p = lay(va);
			q = lay(vb);
			figure_at[i].all += 2;
			if (inside(p, 12)) {
				figure_at[i].seen++;
				sx += p.x;
				sy += p.y;
			}
			if (inside(q, 12)) {
				figure_at[i].seen++;
				sx += q.x;
				sy += q.y;
			}
			if (va[2] <= -0.2f || vb[2] <= -0.2f || (!p.ok && !q.ok) || (p.x < 0 && q.x < 0) ||
			    (p.x >= W && q.x >= W) || (p.y < 0 && q.y < 0) || (p.y >= H && q.y >= H))
				continue;
			len = hypotf(q.x - p.x, q.y - p.y);
			gap = len > 26 ? 7 : len > 12 ? 4 : 0;	/* the stars stay alone */
			if (gap > 0) {
				float gx = (q.x - p.x) * gap / len, gy = (q.y - p.y) * gap / len;

				p.x += gx;
				p.y += gy;
				q.x -= gx;
				q.y -= gy;
			}
			line(px, p, q, 1, blue, known ? 1 : 0.5f, 0, NULL);
			for (float t = 0; t <= len; t += CELL) {
				float x = p.x + (q.x - p.x) * t / len, y = p.y + (q.y - p.y) * t / len;

				take(x, y, x, y, 2);
			}
		}
		if (figure_at[i].seen) {
			figure_at[i].x = sx / figure_at[i].seen;
			figure_at[i].y = sy / figure_at[i].seen;
		}
	}
}

static void draw_stars(uint32_t *px)
{
	int name = 0;				/* both lists go from the brightest */

	for (int i = 0; i < N(cat); i++) {
		float mag = cat[i].mag / 25.0f - 2, v[3], o[3], k;
		struct pt p;

		unpack(cat[i].ra, cat[i].dec, v);
		turn(from_j2000, v, o);
		p = lay(o);
		if (name < N(named) && named[name].star == i)
			star_at[name++] = p;
		if (!inside(p, -6))
			continue;
		k = mag < 2.4f ? 1 : fmaxf(0.34f, 1 - (mag - 2.4f) * 0.25f);
		disc(px, p.x, p.y, size_of(mag), tint(cat[i].bv), k, mag < 1.7f ? 0.42f : 0);
		if (mag < 3.4f)
			take(p.x - 3, p.y - 3, p.x + 3, p.y + 3, 6);
	}
}

static void draw_planets(uint32_t *px, double jd)
{
	static const struct rgb colours[] = { { 240, 226, 208 }, { 255, 250, 232 }, { 255, 150, 100 }, { 255, 236, 205 },
					      { 255, 226, 160 } };

	for (int i = 0; i < N_PLANETS; i++) {
		double v[3], mag;
		float o[3];

		astro_planet(i, jd, v, &mag);
		turnd(from_j2000, v, o);
		body_at[i] = lay(o);
		if (mag > 2.5)			/* Mercury, lost in the Sun's light */
			body_at[i].ok = false;
		if (!inside(body_at[i], -6))
			continue;
		disc(px, body_at[i].x, body_at[i].y, size_of(fmaxf(-1.4f, (float)mag)), colours[i], 1, 0.42f);
		take(body_at[i].x - 6, body_at[i].y - 6, body_at[i].x + 6, body_at[i].y + 6, 20);
	}
}

/* a little further on the sphere from v towards w: which way that is on the screen */
static void towards(const float v[3], const float w[3], float *x, float *y)
{
	float along = v[0] * w[0] + v[1] * w[1] + v[2] * w[2], o[3], len;
	struct pt a = lay(v), b;

	for (int i = 0; i < 3; i++)
		o[i] = v[i] + 0.02f * (w[i] - along * v[i]);
	len = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
	for (int i = 0; i < 3; i++)
		o[i] /= len;
	b = lay(o);
	len = fmaxf(1e-4f, hypotf(b.x - a.x, b.y - a.y));
	*x = (b.x - a.x) / len;
	*y = (b.y - a.y) / len;
}

static void draw_moon(uint32_t *px, double jd)
{
	static const float seas[][4] = {	/* x, y, radius, depth: as in sky.c */
		{ -0.32f, -0.30f, 0.34f, 0.24f }, { 0.24f, -0.34f, 0.24f, 0.20f }, { 0.36f, -0.02f, 0.24f, 0.19f },
		{ -0.46f, 0.14f, 0.30f, 0.19f }, { -0.14f, 0.46f, 0.20f, 0.12f },
	};
	double r[3], us[3], sun[3];
	const float north[3] = { 0, 0, 1 };
	float v[3], s[3], n[3], sx, sy, nx, ny, side, full;

	astro_moon(jd, r);
	astro_place(here_lat, astro_gmst(jd) + here_lon, us);
	for (int i = 0; i < 3; i++)		/* from here, not from the Earth's middle: up to a degree */
		r[i] -= us[i];
	astro_sun(jd, sun);
	turnd(from_date, r, v);
	turnd(from_date, sun, s);
	turn(from_date, north, n);
	moon_at = lay(v);
	if (!inside(moon_at, -MOON_R * 3))
		return;
	side = v[0] * s[0] + v[1] * s[1] + v[2] * s[2];	/* 1 new, -1 full */
	full = 0.5f - 0.5f * side;
	towards(v, s, &sx, &sy);
	towards(v, n, &nx, &ny);
	for (int j = (int)moon_at.y - 56; j <= (int)moon_at.y + 56; j++)
		for (int i = (int)moon_at.x - 56; i <= (int)moon_at.x + 56; i++) {
			float x = (i - moon_at.x) / MOON_R, y = (j - moon_at.y) / MOON_R, d = sqrtf(x * x + y * y);
			float in = (1 - d) * MOON_R + 0.5f, a, b, limb, lit, shade;
			uint32_t *p = &px[j * W + i];

			if (i < 0 || i >= W || j < 0 || j >= H)
				continue;
			if (in < 1)			/* its light around */
				light(px, i, j, (struct rgb){ 150, 160, 190 },
				      0.55f * full * expf(-fmaxf(0, d - 1) * 2.4f) * (1 - smooth(2.6f, 3.7f, d)));
			if (in <= 0)
				continue;
			a = x * sx + y * sy;		/* towards the Sun, and across */
			b = x * -sy + y * sx;
			limb = sqrtf(fmaxf(0, 1 - b * b));
			lit = smooth(-0.10f, 0.10f, a - side * limb);
			shade = 0.96f - 0.14f * d * d * d;
			a = x * -ny + y * nx;		/* its right and its south, for its seas */
			b = -(x * nx + y * ny);
			for (int k = 0; k < N(seas); k++) {
				float q = hypotf(a - seas[k][0], b - seas[k][1]) / seas[k][2];

				shade -= seas[k][3] * (1 - smooth(0.5f, 1.15f, q));
			}
			shade *= 0.055f + 0.945f * lit;
			in = in > 1 ? 1 : in;
			*p = 0xff000000u | (uint32_t)((*p >> 16 & 255) * (1 - in) + 250 * shade * in) << 16 |
			     (uint32_t)((*p >> 8 & 255) * (1 - in) + 247 * shade * in) << 8 |
			     (uint32_t)((*p & 255) * (1 - in) + 236 * shade * in);
		}
	take(moon_at.x - MOON_R - 2, moon_at.y - MOON_R - 2, moon_at.x + MOON_R + 2, moon_at.y + MOON_R + 2, FULL);
}

/* ---- the station ---------------------------------------------------------------------------------- */

/* where it is, of date and from here; its height is the sine; false: no orbit, or an old one */
static bool station_at(double jd, double v[3], float *up, bool *lit)
{
	double r[3], us[3], sun[3], h[3][3], lst = astro_gmst(jd) + here_lon, len;

	if (!have_iss || fabs(jd - iss.epoch) > ORBIT_DAYS || !sat_at(&iss, jd, r))
		return false;
	if (lit) {
		astro_sun(jd, sun);
		*lit = sat_lit(r, sun);
	}
	astro_place(here_lat, lst, us);
	for (int i = 0; i < 3; i++)
		v[i] = r[i] - us[i];
	len = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	astro_horizon(here_lat, lst, h);
	*up = (float)((h[2][0] * v[0] + h[2][1] * v[1] + h[2][2] * v[2]) / len);
	return true;
}

static float azimuth(double jd, const double v[3])	/* degrees */
{
	double h[3][3], az;

	astro_horizon(here_lat, astro_gmst(jd) + here_lon, h);
	az = atan2(h[0][0] * v[0] + h[0][1] * v[1], h[1][0] * v[0] + h[1][1] * v[1] + h[1][2] * v[2]) * 180 / M_PI;
	return (float)(az < 0 ? az + 360 : az);
}

static bool dark(double jd)			/* the Sun 5 degrees down: the station shows */
{
	double sun[3], h[3][3];

	astro_sun(jd, sun);
	astro_horizon(here_lat, astro_gmst(jd) + here_lon, h);
	return h[2][0] * sun[0] + h[2][1] * sun[1] + h[2][2] * sun[2] < -0.087;
}

void stars_station(double t, struct stars_station *s)
{
	static struct { double t, next, lat, lon, epoch; } was;	/* the search, once a pass */
	double jd = astro_jd(t), v[3];
	float up;
	bool lit;

	memset(s, 0, sizeof(*s));
	if (!station_at(jd, v, &up, &lit))
		return;
	s->known = true;
	s->lit = lit;
	s->alt = asinf(up) / RAD;
	s->az = azimuth(jd, v);
	if (up > 0) {
		float most = -1;

		s->up = true;
		for (int way = -1; way <= 1; way += 2)
			for (int k = 0; k < 90; k++) {	/* 15 minutes each way, by 10 seconds */
				double at = t + way * k * 10;

				if (!station_at(astro_jd(at), v, &up, NULL) || up <= 0)
					break;
				if (way > 0)
					s->sets = at;
				if (up > most) {
					most = up;
					s->top_alt = asinf(up) / RAD;
					s->top_az = azimuth(astro_jd(at), v);
				}
			}
		return;
	}
	if (was.t && t >= was.t && t < was.t + 3600 && (!was.next || t < was.next) && was.lat == here_lat &&
	    was.lon == here_lon && was.epoch == iss.epoch) {
		s->next = was.next;
		return;
	}
	for (double at = t; at < t + 14 * 3600 && !s->next; at += 30)
		if (station_at(astro_jd(at), v, &up, &lit) && up > 0.174f && lit && dark(astro_jd(at)))
			s->next = at;
	was.t = t;
	was.next = s->next;
	was.lat = here_lat;
	was.lon = here_lon;
	was.epoch = iss.epoch;
}

static void draw_station(uint32_t *px, double t)
{
	const struct rgb bright = { 120, 240, 198 }, dim = { 96, 120, 118 }, white = { 226, 255, 245 };
	struct pt way[TRACK];
	bool lit = false, now = false;
	float along = 0;

	iss_at.ok = false;
	for (int i = 0; i < TRACK; i++) {
		double v[3], jd = astro_jd(t + (i - TRACK_NOW) * 15);
		float up, o[3];
		bool l;

		way[i].ok = false;
		if (!station_at(jd, v, &up, &l))
			return;
		if (i == TRACK_NOW) {
			lit = l;
			now = up > 0;
		}
		turnd(from_date, v, o);
		way[i] = lay(o);
	}
	if (!now)
		return;
	for (int i = 0; i + 1 < TRACK; i++) {
		struct pt a = way[i], b = way[i + 1];

		if (!a.ok || !b.ok)
			continue;
		if (i < TRACK_NOW)
			line(px, a, b, 1.6f, lit ? bright : dim, 0.12f + 0.7f * i / TRACK_NOW, 0, NULL);
		else
			line(px, a, b, 1.4f, lit ? bright : dim, 0.42f, 9, &along);
		take(a.x - 2, a.y - 2, a.x + 2, a.y + 2, 4);
	}
	iss_at = way[TRACK_NOW];
	if (inside(iss_at, -10)) {
		disc(px, iss_at.x, iss_at.y, lit ? 3.8f : 3, lit ? white : dim, 1, lit ? 0.5f : 0);
		take(iss_at.x - 7, iss_at.y - 7, iss_at.x + 7, iss_at.y + 7, FULL);
	}
}

/* ---- the picture ------------------------------------------------------------------------------------ */

/* darker near the horizon, black under it, and black where the time is */
static void close_down(uint32_t *px, const int16_t keep[4])
{
	const float soft = 26;

	for (int y = 0; y < H; y++) {
		float b = (CY - y) / (2 * SCALE);
		bool low = false;
		int from = W, to = 0;

		for (int side = 0; side < 2; side++) {	/* the corners are the lowest, or the middle is */
			float a = (side ? 0 : CX) / (2 * SCALE), q = 1 / (1 + a * a + b * b);

			low |= 2 * b * q * horizon_up[1] + (2 * q - 1) * horizon_up[2] < 0.10f;
		}
		if (keep && y > keep[1] - soft && y < keep[3] + soft) {
			from = keep[0] - (int)soft < 0 ? 0 : keep[0] - (int)soft;
			to = keep[2] + (int)soft > W ? W : keep[2] + (int)soft;
		}
		if (low) {
			from = 0;
			to = W;
		}
		for (int x = from; x < to; x++) {
			float k = 1;
			uint32_t *p = &px[y * W + x];

			if (low) {
				float a = (x - CX) / (2 * SCALE), q = 1 / (1 + a * a + b * b);

				k = smooth(0, 0.10f, 2 * b * q * horizon_up[1] + (2 * q - 1) * horizon_up[2]);
			}
			if (keep) {
				float dx = fmaxf(0, fmaxf(keep[0] - x, x - keep[2])), dy = fmaxf(0, fmaxf(keep[1] - y, y - keep[3]));

				k *= smooth(0, soft, sqrtf(dx * dx + dy * dy));
			}
			if (k < 1)
				*p = 0xff000000u | (uint32_t)((*p >> 16 & 255) * k) << 16 | (uint32_t)((*p >> 8 & 255) * k) << 8 |
				     (uint32_t)((*p & 255) * k);
		}
	}
}

void stars_draw(uint32_t *px, double t, const int16_t keep[4])
{
	double jd = astro_jd(t);

	aim(jd);
	memset(taken, 0, sizeof(taken));
	draw_milky(px);
	draw_figures(px);
	draw_stars(px);
	draw_planets(px, jd);
	draw_moon(px, jd);
	draw_station(px, t);
	close_down(px, keep);
	if (keep)
		take(keep[0] - 6, keep[1] - 6, keep[2] + 6, keep[3] + 6, FULL);
	for (int i = 0; i < 8; i++) {
		float az = i * 45 * RAD, v[3], w[3] = { sinf(az), cosf(az), 0 };	/* east, north */
		float a = look_az * RAD, h = look_alt * RAD;

		v[0] = cosf(a) * w[0] - sinf(a) * w[1];
		v[2] = sinf(a) * w[0] + cosf(a) * w[1];
		v[1] = -sinf(h) * v[2];
		v[2] *= cosf(h);
		compass_at[i] = lay(v);
		compass_at[i].ok = v[2] > 0.1f;
	}
}

/* ---- the names --------------------------------------------------------------------------------------- */

static struct { int x1, y1, x2, y2; } own = { 0, 0, -1, -1 };	/* the cells of what's being named: beside it is fine */

static int cost(float x, float y, float w, float h)	/* of a text there; FULL or more: no */
{
	int sum = 0;

	if (x < 6 || y < 4 || x + w > W - 6 || y + h > H - 4)
		return FULL;
	for (int j = (int)(y / CELL); j <= (int)((y + h) / CELL) && j < H / CELL; j++)
		for (int i = (int)(x / CELL); i <= (int)((x + w) / CELL) && i < W / CELL; i++)
			if (i < own.x1 || i > own.x2 || j < own.y1 || j > own.y2)
				sum += taken[j][i];
	return sum;
}

/* next to something: right, left, under, over, then the corners; the last one chosen again if it can */
static bool beside(struct pt p, float off, float w, float h, int8_t *was, float *x, float *y)
{
	static const int8_t spots[][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
	int best = -1;
	float least = FULL, mine = off - 4;

	own.x1 = (int)floorf((p.x - mine) / CELL), own.x2 = (int)floorf((p.x + mine) / CELL);
	own.y1 = (int)floorf((p.y - mine) / CELL), own.y2 = (int)floorf((p.y + mine) / CELL);
	for (int i = 0; i < N(spots); i++) {
		float dx = spots[i][0], dy = spots[i][1], far = dx && dy ? off * 0.75f : off;
		float bx = p.x + dx * far - (dx > 0 ? 0 : dx < 0 ? w : w / 2);
		float by = p.y + dy * far - (dy > 0 ? 0 : dy < 0 ? h : h / 2);
		float c = cost(bx - 2, by - 2, w + 4, h + 4) + i * 0.4f - (*was == i ? 5 : 0);

		if (c < least) {
			least = c;
			best = i;
			*x = bx;
			*y = by;
		}
	}
	own.x2 = own.x1 - 1;
	*was = (int8_t)best;
	return best >= 0;
}

/* a constellation's: near its middle, where there's the most room */
static bool within(float cx, float cy, float w, float h, int8_t was[2], float *x, float *y)
{
	float least = 26;			/* rather no name than one across its stars */
	int8_t now[2] = { 127, 127 };

	for (int j = -8; j <= 8; j++)
		for (int i = -6; i <= 6; i++) {
			float bx = cx + i * 12 - w / 2, by = cy + j * 8 - h / 2;
			float c = cost(bx - 2, by - 2, w + 4, h + 4) * 1.5f + hypotf(i * 12, j * 8) / 7 -
				  (was[0] == i && was[1] == j ? 4 : 0);

			if (c < least) {
				least = c;
				now[0] = (int8_t)i;
				now[1] = (int8_t)j;
				*x = bx;
				*y = by;
			}
		}
	was[0] = now[0];
	was[1] = now[1];
	return now[0] != 127;
}

int stars_labels(struct stars_label *out, int max, int (*width)(const char *text, enum stars_kind kind))
{
	static const char *const planets[] = { "Mercure", "Vénus", "Mars", "Jupiter", "Saturne" };
	static const char *const compass[] = { "N", "NE", "E", "SE", "S", "SO", "O", "NO" };
	static int8_t was_iss, was_moon, was_planet[N_PLANETS], was_star[N(named)], was_figure[N(con)][2];
	int n = 0;
	float x, y, w;

#define PUT(what, sort, h) do {								\
		out[n++] = (struct stars_label){ what, sort, (int16_t)lroundf(x), (int16_t)lroundf(y + (h) / 2) };	\
		take(x - 4, y - 3, x + w + 4, y + (h) + 3, FULL);				\
	} while (0)
	for (int i = 0; i < 8 && n < max; i++)
		if (compass_at[i].ok && compass_at[i].x > 14 && compass_at[i].x < W - 14 && compass_at[i].y < H + 34) {
			w = width(compass[i], STAR_COMPASS);
			x = compass_at[i].x - w / 2;
			y = fminf(compass_at[i].y - 16, H - 18);
			if (cost(x, y, w, 10) < FULL)
				PUT(compass[i], STAR_COMPASS, 10);
		}
	if (n < max && inside(iss_at, 4)) {
		w = width("ISS", STAR_STATION);
		if (beside(iss_at, 11, w, 13, &was_iss, &x, &y))
			PUT("ISS", STAR_STATION, 13);
	}
	if (n < max && inside(moon_at, 0)) {
		w = width("Lune", STAR_MOON);
		if (beside(moon_at, MOON_R + 7, w, 12, &was_moon, &x, &y))
			PUT("Lune", STAR_MOON, 12);
	}
	for (int i = 0; i < N_PLANETS && n < max; i++)
		if (inside(body_at[i], 4)) {
			w = width(planets[i], STAR_PLANET);
			if (beside(body_at[i], 11, w, 12, &was_planet[i], &x, &y))
				PUT(planets[i], STAR_PLANET, 12);
		}
	for (int i = 0; i < N(named) && n < max; i++)
		if (inside(star_at[i], 8)) {
			w = width(named[i].name, STAR_STAR);
			if (beside(star_at[i], 9, w, 11, &was_star[i], &x, &y))
				PUT(named[i].name, STAR_STAR, 11);
		}
	for (int i = 0; i < N(con) && n < max; i++) {
		if (con[i].rank > 2 || figure_at[i].seen * 10 < figure_at[i].all * 6)
			continue;
		w = width(con[i].name, STAR_FIGURE);
		if (within(figure_at[i].x, figure_at[i].y, w, 10, was_figure[i], &x, &y))
			PUT(con[i].name, STAR_FIGURE, 10);
	}
#undef PUT
	return n;
}
