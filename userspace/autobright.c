/*
 * autobright: set the backlight from the ambient light sensor.
 *
 * The sensor is a Lite-On LTR-578ALS on i2c-0 at 0x53, with no kernel driver, so it's read
 * through /dev/i2c-0. Readings are smoothed and mapped through a curve to a backlight
 * level, and the backlight fades towards it ~30 times a second on a log scale (4 -> 8
 * looks as big a change as 100 -> 200), so changes are smooth at every brightness.
 *
 * The curve is read from /etc/clock/autobright.conf:
 *   CURVE="3:6 20:60 100:130 300:190 3000:255"      (sensor reading:backlight level, log-interpolated)
 *
 * /var/lib/clock/brightness overrides it: "auto", or a level from 1 to 100 that the clock
 * face's control centre writes (100 * sqrt(backlight / 255), so the low end has room). It's
 * checked on every fade step, so the screen follows the slider as it moves.
 *
 * /run/clock/nightscreen, while the clock face shows its night screen (black, only the time,
 * from 22:00), puts the backlight on a second, very low curve, over the slider too:
 *   NIGHT_CURVE="30:1 300:4 3000:12"
 * so it's at its lowest in a dark room, and a lamp raises it a little. The file holds how many
 * times that light it wants: 1, or more for the sky with its stars. The face rewrites it every
 * second; one older than DAWN_STALE_S is ignored.
 *
 * /run/clock/dawn overrides all of these while the clock face's dawn simulator runs: a
 * backlight level (1-255), rewritten every few seconds; one older than DAWN_STALE_S is ignored.
 *
 * The smoothed reading goes to /run/clock/light (when it moves by 10%), for the clock face's
 * night picture.
 *
 * SIGUSR1 lights the screen up for BOOST_S seconds, e.g. for a tap on the case: to twice
 * its level, and at least BOOST_LEVEL (so at night it's a big step).
 *
 *   autobright [-v]
 *   autobright -c READING    the day and night levels for that sensor reading, to tune the curves
 *
 * Build (static, so it runs on Alpine's musl):
 *   aarch64-linux-gnu-gcc -O2 -static -Wall -o autobright userspace/autobright.c -lm
 */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>

/* AUTOBRIGHT_TEST (tests/test-autobright.sh): every file under ROOT, and the sensor's
 * reading from ROOT/als instead of the chip */
#ifndef ROOT
#define ROOT		""
#endif
#define I2C_DEV		"/dev/i2c-0"
#define LTR578_ADDR	0x53
#define LED		ROOT "/sys/class/leds/lcd-backlight/brightness"
#define CONF		ROOT "/etc/clock/autobright.conf"
#define MANUAL		ROOT "/var/lib/clock/brightness"
#define DAWN		ROOT "/run/clock/dawn"
#define NIGHTSCREEN	ROOT "/run/clock/nightscreen"
#define LIGHT		ROOT "/run/clock/light"
#define DAWN_STALE_S	15

#define TICK_MS		33	/* fade step */
#define READ_MS		500	/* sensor period (400 ms integration) */
#define FADE_TAU	0.7	/* seconds; settles in ~2 s */
#define SMOOTH		0.12	/* weight of each new reading */
#define DEADBAND	0.10	/* ignore target changes under 10%, */
#define MIN_STEP	3	/* and under 3 levels: a single level is a visible flicker when dim */
#define MAX_POINTS	16
#define BOOST_LEVEL	150
#define BOOST_S		10

#define DAY_CURVE	"3:6 20:60 100:130 300:190 3000:255"
#define NIGHT_CURVE	"30:1 300:4 3000:12"

struct curve {
	int n;
	double x[MAX_POINTS], y[MAX_POINTS];	/* log(reading), level */
};
static struct curve day, night;
static int verbose;

static int i2c_fd;
static int manual;		/* 1-100 from MANUAL, or 0 for automatic */
static int dawn;		/* 1-255 from DAWN, or 0 */
static int nightscreen;		/* NIGHTSCREEN is there and fresh: times the night's curve */
static volatile sig_atomic_t boost_requested;

static void on_usr1(int sig)
{
	(void)sig;
	boost_requested = 1;
}

static __attribute__((unused)) int reg_write(unsigned char reg, unsigned char val)
{
	unsigned char buf[2] = { reg, val };

	return write(i2c_fd, buf, 2) == 2 ? 0 : -1;
}

