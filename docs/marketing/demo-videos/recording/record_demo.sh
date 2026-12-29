#!/bin/bash
# Records the demo video with sample data: ../file_tracker-demo-<version>.mp4 (version from the Makefile)
#
#   ./record_demo.sh                       full quality (about 2 minutes)
#   FAST=1 ./record_demo.sh preview.mp4    quick low-frame-rate preview
#
# Needs ffmpeg, python3 and the app's build dependencies. A File Tracker window opens while it runs.
# The sample drives are temporary disk images mounted at /Volumes/Demo, /Volumes/Photo Archive and
# /Volumes/Photo Archive Backup; they are removed at the end. Your own databases are not used.
#
# Copyright (c) 2026 Dennis Metzger
# SPDX-License-Identifier: MIT
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../../.." && pwd)"
VERSION="$(sed -n 's/^VERSION = //p' "$REPO/Makefile")"
OUT="${1:-$HERE/../file_tracker-demo-$VERSION.mp4}"
VOLUMES=("Demo" "Photo Archive" "Photo Archive Backup")
WORK="$(mktemp -d)"
ATTACHED=()

cleanup() {
    for v in ${ATTACHED[@]+"${ATTACHED[@]}"}; do  # only the images attached below
        hdiutil detach -quiet "/Volumes/$v" || hdiutil detach -quiet -force "/Volumes/$v" || echo "Could not eject $v" >&2
    done
    rm -rf "$WORK"
}
trap cleanup EXIT

for v in "${VOLUMES[@]}"; do
    [[ ! -e "/Volumes/$v" ]] || { echo "/Volumes/$v already exists; eject it first" >&2; exit 1; }
done

unset File_Tracker_DB_PATH
make -C "$REPO" file_tracker
BREW="$(brew --prefix)"
gcc -O1 -w -DFT_VERSION="\"$VERSION\"" -I"$REPO" \
    -I"$BREW/opt/openssl@3/include" -I"$BREW/opt/sqlite/include" \
    -L"$BREW/opt/openssl@3/lib" -L"$BREW/opt/sqlite/lib" $(pkg-config --cflags --libs gtk4) \
    -o "$WORK/demo" "$HERE/demo.c" "$REPO/macos_dock_menu.m" "$REPO/macos_appearance.m" \
    -lssl -lcrypto -lsqlite3 -framework Cocoa

for v in "${VOLUMES[@]}"; do
    hdiutil create -quiet -size 4t -type SPARSE -fs APFS -volname "$v" "$WORK/$v"
    hdiutil attach -quiet -nobrowse "$WORK/$v.sparseimage"
    ATTACHED+=("$v")
done
mkdir -p /Volumes/Demo/db/FileTracker
printf '.DS_Store\n.fseventsd\n.Spotlight-V100\n.Trashes\n.TemporaryItems\n' > /Volumes/Demo/.rsync-ignore

# 307 made-up photos (random contents); demo.c refers to some by name
python3 - <<'PY'
import datetime, os, random
random.seed(4)
root = '/Volumes/Photo Archive'
albums = [('2022/Lisbon', 38, (2022, 5, 14)), ('2022/Family Reunion', 44, (2022, 8, 20)),
          ('2023/Garden', 31, (2023, 4, 2)), ('2023/Norway Fjords', 57, (2023, 7, 9)),
          ('2024/Iceland', 49, (2024, 6, 18)), ('2024/New Puppy', 36, (2024, 10, 5)),
          ('2025/Kyoto', 52, (2025, 3, 29))]
n = 1000
for album, count, day in albums:
    os.makedirs(f'{root}/{album}')
    t = datetime.datetime(*day, 9, 12, 5)
    for _ in range(count):
        n += 1
        path = f'{root}/{album}/IMG_{n}.jpg'
        with open(path, 'wb') as f:
            f.write(os.urandom(random.randint(900_000, 2_600_000)))
        t += datetime.timedelta(minutes=random.randint(2, 45), seconds=random.randint(0, 59))
        os.utime(path, (t.timestamp(),) * 2)
PY
cp -Rp "/Volumes/Photo Archive/"20* "/Volumes/Photo Archive Backup/"
HOME=/Volumes/Demo "$REPO/file_tracker" -s "/Volumes/Photo Archive Backup" -v -u -n "Initial baseline"

RATE=30
[[ -z "${FAST:-}" ]] || RATE=2
HOME=/Volumes/Demo DEMO_ICON="$REPO/icon/AppIcon.png" FFCMD="$(command -v ffmpeg) -y -loglevel error \
-f rawvideo -pix_fmt bgra -s 1920x1080 -r $RATE -i - -vf scale=out_color_matrix=bt709:out_range=tv,format=yuv420p \
-c:v libx264 -preset medium -crf 18 -colorspace bt709 -color_primaries bt709 -color_trc bt709 \
-movflags +faststart '$WORK/out.mp4'" "$WORK/demo"
mv "$WORK/out.mp4" "$OUT"
echo "Saved $OUT"
