# 02 — Full backup over the BootROM (mtkclient)

Before changing anything, take a full image of the eMMC. MediaTek SoCs have a BootROM
download mode that works even if everything on the eMMC is broken, so with a backup the
clock is very hard to brick permanently.

[mtkclient](https://github.com/bkerler/mtkclient) talks to that mode. On the MT8167 the
BootROM exploit ("kamakiri") works; the SoC has secure boot and DAA enabled but no SLA.

## Entering BootROM mode

It's the same button as fastboot, **volume up**: the clock goes through BootROM mode for a few
seconds on its way to fastboot. So mtkclient has to be **waiting already**, to catch it there.

1. Unplug the clock's power adapter, and wait about ten seconds. Connect the USB-A to USB-A
   cable to the computer: on its own, it doesn't start the clock.
2. Start the mtkclient command (`mtk printgpt` first: it only reads). It waits for the clock.
3. Hold **volume up**, plug the power adapter in, and keep holding for 5 to 10 seconds, until
   mtkclient says it found the clock. The screen stays **dark**. It then runs the exploit by
   itself, in RAM only.
4. When the command is done, unplug the power adapter. **Each command needs steps 1 to 3 again.**

If nothing happens, the clock went on to fastboot: nothing was written, so unplug the power and
try again. It can take two or three tries. `lsusb` tells the modes apart:

| USB ID | Mode |
|---|---|
| `0e8d:0003` | BootROM: the right one |
| `0e8d:2000` | Preloader (volume down alone): unplug, and use volume up |
| `0e8d:2001` | Still held by the last mtkclient command: unplug the power first |
| `0bb4:0c01` | Fastboot: mtkclient wasn't waiting, or missed it |

The USB cable can stay connected to the computer when the clock restarts: that's how we do it on
ours. One other project saw its computer's USB ports cut out as Android started; only if that
happens to you, unplug the cable.

We haven't replayed these steps on our own clock. They come from three other Gen 1 projects, which
agree on the button and on having mtkclient wait:
[lenovo-clock-ha-kiosk](https://github.com/appriocoles/lenovo-clock-ha-kiosk/blob/main/devices/cube/README.md)
(also the source of the USB IDs),
[lenovo-smart-clock-ha-public](https://github.com/jegoforth/lenovo-smart-clock-ha-public/blob/main/docs/04-backup.md)
(also the USB ports that cut out) and
[techo5](https://github.com/HuskerMinion/techo5/pull/1071).

## macOS setup notes

mtkclient is installed in a `uv` project pinned to Python 3.12 (see
[`pyproject.toml`](../pyproject.toml)). Things that needed fixing on an Apple Silicon Mac:

- `keystone-engine`, `capstone` and `unicorn` aren't declared by mtkclient; add them. Don't
  install the PyPI package called `keystone` (that's OpenStack).
- `keystone-engine` can't find its own library: `brew install keystone` and set
  `LIBKEYSTONE_PATH=/opt/homebrew/lib`.
- mtkclient imports `mfusepy`, which needs a libfuse: with fuse-t installed, set
  `FUSE_LIBRARY_PATH=/usr/local/lib/libfuse-t.dylib` (`libfuse3.dylib` crashes).
- `USB CORE ERROR [Errno 13] Access denied` means the macOS serial driver grabbed the
  device: run mtkclient as root, preserving the environment:

```sh
set -a; source .env; set +a      # LIBKEYSTONE_PATH, FUSE_LIBRARY_PATH
sudo --preserve-env=LIBKEYSTONE_PATH,FUSE_LIBRARY_PATH .venv/bin/mtk printgpt
```

## What to save

```sh
mtk printgpt > gpt.txt                     # partition table
mtk rf full_user.bin                       # whole user area (~7.3 GiB, ~40 min)
mtk r preloader boot1.bin --parttype boot1   # preloader (eMMC boot area 1)
mtk r preloader boot2.bin --parttype boot2   # eMMC boot area 2 (empty on this unit)
```

The image is mostly empty space and compresses to under a tenth of its size (7.3 GiB to
about 0.7 GiB here). To keep it compressed, check it against the original's checksum, then
remove the original:

```sh
zstd -T0 -10 --long=27 full_user.bin -o full_user.bin.zst
zstd -dc --long=27 full_user.bin.zst | shasum -a 256     # must match full_user.bin's
zstd -d --long=27 full_user.bin.zst                      # back to full_user.bin, to restore
```

Then split the full image into partitions and sanity-check each one:

```sh
uv run python tools/split_dump.py backup/full_user.bin backup/gpt.txt backup/parts
```

[`tools/split_dump.py`](../tools/split_dump.py) writes one `<name>.bin` per partition plus
`SHA256SUMS`, and checks the formats it knows (GPT, Android boot images, vbmeta, lk, ext4).

**Keep the backup private**: it holds the clock's own keys and your Wi-Fi password.

The irreplaceable pieces are the full image, `boot1`/`boot2` (preloader) and `seccfg`.
Everything else can be rebuilt or re-downloaded, but keep them anyway: later steps read
`boot_a`, `vendor_a` and `oem_a` from the backup.

## Findings

- A/B layout: `lk`, `tee`, `boot`, `system`, `vbmeta`, `vendor`, `oem` and
  `oem_bootloader` all have `_a` and `_b` copies. There's no recovery partition.
- `nvram` is all zeros **on the device** (the neighbouring partitions parse fine). The
  Android Things build simply doesn't use MediaTek's nvram, so don't chase it.
- `factory` is a nearly empty ext4 (label `factory_iot`). Device config lives there.
- `seccfg` v4 is locked (`lock_state=1`). `mtk da seccfg unlock` can rewrite it, but it
  isn't needed: the fastboot unlock in [01](01-unlocking.md) is what the bootloader honours.
- Reading a single partition later is quick, e.g. `mtk r boot_b boot_b.bin`; this was used
  as a debug channel in [04](04-booting-a-custom-kernel.md).
