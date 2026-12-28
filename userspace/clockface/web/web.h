/*
 * The clock face in a browser (make WEB=1): this file is put in front of each of the face's
 * own, so they stay as they are for the clock. A browser has no processes and no time zones:
 * the commands the face runs go to web_exec() (web.c, which plays the rest of the clock), and
 * local time is worked out by web.c too.
 */
#ifndef WEB_H
#define WEB_H

#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define WEB_W	800
#define WEB_H_	480

extern uint32_t web_px[WEB_W * WEB_H_];	/* the screen: R, G, B, A bytes, as a canvas takes them */
extern bool web_drawn;			/* it changed since sim_frame() last looked */
extern int web_x, web_y;		/* the finger */
extern bool web_down, web_tapped;	/* tapped: down since it was last read */
extern bool web_afar;			/* as if someone had just used the clock from the dashboard */
extern bool web_mic;			/* as if someone listened to its microphones from there */

int web_exec(const char *path, const char *arg0, ...);
struct tm *web_localtime_r(const time_t *t, struct tm *tm);
time_t web_mktime(struct tm *tm);
int clockface_main(int argc, char **argv);

#ifndef WEB_C
/* if (fork() == 0) { execl(...); _exit(127); }: just the command, then on we go */
#define fork()		0
#define execl		web_exec
#define _exit(code)	((void)(code))
#define signal(s, f)	((void)0)
#define tzset()		((void)0)
#define localtime_r	web_localtime_r
#define mktime		web_mktime
#define main		clockface_main
#endif

#endif
