# File Tracker - Project Context

## Overview
File tracking suite using SHA-256 checksums to detect bit-rot and silent corruption on archival storage. Written in C, uses SQLite for storage, GTK4 for GUIs. All tools (CLI and GUI) share the same database schema.

**Primary Use Case:** Periodic verification of external drives and archival storage to detect unauthorized changes or corruption.

## Architecture

### Application
**Unified GUI:** `file_tracker_unified` - All-in-one GTK4 application; a sidebar (left) selects the section shown on the right:
1. **Scanner** - Scan directories and compute checksums
2. **Summary** - View scan history and statistics
3. **Logs** - Browse detailed per-file change logs
4. **Drives** - Track external drive information
5. **Locator** - Search for files across databases
6. **TreeView** - Finder-like browser of one database's file index

### Data Flow
```
file_tracker_unified → SQLite DB (~/db/FileTracker/*.db)
                       ↓
                  run_logs table (detailed per-file status)
                       ↓
                  meta table (run summary stats)
```

## Database Schema Quick Reference

### Primary Tables
- **files:** `id, file_name, full_path (UNIQUE), size, created, last_modified, owner, checksum, keywords, status`
  - status: UNCHANGED, CHANGED, CORRUPT, NEW, MISSING, IGNORED, ERROR (run_logs). `files.status` stores only MISSING and CORRUPT (NULL otherwise)
- **meta:** `id, last_checksum_verify_date, last_date_verify, verify_machine, num_unchanged, num_changed, num_new, num_missing, num_errors, update_mode, note` (num_changed includes CORRUPT files; count them from run_logs)
- **run_logs:** `id, run_id (FK to meta.id), status, full_path, checksum, size, mtime` (index `idx_run_logs_run_status` on run_id, status; created by both scanners and by TreeView via `treeview_ensure_run_index()`)

### Storage Locations
- Databases: `$File_Tracker_DB_PATH/*.db` when the `File_Tracker_DB_PATH` environment variable is set, otherwise `~/db/FileTracker/*.db`
- Drive tracking: `drives.db` in the same folder
- Code: always build paths from `db_dir_path` (GUI) / `db_dir` (CLI), never from `$HOME`; the GUI shows the folder in the page header (`w->db_folder_label`)
- Ignore list: `~/.rsync-ignore`
- GUI settings: `~/.config/file_tracker/settings.ini` (`g_get_user_config_dir()`; group `[drive-columns]`: widths of the Logs and TreeView drive columns with the sidebar expanded)
- Errors and corruption file: `~/data/file_tracker/file_tracker-errors_and_corruption-YYYY-MM-DD-HHMMSS.txt`, one per run, created only when the run has an ERROR or CORRUPT entry (`error_log.h`)

## Build System

### Dependencies
- **Required:** GCC, OpenSSL 3 (`libssl`, `libcrypto`), SQLite3, GTK4 (GLib threads)
- **macOS:** Homebrew paths auto-detected in Makefile
- **Install:** `brew install openssl@3 sqlite gtk4` (macOS)

### Build Targets
```bash
make              # Build file_tracker_unified
make apps         # Build and create .app bundle
make clean        # Remove binaries
make install      # Copy File Tracker Unified.app to /Applications
make dmg          # Self-contained app (Homebrew libs bundled) -> dist/FileTracker-$(VERSION).dmg
```

### Manual Compilation
```bash
gcc -Wall -Wextra -O2 \
  -I/opt/homebrew/opt/openssl@3/include \
  -L/opt/homebrew/opt/openssl@3/lib \
  `pkg-config --cflags --libs gtk4` \
  -o file_tracker_unified file_tracker_unified.c \
  -lssl -lcrypto -lsqlite3
```

## Key Source Files