/* ALS_DATA: 20 bits at 0x0d..0x0f, little-endian */
static int read_als(double *out)
{
#ifdef AUTOBRIGHT_TEST
	FILE *f = fopen(ROOT "/als", "r");
	int ok = f && fscanf(f, "%lf", out) == 1;

	if (f)
		fclose(f);
	return ok ? 0 : -1;
#endif
	unsigned char reg = 0x0d, d[3];
	struct i2c_msg msgs[2] = {
		{ .addr = LTR578_ADDR, .flags = 0, .len = 1, .buf = &reg },
		{ .addr = LTR578_ADDR, .flags = I2C_M_RD, .len = 3, .buf = d },
	};
	struct i2c_rdwr_ioctl_data xfer = { .msgs = msgs, .nmsgs = 2 };

	if (ioctl(i2c_fd, I2C_RDWR, &xfer) != 2)
		return -1;
	*out = d[0] | (d[1] << 8) | ((d[2] & 0x0f) << 16);
	return 0;
}

static void parse_curve(struct curve *c, const char *s)
{
	double x, y;
	int n;

	c->n = 0;
	while (c->n < MAX_POINTS && sscanf(s, " %lf:%lf%n", &x, &y, &n) == 2) {
		c->x[c->n] = log(x < 1 ? 1 : x);
		c->y[c->n] = y < 1 ? 1 : y > 255 ? 255 : y;
		c->n++;
		s += n;
	}
}

static void load_conf(void)
{
	char line[256], *p;
	FILE *f = fopen(CONF, "r");

	parse_curve(&day, DAY_CURVE);
	parse_curve(&night, NIGHT_CURVE);
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		struct curve *c = !strncmp(line, "CURVE=", 6) ? &day :
				  !strncmp(line, "NIGHT_CURVE=", 12) ? &night : NULL;

		if (!c)
			continue;
		p = strchr(line, '=') + 1;
		if (*p == '"')		/* the value may be quoted */
			p++;
		p[strcspn(p, "\"\n")] = 0;
		parse_curve(c, p);
		if (c->n < 2) {
			fprintf(stderr, "autobright: can't read %.*s in %s, using the default\n",
				(int)(strchr(line, '=') - line), line, CONF);
			parse_curve(c, c == &day ? DAY_CURVE : NIGHT_CURVE);
		}
	}
	fclose(f);
}

static double curve(const struct curve *c, double reading)
{
	double v = log(reading < 1 ? 1 : reading);
	int i;

	if (v <= c->x[0])
		return c->y[0];
	for (i = 1; i < c->n; i++)
		if (v <= c->x[i])
			return c->y[i - 1] + (c->y[i] - c->y[i - 1]) *
			       (v - c->x[i - 1]) / (c->x[i] - c->x[i - 1]);
	return c->y[c->n - 1];
}

/* Re-read MANUAL when it changes (the clock face replaces it whole) */
static void check_manual(void)
{
	static struct timespec seen;
	static ino_t seen_ino;
	struct stat st;
	FILE *f;
	int p;

	if (stat(MANUAL, &st)) {
		manual = 0;
		return;
	}
	if (st.st_ino == seen_ino && st.st_mtim.tv_sec == seen.tv_sec &&
	    st.st_mtim.tv_nsec == seen.tv_nsec)
		return;
	seen_ino = st.st_ino;
	seen = st.st_mtim;
	manual = 0;
	if ((f = fopen(MANUAL, "r"))) {
		if (fscanf(f, "%d", &p) == 1 && p >= 1 && p <= 100)
			manual = p;
		fclose(f);
	}
	if (verbose)
		fprintf(stderr, "autobright: %s\n", manual ? "manual" : "auto");
}

/* The room's light, for the clock face; written whole, and only when it has moved */
static void publish_light(double avg)
{
	static double written = -1;
	FILE *f;

	if (written >= 0 && fabs(avg - written) <= fmax(1, 0.1 * written))
		return;
	if (!(f = fopen(LIGHT ".new", "w")))
		return;
	fprintf(f, "%.0f\n", avg);
	if (fclose(f) == 0 && rename(LIGHT ".new", LIGHT) == 0)
		written = avg;
}

/* The dawn simulator's level, while DAWN is fresh */
static void check_dawn(void)
{
	static struct timespec seen;
	struct stat st;
	FILE *f;
	int v;

	if (stat(DAWN, &st) || time(NULL) - st.st_mtime > DAWN_STALE_S) {
		dawn = 0;
		return;
	}
	if (st.st_mtim.tv_sec == seen.tv_sec && st.st_mtim.tv_nsec == seen.tv_nsec)
		return;
	seen = st.st_mtim;
	if ((f = fopen(DAWN, "r"))) {
		if (fscanf(f, "%d", &v) == 1 && v >= 1 && v <= 255)
			dawn = v;
		fclose(f);
	}
}

/* The clock face's night screen, while its file is fresh */
static void check_nightscreen(void)
{
	struct stat st;
	FILE *f;
	int v;

	if (stat(NIGHTSCREEN, &st) || time(NULL) - st.st_mtime > DAWN_STALE_S) {
		nightscreen = 0;
	} else if ((f = fopen(NIGHTSCREEN, "r"))) {
		nightscreen = fscanf(f, "%d", &v) == 1 && v >= 1 && v <= 20 ? v : 1;
		fclose(f);
	}
}

