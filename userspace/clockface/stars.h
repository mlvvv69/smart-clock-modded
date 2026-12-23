/*
 * stars: the night sky over the clock, as through a window: the real stars, the constellations and
 * their names, the planets, the Moon in its phase, the Milky Way, and the space station when it
 * passes. Plain pixel work into an XRGB8888 buffer, no LVGL; it says where the names go.
 */
#ifndef CLOCK_STARS_H
#define CLOCK_STARS_H

#include <stdbool.h>
#include <stdint.h>

void stars_place(double lat, double lon);	/* where the clock is, degrees */
/* The space station's orbit, two lines of elements; false (and no station): not elements */
bool stars_orbit(const char *line1, const char *line2);

/* Where the window looks, degrees: az 0 north, 90 east, 180 south; alt 0 the horizon, 90 straight up */
void stars_look(float az, float alt);
#define STARS_PER_PX	0.1736f			/* degrees a pixel, in the middle of the window */

/* The whole screen (GFX_W x GFX_H), t seconds since 1970. keep: x1, y1, x2, y2, a place left
 * black for the time. Nothing else is known of the labels until it's drawn. */
void stars_draw(uint32_t *px, double t, const int16_t keep[4]);

enum stars_kind { STAR_STATION, STAR_PLANET, STAR_MOON, STAR_STAR, STAR_FIGURE, STAR_COMPASS, STAR_KINDS };
struct stars_label {
	const char *text;
	enum stars_kind kind;
	int16_t x, y;				/* its left, and the middle of its capitals */
};
/* The names for the picture just drawn, the most important first, each where it covers nothing;
 * width says how wide a text is */
int stars_labels(struct stars_label *out, int max, int (*width)(const char *text, enum stars_kind kind));

/* The station: over the horizon now? where, and lit by the Sun (else it's there, but unseen) */
struct stars_station {
	bool known;				/* its orbit is, and still good */
	bool up, lit;
	float az, alt;
	double sets;				/* when it goes, if it's up */
	float top_az, top_alt;			/* the highest of this pass */
	double next;				/* else the next one to be seen from here within 14 hours, or 0 */
};
void stars_station(double t, struct stars_station *s);

#endif
