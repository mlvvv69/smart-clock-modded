#!/bin/sh
# The dashboard's pictures of the faces and the backgrounds (dashboard/cmd/smartclock-dashboard/web/
# faces and backs), drawn again by the clock face itself: after a change to faces.c, or to backs[]
# in gfx.c. In the Linux VM, once tools/clocksim.sh has drawn its views:
#   sh tools/previews.sh FOLDER	the folder clocksim.sh wrote to
set -eu
cd "$(dirname "$0")/.."
VIEWS=${1:?the folder of the views}
BUILD=${BUILD:-$PWD/build}
WEB=$PWD/dashboard/cmd/smartclock-dashboard/web
mkdir -p "$VIEWS/backs/run" "$WEB/faces" "$WEB/backs"
SIM_BACKS=$VIEWS/backs SIM_RUN=$VIEWS/backs/run SIM_FONTS=$PWD/userspace/clockface/fonts \
	"$BUILD/clockface-sim/clockface"
python3 -I - "$VIEWS" "$WEB" <<'PY'
import glob, os, sys
from PIL import Image

views, web = sys.argv[1:]
faces = "liquide titan flottant verre californie solaire anneaux modulaire calendrier monde mots volets".split()
for k in faces:
    im = Image.open(f"{views}/cadran-{k}.png").convert("RGB").resize((400, 240), Image.LANCZOS)
    im.save(f"{web}/faces/{k}.jpg", quality=86, optimize=True)
backs = {os.path.basename(p)[:-4]: Image.open(p).convert("RGB") for p in glob.glob(f"{views}/backs/*.ppm")}
# the time of day's: a band of each
w, h = backs["day"].size
backs["auto"] = Image.new("RGB", (w, h))
for i, k in enumerate(("dawn", "day", "evening", "night")):
    x = i * w // 4
    backs["auto"].paste(backs[k].crop((x, 0, x + w // 4, h)), (x, 0))
for k, im in backs.items():
    im.save(f"{web}/backs/{k}.jpg", quality=90, optimize=True)
print(len(faces), "faces,", len(backs), "backgrounds")
PY
