#!/bin/sh
# Put Linux (Alpine and the clock face) on the clock's slot A, keeping Android on slot B.
# With the clock in fastboot mode (hold volume up while plugging it in) and connected by USB:
#   sh tools/install-slot-a.sh [--dry-run] [--yes] [--commit]
#
# It writes boot_a and system_a only (never a *_b partition), then starts Linux once from
# RAM (fastboot boot): unplugging or restarting the clock brings Android back.
#   --commit   also make slot A the one the clock starts (fastboot set_active a). Linux tells
#              the bootloader it came up fine after a minute (abmark); if it doesn't, the
#              bootloader falls back to Android on slot B after a few tries.
#   --dry-run  only show the fastboot commands
#   --yes      don't ask before each step
# Back to Android at any time, from fastboot mode: fastboot set_active b
#
# Images: BOOT_IMG (default build/boot_a-linux.img, from tools/repack_boot.py) and
# SYSTEM_IMG (default build/system_a-alpine.img, from CLOCK_SLOT=a tools/mkrootfs.sh).
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
BOOT_IMG=${BOOT_IMG:-$PROJ/build/boot_a-linux.img}
SYSTEM_IMG=${SYSTEM_IMG:-$PROJ/build/system_a-alpine.img}
DRY=0 YES=0 COMMIT=0
for arg; do
	case "$arg" in
	--dry-run) DRY=1 ;;
	--yes) YES=1 ;;
	--commit) COMMIT=1 ;;
	*) sed -n '2,17s/^# \{0,1\}//p' "$0" >&2; exit 2 ;;
	esac
done

die() { echo "install-slot-a: $*" >&2; exit 1; }

ask() {		# question: carry on only on "o" (oui) / "y"
	[ $YES = 1 ] && return 0
	printf '%s [o/N] ' "$1"
	read -r answer
	case "$answer" in o|O|oui|y|Y|yes) ;; *) die "stopped" ;; esac
}

run() {
	echo "+ $*"
	[ $DRY = 1 ] || "$@"
}

# fastboot getvar prints "name: value" on stderr
getvar() {
	fastboot getvar "$1" 2>&1 | sed -n "s/^$1: *//p" | head -1
}

# the one place partitions are written: slot A only
flash() {
	case "$1" in
	boot_a|system_a) ;;
	*) die "refusing to write $1 (only boot_a and system_a)" ;;
	esac
	run fastboot flash "$1" "$2"
}

# ---- the images ---------------------------------------------------------------------------
[ -r "$BOOT_IMG" ] || die "no boot image at $BOOT_IMG"
[ -r "$SYSTEM_IMG" ] || die "no system image at $SYSTEM_IMG"
[ "$(head -c 8 "$BOOT_IMG")" = ANDROID! ] || die "$BOOT_IMG isn't an Android boot image"
# the initramfs keeps its log 16 MiB into boot_a: the image must end before that
[ "$(wc -c < "$BOOT_IMG")" -lt 16777216 ] || die "$BOOT_IMG is 16 MiB or more"
# the initramfs only mounts a partition labelled clockroot
[ "$(dd if="$SYSTEM_IMG" bs=1 skip=1144 count=9 2>/dev/null)" = clockroot ] ||
	die "$SYSTEM_IMG isn't labelled clockroot (build it with tools/mkrootfs.sh)"
echo "boot:    $BOOT_IMG"
echo "system:  $SYSTEM_IMG"

# ---- the clock ------------------------------------------------------------------------------
command -v fastboot >/dev/null || die "no fastboot (sudo apt install fastboot)"
if [ $DRY = 0 ]; then
	n=$(fastboot devices | grep -c . || true)
	[ "$n" = 1 ] || die "expected one device in fastboot mode, found $n (hold volume up while plugging the clock in)"
	product=$(getvar product)
	unlocked=$(getvar unlocked)
	slot=$(getvar current-slot)
	echo "clock:   product $product, unlocked $unlocked, current slot $slot"
	[ "$product" = mt8167s ] || die "this isn't a Smart Clock (product $product)"
	[ "$unlocked" = yes ] || die "the bootloader is locked (docs/01-unlocking.md)"
fi

ask "Write Linux to boot_a and system_a (slot B and Android stay as they are)?"
flash boot_a "$BOOT_IMG"
flash system_a "$SYSTEM_IMG"

if [ $COMMIT = 1 ]; then
	ask "Make slot A the clock's slot and restart it on Linux?"
	run fastboot set_active a
	run fastboot reboot
	echo "Linux starts from slot A from now on. Back to Android: fastboot set_active b"
else
	ask "Start Linux once from RAM (Android comes back at the next restart)?"
	run fastboot boot "$BOOT_IMG"
	echo "Linux is starting. To start it every time: sh tools/install-slot-a.sh --commit"
fi