/* the control centre's percent as a backlight level */
static double manual_level(void)
{
	double v = 255.0 * manual * manual / 10000;

	return v < 1 ? 1 : v;
}

static int led_get(void)
{
	FILE *f = fopen(LED, "r");
	int v = 128;

	if (f) {
		if (fscanf(f, "%d", &v) != 1)
			v = 128;
		fclose(f);
	}
	return v;
}

static void led_set(int v)
{
	FILE *f = fopen(LED, "w");

	if (f) {
		fprintf(f, "%d\n", v);
		fclose(f);
	}
}

int main(int argc, char **argv)
{
	double avg, raw, target, ntarget, level;
	const double k = 1 - exp(-TICK_MS / 1000.0 / FADE_TAU);
	struct timespec tick = { 0, TICK_MS * 1000000L };
	int since_read = 0, shown, boost_ticks = 0;

	if (argc > 1 && !strcmp(argv[1], "-v"))
		verbose = 1;
	load_conf();
	if (argc > 2 && !strcmp(argv[1], "-c")) {
		double r = atof(argv[2]);

		printf("reading %g: day %.1f, night %.1f\n", r, curve(&day, r), curve(&night, r));
		return 0;
	}
	signal(SIGUSR1, on_usr1);
	if (verbose) {
		int i;

		fprintf(stderr, "autobright: curve");
		for (i = 0; i < day.n; i++)
			fprintf(stderr, " %.0f:%.0f", exp(day.x[i]), day.y[i]);
		fprintf(stderr, ", night");
		for (i = 0; i < night.n; i++)
			fprintf(stderr, " %.0f:%.0f", exp(night.x[i]), night.y[i]);
		fprintf(stderr, "\n");
	}

#ifndef AUTOBRIGHT_TEST
	i2c_fd = open(I2C_DEV, O_RDWR);
	if (i2c_fd < 0 || ioctl(i2c_fd, I2C_SLAVE_FORCE, LTR578_ADDR) < 0) {
		perror(I2C_DEV);
		return 1;
	}
	/* ALS off; 20-bit / 400 ms, measured every 500 ms; gain 18x; ALS on */
	if (reg_write(0x00, 0x00) || reg_write(0x04, 0x05) || reg_write(0x05, 0x04) ||
	    reg_write(0x00, 0x02)) {
		perror("autobright: LTR-578 setup");
		return 1;
	}
	sleep(1);
#endif
	if (read_als(&avg)) {
		perror("autobright: LTR-578 read");
		return 1;
	}

	shown = led_get();
	if (shown < 1)
		shown = 1;
	level = shown;
	target = curve(&day, avg);
	ntarget = curve(&night, avg);

	for (;;) {
		since_read += TICK_MS;
		if (since_read >= READ_MS) {
			since_read = 0;
			if (read_als(&raw) == 0) {
				double t;

				avg += (raw - avg) * SMOOTH;
				publish_light(avg);
				t = curve(&day, avg);
				if (fabs(t - target) > fmax(DEADBAND * target, MIN_STEP))
					target = t;
				/* at night a single level shows: move by 2 or 25% at least, but always
				 * all the way down once the room is dark */
				t = curve(&night, avg);
				if (t <= 1 || fabs(t - ntarget) >= fmax(0.25 * ntarget, 2))
					ntarget = t;
				if (verbose)
					fprintf(stderr, "raw %.0f avg %.1f target %.1f level %.1f\n",
						raw, avg, target, level);
			}
		}
		check_manual();
		check_dawn();
		check_nightscreen();
		if (boost_requested) {
			boost_requested = 0;
			boost_ticks = manual || dawn || nightscreen ? 0 : BOOST_S * 1000 / TICK_MS;
		}
		/* fade in log space; to a boost, or to the slider, three times as fast */
		if (dawn) {
			level = exp(log(level) + (log(dawn) - log(level)) * k);
		} else if (nightscreen) {
			boost_ticks = 0;
			level = exp(log(level) + (log(fmin(255, ntarget * nightscreen)) - log(level)) * k);
		} else if (manual) {
			level = exp(log(level) + (log(manual_level()) - log(level)) * k * 3);
		} else if (boost_ticks > 0) {
			double boost = fmin(255, fmax(BOOST_LEVEL, target * 2));

			boost_ticks--;
			level = exp(log(level) + (log(boost) - log(level)) * k * 3);
		} else {
			level = exp(log(level) + (log(target) - log(level)) * k);
		}
		if ((int)lround(level) != shown) {
			shown = lround(level);
			if (shown < 1)
				shown = 1;
			if (shown > 255)
				shown = 255;
			led_set(shown);
		}
		nanosleep(&tick, NULL);
	}
}
