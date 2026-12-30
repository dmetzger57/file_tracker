#!/bin/bash
# Retakes every screenshot in docs/screenshots from the real app, with made-up sample drives.
#
#   ./take_screenshots.sh [folder]     default folder: docs/screenshots
#
# Needs python3 and the app's build dependencies. A File Tracker window opens while it runs.
# The sample drives are temporary disk images mounted in /Volumes; they are removed at the end.
# Your own databases and settings are not used. Rebuild the PDF guide afterwards (docs/user-guide/build_pdf.sh).
#
# Copyright (c) 2026 Dennis Metzger
# SPDX-License-Identifier: MIT
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
VERSION="$(sed -n 's/^VERSION = //p' "$REPO/Makefile")"
mkdir -p "${1:-$HERE/..}"
OUT="$(cd "${1:-$HERE/..}" && pwd)"
DRIVES=("Photo Archive" "Photo Archive Backup" "Home Videos - Copy 1" "Home Videos - Copy 2" "Music Library" "Travel Laptop Backup")
VOLUMES=("Demo" "${DRIVES[@]}")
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

unset File_Tracker_DB_PATH XDG_CONFIG_HOME
make -C "$REPO" file_tracker
BREW="$(brew --prefix)"
gcc -O1 -w -DFT_VERSION="\"$VERSION\"" -I"$REPO" \
    -I"$BREW/opt/openssl@3/include" -I"$BREW/opt/sqlite/include" \
    -L"$BREW/opt/openssl@3/lib" -L"$BREW/opt/sqlite/lib" $(pkg-config --cflags --libs gtk4) \
    -o "$WORK/screenshots" "$HERE/screenshots.c" "$REPO/macos_dock_menu.m" "$REPO/macos_appearance.m" \
    -lssl -lcrypto -lsqlite3 -framework Cocoa

for v in "${VOLUMES[@]}"; do
    hdiutil create -quiet -size 1t -type SPARSE -fs APFS -volname "$v" "$WORK/$v"
    hdiutil attach -quiet -nobrowse "$WORK/$v.sparseimage"
    ATTACHED+=("$v")
done
export HOME=/Volumes/Demo
DB="$HOME/db/FileTracker"
mkdir -p "$DB"
printf '.DS_Store\n.fseventsd\n.Spotlight-V100\n.Trashes\n.TemporaryItems\n' > "$HOME/.rsync-ignore"

# Made-up files: a few random bytes, extended to a realistic size without using disk space
cat > "$WORK/files.py" <<'PY'
import datetime, os, random, shutil, sys
random.seed(4)
P, B, V1, V2, M, L = ('/Volumes/' + n for n in ('Photo Archive', 'Photo Archive Backup', 'Home Videos - Copy 1',
                                                'Home Videos - Copy 2', 'Music Library', 'Travel Laptop Backup'))

def make(path, low, high, when):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(random.randbytes(4096))
        f.truncate(random.randint(low, high))
    os.utime(path, (when.timestamp(),) * 2)

def photos(root, album, first, count, day):
    t = datetime.datetime(*day, 9, 12, 5)
    for n in range(first, first + count):
        make(f'{root}/{album}/IMG_{n}.jpg', 1_900_000, 6_400_000, t)
        t += datetime.timedelta(minutes=random.randint(2, 45), seconds=random.randint(0, 59))

def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    os.system(f'cp -p "{src}" "{dst}"')

