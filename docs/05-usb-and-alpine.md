# 05 — USB console and Alpine Linux

## A shell over USB, no UART needed

The clock's USB-A port can be a USB *device*, which is how fastboot works. The kernel can do
the same with a configfs USB gadget, giving a root shell over the same cable used for
fastboot. No serial adapter and no soldering.

Two things are needed:

1. **Force device mode.** The port's OTG ID pin is pulled low internally, which means
   "host". `CONFIG_MTK_MUSB_SW_WITCH_MODE` adds a sysfs switch:
   `echo device > /sys/devices/platform/soc/mt_usb/swmode`.
2. **A gadget** with CDC-ACM (serial) and CDC-ECM (network) functions, bound to the
   `musb-hdrc` controller. See [`initramfs/init`](../initramfs/init).

On macOS it shows up as `/dev/cu.usbmodem*` (macOS asks once whether to allow the
accessory) and a new network interface. The clock is `192.168.7.2`; give the Mac
`192.168.7.1`:

```sh
screen /dev/cu.usbmodem* 115200                       # serial shell
sudo ifconfig enX 192.168.7.1 netmask 255.255.255.0   # then telnet/ssh 192.168.7.2
```

Known problem: the USB network link handles pings and interactive use, but **bulk
transfers stall** after roughly 30–230 KB in either direction. So we move files with
`fastboot flash` or over Wi-Fi instead.

### The port as a charger

Lenovo's system charges a phone on this port. Here the kernel's own switch by the ID pin is compiled
out (`CONFIG_MTK_MUSB_SW_WITCH_MODE`), and [`initramfs/init`](../initramfs/init) chooses the device
side at each start, so nothing gives the port its 5 V. Writing `host` to `swmode` does
(`mt_usb_set_vbus`), and `device` takes it away.

**The controller has to be awake first.** In this build `mt_usb_connect` and `mt_usb_disconnect` are
empty, so the controller is only started when something writes `device` to `swmode`, and only if a cable
gives power at that moment (`usb_cable_connected`). Started without one, it stays off: a computer plugged
in later isn't seen, and `host` then writes to registers whose clock isn't running
(`musb_generic_disable`), which is ignored at best. So
`echo 1 > /sys/module/musb_hdrc/parameters/musb_force_on`, then `device`, wake it up and keep it awake;
`clock-usb` does that at each start, and before each change. Changing the gadget puts it to sleep again.

[`clock-usb`](../rootfs-overlay/usr/local/bin/clock-usb) does it, from Réglages or the dashboard: `pc`
(the default) or `charger`, kept in `/var/lib/clock/usb`. A computer gives 5 V too, and two supplies on
one line can harm its port, so:

- it never switches once a computer has been seen, in `/sys/class/udc/*/state` or `current_speed`. This
  kernel leaves the state at `configured` after an unplugging, so it takes a restart without the
  computer. A computer that's off isn't seen: hence the warning on the screen;
- at a start it waits until 45 s of uptime, for a computer to show up, before switching, and 5 s each
  time it has just woken the port up;
- it writes `/var/lib/clock/usb.trying` just before, and removes it 20 s later: found at the next start,
  it means that the clock went down with it, and the port goes back to `pc`. `usb.waking` does the same
  for the waking up: found at a start, the port is left asleep until something is chosen.

Then it checks: `/sys/class/switch/otg_state/state` has to be 1, and `ocp-gpio` in
`/sys/kernel/debug/gpio` (the pin that `mt_usb_set_vbus` drives) `hi`. `hi` is sure, and `lo` after a
`hi` means that the power was cut. `lo` from the beginning may only mean that the chip doesn't read a pin
it drives: the state is then `unsure`, and the screen says so. It's the kernel's order that is checked,
not the volts on the port.

### Sending files

`clock-usb files`, from Réglages, the dashboard, or **volume + and − held for 2 seconds**
(`BOTH_LONG` in `keys.conf`; the same again stops it): the clock shows a computer two folders, as an
Android phone does (MTP), `Fichiers` (`/var/lib/clock/files`, to read and write) and `Sonneries` (the
wake sounds, to read). Windows opens it by itself; macOS needs a program for Android phones.

- The program is Alpine's [`umtprd`](https://github.com/viveris/uMTP-Responder) (GPL-3.0), through
  FunctionFS, with [`usb-files.conf`](../rootfs-overlay/etc/clock/usb-files.conf). It runs as `nobody`:
  it can't read what's private, nor take the disk's last 5 %.
- The function changes inside the one gadget that `initramfs/init` made: this kernel has a single
  `android0` device for all gadgets (`CONFIG_USB_CONFIGFS_UEVENT`), and a second gadget breaks it. The
  serial console and the USB network come back with `pc`.
