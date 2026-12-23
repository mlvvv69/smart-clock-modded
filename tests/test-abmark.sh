#!/bin/sh
# Host test for userspace/abmark.c: builds it with the host compiler and runs it on fake misc
# images. Run from anywhere: sh tests/test-abmark.sh
set -eu

PROJ=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

cc -O2 -Wall -Wextra -Werror -o "$T/abmark" "$PROJ/userspace/abmark.c"

# mkmisc FILE A_PRI A_TRIES A_OK B_PRI B_TRIES B_OK [corrupt]
mkmisc() {
	python3 - "$@" <<'EOF'
import struct, sys, zlib
f, ap, at, ao, bp, bt, bo = sys.argv[1], *map(int, sys.argv[2:8])
blk = b"\0AB0" + bytes([1, 0, 0, 0]) + bytes([ap, at, ao, 0, bp, bt, bo, 0]) + bytes(12)
blk += struct.pack(">I", zlib.crc32(blk))
if len(sys.argv) > 8:
    blk = blk[:20] + b"\x55" + blk[21:]
img = bytearray(b"\xa5" * (1 << 20))
img[0x800:0x820] = blk
open(f, "wb").write(img)
EOF
}

fail() { echo "FAIL: $*"; exit 1; }

# 1. A active but not yet successful: abmark -s a marks it, CRC stays valid.
mkmisc "$T/m1" 15 7 0 14 0 1
cp "$T/m1" "$T/m1.orig"
"$T/abmark" -s a "$T/m1" || fail "abmark -s a exited $?"
out=$(python3 "$PROJ/tools/ab_control.py" decode "$T/m1")
echo "$out" | grep -q 'crc ok' || fail "crc after marking: $out"
echo "$out" | grep -q 'slot A: priority 15, tries 0, successful 1' || fail "slot A: $out"
echo "$out" | grep -q 'slot B: priority 14, tries 0, successful 1' || fail "slot B changed: $out"
# Nothing outside the 32-byte block may change.
python3 - "$T/m1" "$T/m1.orig" <<'EOF' || fail "bytes outside the block changed"
import sys
a, b = open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read()
sys.exit(0 if a[:0x800] == b[:0x800] and a[0x820:] == b[0x820:] else 1)
EOF

# 2. Already successful: exit 0, file untouched.
cp "$T/m1" "$T/m2"
"$T/abmark" -s a "$T/m2" || fail "second run exited $?"
cmp -s "$T/m1" "$T/m2" || fail "second run rewrote the block"

# 3. Bad CRC: refuse (exit 1), file untouched.
mkmisc "$T/m3" 15 7 0 14 0 1 corrupt
cp "$T/m3" "$T/m3.orig"
if "$T/abmark" -s a "$T/m3" 2>/dev/null; then fail "accepted a bad CRC"; fi
cmp -s "$T/m3" "$T/m3.orig" || fail "wrote despite a bad CRC"

# 4. No magic: refuse, untouched.
python3 -c "open('$T/m4','wb').write(bytes(1 << 20))"
if "$T/abmark" -s a "$T/m4" 2>/dev/null; then fail "accepted a missing block"; fi
python3 -c "import sys; sys.exit(any(open('$T/m4','rb').read()))" || fail "wrote into an empty misc"

# 5. Slot not bootable (priority 0, e.g. RAM test boot right after flashing): leave it.
mkmisc "$T/m5" 0 0 0 15 0 1
cp "$T/m5" "$T/m5.orig"
"$T/abmark" -s a "$T/m5" || fail "priority-0 slot exited $?"
cmp -s "$T/m5" "$T/m5.orig" || fail "marked an unbootable slot"

# 6. Dry run changes nothing.
mkmisc "$T/m6" 15 7 0 14 0 1
cp "$T/m6" "$T/m6.orig"
"$T/abmark" -n -s a "$T/m6" | grep -q 'would mark slot a' || fail "dry run message"
cmp -s "$T/m6" "$T/m6.orig" || fail "dry run wrote"

# 7. Slot b works too and leaves a alone.
mkmisc "$T/m7" 14 0 1 15 7 0
"$T/abmark" -s b "$T/m7" || fail "abmark -s b exited $?"
out=$(python3 "$PROJ/tools/ab_control.py" decode "$T/m7")
echo "$out" | grep -q 'slot B: priority 15, tries 0, successful 1' || fail "slot B: $out"
echo "$out" | grep -q 'slot A: priority 14, tries 0, successful 1' || fail "slot A changed: $out"

echo PASS