step = sys.argv[1]
if step == 'baseline':
    n = 1001
    for album, count, day in [('2022/Lisbon', 38, (2022, 5, 14)), ('2022/Family Reunion', 44, (2022, 8, 20)),
                              ('2023/Garden', 31, (2023, 4, 2)), ('2023/Norway Fjords', 57, (2023, 7, 9)),
                              ('2024/Iceland', 49, (2024, 6, 18)), ('2024/New Puppy', 36, (2024, 10, 5)),
                              ('2025/Kyoto', 52, (2025, 3, 29))]:
        photos(P, album, n, count, day)
        n += count
    for i, title in enumerate(['Birthday Party', 'First Day of School', 'Beach Holiday', 'Winter Cabin', 'School Concert', 'Road Trip']):
        make(f'{V1}/202{i % 5 + 1}/{title}.mov', 40_000_000, 90_000_000, datetime.datetime(2021 + i % 5, i + 3, 11, 15, 20))
    os.system(f'cp -Rp "{V1}/"20* "{V2}/"')
    for a in range(1, 13):
        for t in range(1, 11):
            make(f'{M}/Artist {(a + 2) // 3:02d}/Album {a:02d}/Track {t:02d}.flac', 9_000_000, 19_000_000, datetime.datetime(2020, a, 3, 20, t))
    for name in ('IMG_1181.jpg', 'IMG_1182.jpg', 'IMG_1184.jpg'):
        copy(f'{P}/2024/Iceland/{name}', f'{L}/Pictures/Iceland/{name}')
    make(f'{L}/Pictures/Iceland/IMG_1183.jpg', 1_400_000, 1_500_000, datetime.datetime(2024, 7, 2, 21, 4))  # an edited copy
    for i, name in enumerate(['Itinerary.pdf', 'Packing List.txt', 'Expenses.xlsx']):
        make(f'{L}/Documents/{name}', 20_000, 400_000, datetime.datetime(2024, 5, 10 + i, 18, 30))
elif step == 'autumn':
    photos(P, '2025/Summer Garden', 1308, 14, (2025, 8, 3))
elif step == 'backup':
    os.system(f'cp -Rp "{P}/"20* "{B}/"')
elif step == 'damage':
    path = f'{P}/2024/Iceland/IMG_1183.jpg'  # one byte changes; size and date do not
    s = os.stat(path)
    with open(path, 'r+b') as f:
        f.seek(2000)
        b = f.read(1)
        f.seek(2000)
        f.write(bytes([b[0] ^ 1]))
    os.utime(path, ns=(s.st_atime_ns, s.st_mtime_ns))
    for name in ('IMG_1262.jpg', 'IMG_1270.jpg'):  # edited normally
        with open(f'{P}/2025/Kyoto/{name}', 'ab') as f:
            f.write(b'edited')
    os.remove(f'{P}/2022/Lisbon/IMG_1012.jpg')
    photos(P, '2026/Spring Hike', 1322, 12, (2026, 4, 18))
PY

scan() {  # drive, days ago, note, options
    "$REPO/file_tracker" -s "/Volumes/$1" -u "${@:4}" -n "$3"
    # Backdate the run, and replace this Mac's name and user
    sqlite3 "$DB/$1.db" "UPDATE meta SET last_date_verify = datetime(last_date_verify, '-$2 days'), verify_machine = 'demo-mac',
        last_checksum_verify_date = datetime(last_checksum_verify_date, '-$2 days') WHERE id = (SELECT max(id) FROM meta);
        UPDATE files SET owner = 'demo';"
}
python3 "$WORK/files.py" baseline
scan "Photo Archive" 184 "Initial baseline" -v
scan "Home Videos - Copy 1" 120 "Initial baseline" -v
scan "Home Videos - Copy 2" 119 "Initial baseline" -v
scan "Music Library" 76 "Initial baseline" -v
scan "Travel Laptop Backup" 41 "Initial baseline" -v
python3 "$WORK/files.py" autumn
scan "Photo Archive" 92 "Quarterly full check" -v
python3 "$WORK/files.py" backup
scan "Photo Archive Backup" 91 "Initial baseline" -v
python3 "$WORK/files.py" damage

while IFS='|' read -r name location free description; do
    sqlite3 "$DB/drives.db" "UPDATE drives SET storage_container = '$location', space_available = $free * 1000000000,
        description = '$description' WHERE drive_name = '$name'"
done <<'EOF_DRIVES'
Photo Archive|Shelf A, slot 1|1210|Family photos, sorted by year and album
Photo Archive Backup|Fire safe|1214|Second copy of Photo Archive
Home Videos - Copy 1|Shelf A, slot 2|388|Home videos
Home Videos - Copy 2|Office cabinet|388|Second copy of the home videos
Music Library|Shelf A, slot 3|642|Lossless music
Travel Laptop Backup|Desk drawer|517|Pictures and documents from the old laptop
EOF_DRIVES

OUT="$OUT" "$WORK/screenshots"
echo "Saved the screenshots in $OUT"
