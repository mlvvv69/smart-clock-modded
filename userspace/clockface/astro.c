/*
 * astro: see astro.h.
 *
 * The Sun, the Moon and the sidereal time: the main terms of Jean Meeus, Astronomical
 * Algorithms (chapters 12, 21, 25 and 47). The planets: JPL's approximate elements for
 * 1800-2050 (E. M. Standish). The satellite: SGP4 for near-Earth orbits, from Spacetrack
 * Report #3 as revised by Vallado, Crawford, Hujsak and Kelso (2006), with its WGS-72 numbers.
 * tests/test-stars.sh checks them against those books' own examples.
 */
#include "astro.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RAD	(M_PI / 180)
#define TURN	(2 * M_PI)
#define EARTH	6378.137			/* WGS-84, km */
#define EARTH_E2 0.00669437999014
#define EPS2000	(23.4392911 * RAD)		/* the ecliptic's tilt in 2000 */
#define TT_UT	(69.2 / 86400)			/* what the Earth's turning lags behind, in days */

static double centuries(double jd)
{
	return (jd - 2451545.0) / 36525;
}

double astro_jd(double unix_s)
{
	return unix_s / 86400 + 2440587.5;
}

double astro_gmst(double jd)
{
	double t = centuries(jd);
	double a = fmod(280.46061837 + 360.98564736629 * (jd - 2451545.0) + t * t * (0.000387933 - t / 38710000), 360);

	return (a < 0 ? a + 360 : a) * RAD;
}

void astro_precess(double jd, double m[3][3])
{
	double t = centuries(jd), as = RAD / 3600;
	double zeta = t * (2306.2181 + t * (0.30188 + t * 0.017998)) * as;
	double z = t * (2306.2181 + t * (1.09468 + t * 0.018203)) * as;
	double th = t * (2004.3109 - t * (0.42665 + t * 0.041833)) * as;
	double cx = cos(zeta), sx = sin(zeta), cz = cos(z), sz = sin(z), ct = cos(th), st = sin(th);

	m[0][0] = cx * ct * cz - sx * sz;
	m[0][1] = -sx * ct * cz - cx * sz;
	m[0][2] = -st * cz;
	m[1][0] = cx * ct * sz + sx * cz;
	m[1][1] = -sx * ct * sz + cx * cz;
	m[1][2] = -st * sz;
	m[2][0] = cx * st;
	m[2][1] = -sx * st;
	m[2][2] = ct;
}

void astro_place(double lat, double lst, double r[3])
{
	double s = sin(lat), n = EARTH / sqrt(1 - EARTH_E2 * s * s);

	r[0] = n * cos(lat) * cos(lst);
	r[1] = n * cos(lat) * sin(lst);
	r[2] = n * (1 - EARTH_E2) * s;
}

void astro_horizon(double lat, double lst, double m[3][3])
{
	double sl = sin(lat), cl = cos(lat), st = sin(lst), ct = cos(lst);

	m[0][0] = -st;
	m[0][1] = ct;
	m[0][2] = 0;
	m[1][0] = -sl * ct;
	m[1][1] = -sl * st;
	m[1][2] = cl;
	m[2][0] = cl * ct;
	m[2][1] = cl * st;
	m[2][2] = sl;
}

/* from the ecliptic to the equator, tilted by eps */
static void tilt(double eps, const double e[3], double v[3])
{
	double y = e[1], z = e[2];

	v[0] = e[0];
	v[1] = y * cos(eps) - z * sin(eps);
	v[2] = y * sin(eps) + z * cos(eps);
}

static double obliquity(double t)
{
	return EPS2000 - 0.0130042 * t * RAD;
}

/* ---- the Sun and the Moon -------------------------------------------------------------------- */

void astro_sun(double jd, double v[3])
{
	double t = centuries(jd + TT_UT), m = (357.52911 + t * (35999.05029 - 0.0001537 * t)) * RAD;
	double l = 280.46646 + t * (36000.76983 + 0.0003032 * t) + (1.914602 - t * 0.004817) * sin(m) +
		   0.019993 * sin(2 * m) + 0.000289 * sin(3 * m) - 0.00569;	/* the light's way */
	double e[3] = { cos(l * RAD), sin(l * RAD), 0 };

	tilt(obliquity(t), e, v);
}

