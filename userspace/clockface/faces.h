/*
 * faces: the clock's faces, chosen in Réglages. Each one fills the screen and shows the time;
 * main.c adds the pill with the weather and the alarm where the face leaves room for it.
 */
#ifndef CLOCK_FACES_H
#define CLOCK_FACES_H

#include "ui.h"

enum face_id { FACE_LIQUID, FACE_BOLD, FACE_FLOAT, FACE_GLASS, FACE_CALIFORNIA, FACE_SOLAR, FACE_RINGS,
	       FACE_MODULAR, FACE_CALENDAR, FACE_WORLD, FACE_WORDS, FACE_FLIP, N_FACES };

enum pill_place { PILL_NONE, PILL_ROW, PILL_CARD };

struct face_info {
	const char *key;		/* in the settings file */
	const char *name;		/* on the screen */
	bool colour;			/* the colour chosen in Réglages shows on it */
	bool back;			/* and so does the background: it has none of its own */
	enum pill_place pill;		/* a row, centred, from y; or two lines, w wide, up to y */
	int16_t x, y, w;
};
extern const struct face_info faces[N_FACES];

struct face_data {			/* what a face may show, besides the time */
	bool weather;
	char condition[32], temp[16], cond[64], high[12], low[12];
	char rain_word[32], rain[64], rain_detail[64];	/* "Pluie", "dans 20 min", "jusqu'à 22:15" */
	int sunrise, sunset;		/* minutes of the day; -1: not known */
	char alarm[64];			/* "dans 7 h 30", the timer, the nap */
	const void *alarm_icon;
	char air[32], air_detail[64];
	bool dim;			/* at night: softer */
	bool h12;			/* "9:41" for 21:41 */
	uint32_t colour;		/* 0: the face's own */
};

/* a tap on what a face shows of the alarm calls on_alarm */
lv_obj_t *face_create(lv_obj_t *parent, enum face_id id, lv_event_cb_t on_alarm);
/* to be called every second, or more: only what changed is drawn again */
void face_update(lv_obj_t *face, time_t now, const struct face_data *d);

#endif
