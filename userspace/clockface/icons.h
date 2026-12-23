/*
 * icons: the clock face's line icons (weather, bell, volume, media), as in the design. They're
 * SVG path data on a 24 px grid, drawn once per size with LVGL's vector graphics (ThorVG) into
 * white ARGB8888 images; tint them with image_recolor and fade them with image_opa.
 */
#ifndef ICONS_H
#define ICONS_H

enum icon_id {
	IC_SUN, IC_MOON, IC_CLOUD, IC_CLOUD_SUN, IC_CLOUD_MOON, IC_FOG, IC_RAIN, IC_POUR,
	IC_SNOW, IC_SLEET, IC_HAIL, IC_THUNDER, IC_THUNDER_RAIN, IC_WIND, IC_ALERT,
	IC_BELL, IC_VOLUME, IC_VOLUME_LOW, IC_MUTE, IC_NOTE,
	IC_PREV, IC_NEXT, IC_PLAY, IC_PAUSE, IC_DEVICE, IC_RADIO, IC_CHEVRON,
	IC_TIMER, IC_LEAF, IC_FLOWER, IC_GEAR, IC_FACE, IC_SUNSET, IC_UMBRELLA, IC_CHECK, IC_BED,
	IC_CALENDAR, IC_DROP,
	IC_COUNT
};

/* The icon at px x px, as an LVGL image source (kept for the life of the program) */
const void *icon_get(enum icon_id id, int px);

/* Home Assistant's weather condition names ("partlycloudy-night", ...) to icons */
enum icon_id icon_for_condition(const char *condition);

#endif
