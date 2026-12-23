#ifndef CLOCK_GLASS_H
#define CLOCK_GLASS_H

#include <stdbool.h>
#include "lvgl.h"

/* Liquid Glass (glass.c): clear panels, whose rounded rim bends what's behind and catches the
 * light */
void lens_init(lv_display_t *disp);	/* once, after the display is made */
void lens_attach(lv_obj_t *o);		/* a glass panel */
void lens_frost(lv_obj_t *o);		/* one shown over text: frosted, evenly */
/* where the light comes from (radians from straight above, clockwise) and how strong it is (1);
 * true if that changed: the glass is to be redrawn */
bool lens_light(float angle, float power);
void lens_enable(bool on);
void lens_moving(bool on);		/* the picture behind it is an animation: quicker */
void lens_forget(void);			/* the picture behind the glass has changed */
/* to draw straight into a layer's picture: true once what LVGL drew so far is in it (not for a
 * layer of its own, an ARGB one) */
bool lens_layer(lv_layer_t *layer);
double lens_ms(void);			/* time spent, for the simulator */

#endif
