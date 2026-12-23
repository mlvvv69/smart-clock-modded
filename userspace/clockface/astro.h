/*
 * astro: where things are in the sky: the planets, the Moon, the Sun and the space station, for
 * a time and a place. Good to a few hundredths of a degree (a tenth for the planets), from the
 * clock alone; only the station needs its orbit from the internet, less than ten days old.
 *
 * Directions are vectors of the equator's frame: x to the spring point, z to the north pole;
 * "of date" (the equator of that day) or J2000, the star catalogue's.
 */
#ifndef CLOCK_ASTRO_H
#define CLOCK_ASTRO_H

#include <stdbool.h>

double astro_jd(double unix_s);			/* the Julian day */
double astro_gmst(double jd);			/* Greenwich's sidereal time, radians */
void astro_precess(double jd, double m[3][3]);	/* J2000 to the equator of date */

/* Where someone stands: from the Earth's centre, km, of date. lst: the sidereal time there */
void astro_place(double lat, double lst, double r[3]);
/* Of date to that place's horizon: x east, y north, z up */
void astro_horizon(double lat, double lst, double m[3][3]);

void astro_sun(double jd, double v[3]);		/* its direction, of date */
void astro_moon(double jd, double r[3]);	/* from the Earth's centre, km, of date */

enum { MERCURY, VENUS, MARS, JUPITER, SATURN, N_PLANETS };
void astro_planet(int planet, double jd, double v[3], double *mag);	/* its direction, J2000 */

/* A satellite near the Earth, by SGP4, the model its two-line elements are made for */
struct sat {
	double epoch;				/* the elements' day, as a Julian day */
	double no, ecc, inc, node, argp, mo, bstar;
	bool simple;
	double con41, cc1, cc4, cc5, d2, d3, d4, delmo, eta, argpdot, omgcof, sinmao, t2cof, t3cof,
	       t4cof, t5cof, x1mth2, x7thm1, mdot, nodedot, nodecf, xmcof, xlcof, aycof;
};
bool sat_read(struct sat *s, const char *line1, const char *line2);	/* false: not elements */
bool sat_at(const struct sat *s, double jd, double r[3]);	/* km, of date; false: fallen */
bool sat_lit(const double r[3], const double sun[3]);		/* not in the Earth's shadow */

#endif
