#!/bin/sh
# Build the Alpine root filesystem image for the clock's system_<slot> partition (512 MiB).
# Run as root in the Linux build environment (needs qemu-aarch64 binfmt for the chroot,
# aarch64-linux-gnu-gcc and -g++, and LVGL v9.6 in $BUILD/lvgl for the clock face):
#   sudo BUILD=/path/to/build SSH_PUBKEY=/path/to/id_ed25519.pub sh tools/mkrootfs.sh
# Flash with the clock in fastboot mode:
#   fastboot flash system_b build/system_b-alpine.img
#
# Optional settings:
#   CLOCK_SLOT=a|b   the slot it's for (default b); only names the output file
#   VENDOR=FILE      the stock vendor partition image to take the firmware from
#                    (default backup/parts/vendor_a.bin)
#   SSH_PUBKEY=FILE  key authorized for root over SSH; without one, use the USB serial
#                    console (root, no password) and add a key later
#   TZ_NAME=Area/City  time zone (default America/New_York)
#   WALLPAPER=FILE   the clock's background picture (default $BUILD/wallpaper.ppm), PPM
#                    (P6) or baseline JPEG, best 800x480: installed as
#                    /etc/clock/wallpaper.ppm when there's one
#   $BUILD/ha.conf   Home Assistant settings (rootfs-overlay/etc/clock/ha.conf.example: the
#                    URL, a long-lived token): installed as /etc/clock/ha.conf, mode 600
#   WALLPAPER_NIGHT=FILE  the night's picture (default $BUILD/wallpaper-night.ppm), the same
#                    way: /etc/clock/wallpaper-night.ppm
#   WAKE_SOUNDS=DIR  the alarm's wake sounds (default $BUILD/wake-sounds): N-Name.wav,
#                    48 kHz 16-bit stereo, installed in /usr/local/share/clock/wake
#   $BUILD/wifi.conf   a network block from `wpa_passphrase SSID` (it asks for the
#                    password), added to /etc/wpa_supplicant/wpa_supplicant.conf
#   $BUILD/clock-agent (dashboard/build.sh) the dashboard's agent; $BUILD/dashboard.conf
#                    (DASHBOARD_URL=http://server:8780) if the clock can't find it itself
#   CLOCK_VERSION=V  the version written to /etc/clock/version (default: the date and time)
#   $BUILD/squeezelite (tools/build-squeezelite.sh) the Music Assistant player; left out,
#                    with its inittab line, when it isn't there
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:?set BUILD to the build directory holding kernel/ and gcc49/}
SSH_PUBKEY=${SSH_PUBKEY:-}
CLOCK_SLOT=${CLOCK_SLOT:-b}
WORK=$BUILD/alpine
KOUT=$BUILD/kernel/out
STRIP=$BUILD/gcc49/bin/aarch64-linux-android-strip
VENDOR=${VENDOR:-$PROJ/backup/parts/vendor_a.bin}
WALLPAPER=${WALLPAPER:-$BUILD/wallpaper.ppm}
WALLPAPER_NIGHT=${WALLPAPER_NIGHT:-$BUILD/wallpaper-night.ppm}
WAKE_SOUNDS=${WAKE_SOUNDS:-$BUILD/wake-sounds}
ALPINE=3.24.2
TARBALL=alpine-minirootfs-$ALPINE-aarch64.tar.gz
URL=https://dl-cdn.alpinelinux.org/alpine/v${ALPINE%.*}/releases/aarch64/$TARBALL
PACKAGES="dropbear openssh-sftp-server wpa_supplicant hostapd iw alsa-utils i2c-tools ca-certificates tzdata font-inter jq flac-libs libvorbis opusfile soxr faad2-libs libmad mpg123 mpg123-libs dbus bluez bluez-alsa bluez-alsa-utils bluez-tools libjpeg-turbo-utils caps zam-plugins-ladspa faad2 umtprd"
TZ_NAME=${TZ_NAME:-America/New_York}
SIZE=512M
OUT=$PROJ/build/system_${CLOCK_SLOT}-alpine.img

case "$CLOCK_SLOT" in a|b) ;; *) echo "CLOCK_SLOT must be a or b" >&2; exit 2 ;; esac
[ -r "$VENDOR" ] || { echo "no vendor image at $VENDOR (set VENDOR)" >&2; exit 1; }

mkdir -p "$WORK"
cd "$WORK"
if [ ! -f "$TARBALL" ]; then
	curl -sfO "$URL"
	curl -sf "$URL.sha256" | sha256sum -c