void astro_moon(double jd, double r[3])
{
	double t = centuries(jd + TT_UT);
	double l = 218.3164477 + 481267.88123421 * t;		/* its mean longitude */
	double d = (297.8501921 + 445267.1114034 * t) * RAD;	/* from the Sun */
	double m = (357.5291092 + 35999.0502909 * t) * RAD;	/* the Sun's anomaly */
	double n = (134.9633964 + 477198.8675055 * t) * RAD;	/* its own */
	double f = (93.2720950 + 483202.0175233 * t) * RAD;	/* from its node */
	double b, dist, e[3];

	l += 6.288774 * sin(n) + 1.274027 * sin(2 * d - n) + 0.658314 * sin(2 * d) + 0.213618 * sin(2 * n) -
	     0.185116 * sin(m) - 0.114332 * sin(2 * f) + 0.058793 * sin(2 * d - 2 * n) +
	     0.057066 * sin(2 * d - m - n) + 0.053322 * sin(2 * d + n) + 0.045758 * sin(2 * d - m) -
	     0.040923 * sin(m - n) - 0.034720 * sin(d) - 0.030383 * sin(m + n) +
	     0.015327 * sin(2 * d - 2 * f) - 0.012528 * sin(n + 2 * f) + 0.010980 * sin(n - 2 * f);
	b = 5.128122 * sin(f) + 0.280602 * sin(n + f) + 0.277693 * sin(n - f) + 0.173237 * sin(2 * d - f) +
	    0.055413 * sin(2 * d - n + f) + 0.046271 * sin(2 * d - n - f) + 0.032573 * sin(2 * d + f) +
	    0.017198 * sin(2 * n + f) + 0.009266 * sin(2 * d + n - f);
	dist = 385000.56 - 20905.355 * cos(n) - 3699.111 * cos(2 * d - n) - 2955.968 * cos(2 * d) -
	       569.925 * cos(2 * n) + 48.888 * cos(m) + 246.158 * cos(2 * d - 2 * n) -
	       152.138 * cos(2 * d - m - n) - 170.733 * cos(2 * d + n) - 204.586 * cos(2 * d - m);
	l *= RAD;
	b *= RAD;
	e[0] = dist * cos(b) * cos(l);
	e[1] = dist * cos(b) * sin(l);
	e[2] = dist * sin(b);
	tilt(obliquity(t), e, r);
}

/* ---- the planets ------------------------------------------------------------------------------ */

/* a (AU), e, inclination, mean longitude, perihelion's longitude, node (degrees), in 2000 and
 * their change in a century; ecliptic and equinox of J2000 */
static const double el[][2][6] = {
	{ { 0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593 },
	  { 0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081 } },
	{ { 0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255 },
	  { 0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418 } },
	{ { 1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891 },
	  { 0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343 } },
	{ { 5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909 },
	  { -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106 } },
	{ { 9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448 },
	  { -0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794 } },
	{ { 1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0 },	/* the Earth */
	  { 0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0 } },
};
#define US	N_PLANETS

static void around_sun(int p, double t, double v[3])
{
	double x[6], m, e, a, b, w, o, i;

	for (int k = 0; k < 6; k++)
		x[k] = el[p][0][k] + el[p][1][k] * t;
	m = e = remainder(x[3] - x[4], 360) * RAD;
	for (int k = 0; k < 12; k++)
		e -= (e - x[1] * sin(e) - m) / (1 - x[1] * cos(e));
	a = x[0] * (cos(e) - x[1]);
	b = x[0] * sqrt(1 - x[1] * x[1]) * sin(e);
	w = (x[4] - x[5]) * RAD;
	o = x[5] * RAD;
	i = x[2] * RAD;
	v[0] = (cos(w) * cos(o) - sin(w) * sin(o) * cos(i)) * a + (-sin(w) * cos(o) - cos(w) * sin(o) * cos(i)) * b;
	v[1] = (cos(w) * sin(o) + sin(w) * cos(o) * cos(i)) * a + (-sin(w) * sin(o) + cos(w) * cos(o) * cos(i)) * b;
	v[2] = sin(w) * sin(i) * a + cos(w) * sin(i) * b;
}

