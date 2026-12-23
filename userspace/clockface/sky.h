/*
 * sky: the living weather behind the forecast and the morning's summary: a sun with its rays,
 * drifting clouds, drops running down the glass, snow settling on the panels, a storm, stars
 * and the moon in its real phase. Plain pixel work into an XRGB8888 buffer, no LVGL.
 */
#ifndef CLOCK_SKY_H
#define CLOCK_SKY_H

#include <stdbool.h>
#include <stdint.h>

enum sky_kind { SKY_CLEAR, SKY_PARTLY, SKY_CLOUDY, SKY_WIND, SKY_FOG, SKY_RAIN, SKY_POUR,
		SKY_THUNDER, SKY_SNOW };

/* Home Assistant's weather condition names ("partlycloudy-night", ...) */
enum sky_kind sky_for(const char *condition);

/* The weather to draw. sun: how far through the day, from 0 at sunrise to 1 at sunset (the
 * colours are warm near both); moon: its phase, 0 new, 0.5 full. Nothing happens when it's what
 * is drawn already. */
void sky_set(enum sky_kind kind, bool night, float sun, float moon);

/* The edges the snow settles on: x1, x2, y each */
void sky_ledges(const int16_t (*l)[3], int n);

void sky_step(float seconds);
void sky_touch(int x, int y);		/* a finger: a drop runs, the snow scatters, the sun flares */
void sky_draw(uint32_t *px);		/* the whole screen, GFX_W x GFX_H */

#endif
