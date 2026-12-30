# File Tracker

File Tracker detects bit-rot and silent corruption on archival storage. It records every file's size, modification time and SHA-256 checksum in a SQLite database, then re-scans the drive later and reports what changed, what is new, and what has gone missing.

![File Tracker's TreeView: a drive's files in a Finder-like list, with the drive list on the left and file details on the right](docs/screenshots/treeview.png)

The repository contains two programs that share the same databases:

| Program | Source | What it is |
|---------|--------|------------|
| `file_tracker_unified` | `file_tracker_unified.c` | GTK4 desktop application with sidebar sections for scanning, browsing results, managing drives and finding duplicates. Packaged as **File Tracker Unified.app** |
| `file_tracker` | `file_tracker.c` | Command-line scanner, for scripts and scheduled scans |

## Download

Download **FileTracker-<version>.dmg** from the [latest release](https://github.com/dmetzger57/file_tracker/releases/latest), open it and drag **File Tracker Unified** to Applications. It needs an Apple silicon Mac with macOS 27.3 or later. GTK and the other libraries are inside the app, so Homebrew is not needed.

> The app isn't notarized by Apple, so the first time you open it macOS says it can't verify the developer. Go to **System Settings → Privacy & Security** and click **Open Anyway**, or run
> `xattr -dr com.apple.quarantine "/Applications/File Tracker Unified.app"`.

The disk image also contains the license (`LICENSE.txt`). The download contains the desktop application only. To use the command-line `file_tracker`, build from source.

![About page showing the version](docs/screenshots/about.png)

## Quick Start (build from source)

```bash
brew install openssl@3 sqlite gtk4   # dependencies (macOS)
make                                 # builds file_tracker_unified and file_tracker
make apps                            # optional: creates File Tracker Unified.app
```

Launch the application:

```bash
./file_tracker_unified
# or double-click "File Tracker Unified.app" in Finder
```

The `.app` bundle launches without a terminal window. Double-clicking the raw `file_tracker_unified` executable in Finder opens a terminal as well.

## How It Works

1. **Baseline:** scan a drive with *Update Database* enabled. Every file is recorded in `~/db/FileTracker/<drive name>.db`.
2. **Verify:** scan the same drive again later. Each file is compared with its stored record and given a status. The scan is saved as a *run*, with totals and a per-file log.
3. **Investigate:** use the Summary, Logs and TreeView tabs to see what changed and when.

A quick verification compares only size and modification time. A deep verification recomputes every SHA-256 checksum, which also catches corruption that leaves the modification time unchanged.

### File Status Values

| Status | Meaning |
|--------|---------|
| **UNCHANGED** | File matches its database record |
| **CHANGED** | Modification time differs (the file was written; size and checksum may differ too). The log says what differs (e.g. `CHANGED: CheckSum, Date-Time`) |
| **CORRUPT** | The file's size changed, or a checksum scan found contents that no longer match the stored checksum, although its modification time is unchanged: possible bit rot. See [Bit Rot](#bit-rot) |
| **NEW** | On disk but not in the database, or back on disk after being marked MISSING |
| **MISSING** | In the database but no longer on disk |
| **IGNORED** | Matches a pattern in `~/.rsync-ignore` (see [Ignore Patterns](#ignore-patterns)) |
| **ERROR** | Could not be processed (permission denied, path too long, unreadable) |

A scan stops before touching the database if the folder can't be read, e.g. because the drive is not connected. If the drive is disconnected during a scan, the run logs an ERROR for it and no files are reported or marked MISSING.

With *Update Database* on (`-u` on the command line), changed files have their stored size, time and checksum updated, new files are added, and missing files are marked `status = 'MISSING'` so they are reported only once. New files found by a scan without checksum verification are stored without a checksum; the next checksum scan with *Update Database* on adds it (and reports how many it added). Without *Update Database*, the run and its log are still saved but the `files` table is left alone.

### Bit Rot

When a file's contents changed but its modification time did not, nothing wrote to the file the normal way (a normal write updates the time), so the change is treated as corruption rather than an edit. A different size is caught by every scan; a same-size change needs a checksum scan:

- The file is logged as **CORRUPT** (shown separately from Changed files, although the database's `num_changed` includes both) and the scan ends with a warning.
- With *Update Database* on, the file is marked `status = 'CORRUPT'` in the `files` table and its **original checksum and size are kept**, so the damage stays visible. Later scans keep reporting it as CORRUPT, including quick (mtime-only) scans, which cannot re-check it.
- The mark clears by itself when the file is fixed: a checksum scan finds the contents match the original checksum again (restored from a backup with its original date), or the file is rewritten (its date changes, which stores the new size and checksum).
- If the current contents are known to be good, select the file in the TreeView and click **Accept Current Contents**: its checksum is recomputed and stored, and the mark is cleared.

A read-only checksum scan reports CORRUPT files in its log but does not mark them.

### Errors and Corruption File

A run that meets an error or a CORRUPT file also writes a text file, `~/data/file_tracker/file_tracker-errors_and_corruption-YYYY-MM-DD-HHMMSS.txt`, named after the time the run started. It lists each error with its reason, and each corrupt file with its current and recorded size and checksum. A run without errors or corruption creates no file. Both programs write it, with *Update Database* on or off, and show its path when the run ends.

## Desktop Application

The window has a sidebar on the left; pick a section there and it opens on the right. The sections ("tabs" below) are listed alphabetically, with About last: Drives, DupeFinder, File Locator, File Scanner, Logs, Summary, TreeView, About. The window opens on TreeView. The sidebar button at the left of the page header (or View > Toggle Sidebar, ⌃⌘S) collapses the sidebar to a narrow column of its icons (the window buttons move into the page header); the drive lists in TreeView and Logs use the room to show longer drive names. The window follows the macOS Light/Dark appearance.

![TreeView with the sidebar collapsed to its icons, giving the drive list room for longer names](docs/screenshots/treeview-collapsed-sidebar.png)

### Multiple Windows

Open another window with **File → New Window** (⌘N) or by right-clicking the Dock icon and choosing **New Window**. All windows belong to one running application with a single Dock icon, like Terminal. Each window has its own tabs and selections, so you can, for example, scan one drive while browsing logs or scanning another drive in a second window.

- Windows after the first are numbered (*File Tracker Unified 2*, *3*, ...), and a window that is scanning shows the drive in its title (*File Tracker Unified 2 — Scanning MyDrive*).
- Right-clicking the Dock icon lists the open windows; choose one to bring it to the front.
- **File → Close Window** (⌘W) closes one window. If it is scanning, you are asked first: *Stop Scan and Close* stops the scan, saves the files checked so far as a run, and then closes the window.
- ⌘Q closes every window (asking about any running scans) and quits.
- Deleting or renaming a drive on the Drives tab updates the database lists in every window.

Avoid scanning the same database from two windows at once: the second scan waits on the first's database lock and the results would interleave.

### File Scanner

Scans one directory tree and saves the results as a run.

![File Scanner: mounted volumes on the left, scan options and results on the right](docs/screenshots/file-scanner.png)

- **Volumes:** drives mounted under `/Volumes`. Time Machine volumes, `mbp_backup` and `Macintosh HD` are hidden (see `is_excluded_volume()`). Clicking a volume fills in Path and Database. **Refresh** reloads the list.
- **Path / Database:** the directory to scan and the database name (stored as `~/db/FileTracker/<name>.db`). Both can be typed in.
- **Verify Checksums:** on by default; recompute SHA-256 for every file (deep verification). Off: compare size and modification time only.
- **Update Database:** save file changes to the database (see above).
- **Workers:** how many files are processed in parallel (1 to 2× CPU cores, default 1). Keep it at 1 for spinning hard drives, where parallel reads cause head seeking. Raise it for checksum scans on SSD/NVMe.
- **Note:** text saved with the run, e.g. "Monthly deep scan".
- **Start Scan / Stop:** progress, the file being processed, and a summary when the scan finishes.

The scanned drive is registered in the drives database automatically, and its capacity and free space are recorded.

### TreeView

Browse one database's file index like Finder's list view, whether or not the drive is mounted.

![TreeView: Show only filters above a drive's folder tree, with the selected file's details on the right](docs/screenshots/treeview.png)

- **Drives:** the list beside the sidebar shows every drive database, like Finder's Locations. Click a drive to browse it. Drag the divider beside the list to make room for long drive names; the app remembers the width, separately from the Logs tab's (in `~/.config/file_tracker/settings.ini`). The tree starts at the root of the drive (`/Volumes/<name>` for an external drive, `/` for the startup disk), shown above the tree with the file count and total size. Above the tree, **Location** shows where the drive is stored, as set on the Drives tab. **Refresh** reloads the drive list and the tree.
- **Run:** **Current files** (the drive's file index now, the default) or one of the drive's scan runs, newest first. A run shows the files as that run found them: its size, date, checksum and status for each file (UNCHANGED, NEW, CHANGED, CORRUPT, MISSING, ERROR), with the Show only filters, totals and corrupt count applying to that run. Ignored entries are left out; missing and error entries show the file's last recorded size and date. A run that covered part of a drive, or was stopped, shows only what it reached. A run is read-only: Accept Current Contents works on Current files. Opening a drive shows its current files; **Open in TreeView** on the Logs tab opens a run directly.
- **Folders** open with their disclosure triangle or a double-click and are loaded when first opened. A folder's Size, Files and Date Modified cover every file below it (Date Modified is the newest file's). Its Status summarizes the files below it, e.g. *1 corrupt, 2 missing*. A file's Status is its MISSING or CORRUPT mark, otherwise its status in the drive's most recent scan (NEW or CHANGED).
- **Columns:** Name, Date Modified, Size, Files, Status, all sortable. CORRUPT files are highlighted across the whole row (red tint, warning icon, bold red name), and folders containing one show their name in red. File names and statuses are colored by status: corrupt and error red, changed (written, not corrupt) and missing yellow, new green. A folder's Status takes the color of the worst status below it. Type to search the names of the visible rows.
- **Show Missing Files:** untick to hide files the last scan could not find.
- **Corrupt count:** the toolbar shows how many files on the drive are marked CORRUPT (in red when there are any).
- **Show only:** **All** (every file) or one filter at a time; the selected button is highlighted in the accent color, and selecting another deselects it. A filter limits the tree to the matching files and the folders that contain them, and the totals above the tree cover only those files. The filtered tree opens all its folders so the matching files are in view (up to 5,000 matching files; beyond that, open folders by hand). Opening a drive, or coming back to the TreeView from another section, selects All.
  - **Unchanged** / **New** / **Modified:** files the drive's most recent scan logged as UNCHANGED / NEW / CHANGED.
  - **Deleted:** files that went missing in the most recent scan.
  - **Missing:** every file marked MISSING, whenever it disappeared.
  - **Corrupt:** files marked CORRUPT. Accepting a file's current contents removes it from the filtered tree.
- **Info:** the selected file's size, dates, owner, status and SHA-256, or the folder's totals. For a CORRUPT file the SHA-256 is the original checksum. **Show in Finder** (or double-clicking a file) reveals the item when its drive is mounted.
- **Copy Name / Copy Path / Copy Checksum:** right-click (or Control-click) a file or folder to copy its name, full path or SHA-256 to the clipboard. This works whether or not the drive is mounted. The checksum is the one shown in Info: for current files the stored checksum (a CORRUPT file's original), for a run the checksum that run logged. Copy Checksum is unavailable for folders and files without a checksum.
- **Accept Current Contents:** for a CORRUPT file on a mounted drive, store the checksum of its current contents and clear the mark (after confirming). See [Bit Rot](#bit-rot).
- **Collapse All:** close every open folder.

### Summary

![Summary: a database's runs with changed and corrupt files counted apart, and the selected run's totals](docs/screenshots/summary.png)

Pick a database to see its 10 most recent runs, with counts of unchanged, changed, corrupt, new, missing, ignored and error files. Select a run to see its totals. **Refresh** reloads the database list and runs.

- **Changed or Corrupt:** the two are counted apart, in the run list (**Chg** and **Corrupt** columns) and in the totals. Changed files were written: their modification date changed. Corrupt files have a different checksum or size although their modification date did not change. See [Bit Rot](#bit-rot).

- **Colors:** as on the Logs tab. A run with corrupt or error entries is red, a run with changed or missing files (and none corrupt or in error) is gold. In the totals, non-zero Corrupt and Errors counts are red, Changed and Missing yellow, New green.

### Logs

The detailed, per-file log of any run.

![Logs: a database's scan runs, the selected run's totals, and its per-file log with status filters](docs/screenshots/logs.png)

- **Drives / Scan Runs:** pick a drive in the Drives column (as in the TreeView), then a run. Drag the divider beside the Drives column to make room for long drive names; the app remembers the width. **Refresh** reloads the drive list and the selected drive's runs. A drive's name is red when its latest run has corrupt or error entries. Runs with corrupt or error entries are listed in red, runs with changed or missing files in gold.
- **Filters:** All, New, Changed, Corrupt, Missing, Unchanged, Ignored, Errors. One is selected at a time: choosing a filter clears the previous one. The run details show the Corrupt count when there is one.
- **Note / Save Note:** select a run, edit its note in the Note box, and click **Save Note** (beside the Note label) — this works for any run, not just the latest. The note is also shown in Run Information, which updates when you save.
- **Export** (on the Logs line, with Export Contents and Open in TreeView): save the files matching the current filter as CSV (`Status,Full Path`).
- **Export Contents:** save the files matching the current filter with their details, in the same format as the Drives tab's Export Contents, sorted by path: `Full Path,File Name,Size (bytes),Last Modified,Created,Owner,Checksum,Status`. Size, Last Modified and Checksum are the values the run recorded; for Missing, Ignored and Error entries (which the run logs without them) they are the file's last recorded values, or empty. Created and Owner are the file's current database values.
- **Colors:** log lines are colored like the TreeView: CORRUPT and ERROR red, CHANGED and MISSING yellow, NEW green.
- **Copy Name / Copy Path / Copy Checksum:** right-click (or Control-click) a log line to copy that file's name, full path or the checksum this run logged for it (unavailable when it logged none, e.g. missing files or quick scans of unchanged files). The usual Copy and Select All are in the same menu.
- **Open in TreeView:** browse the selected run's files in the TreeView, as that run found them (see TreeView › Run).
- **Delete Selected Run:** remove a run and its log.

### Drives

Tracks the drives you have databases for, in `~/db/FileTracker/drives.db`.

![Drives: tracked drives with location, free space, description, last checksum scan and file count](docs/screenshots/drives.png)

| Column | Meaning |
|--------|---------|
| Name, Location, Description | The drive's name (also its database name), where it is kept, and notes |
| Available | Free space when last updated |
| Last Checksum Scan | Date of the most recent run with checksum verification ("Never" if none, "No database" if the drive has no database file) |
| Files (Last Run) | Files in the most recent run: unchanged + changed + new + missing + errors, the same total the Summary tab shows (ignored files are not counted) |

All columns are sortable; Available and Files (Last Run) sort numerically.

- **Add / Update:** register a drive, or save changes to the selected drive's location and description.
- **Rename:** rename the drive and its database file, keeping all scan history. Afterwards, scan with the new database name.
- **Delete:** remove only the drive entry (keeping its database), or also permanently delete its database file.
- **Refresh:** reload the list.
- **Update Mounted Drives:** refresh capacity and free space for every tracked drive that is currently mounted.
- **Export to CSV:** save the table, in its current sort order, to a file you choose: `ID,Name,Location,Available,Available (bytes),Description,Last Checksum Scan,Files (Last Run)`. Files (Last Run) is written without thousands separators and is empty when unknown.
- **Export Contents:** save the file index of the selected drive (from its database, as of the last scan with "Update Database" enabled) as CSV, sorted by path: `Full Path,File Name,Size (bytes),Last Modified,Created,Owner,Checksum,Status (Last Run)`. Status (Last Run) is the file's status in the drive's most recent scan (empty if that scan did not cover it). Files marked MISSING are left out; times are local `YYYY-MM-DD HH:MM:SS`.

### File Locator

Find a file across databases.

![File Locator: one file name found on three drives, one of them with different contents](docs/screenshots/file-locator.png)

- **Search by:** File Name (exact, or tick **Partial** to match part of the name) or Checksum.
- **Database:** one database or All Databases. **Refresh** reloads the list.
- **Results:** database, path, size, modified date, owner and checksum. The ✓ column shows ✓ when a result's checksum matches the first result, and ⚠ when it differs, so copies that have diverged stand out.

### DupeFinder

Find every copy of a file, or list every set of duplicates, within one drive, a chosen set of drives, or all drives.

![DupeFinder: copies of a group of photos across three drives, with their checksums](docs/screenshots/dupefinder.png)

**Modes:**
- **Search By File Name / Checksum:** find every copy of one file name or checksum. In names, `*` matches any run of characters (e.g. `*File*should*`); other characters, including `?` and `[`, match literally. Matching is case-sensitive. Checksum search is an exact SHA-256 match, case-insensitive.
- **All Files With Matching Names:** every file whose exact file name (not path) appears more than once. Case-sensitive.
- **All Files With Matching Name + Checksum:** every file whose name and checksum both match another file. Files without a checksum are left out.

**Scope:** search mode takes one database or All Databases. The two "All Files" modes take any set of databases from a checkbox list, or All Databases. **Refresh** reloads the database list and keeps your ticks.

**Results:** File Name, Drive, Checksum, Full Path and Last Checksum Calculation (all sortable). In the "All Files" modes, duplicates are grouped together and sorted by file name, and the status line shows the number of files, groups and drives. Files marked MISSING are excluded. Checksum dates are not stored per file, so the date shown is the drive's latest run with checksum verification.

### Picking Up New Data

Each tab loads its database list when the application starts. Use the tab's **Refresh** button to pick up drives, databases or runs created since then, for example by a `file_tracker` scan from the command line. Refresh keeps the currently selected database where it still exists.

## Command-Line Scanner

`file_tracker` scans a directory from the terminal using the same databases as the application. The database is `~/db/FileTracker/<last path component>.db`, the same name the File Scanner tab uses.

```bash
file_tracker -s /Volumes/Archive                        # record the run, file details untouched
file_tracker -s /Volumes/Archive -u -n "Weekly check"   # update file details and record the run
file_tracker -s /Volumes/Archive -u -v                  # deep verification (SHA-256)
```

| Option | Meaning |
|--------|---------|
| `-s path` | Directory to scan (required) |
| `-v` | Verify via SHA-256 checksum; without it, compare size and modification time |
| `-u` | Update file details in the database; without it the run is still recorded but the `files` table is not changed |
| `-n note` | Note stored with the run |

Output is one line: `Total: X - Processed: X - New: X - Changed: X - Corrupt: X - Unchanged: X - Missing: X - Errors: X`, followed by a warning when files are CORRUPT. Status rules, missing-file handling, ignore patterns and drive registration are the same as in the File Scanner tab. The run then shows up in the application's Summary, Logs and TreeView tabs after a **Refresh**.

## Ignore Patterns

Both programs read `~/.rsync-ignore` when they start, so the same file can drive your rsync backups. Matching follows rsync's rules:

| Pattern | Matches |
|---------|---------|
| `.DS_Store` | Any file or directory with that exact name, at any depth |
| `._*`, `*.swp` | Names matching the wildcard (`*`, `?`, `[...]`), at any depth |
| `.AppleDouble/` | A trailing `/` limits the pattern to directories |
| `/.fseventsd/` | A leading `/` (or any `/` in the pattern) anchors it to the top of the scan, so this matches `.fseventsd` at the root of the scanned drive but not `docs/.fseventsd` |
| `# comment`, blank lines | Skipped |

Ignored entries are logged as IGNORED and counted in the run's ignored total. Ignored directories are not scanned inside. With *Update Database* on, ignored regular files are added to the `files` table without a checksum. Files recorded before a pattern matched them are not reported as MISSING when they later disappear.

Anchored patterns are relative to the scanned directory. When you scan a whole drive that is the drive's root. When you scan a subfolder, it is that subfolder.

## Database Structure

Each drive has its own database, `~/db/FileTracker/<drive name>.db`, plus one shared `~/db/FileTracker/drives.db`.

### Database Folder (`File_Tracker_DB_PATH`)

The databases are kept in `~/db/FileTracker` unless the `File_Tracker_DB_PATH` environment variable is set, in which case its value is used as the folder (it is created if needed; a relative path is taken from the current directory). The application, the `file_tracker` CLI and the `migrate_*.sh` scripts all honor it, and the application shows the folder in use at the right of the page header on every section.

```bash
File_Tracker_DB_PATH=/Volumes/Archive/FileTracker ./file_tracker_unified
File_Tracker_DB_PATH=/Volumes/Archive/FileTracker ./file_tracker -s /Volumes/Photos -u
```

Apps opened from Finder or the Dock do not see variables set in your shell profile. To use `File_Tracker_DB_PATH` there, run `launchctl setenv File_Tracker_DB_PATH /path/to/folder` (lasts until logout) before opening the app, or start the app from Terminal with `File_Tracker_DB_PATH=... open "/Applications/File Tracker Unified.app"`.

**files:** one row per file
- `id, file_name, full_path (UNIQUE), size, created, last_modified, owner, checksum, keywords, status`

**meta:** one row per run
- `id, last_checksum_verify_date, last_date_verify, verify_machine, num_unchanged, num_changed, num_new, num_missing, num_ignored, num_errors, update_mode, note`
- `last_checksum_verify_date` is set only for runs with checksum verification

**run_logs:** the per-file log of each run
- `id, run_id (→ meta.id), status, full_path, checksum, size, mtime`
- Indexed on `(run_id, status)` (`idx_run_logs_run_status`), added by the scanners and by the TreeView to older databases

**drives** (in `drives.db`)
- `drive_id, drive_name (UNIQUE), capacity, space_available, space_used, description, last_updated, last_verified, storage_container`
- `storage_container` is the Location shown in the Drives tab

Missing columns (such as `files.status`) are added automatically to older databases on their next scan. The `migrate_*.sh` scripts upgrade databases created by much older versions (adding `run_logs`, `meta.note` and `run_logs.checksum`). They are safe to run more than once, and with no arguments they migrate every database in the database folder (`$File_Tracker_DB_PATH`, or `~/db/FileTracker/`).

## Building

### Dependencies

- GCC (or Clang)
- OpenSSL 3 (`libssl`, `libcrypto`)
- SQLite3
- GTK4 (the application only; also provides GLib threads)

On macOS: `brew install openssl@3 sqlite gtk4`. The Makefile adds the Homebrew include and library paths automatically.

### Make Targets

| Target | What it does |
|--------|--------------|
| `make` | Build `file_tracker_unified` and `file_tracker` |
| `make apps` | Build `file_tracker_unified` and create **File Tracker Unified.app** (`create_app_bundles.sh`) |
| `make install` | Copy **File Tracker Unified.app** to `/Applications` (run `make apps` first) |
| `make dmg` | Create the downloadable `dist/FileTracker-<version>.dmg`: a self-contained app with the Homebrew libraries and GTK data inside (`make_dmg.sh`) |
| `make clean` | Remove the built binaries and `dist/` |

`make install` does not install `file_tracker`. Copy it somewhere on your `PATH` (e.g. `~/bin`) yourself.

The version number is `VERSION` at the top of the Makefile. It is shown on the About page and in the app's Info.plist.

### Releases

1. Set `VERSION` in the Makefile, commit, and run `make dmg`.
2. Tag and publish: `git tag v<version> && git push --tags`, then `gh release create v<version> dist/FileTracker-<version>.dmg dist/SHA256SUMS`.

The dmg's app requires the macOS version Homebrew built its libraries for (`make dmg` prints it and writes it into the app's Info.plist), and only runs on Apple silicon.

After rebuilding, run `make apps` again so the bundle picks up the new binary. If the app reports missing libraries, check the Homebrew packages above are installed.

## Recommended Workflow

- **Initial baseline:** select the drive in File Scanner, enable *Update Database* and *Verify Checksums*, add a note such as "Initial baseline", and start the scan.
- **Weekly quick check:** same drive, with *Verify Checksums* and *Update Database* turned off. New files are then recorded, with their checksums, by the next deep check.
- **Monthly deep check:** with *Verify Checksums* and *Update Database* on. Only this catches content changes that leave the size and modification time untouched (a quick check still catches a size change with an unchanged time).
- **Investigate:** Summary for the totals, Logs filtered to Changed / Missing / Errors for the files, TreeView to browse a drive as of any run.

## Performance

- Throughput is roughly 500 MB/s on SSD with checksums, and about 10 GB/s of data covered in modification-time-only mode.
- Reading files and SHA-256 hashing are the bottlenecks. On SSD/NVMe, raising Workers hashes several files at once. On spinning drives, keep it at 1.

## Repository Layout

| Path | Contents |
|------|----------|
| `file_tracker_unified.c` | Desktop application |
| `file_tracker.c` | Command-line scanner |
| `error_log.h` | Per-run errors and corruption file, shared by both programs |
| `macos_dock_menu.m` | macOS Dock menu ("New Window") for the desktop application |
| `macos_appearance.m` | Follows the macOS Light/Dark appearance in the desktop application |
| `Makefile`, `create_app_bundles.sh`, `icon/` | Build and `.app` packaging |
| `make_dmg.sh` | Self-contained app and release disk image (`make dmg`) |
| `migrate_*.sh`, `migrate_*.sql` | Database migrations for old databases |
| `launcher.c`, `launcher.m` | Legacy `.app` launchers. Not used: the bundle now runs the real binary directly |
| `CLAUDE.md` | Notes for AI-assisted development |
| `LICENSE` | MIT License |
| `docs/user-guide/` | [User guide](<docs/user-guide/file_tracker - User Guide.md>): overview, workflows and detailed usage (Markdown and PDF). `build_pdf.sh` rebuilds the PDF from the Markdown |
| `docs/marketing/demo-videos/` | Demo videos, one per version. `recording/record_demo.sh` records one from the real app with sample drives |
| `docs/marketing/file_tracker-brochure.md`, `.pdf` | Two-page marketing brochure. `build_brochure.sh` rebuilds the PDF from the Markdown |
| `docs/screenshots/` | Screenshots used in this README and the user guide. `recording/take_screenshots.sh` retakes them from the real app with sample drives |

## License

File Tracker is released under the [MIT License](LICENSE).
Copyright (c) 2026 Dennis Metzger.