static double length(const double v[3])
{
	return sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

void astro_planet(int p, double jd, double v[3], double *mag)
{
	double t = centuries(jd + TT_UT), us[3], it[3], d[3], dist = 0, r, i;

	around_sun(US, t, us);
	for (int turn = 0; turn < 2; turn++) {		/* where it was when the light left it */
		around_sun(p, t - dist * 0.0057755 / 36525, it);
		for (int k = 0; k < 3; k++)
			d[k] = it[k] - us[k];
		dist = length(d);
	}
	r = length(it);
	/* how much of its night side we see */
	i = acos(fmax(-1, fmin(1, (d[0] * it[0] + d[1] * it[1] + d[2] * it[2]) / (r * dist)))) / RAD;
	*mag = 5 * log10(r * dist);
	switch (p) {
	case MERCURY: *mag += -0.42 + i * (0.0380 - i * (0.000273 - i * 0.000002)); break;
	case VENUS: *mag += -4.40 + i * (0.0009 + i * (0.000239 - i * 0.00000065)); break;
	case MARS: *mag += -1.52 + 0.016 * i; break;
	case JUPITER: *mag += -9.40 + 0.005 * i; break;
	}
	for (int k = 0; k < 3; k++)
		d[k] /= dist;
	tilt(EPS2000, d, v);
	if (p == SATURN) {				/* its rings: how open, seen from here */
		const double ra = 40.589 * RAD, dec = 83.537 * RAD;	/* its pole */
		double open = fabs(v[0] * cos(dec) * cos(ra) + v[1] * cos(dec) * sin(ra) + v[2] * sin(dec));

		*mag += -8.88 + 0.044 * i - open * (2.60 - 1.25 * open);
	}
}

/* ---- a satellite ------------------------------------------------------------------------------ */

#define RE	6378.135		/* WGS-72: what the elements are made with */
#define XKE	0.0743669161331734132
#define J2	0.001082616
#define J3	-0.00000253881
#define J4	-0.00000165597
#define J3J2	(J3 / J2)

static bool checksum(const char *l)
{
	int sum = 0;

	if (strlen(l) < 69)
		return false;
	for (int i = 0; i < 68; i++)
		sum += isdigit((unsigned char)l[i]) ? l[i] - '0' : l[i] == '-';
	return l[68] == '0' + sum % 10;
}

static double field(const char *l, int from, int to)	/* columns, from 1 */
{
	char b[24];
	int n = to - from + 1;

	memcpy(b, l + from - 1, n);
	b[n] = 0;
	return atof(b);
}

bool sat_read(struct sat *s, const char *a, const char *b)
{
	double year, e2, omeosq, rteosq, cosio, cosio2, cosio4, sinio, ak, d1, del, ao, po, con42, rp, sfour, qzms24,
	       perige, pinvsq, tsi, etasq, eeta, psisq, coef, coef1, cc2, cc3 = 0, temp1, temp2, temp3, xhdot1, no;

	memset(s, 0, sizeof(*s));
	if (a[0] != '1' || b[0] != '2' || !checksum(a) || !checksum(b))
		return false;
	year = field(a, 19, 20);
	year += year < 57 ? 2000 : 1900;
	s->epoch = 367 * year - floor(7 * year / 4) + 30 + 1721013.5 + field(a, 21, 32);	/* 1 January */
	s->bstar = field(a, 54, 59) * 1e-5 * pow(10, field(a, 60, 61));
	s->inc = field(b, 9, 16) * RAD;
	s->node = field(b, 18, 25) * RAD;
	s->ecc = field(b, 27, 33) * 1e-7;
	s->argp = field(b, 35, 42) * RAD;
	s->mo = field(b, 44, 51) * RAD;
	no = field(b, 53, 63) * TURN / 1440;		/* radians a minute */
	if (no < TURN / 225 || s->ecc > 0.9)		/* a far one: another model */
		return false;

	e2 = s->ecc * s->ecc;
	omeosq = 1 - e2;
	rteosq = sqrt(omeosq);
	cosio = cos(s->inc);
	sinio = sin(s->inc);
	cosio2 = cosio * cosio;
	cosio4 = cosio2 * cosio2;
	ak = pow(XKE / no, 2.0 / 3);
	d1 = 0.75 * J2 * (3 * cosio2 - 1) / (rteosq * omeosq);
	del = d1 / (ak * ak);
	ak *= 1 - del * del - del * (1.0 / 3 + 134 * del * del / 81);
	del = d1 / (ak * ak);
	s->no = no /= 1 + del;
	ao = pow(XKE / no, 2.0 / 3);
	po = ao * omeosq;
	con42 = 1 - 5 * cosio2;
	s->con41 = -con42 - 2 * cosio2;
	rp = ao * (1 - s->ecc);
	s->simple = rp < 220 / RE + 1;
	sfour = 78 / RE + 1;
	qzms24 = pow((120 - 78) / RE, 4);
	perige = (rp - 1) * RE;
	if (perige < 156) {
		sfour = perige < 98 ? 20 : perige - 78;
		qzms24 = pow((120 - sfour) / RE, 4);
		sfour = sfour / RE + 1;
	}
	pinvsq = 1 / (po * po);
	tsi = 1 / (ao - sfour);
	s->eta = ao * s->ecc * tsi;
	etasq = s->eta * s->eta;
	eeta = s->ecc * s->eta;
	psisq = fabs(1 - etasq);
	coef = qzms24 * pow(tsi, 4);
	coef1 = coef / pow(psisq, 3.5);
	cc2 = coef1 * no * (ao * (1 + 1.5 * etasq + eeta * (4 + etasq)) +
			    0.375 * J2 * tsi / psisq * s->con41 * (8 + 3 * etasq * (8 + etasq)));
	s->cc1 = s->bstar * cc2;
	if (s->ecc > 1e-4)
		cc3 = -2 * coef * tsi * J3J2 * no * sinio / s->ecc;
	s->x1mth2 = 1 - cosio2;
	s->cc4 = 2 * no * coef1 * ao * omeosq *
		 (s->eta * (2 + 0.5 * etasq) + s->ecc * (0.5 + 2 * etasq) -
		  J2 * tsi / (ao * psisq) *
			  (-3 * s->con41 * (1 - 2 * eeta + etasq * (1.5 - 0.5 * eeta)) +
			   0.75 * s->x1mth2 * (2 * etasq - eeta * (1 + etasq)) * cos(2 * s->argp)));
	s->cc5 = 2 * coef1 * ao * omeosq * (1 + 2.75 * (etasq + eeta) + eeta * etasq);
	temp1 = 1.5 * J2 * pinvsq * no;
	temp2 = 0.5 * temp1 * J2 * pinvsq;
	temp3 = -0.46875 * J4 * pinvsq * pinvsq * no;
	s->mdot = no + 0.5 * temp1 * rteosq * s->con41 + 0.0625 * temp2 * rteosq * (13 - 78 * cosio2 + 137 * cosio4);
	s->argpdot = -0.5 * temp1 * con42 + 0.0625 * temp2 * (7 - 114 * cosio2 + 395 * cosio4) +
		     temp3 * (3 - 36 * cosio2 + 49 * cosio4);
	xhdot1 = -temp1 * cosio;
	s->nodedot = xhdot1 + (0.5 * temp2 * (4 - 19 * cosio2) + 2 * temp3 * (3 - 7 * cosio2)) * cosio;
	s->omgcof = s->bstar * cc3 * cos(s->argp);
	if (s->ecc > 1e-4)
		s->xmcof = -2.0 / 3 * coef * s->bstar / eeta;
	s->nodecf = 3.5 * omeosq * xhdot1 * s->cc1;
	s->t2cof = 1.5 * s->cc1;
	s->xlcof = -0.25 * J3J2 * sinio * (3 + 5 * cosio) / fmax(1 + cosio, 1.5e-12);
	s->aycof = -0.5 * J3J2 * sinio;
	s->delmo = pow(1 + s->eta * cos(s->mo), 3);
	s->sinmao = sin(s->mo);
	s->x7thm1 = 7 * cosio2 - 1;
	if (!s->simple) {
		double c2 = s->cc1 * s->cc1, temp;

		s->d2 = 4 * ao * tsi * c2;
		temp = s->d2 * tsi * s->cc1 / 3;
		s->d3 = (17 * ao + sfour) * temp;
		s->d4 = 0.5 * temp * ao * tsi * (221 * ao + 31 * sfour) * s->cc1;
		s->t3cof = s->d2 + 2 * c2;
		s->t4cof = 0.25 * (3 * s->d3 + s->cc1 * (12 * s->d2 + 10 * c2));
		s->t5cof = 0.2 * (3 * s->d4 + 12 * s->cc1 * s->d3 + 6 * s->d2 * s->d2 + 15 * c2 * (2 * s->d2 + c2));
	}
	return true;
}

bool sat_at(const struct sat *s, double jd, double r[3])
{
	double t = (jd - s->epoch) * 1440, t2 = t * t, xmdf = s->mo + s->mdot * t, argpm = s->argp + s->argpdot * t,
	       mm = xmdf, nodem = s->node + s->nodedot * t + s->nodecf * t2, tempa = 1 - s->cc1 * t,
	       tempe = s->bstar * s->cc4 * t, templ = s->t2cof * t2, am, em, axnl, aynl, temp, xl, u, eo, step = 1,
	       se = 0, ce = 0, ecose, esine, el2, pl, rl, betal, sinu, cosu, su, sin2u, cos2u, temp1, temp2, mrt, node,
	       inc, cosio = cos(s->inc), sinio = sin(s->inc);

	if (!s->simple) {
		double t3 = t2 * t, t4 = t3 * t;

		temp = s->omgcof * t + s->xmcof * (pow(1 + s->eta * cos(xmdf), 3) - s->delmo);
		mm = xmdf + temp;
		argpm -= temp;
		tempa -= s->d2 * t2 + s->d3 * t3 + s->d4 * t4;
		tempe += s->bstar * s->cc5 * (sin(mm) - s->sinmao);
		templ += s->t3cof * t3 + t4 * (s->t4cof + t * s->t5cof);
	}
	am = pow(XKE / s->no, 2.0 / 3) * tempa * tempa;
	em = s->ecc - tempe;
	if (em >= 1 || em < -0.001 || am < 0.95)
		return false;
	em = fmax(em, 1e-6);
	mm += s->no * templ;
	axnl = em * cos(argpm);
	temp = 1 / (am * (1 - em * em));
	aynl = em * sin(argpm) + temp * s->aycof;
	xl = mm + argpm + nodem + temp * s->xlcof * axnl;
	u = eo = fmod(xl - nodem, TURN);
	for (int k = 0; k < 10 && fabs(step) >= 1e-12; k++) {
		se = sin(eo);
		ce = cos(eo);
		step = (u - aynl * ce + axnl * se - eo) / (1 - ce * axnl - se * aynl);
		step = fmax(-0.95, fmin(0.95, step));
		eo += step;
	}
	ecose = axnl * ce + aynl * se;
	esine = axnl * se - aynl * ce;
	el2 = axnl * axnl + aynl * aynl;
	pl = am * (1 - el2);
	if (pl < 0)
		return false;
	rl = am * (1 - ecose);
	betal = sqrt(1 - el2);
	temp = esine / (1 + betal);
	sinu = am / rl * (se - aynl - axnl * temp);
	cosu = am / rl * (ce - axnl + aynl * temp);
	su = atan2(sinu, cosu);
	sin2u = 2 * cosu * sinu;
	cos2u = 1 - 2 * sinu * sinu;
	temp1 = 0.5 * J2 / pl;
	temp2 = temp1 / pl;
	mrt = rl * (1 - 1.5 * temp2 * betal * s->con41) + 0.5 * temp1 * s->x1mth2 * cos2u;
	if (mrt < 1)
		return false;
	su -= 0.25 * temp2 * s->x7thm1 * sin2u;
	node = nodem + 1.5 * temp2 * cosio * sin2u;
	inc = s->inc + 1.5 * temp2 * cosio * sinio * cos2u;
	r[0] = RE * mrt * (cos(node) * cos(su) - sin(node) * cos(inc) * sin(su));
	r[1] = RE * mrt * (sin(node) * cos(su) + cos(node) * cos(inc) * sin(su));
	r[2] = RE * mrt * sin(inc) * sin(su);
	return true;
}

bool sat_lit(const double r[3], const double sun[3])
{
	double along = r[0] * sun[0] + r[1] * sun[1] + r[2] * sun[2];

	return along > 0 || length(r) * length(r) - along * along > EARTH * EARTH;
}
