/*
 * astro.c against published numbers (tests/test-stars.sh builds and runs it): the worked examples
 * of Jean Meeus, Astronomical Algorithms, the test cases of SGP4's own report and its revision,
 * and what everyone saw: a total eclipse, Jupiter against Saturn.
 */
#include "../userspace/clockface/astro.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define RAD	(M_PI / 180)
static int bad;

static void near(const char *what, double got, double want, double within)
{
	bool good = fabs(got - want) <= within;

	printf("%s %s: %.5f, expected %.5f (within %g)\n", good ? "ok  " : "FAIL", what, got, want, within);
	bad += !good;
}

static double ra(const double v[3])
{
	double a = atan2(v[1], v[0]) / RAD;

	return a < 0 ? a + 360 : a;
}

static double dec(const double v[3])
{
	return atan2(v[2], hypot(v[0], v[1])) / RAD;
}

static double between(const double a[3], const double b[3])
{
	double dot = 0, la = 0, lb = 0;

	for (int i = 0; i < 3; i++) {
		dot += a[i] * b[i];
		la += a[i] * a[i];
		lb += b[i] * b[i];
	}
	return acos(fmin(1, dot / sqrt(la * lb))) / RAD;
}

static void turn(double m[3][3], const double v[3], double o[3])
{
	for (int i = 0; i < 3; i++)
		o[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
}

static void from(double a, double d, double v[3])
{
	v[0] = cos(d * RAD) * cos(a * RAD);
	v[1] = cos(d * RAD) * sin(a * RAD);
	v[2] = sin(d * RAD);
}

static void sat(const char *name, const char *a, const char *b, double minutes, double x, double y, double z)
{
	struct sat s;
	double r[3] = { 0 };
	char what[80];

	if (!sat_read(&s, a, b) || !sat_at(&s, s.epoch + minutes / 1440, r)) {
		printf("FAIL %s: not read\n", name);
		bad++;
		return;
	}
	snprintf(what, sizeof(what), "%s after %g min: x", name, minutes);
	near(what, r[0], x, 0.01);
	near("  y", r[1], y, 0.01);
	near("  z", r[2], z, 0.01);
}

int main(void)
{
	double v[3], w[3], o[3], m[3][3], mag, jd, lst;
	const double lat = 38.921389 * RAD, lon = -77.065556 * RAD;
	struct sat s;

	near("1970", astro_jd(0), 2440587.5, 0);
	/* Meeus 12.a */
	near("sidereal time, 10 April 1987", astro_gmst(2446895.5) / RAD, 197.693195, 1e-4);
	/* 13.b: Venus over Washington, 19:21 UT */
	jd = 2446895.5 + (19 + 21 / 60.0) / 24;
	lst = astro_gmst(jd) + lon;
	from(347.3193375, -6.719892, v);
	astro_horizon(lat, lst, m);
	turn(m, v, o);
	near("its azimuth", fmod(atan2(o[0], o[1]) / RAD + 360, 360), 248.0337, 0.01);
	near("its height", asin(o[2]) / RAD, 15.1249, 0.01);
	/* 21.b: theta Persei, to 13.19 November 2028 */
	from(41.054063, 49.227750, v);
	astro_precess(2462088.69, m);
	turn(m, v, o);
	near("precession, ra", ra(o), 41.547214, 2e-4);
	near("precession, dec", dec(o), 49.348483, 2e-4);
	/* 25.a: the Sun, 13 October 1992 */
	astro_sun(2448908.5 - 69.2 / 86400, v);
	near("the Sun, ra", ra(v), 198.38083, 0.01);
	near("the Sun, dec", dec(v), -7.78507, 0.01);
	/* 47.a: the Moon, 12 April 1992 */
	astro_moon(2448724.5 - 69.2 / 86400, v);
	near("the Moon, ra", ra(v), 134.688470, 0.05);
	near("the Moon, dec", dec(v), 13.768368, 0.05);
	near("the Moon, km", sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 368409.7, 150);
	/* 33.a: Venus, 20 December 1992 */
	jd = 2448976.5;
	astro_planet(VENUS, jd, v, &mag);
	astro_precess(jd, m);
	turn(m, v, o);
	near("Venus, ra", ra(o), 316.17291, 0.05);
	near("Venus, dec", dec(o), -18.88802, 0.05);
	near("Venus, magnitude", mag, -4.3, 0.3);
	/* seen by all: Jupiter 0.1 degree from Saturn on 21 December 2020, 18:20 UT */
	jd = astro_jd(1608574800);
	astro_planet(JUPITER, jd, v, &mag);
	near("Jupiter, magnitude", mag, -2.0, 0.2);
	astro_planet(SATURN, jd, w, &mag);
	near("Saturn, magnitude", mag, 0.6, 0.3);
	near("Jupiter to Saturn", between(v, w), 0.10, 0.08);
	/* Mars at its brightest, against the Sun on 16 January 2025 */
	jd = astro_jd(1736995920);
	astro_planet(MARS, jd, v, &mag);
	astro_sun(jd, w);
	near("Mars, magnitude", mag, -1.4, 0.2);
	near("Mars, from the Sun", between(v, w), 176, 2);
	/* the total eclipse of 12 August 2026, in Burgos at 18:29 UT: the Moon right on the Sun */
	jd = astro_jd(1786559340);
	lst = astro_gmst(jd) - 3.70 * RAD;
	astro_moon(jd, v);
	astro_place(42.35 * RAD, lst, w);
	for (int i = 0; i < 3; i++)
		v[i] -= w[i];
	astro_sun(jd, w);
	near("eclipse: the Moon to the Sun", between(v, w), 0, 0.06);

	/* Spacetrack Report #3, and the revision's first case (to the metre and more there) */
	sat("report 3", "1 88888U          80275.98708465  .00073094  13844-3  66816-4 0    87",
	    "2 88888  72.8435 115.9689 0086731  52.6988 110.5714 16.05824518  1058", 0,
	    2328.96975262, -5995.22051338, 1719.97297192);
	sat("Vanguard 1", "1 00005U 58002B   00179.78495062  .00000023  00000-0  28098-4 0  4753",
	    "2 00005  34.2682 348.7242 1859667 331.7664  19.3264 10.82419157413667", 0,
	    7022.46529266, -1400.08296755, 0.03995155);
	sat("Vanguard 1", "1 00005U 58002B   00179.78495062  .00000023  00000-0  28098-4 0  4753",
	    "2 00005  34.2682 348.7242 1859667 331.7664  19.3264 10.82419157413667", 360,
	    -7154.03120202, -3783.17682504, -3536.19412294);
	near("an elements' day", (sat_read(&s, "1 25544U 98067A   26356.41438001  .00006286  00000+0  11819-3 0  9997",
					  "2 25544  51.6325  88.4731 0006733 155.1090 205.0224 15.49955939600937"), s.epoch),
	     astro_jd(1797933402.4), 1e-4);			/* 22 December 2026, 09:56:42 UTC */
	if (sat_read(&s, "1 25544U 98067A   26356.41438001  .00006286  00000+0  11819-3 0  9998",
		     "2 25544  51.6325  88.4731 0006733 155.1090 205.0224 15.49955939600937") ||
	    sat_read(&s, "", "") || sat_read(&s, "<html>", "404")) {
		printf("FAIL: broken elements are taken\n");
		bad++;
	}
	{	/* the shadow: behind the Earth, beside it, before it */
		const double sun[3] = { 1, 0, 0 }, in[3] = { -6800, 0, 0 }, side[3] = { -2000, 6700, 0 }, front[3] = { 6800, 0, 0 };

		if (sat_lit(in, sun) || !sat_lit(side, sun) || !sat_lit(front, sun)) {
			printf("FAIL: the Earth's shadow\n");
			bad++;
		}
	}
	printf("%s\n", bad ? "FAIL astro" : "PASS astro");
	return bad != 0;
}
