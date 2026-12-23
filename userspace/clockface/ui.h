/*
 * ui: the clock face's building blocks (main.c), shared with its faces (faces.c).
 */
#ifndef CLOCK_UI_H
#define CLOCK_UI_H

#include <stdbool.h>
#include <time.h>

#include "lvgl.h"
#include "icons.h"

lv_obj_t *box(lv_obj_t *parent);		/* a bare container */
void row_layout(lv_obj_t *o, lv_flex_align_t main, int32_t gap);
lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_opa_t opa);
void one_line(lv_obj_t *l);			/* cut with "..." past its width */
lv_obj_t *icon(lv_obj_t *parent, enum icon_id id, int px, lv_opa_t opa);
void ic_tint(lv_obj_t *img, uint32_t c);	/* 0: white again */
int32_t top_at(const lv_font_t *f, int32_t baseline);
void set_text_if(lv_obj_t *label, const char *t);
void set_icon_if(lv_obj_t *img, const void *src);
void set_weather_icon(lv_obj_t *img, const char *condition, int px);
void glass(lv_obj_t *o, int32_t radius, bool dark);

enum weight { THIN, REGULAR, BOLD };
const lv_font_t *ui_font(enum weight w, int px);	/* made once per size */

/* the time in three labels, so that the colon sits at the digits' middle */
lv_obj_t *big_time_create(lv_obj_t *parent, const lv_font_t *font, int px);
void big_time_set(lv_obj_t *row, const char *hm);	/* "10:16" */

extern const char *const jours[7], *const mois[12];

#endif