- It isn't kept over a restart, and it never goes straight back to `charger` once a computer was seen.
- The USB network stalls on bulk transfers (above). Whether big files suffer from it too isn't known.

All of this comes from reading the kernel's source (`usb20.c`, `usb20_host.c`, `configfs.c`), and is
tested against made-up files ([`tests/test-usb.sh`](../tests/test-usb.sh)), not on a real clock yet.
`clock-usb report` prints what the kernel says of the port; the dashboard shows it in the logs.

The community UART (USB-A pins 5/6, **1.8 V**, 921600 baud) is documented in
[lenovo-cube-hacking](https://github.com/untocodes/lenovo-cube-hacking), but none of this
work needed it.

## The Alpine root filesystem

[`tools/mkrootfs.sh`](../tools/mkrootfs.sh) builds a 512 MiB ext4 image for `system_b` (the
unused slot-B copy of Android's system partition):

- Alpine 3.24 aarch64 minirootfs, plus `dropbear`, `wpa_supplicant`, `iw`, `alsa-utils`,
  `i2c-tools` and a few others, installed with `apk` in a chroot (qemu binfmt emulation in
  the build VM).
- [`rootfs-overlay/`](../rootfs-overlay/): busybox init (no OpenRC), the boot script
  `/etc/clock/rcS`, audio setup and the register tables.
- The Wi-Fi kernel module (stripped) and firmware, extracted from your own `vendor_a`
  backup.
- Your SSH public key for `root` (dropbear runs key-only).
- ext4 made without `metadata_csum` features, for the 4.4 kernel.

About 40 MB is used.

```sh
fastboot flash system_b build/system_b-alpine.img   # raw image; fastboot sparses it
fastboot boot build/boot_linux.img                   # try it without changing the boot slot
```

Busybox `init` runs `/etc/clock/rcS` (mounts, audio, USB network, Wi-Fi, time), then a
serial login on the USB port, dropbear, and a watchdog daemon.

### Time

The clock has no working RTC and starts in 2009 on every boot. chrony 4.8 refused every
server here (`No suitable source for synchronisation`), while busybox `ntpd` works. So
`rcS` waits for DHCP and DNS, steps the time once with `ntpd -q`, then keeps `ntpd`
running.

## Making Alpine the default boot

With `boot_linux.img` in `boot_b`, the remaining step is telling the bootloader to prefer
slot B. It keeps A/B state in the `misc` partition at offset `0x800`, in the old libavb
**`\0AB0`** format (32 bytes):

| Offset | Field |
|---|---|
| 0 | magic `00 41 42 30` |
| 4 | version major 1, minor 0, 2 reserved |
| 8 | slot A: priority, tries remaining, successful, reserved |
| 12 | slot B: same |
| 16 | 12 reserved bytes |
| 28 | CRC32 (big-endian) of bytes 0–27 |

We set **A = priority 14, successful** and **B = priority 15, successful**. Marking B
"successful" matters: otherwise the bootloader counts down retries and falls back to A, and
nothing on Alpine tells it the boot succeeded. [`tools/ab_control.py`](../tools/ab_control.py)
decodes a `misc` dump and builds the block (`build --prefer b ab_slotb.bin`). Then, from the
running clock:

```sh
dd if=build/boot_linux.img of=/dev/mmcblk0p16 bs=1M conv=fsync     # boot_b
dd if=ab_slotb.bin of=/dev/mmcblk0p3 bs=1 seek=2048 count=32 conv=notrunc,fsync  # misc
```

(Partition numbers are from this unit's GPT; check yours via `PARTNAME` in
`/sys/class/block/*/uevent`.)

Note that `fastboot flash system_b` sets slot B's priority to 0 (unbootable), so write the
A/B block after flashing.

The downside of "successful": a broken kernel in `boot_b` won't fall back to Android by
itself. So test new kernels with `fastboot boot` first, and keep the last good image.

### Going back to Android

Hold volume up while powering on (fastboot), then:

```sh
fastboot set_active a
```

Slot A (`boot_a`, `system_a`, `vendor_a`) is never modified by any of this.

To come back, `fastboot set_active b` from fastboot mode. That leaves slot B with retries
counting down and not "successful", so once Alpine is up, write the A/B block above again
(or the 32 bytes saved from `misc` before switching), or the bootloader returns to Android
after a few boots.

On this unit, stock Android no longer gets past its boot animation, neither from storage nor
with `fastboot boot` of the original `boot_a` (which reached the "set up with Google Home"
screen once, right after the AVB unlock). Slot A is unchanged, so it's probably Android's own
state in `userdata`; with no adb or serial console on this build, it wasn't pursued.
