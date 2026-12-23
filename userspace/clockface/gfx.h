/*
 * gfx: the clock face's pixel work. Backgrounds and covers are computed once (per time of day,
 * per track) into plain buffers that LVGL then only copies: there's no GPU and one CPU core, so
 * nothing here runs per frame.
 *
 * Buffers are LVGL's 32-bit formats: XRGB8888 / ARGB8888 as uint32_t 0xAARRGGBB.
 */
#ifndef CLOCK_GFX_H
#define CLOCK_GFX_H

#include <stdbool.h>
#include <stdint.h>

#define GFX_W		800
#define GFX_H		480

/* the music screen's cover, as in the design: 20 px from the left, 16 from the top, 368 px, radius 28 */
#define COVER_X		20
#define COVER_Y		16
#define COVER_SIZE	368
#define COVER_RADIUS	28

/* The four times of day, which the background can follow, then those only chosen in Réglages */
enum moment {
	MOMENT_AUBE, MOMENT_JOUR, MOMENT_SOIR, MOMENT_NUIT,
	BACK_BOREALE, BACK_OCEAN, BACK_LAGON, BACK_FORET, BACK_LAVANDE, BACK_ROSE,
	BACK_CORAIL, BACK_DUNE, BACK_BRAISE, BACK_CERISE, BACK_COSMOS, BACK_GRAPHITE, N_BACKS
};

/* CSS radial-gradient(RX% RY% at CX% CY%, color(alpha) 0%, transparent STOP) */
struct radial {
	uint32_t color;
	float alpha, rx, ry, cx, cy, stop;
};

struct back {
	const char *key, *name;		/* in the files, on the screen */
	uint32_t shade;			/* a bright one: what the glass on it is darkened with */
	bool flip;			/* mirrored: the circles are at the other two corners */
	uint32_t lin[3];		/* linear-gradient(180deg, ...) */
	float pos[3];
	int n;
	struct radial top, under;	/* the first CSS layer is drawn last */
	uint32_t orb_a, orb_b;		/* the two blurred circles, bottom left and top right */
};
extern const struct back backs[N_BACKS];

/* The home screen's background: gradients and two soft glows, w x h (GFX_W x GFX_H, or a small
 * one for a thumbnail) */
void gfx_home_bg(uint32_t *out, int w, int h, enum moment m);

/*
 * Load a picture (PPM P6, or a baseline JPEG), centre-cropped to the w:h shape and resampled
 * to w x h, as R, G, B bytes. Returns 0 if it worked.
 */
int gfx_load_image(const char *path, int w, int h, uint8_t *rgb);

/* The same for a cover: a size x size square */
int gfx_load_cover(const char *path, int size, uint8_t *rgb);

/* A GFX_W x GFX_H picture from gfx_load_image as the home screen's background */
void gfx_wallpaper(uint32_t *out, const uint8_t *rgb);

/* The cover's colour, made light enough to tint the bar and the source pill: 0xRRGGBB */
uint32_t gfx_cover_tint(const uint8_t *rgb, int size);

/*
 * The whole static music screen: the cover blurred and darkened over the screen, then the
 * cover itself (COVER_SIZE, rounded, with its rim, gloss, shadow and a glow of its tint).
 * Without a cover (rgb NULL), the home background darkened and an empty glass square.
 */
void gfx_music_bg(uint32_t *out, const uint8_t *rgb, uint32_t tint, const uint32_t *home_bg);

/* A small rounded cover for the pill on the clock: ARGB8888, size x size */
void gfx_thumb(uint32_t *out, int size, int radius, const uint8_t *rgb, int rgb_size);

#endif