fi
rm -rf rootfs
mkdir rootfs
tar -xzf "$TARBALL" -C rootfs

cp /etc/resolv.conf rootfs/etc/resolv.conf
# Under qemu-user, apk can't set the setuid bit of dbus's launch helper ("failed to
# preserve ...: permission") and reports an error: then every package must still be
# there, and the bit is set from here.
chroot rootfs /bin/sh -c "apk update >/dev/null && apk add --no-progress $PACKAGES >/dev/null" ||
	chroot rootfs apk info -e $PACKAGES >/dev/null
chmod 4750 rootfs/usr/libexec/dbus-daemon-launch-helper
# /etc/asound.conf's default device runs caps' equaliser and zam's limiter: without them
# there'd be no sound
for p in caps.so ZaMaximX2-ladspa.so; do
	[ -e rootfs/usr/lib/ladspa/$p ] || { echo "$p missing (asound.conf needs it)" >&2; exit 1; }
done
rm -f rootfs/etc/resolv.conf

cp -a "$PROJ/rootfs-overlay/." rootfs/
# the scripts must be executable, even from a copy of the project that lost it (files sent
# through GitHub's website, a zip)
for f in rootfs/usr/local/bin/* rootfs/etc/clock/*; do
	[ "$(head -c 2 "$f")" != '#!' ] || chmod 755 "$f"
done
chown -R root:root rootfs/etc rootfs/usr/local

# Wi-Fi/BT modules from our kernel build, stripped of debug info (41 MB -> 3 MB).
mkdir -p rootfs/lib/modules rootfs/lib/firmware
for ko in misc/mediatek/connectivity/wlan/gen4-mt7668/wlan_drv_gen4_mt7668.ko \
	  misc/mediatek/connectivity/bt/mt76xx/sdio/btmtksdio.ko; do
	"$STRIP" --strip-debug -o "rootfs/lib/modules/$(basename $ko)" "$KOUT/drivers/$ko"
done

# Firmware from the stock vendor partition. FT6336U_*.bin (touch) is deliberately left out:
# the touch driver reflashes the controller when it finds a newer file.
for fw in EEPROM_MT7668.bin TxPwrLimit_MT76x8.dat WIFI_RAM_CODE2_SDIO_MT7668.bin \
	  WIFI_RAM_CODE_MT7668.bin mt7668_patch_e2_hdr.bin wifi.cfg rgx.fw.signed.22.40.54.30; do
	debugfs -R "dump /firmware/$fw rootfs/lib/firmware/$fw" "$VENDOR" 2>/dev/null
	[ -s "rootfs/lib/firmware/$fw" ] || { echo "missing firmware $fw" >&2; exit 1; }
done

# The clock face (userspace/clockface), started from inittab.
make -s -C "$PROJ/userspace/clockface" LVGL="$BUILD/lvgl" OUT="$BUILD/clockface-out"
install -m 755 "$BUILD/clockface-out/clockface" rootfs/usr/local/bin/clockface
# Backlight from the ambient light sensor, also started from inittab.
aarch64-linux-gnu-gcc -O2 -static -Wall -o rootfs/usr/local/bin/autobright \
	"$PROJ/userspace/autobright.c" -lm
# Music Assistant player (built by tools/build-squeezelite.sh), when there is one.
if [ -x "$BUILD/squeezelite" ]; then
	install -m 755 "$BUILD/squeezelite" rootfs/usr/local/bin/squeezelite
else
	sed -i '/^# Music Assistant player/,/music-player$/d' rootfs/etc/inittab
fi
# The dashboard's agent (dashboard/build.sh), when built: pairing, remote control and updates
# the clock asks for (dashboard/LISEZMOI.md). DASHBOARD_URL in $BUILD/dashboard.conf skips the
# search for the dashboard on the network.
if [ -x "$BUILD/clock-agent" ]; then
	install -m 755 "$BUILD/clock-agent" rootfs/usr/local/bin/clock-agent
	if [ -r "$BUILD/dashboard.conf" ]; then
		install -m 644 "$BUILD/dashboard.conf" rootfs/etc/clock/dashboard.conf
	fi
else
	echo "no $BUILD/clock-agent (sh dashboard/build.sh): no dashboard" >&2
	sed -i '/^# The dashboard/,/clock-agent serve/d' rootfs/etc/inittab
fi
# The version: the dashboard compares it with its update packages (tools/mkupdate.sh).
CLOCK_VERSION=${CLOCK_VERSION:-$(date +%Y.%m.%d-%H%M)}
echo "$CLOCK_VERSION" > rootfs/etc/clock/version
# Bluetooth: MediaTek's /dev/stpbt relayed to BlueZ.
mkdir -p rootfs/usr/local/sbin
aarch64-linux-gnu-gcc -O2 -static -Wall -o rootfs/usr/local/sbin/btrelay "$PROJ/userspace/btrelay.c"
# Buttons, mic switch and taps.
aarch64-linux-gnu-gcc -O2 -static -Wall -o rootfs/usr/local/bin/clockkeys \
	"$PROJ/userspace/clockkeys.c"
# `reboot-to bootloader`: straight to fastboot (freestanding, no libc), and a display test.
aarch64-linux-gnu-gcc -Os -static -nostdlib -ffreestanding -fno-stack-protector \
	-o rootfs/usr/local/sbin/reboot-to "$PROJ/initramfs/probe/reboot-to.c"
aarch64-linux-gnu-gcc -O2 -static -Wall -o rootfs/usr/local/sbin/fbtest "$PROJ/userspace/fbtest.c"
# Marks the running slot as booted fine for the bootloader (inittab, after a minute).
aarch64-linux-gnu-gcc -O2 -static -Wall -o rootfs/usr/local/sbin/abmark "$PROJ/userspace/abmark.c"
# The clock face's fonts: static Inter weights (userspace/clockface/fonts, OFL).
mkdir -p rootfs/usr/share/fonts/clock
install -m 644 "$PROJ"/userspace/clockface/fonts/*.otf "$PROJ/userspace/clockface/fonts/OFL.txt" \
	rootfs/usr/share/fonts/clock/

# The background picture, when there's one (BACKGROUND in /etc/clock/clockface.conf).
if [ -r "$WALLPAPER" ]; then
	install -m 644 "$WALLPAPER" rootfs/etc/clock/wallpaper.ppm
fi
# and the night's (WALLPAPER_NIGHT): a dark room, or no touch for 10 minutes
if [ -r "$WALLPAPER_NIGHT" ]; then
	install -m 644 "$WALLPAPER_NIGHT" rootfs/etc/clock/wallpaper-night.ppm
fi

# Home Assistant (alarms and music through Music Assistant), when set up: holds a token
if [ -r "$BUILD/ha.conf" ]; then
	install -m 600 "$BUILD/ha.conf" rootfs/etc/clock/ha.conf
fi

# The wake sounds, when there are some (clock-alarm wake): WAV, 48 kHz 16-bit stereo, named
# N-Name.wav (N for the order "all" plays them in; Name is what the settings screen shows).
if ls "$WAKE_SOUNDS"/*.wav >/dev/null 2>&1; then
	mkdir -p rootfs/usr/local/share/clock/wake
	install -m 644 "$WAKE_SOUNDS"/*.wav rootfs/usr/local/share/clock/wake/
fi

mkdir -p -m 700 rootfs/root/.ssh
if [ -n "$SSH_PUBKEY" ]; then
	cp "$SSH_PUBKEY" rootfs/root/.ssh/authorized_keys
	chmod 600 rootfs/root/.ssh/authorized_keys
else
	echo "no SSH_PUBKEY: SSH logins need a key in /root/.ssh/authorized_keys later" >&2
fi
# Wi-Fi network from $BUILD/wifi.conf (wpa_passphrase output), without the plain-text
# password comment wpa_passphrase adds.
if [ -r "$BUILD/wifi.conf" ]; then
	grep -v '^[[:space:]]*#psk=' "$BUILD/wifi.conf" >> rootfs/etc/wpa_supplicant/wpa_supplicant.conf
fi
chmod 600 rootfs/etc/wpa_supplicant/wpa_supplicant.conf
cp "rootfs/usr/share/zoneinfo/$TZ_NAME" rootfs/etc/localtime
echo "$TZ_NAME" > rootfs/etc/timezone
mkdir -p rootfs/etc/dropbear rootfs/var/log

# ext4 without metadata_csum_seed/orphan_file-era features, for the 4.4 kernel.
rm -f "$OUT"
mke2fs -q -t ext4 -O ^metadata_csum,^metadata_csum_seed -L clockroot -d rootfs "$OUT" "$SIZE"
[ -z "${SUDO_UID:-}" ] || chown "$SUDO_UID" "$OUT"
echo "$OUT: $(du -h --apparent-size "$OUT" | cut -f1) ($(du -sh rootfs | cut -f1) used)"