### Application
- `file_tracker_unified.c` (~120KB): All-in-one GTK4 application; sidebar sections ("tabs") in a `GtkStack`
  - Scanner tab: SHA-256 / mtime scanner with an adjustable worker pool (Workers setting)
  - Summary tab: Run history and statistics viewer; Changed and Corrupt are separate counts (Changed = `num_changed` minus the run's CORRUPT rows in `run_logs`)
  - Logs tab: Per-run detailed log viewer with filters (one at a time: a check-button radio group); drives are picked from the same Finder-style drive column as the TreeView (`w->logs_drive_list`). The column is shared code: `drive_column_new()`, `drive_list_fill()` (rows carry `db-file`), `drive_column_paned_new()` (draggable divider, `w->logs_drives_paned` / `w->treeview_drives_paned`; the width is saved on mouse release by `on_drive_column_event()`). Log lines are `[STATUS] /path`; right-click adds Copy Name / Copy Path / Copy Checksum (from `run_logs`) to the text view's own menu (`logs_add_context_menu()`, `gtk_text_view_set_extra_menu`; `logs_pick_line()` reads the clicked line)
  - Drives tab: Drive metadata tracking with auto-capacity detection
  - Locator tab: Search by filename across databases, checksum comparison
  - TreeView tab: Finder-like list view of a database's `files` table; drives are picked from a Finder-style list (`w->treeview_drive_list`) beside the app sidebar and the tree starts at the drive root (`/Volumes/<name>`, or `/`); folders load lazily on `test-expand-row` (placeholder child) with one range query (`full_path >= 'dir/' AND full_path < 'dir0'`) grouped by the next path component. Row status = `files.status` (MISSING/CORRUPT) else the latest run's NEW/CHANGED (`treeview_status_expr()`, `TV_LAST_RUN` subqueries); the Show only toggles (All/Unchanged/New/Modified/Deleted/Missing/Corrupt) are one `gtk_toggle_button_set_group` group (one selected; drive open or tab entry resets to All via `treeview_reset_filter()`) and become `w->treeview_filter` (`treeview_build_filter()`), applied to every TreeView files query. The Run combo (`w->treeview_run_combo`, `treeview_fill_runs()`) shows Current files (`treeview_run_id` 0) or a scan run: TreeView queries read `treeview_source(w)`, either `files` or that run's `run_logs` rows as a subquery with the files table's columns and the run's status (`treeview_build_source()`; read-only, Accept disabled). `treeview_ensure_run_index()` also adds `idx_run_logs_run_path` (run_id, full_path) for it. Logs › Open in TreeView calls `treeview_show_run()`. Right-click / Control-click a row: Copy Name / Copy Path / Copy Checksum (`treeview_add_context_menu()`; checksum read from `treeview_source(w)` by the row's `TV_COL_ID`; the `GtkPopoverMenu` is parented to the tree's box, not the `GtkTreeView`, which warns about extra children)
  - Multiple windows in one process (File > New Window ⌘N, Dock menu). All per-window widgets and state live in `AppWindow` (`w->...`); open windows are in `app_windows`. Callbacks receive the `AppWindow *` as `user_data` (or via a request struct such as `DriveDeleteRequest`/`RenameDialog`; `ScannerContext.win` for scanner idle callbacks)
- `error_log.h`: Per-run errors and corruption text file (`ErrorLog`), included by both scanners; in the GUI call it under `ctx->lock`. Report errors through `scanner_log_error()` (GUI) / `process_error()` (CLI), which write both `run_logs` and this file
- `macos_dock_menu.m`: Adds `applicationDockMenu:` to GTK's NSApp delegate at runtime (macOS only; linked with `-framework Cocoa`)
- `macos_appearance.m`: Reports the macOS Light/Dark appearance and its changes; `app_apply_color_scheme()` mirrors it into GTK

### Scripts
- `create_app_bundles.sh`: Create macOS app bundle from binary (Info.plist version from `VERSION`)
- `make_dmg.sh`: Copies Homebrew dylibs into `Contents/Frameworks` (rewritten to `@rpath`), GTK icons/schemas into `Contents/Resources/share` (found at startup by `use_bundled_gtk_data()`), ad-hoc signs, builds the release dmg. Version is `VERSION` in the Makefile (`FT_VERSION` in C)
- `docs/marketing/demo-videos/recording/record_demo.sh`: Records the demo video for the Makefile's `VERSION`. Its `demo.c` includes `file_tracker_unified.c` and uses `AppWindow` fields and handlers by name, so renames there can break it (`FAST=1` for a quick check)
- `docs/screenshots/recording/take_screenshots.sh`: Retakes all screenshots from the real app with sample drives; like `demo.c`, its `screenshots.c` uses `AppWindow` fields by name
- `docs/user-guide/build_pdf.sh`: Rebuilds the PDF guide from the Markdown (run after editing the guide or retaking screenshots; the guide must name the Makefile's `VERSION`)
- `migrate_add_*.sh`: Database schema migration scripts (idempotent)

## Code Conventions

### License
- MIT (`LICENSE`). New source files start with `Copyright (c) 2026 Dennis Metzger` and `SPDX-License-Identifier: MIT` comment lines. `LICENSE` ships in the app (`Contents/Resources`) and on the dmg (`LICENSE.txt`)

### Windows
- Never add file-scope globals for UI or tab state: put them in `AppWindow` and pass `w` as `user_data` when connecting signals or starting async dialogs
- Functions that need the window take `AppWindow *w` as their first parameter
- A window with a running scan is not closed until the scan stops (`close-request` → prompt → `close_after_scan`); `app_window_detach()` disconnects the window's handlers before it is destroyed
- `refresh_database_lists_everywhere()` refreshes every window after a database is deleted or renamed

### Multi-threading
- Scanner tab scans a single path. "Start Scan" starts one `GThread` (`scanner_thread_func`) that walks the directory tree
- Regular files are queued to a `GThreadPool` of N workers (`scanner_worker_func` → `scanner_process_file`); N comes from the "Workers" spin button (default 1, max 2× CPU cores)
- `ScannerContext.lock` (`GMutex`) guards the shared SQLite connection, counters and `log_buffer`; SHA-256 hashing runs outside the lock so workers hash in parallel
- The walker handles ignored files itself (under the lock) and pauses when more than `SCANNER_MAX_QUEUED` files are waiting
- `g_thread_pool_free(pool, FALSE, TRUE)` waits for the workers before `scanner_find_missing()` and the run summary/log writes
- Guidance: keep Workers at 1 for spinning HDDs (parallel reads cause head seeking); raise it for checksum scans on SSD/NVMe

### Database Operations
- Always check `sqlite3_open()` return value
- Use prepared statements for queries: `sqlite3_prepare_v2()`
- Transaction pattern: `BEGIN TRANSACTION` → operations → `COMMIT`
- Scanner: the whole scan runs in one transaction committed about once a second (`scanner_begin()`/`scanner_maybe_commit()`, called from `scanner_log_message()` under `ctx->lock`); finishing steps (missing check, run log save) report progress to Results via `scanner_step_begin/progress/done()`. Run log paths/statuses live in `ctx->log_strings` (`GStringChunk`), not fixed `MAX_PATH` buffers
- Close statements with `sqlite3_finalize()`

### Error Handling
- Errors logged to `run_logs` table with status='ERROR'
- GUI: Show error dialogs with GTK `gtk_alert_dialog_show()`
- Continue processing after errors (don't abort entire scan)

### Checksum Strategy
- Default: Compare mtime only (fast verification)
- `-c` flag: Force SHA-256 recomputation (deep verification)
- Unchanged mtime + no `-c` = skip checksum (optimization)
- A file recorded without a checksum (NEW in a quick update scan) gets one from the next checksum update scan (still UNCHANGED; `checksums_added`)
- Missing-file check: only while the scan root is still present on the same device (`scanner_root_present()` / `scan_root_present()`), so a disconnected drive never marks files MISSING. An unreadable scan path ends the scan before the database is opened

### Status Values
- **UNCHANGED:** File matches database record
- **CHANGED:** mtime differs (file was written; size and checksum may differ too)
- **CORRUPT:** mtime unchanged but size differs (any scan) or checksum differs (checksum scan): bit rot / change outside a normal write. Update scans set `files.status='CORRUPT'` and keep the original checksum and size; cleared when a checksum scan matches again, the file is rewritten, or TreeView "Accept Current Contents". Both scanners (`file_tracker_unified.c` and `file_tracker.c`) implement this
- **NEW:** File found on disk, not in database
- **MISSING:** In database, not found on disk
- **IGNORED:** Matched `.rsync-ignore` pattern
- **ERROR:** Processing failed (path too long, permission denied, etc.)

## Common Workflows

### Initial Setup (Scanner Tab)
1. Launch File Tracker Unified
2. Go to Scanner tab
3. Select drive from Mounted Volumes list
4. Enable "Update Database"
5. Add note: "Initial baseline"
6. Click "Start Scan"

### Periodic Verification (Scanner Tab)
**Quick check (mtime only):**
1. Select drive
2. Enable "Update Database"
3. **Disable** "Enable Checksum Verification"
4. Add note: "Weekly check"
5. Start scan

**Deep verification (full checksum):**
1. Select drive
2. Enable "Update Database"
3. **Enable** "Enable Checksum Verification"
4. Add note: "Monthly deep scan"
5. Start scan

### Investigation (Summary/Logs/TreeView Tabs)
**What changed?**
1. Go to Summary tab
2. Select database
3. View Changed Files tab

**View detailed logs:**
1. Go to Logs tab
2. Select database and run
3. Filter by status (CHANGED, NEW, MISSING, etc.)

**Find duplicates:**
1. Go to Locator tab
2. Search for filename
3. View results across all databases

## GUI Application Bundle

Created by `create_app_bundles.sh` (`make apps`), installed to /Applications via `make install`:
- **File Tracker Unified.app:** All-in-one sidebar interface with Scanner, Summary, Logs, Drives, Locator, and TreeView tabs

## Development Notes

### When Modifying Scanner Logic
- Update `file_tracker_unified.c` Scanner tab code
- Test with "Update Database" enabled and disabled (read-only)
- Test with "Enable Checksum Verification" on and off (mtime-only)
- Verify thread safety: any access to `ctx->db`, counters or `scanner_log_message()` from worker code must hold `ctx->lock`

### When Adding Database Fields
1. Update schema in source file `CREATE TABLE` statements
2. Create migration script in `migrate_*.sql`
3. Wrap in shell script with safety checks
4. Test idempotency (safe to re-run)
5. Update all tools that query the table

### GUI Development
- Window layout (modeled on ../photo-meta): sidebar `GtkListBox` → `GtkStack` of sections, built from the `app_pages[]` table in `app_window_build_layout()`; add a section there, keeping the table sorted alphabetically by title (About stays last). The window opens on TreeView. `win.toggle-sidebar` (⌃⌘S, View menu, page-header button) collapses the sidebar to icons (44px; the native traffic lights move from `w->sidebar_bar` to `w->header_controls` in the page header) via `app_window_set_sidebar_collapsed()`; `drive_column_shift()` gives the freed width to the Logs and TreeView drive columns. The window has no title bar: the sidebar's `GtkHeaderBar` holds the native traffic lights and the page header is a `GtkWindowHandle`
- Look and feel: one app-wide stylesheet (`app_css`) with macOS colors as `@define-color ft_*` tokens, redefined under `@media (prefers-color-scheme: dark)`. Style with these tokens; use the stock classes (`suggested-action`, `destructive-action`, `heading`, `dim-label`) on widgets
- Progress updates: `g_idle_add()` for thread-safe UI updates
- Use `GtkColumnView` for tables, `GtkTextView` for logs
- File dialogs: `GtkFileDialog` (async API)
- Each tab has independent functionality and state

### Testing Checklist
- [ ] Scanner tab: Read-only mode (Update Database disabled)
- [ ] Scanner tab: Update mode (Update Database enabled)
- [ ] Scanner tab: With and without checksum verification
- [ ] Scanner tab: Workers = 1 and Workers > 1 give identical counts
- [ ] Multiple windows: New Window (menu + Dock), scans in two windows at once, Close Window during a scan, ⌘Q
- [ ] Scanner tab: Missing/changed/new file detection
- [ ] Summary tab: Run history and tabbed file lists
- [ ] Logs tab: Filtering by status
- [ ] Drives tab: Add, verify, edit operations
- [ ] Locator tab: Search across databases
- [ ] TreeView tab: Expand folders, folder totals/status, Show Missing Files, Show in Finder
- [ ] GUI responsiveness during long scans
- [ ] Database schema compatibility across all tabs

## Performance Characteristics

- **Bottlenecks:** I/O (reading files), SHA-256 computation
- **Optimization:** Worker pool hashes files in parallel (Workers setting; helps SSD/NVMe, not HDDs)
- **Fast mode:** mtime-only comparison (default)
- **Slow mode:** Full checksum verification (`-c`)
- **Typical Speed:** ~500MB/s on SSD (checksum mode), ~10GB/s (mtime mode)

## Documentation Files

- `README.md`: Reference for the whole repository (application, CLI, ignore patterns, schema, build). Keep it current when behavior changes
- `docs/user-guide/file_tracker - User Guide.md`: End-user guide (overview, workflows, usage of each section). Keep it current when behavior changes

## Common Issues

### macOS-Specific
- Homebrew paths must be in CFLAGS/LDFLAGS (Makefile handles this)
- Use `pkg-config` for GTK4 flags
- App bundles need launcher script to set `DYLD_LIBRARY_PATH`

### Database Locking
- SQLite busy errors: Wait and retry with `sqlite3_busy_timeout()`
- Multiple writers: Use transactions
- Long-running queries: Keep statements finalized when not in use

### Path Handling
- Maximum path length: Check `PATH_MAX` or `4096`
- Special characters: Use prepared statements (auto-escaping)
- Symbolic links: Follow them (`stat()` vs `lstat()`)

## Token Optimization Tips

### Instead of reading README.md (~14KB), reference this file for:
- Tool purposes and relationships
- Database schema
- Build commands
- Common workflows

### For code changes:
- Only read the specific `*.c` file being modified
- Reference schema here instead of grepping database code
- Use Makefile pattern shown here instead of reading full Makefile

### For debugging:
- Status values and their meanings are documented above
- Error patterns (logged to run_logs with status='ERROR')
- Multi-threading uses a GLib `GThreadPool` + `GMutex` (see Code Conventions)

## Quick Reference

### Launch Application
```bash
./file_tracker_unified
# Or double-click File Tracker Unified.app
```

### Scanner Tab
1. Select drive/path
2. Enable "Update Database" to save changes
3. Enable "Enable Checksum Verification" for deep scan
4. Add note (optional)
5. Click "Start Scan"

### Query Operations
- **Summary tab:** View run history and file lists
- **Logs tab:** Browse detailed change logs with filters
- **Locator tab:** Search for files across databases

### Drive Management
- **Drives tab:** Add, verify, edit drive metadata

### Build
```bash
make                            # Build application
make apps                       # Build + create .app bundle
```

## Current Development Status

**Latest Changes:**
- Consolidated all functionality into file_tracker_unified
- Removed legacy individual CLI and GUI tools
- Updated documentation to focus on unified application
- All features accessible from the sidebar

**Active Development:**
- Enhancements to unified GUI application
- Additional tab features and improvements
- Database schema optimizations
