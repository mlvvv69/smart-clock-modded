/*
 * abmark: tell the bootloader that the running A/B slot booted fine.
 *
 * The lk keeps slot state at misc+0x800 in the old libavb "\0AB0" layout (see
 * tools/ab_control.py): magic, version, then per slot {priority, tries_remaining,
 * successful_boot, reserved}, 12 reserved bytes and a big-endian CRC32 of the first 28.
 * A slot that is never marked successful runs out of tries and the lk falls back to the
 * other one. Android marks itself from its boot_control HAL; on Alpine, inittab runs this
 * once the clock face is up.
 *
 * Like avb_ab_mark_slot_successful(): successful_boot = 1, tries_remaining = 0, priority
 * untouched. Writes nothing when the block's magic or CRC is wrong, when the slot isn't
 * bootable (priority 0, e.g. a `fastboot boot` test right after flashing it), or when it is
 * already marked.
 *
 *   abmark [-n] [-s a|b] [misc-device]
 *     -n  dry run: say what would change
 *     -s  slot (default: the slot whose system_<x> partition is mounted as /)
 *     misc-device defaults to the partition named "misc".
 *
 * Exit: 0 marked, already marked or not bootable; 1 refused or failed.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define AB_OFFSET 0x800
#define AB_SIZE 32

static uint32_t crc32_ieee(const uint8_t *p, size_t n)
{
	uint32_t c = 0xffffffffu;
	while (n--) {
		c ^= *p++;
		for (int k = 0; k < 8; k++)
			c = (c >> 1) ^ (0xedb88320u & -(c & 1));
	}
	return ~c;
}

static int read_small(const char *path, char *buf, size_t len)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	size_t n = fread(buf, 1, len - 1, f);
	fclose(f);
	buf[n] = 0;
	return 0;
}

/* Value of KEY= in a sysfs uevent file, or NULL. */
static const char *uevent_get(const char *uevent, const char *key, char *out, size_t len)
{
	size_t kl = strlen(key);
	for (const char *l = uevent; *l; ) {
		const char *e = strchr(l, '\n');
		size_t ll = e ? (size_t)(e - l) : strlen(l);
		if (ll > kl && !strncmp(l, key, kl) && l[kl] == '=') {
			size_t vl = ll - kl - 1;
			if (vl >= len)
				vl = len - 1;
			memcpy(out, l + kl + 1, vl);
			out[vl] = 0;
			return out;
		}
		if (!e)
			break;
		l = e + 1;
	}
	return NULL;
}

/* Walk /sys/class/block; match either PARTNAME (name) or the "maj:min" dev string (dev). */
static int find_block(const char *name, const char *dev, char *devname, size_t dlen,
		      char *partname, size_t plen)
{
	DIR *d = opendir("/sys/class/block");
	if (!d)
		return -1;
	struct dirent *de;
	int found = -1;
	while (found && (de = readdir(d))) {
		char path[512], ue[2048], v[64], pn[64];
		if (de->d_name[0] == '.')
			continue;
		if (dev) {
			snprintf(path, sizeof path, "/sys/class/block/%s/dev", de->d_name);
			if (read_small(path, v, sizeof v) || strncmp(v, dev, strlen(dev)) ||
			    (v[strlen(dev)] != '\n' && v[strlen(dev)] != 0))
				continue;
		}
		snprintf(path, sizeof path, "/sys/class/block/%s/uevent", de->d_name);
		if (read_small(path, ue, sizeof ue) || !uevent_get(ue, "PARTNAME", pn, sizeof pn))
			continue;
		if (name && strcmp(pn, name))
			continue;
		if (devname && uevent_get(ue, "DEVNAME", v, sizeof v))
			snprintf(devname, dlen, "/dev/%s", v);
		if (partname)
			snprintf(partname, plen, "%s", pn);
		found = 0;
	}
	closedir(d);
	return found;
}

static char slot_of_root(void)
{
	struct stat st;
	char dev[32], pn[64];
	if (stat("/", &st))
		return 0;
	snprintf(dev, sizeof dev, "%u:%u", major(st.st_dev), minor(st.st_dev));
	if (find_block(NULL, dev, NULL, 0, pn, sizeof pn))
		return 0;
	if (!strcmp(pn, "system_a"))
		return 'a';
	if (!strcmp(pn, "system_b"))
		return 'b';
	return 0;
}

int main(int argc, char **argv)
{
	int dry = 0, opt;
	char slot = 0, misc[300] = "";

	while ((opt = getopt(argc, argv, "ns:")) != -1) {
		if (opt == 'n')
			dry = 1;
		else if (opt == 's' && (optarg[0] == 'a' || optarg[0] == 'b') && !optarg[1])
			slot = optarg[0];
		else {
			fprintf(stderr, "usage: abmark [-n] [-s a|b] [misc-device]\n");
			return 1;
		}
	}
	if (optind < argc)
		snprintf(misc, sizeof misc, "%s", argv[optind]);
	else if (find_block("misc", NULL, misc, sizeof misc, NULL, 0)) {
		fprintf(stderr, "abmark: no partition named misc\n");
		return 1;
	}
	if (!slot && !(slot = slot_of_root())) {
		fprintf(stderr, "abmark: / is not on system_a or system_b, give -s\n");
		return 1;
	}

	int fd = open(misc, dry ? O_RDONLY : O_RDWR);
	uint8_t b[AB_SIZE];
	if (fd < 0 || pread(fd, b, AB_SIZE, AB_OFFSET) != AB_SIZE) {
		fprintf(stderr, "abmark: %s: %s\n", misc, strerror(errno));
		return 1;
	}
	uint32_t want = (uint32_t)b[28] << 24 | b[29] << 16 | b[30] << 8 | b[31];
	if (memcmp(b, "\0AB0", 4) || b[4] != 1) {
		fprintf(stderr, "abmark: no \\0AB0 v1 block in %s, not touching it\n", misc);
		return 1;
	}
	if (crc32_ieee(b, 28) != want) {
		fprintf(stderr, "abmark: bad CRC in %s, not touching it\n", misc);
		return 1;
	}

	uint8_t *s = b + (slot == 'a' ? 8 : 12);
	if (s[0] == 0) {
		printf("abmark: slot %c is not bootable (priority 0), leaving it\n", slot);
		return 0;
	}
	if (s[2] == 1 && s[1] == 0) {
		printf("abmark: slot %c already marked successful\n", slot);
		return 0;
	}
	if (dry) {
		printf("abmark: would mark slot %c successful (priority %u, tries %u -> 0)\n",
		       slot, s[0], s[1]);
		return 0;
	}

	s[1] = 0;
	s[2] = 1;
	uint32_t c = crc32_ieee(b, 28);
	b[28] = c >> 24;
	b[29] = c >> 16;
	b[30] = c >> 8;
	b[31] = c;
	if (pwrite(fd, b, AB_SIZE, AB_OFFSET) != AB_SIZE || fsync(fd)) {
		fprintf(stderr, "abmark: writing %s: %s\n", misc, strerror(errno));
		return 1;
	}
	close(fd);
	printf("abmark: marked slot %c successful\n", slot);
	return 0;
}
