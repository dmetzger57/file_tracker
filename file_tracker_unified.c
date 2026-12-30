// Copyright (c) 2026 Dennis Metzger
// SPDX-License-Identifier: MIT

#include <gtk/gtk.h>
#include <sqlite3.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <unistd.h>
#include <pwd.h>
#include <locale.h>
#include "error_log.h"
#ifdef __APPLE__
#include <mach-o/dyld.h>
// macos_dock_menu.m
void macos_install_dock_menu(const char *title, void (*callback)(void));
// macos_appearance.m
int macos_dark_mode(void);
void macos_watch_appearance(void (*callback)(int dark));
#endif

#ifndef FT_VERSION
#define FT_VERSION "dev"  // set by the Makefile (VERSION)
#endif

#define HASH_SIZE 65
#define MAX_PATH 4096
#define MAX_IGNORES 1024

// ============================================================================
// GLOBAL UI AND STATE
// ============================================================================

char db_dir_path[MAX_PATH];  // folder holding the databases: $File_Tracker_DB_PATH, or ~/db/FileTracker

typedef struct ScannerContext ScannerContext;

// One main window. Every window has its own tabs and state, so several can be open at once
// (File > New Window) - e.g. one scanning a drive while another browses logs.
typedef struct {
    GtkWidget *window;
    GtkWidget *main_stack;        // one page per sidebar item
    GtkWidget *page_title;        // header above the page: name of the selected sidebar item
    GtkWidget *page_subtitle;
    GtkWidget *db_folder_label;   // right end of the page header: the database folder in use
    GtkWidget *sidebar;           // the tab list; collapses to icons (View > Toggle Sidebar)
    GtkWidget *sidebar_heading;
    GtkWidget *sidebar_bar;       // holds the traffic lights while the sidebar is expanded
    GtkWidget *header_controls;   // traffic lights in the page header while it is collapsed
    GtkWidget *sidebar_footer;
    GtkWidget *nav;
    gboolean sidebar_collapsed;
    int number;                   // 1 for the first window opened, 2 for the next, ...
    gboolean close_prompt_open;   // "A scan is running" prompt is showing
    gboolean close_after_scan;    // close was confirmed while a scan was running

    // File Locator
    GtkWidget *locator_search_entry;
    GtkWidget *locator_db_combo;
    GtkWidget *locator_partial_check;
    GtkWidget *locator_mode_combo;   // 0 = File Name, 1 = Checksum
    GtkWidget *locator_results_tree;
    GtkWidget *locator_status_label;

    // Drives
    GtkWidget *drives_tree;
    GtkWidget *drives_name_entry;
    GtkWidget *drives_location_entry;
    GtkWidget *drives_desc_text;
    sqlite3_int64 selected_drive_id;

    // Summary
    GtkWidget *summary_db_combo;
    GtkWidget *summary_tree;
    GtkWidget *summary_details_text;

    // Logs
    GtkWidget *logs_drive_list;          // Finder-style list of drive databases (as in TreeView)
    GtkWidget *logs_drives_paned;        // divider beside it; moves right while the sidebar is collapsed
    GtkWidget *logs_runs_list;
    GtkWidget *logs_run_info_text;
    GtkWidget *logs_note_text;
    GtkWidget *logs_text;
    char logs_menu_path[MAX_PATH];       // full path on the log line last right-clicked ("" if none)
    char logs_menu_checksum[HASH_SIZE];  // that file's checksum in the run's log ("" if it has none)
    GSimpleActionGroup *logs_menu_actions;  // its Copy Name / Path / Checksum actions (owned by logs_text)
    GtkWidget *logs_filter_new_check;
    GtkWidget *logs_filter_changed_check;
    GtkWidget *logs_filter_missing_check;
    GtkWidget *logs_filter_unchanged_check;
    GtkWidget *logs_filter_ignored_check;
    GtkWidget *logs_filter_errors_check;
    GtkWidget *logs_filter_corrupt_check;
    GtkWidget *logs_filter_all_check;
    char logs_current_db_path[MAX_PATH];
    sqlite3_int64 logs_selected_run_id;

    // File Scanner
    GtkWidget *scanner_volumes_list;
    GtkWidget *scanner_path_entry;
    GtkWidget *scanner_db_entry;
    GtkWidget *scanner_checksum_check;
    GtkWidget *scanner_update_check;
    GtkWidget *scanner_workers_spin;
    GtkWidget *scanner_note_text;
    GtkWidget *scanner_start_button;
    GtkWidget *scanner_stop_button;
    GtkProgressBar *scanner_progress_bar;
    GtkWidget *scanner_status_label;
    GtkWidget *scanner_current_file_label;
    GtkWidget *scanner_results_text;
    ScannerContext *current_scanner_scan;  // NULL when no scan is running


    // DupeFinder
    GtkWidget *dupe_mode_combo;       // DUPE_MODE_*
    GtkWidget *dupe_search_by_label;
    GtkWidget *dupe_search_by_combo;  // 0 = File Name, 1 = Checksum
    GtkWidget *dupe_search_entry;
    GtkWidget *dupe_search_filler;    // Takes the entry's space when the entry is hidden
    GtkWidget *dupe_db_combo;         // Single database or All (search mode)
    GtkWidget *dupe_db_multi_button;  // Popover of database checkboxes (duplicate-group modes)
    GtkWidget *dupe_db_all_check;
    GtkWidget *dupe_db_check_box;     // Holds one check button per database
    GtkWidget *dupe_results_tree;
    GtkWidget *dupe_status_label;

    // TreeView
    GtkWidget *treeview_drive_list;      // Finder-style list of drive databases
    GtkWidget *treeview_drives_paned;    // divider beside it; moves right while the sidebar is collapsed
    GtkWidget *treeview_missing_check;
    GtkWidget *treeview_filter_toggles[6];  // Show only: Unchanged, New, Modified, Deleted, Missing, Corrupt (TV_FILTER_*)
    GtkWidget *treeview_filter_all;      // "All": on when no filter is; clicking it clears them
    gboolean treeview_filter_updating;   // toggles are being set in code; don't reload per toggle
    gboolean treeview_has_runs;          // run_logs and meta exist (New/Modified/Deleted need them)
    gboolean treeview_filtering;         // a Show only filter is on
    char treeview_filter[1024];          // "AND (...)" condition on the files shown, or ""
    GtkWidget *treeview_corrupt_label;   // count of CORRUPT files on the drive
    GtkWidget *treeview_root_label;
    GtkWidget *treeview_location_label;  // where the drive is stored (Drives tab's Location)
    GtkWidget *treeview_tree;
    GtkWidget *treeview_details_text;
    GtkWidget *treeview_reveal_button;
    GtkWidget *treeview_accept_button;   // Accept Current Contents: clears a CORRUPT mark
    char treeview_db_path[MAX_PATH];  // "" when no database is loaded
    char treeview_db_file[256];       // selected drive database file name ("Name.db"), "" for none
    char treeview_root[MAX_PATH];     // common folder of every file in the database ("" for "/")
    gboolean treeview_has_status;     // files.status exists (older databases lack it)
    GtkWidget *treeview_run_combo;    // Run: "Current files" (id "0") or a scan run (id = meta.id)
    sqlite3_int64 treeview_run_id;    // 0: the files table (current files); else the run whose log is shown
    gboolean treeview_run_updating;   // the Run list is being refilled: don't reload per change
    char treeview_source[2048];       // what the tree's queries read: "files", or the run's log as a subquery
    GtkWidget *treeview_context_menu; // right-click menu: Copy Name / Copy Path (child of the tree's box)
    char treeview_menu_name[1024];    // the right-clicked row's name and full path, for the menu's actions
    char treeview_menu_path[MAX_PATH];
    char treeview_menu_checksum[HASH_SIZE];  // its SHA-256 ("" for folders or files without one)
    GSimpleActionGroup *treeview_menu_actions;  // the menu's actions (owned by the tree's box)
} AppWindow;

// Open main windows, oldest first
static GList *app_windows = NULL;

// Window titles are numbered after the first window so they can be told apart in the Dock
// menu; activity (e.g. "Scanning MyDrive") is appended when not NULL
static void app_window_set_title(AppWindow *w, const char *activity) {
    char title[512];
    int len = w->number > 1 ? snprintf(title, sizeof(title), "File Tracker Unified %d", w->number)
                            : snprintf(title, sizeof(title), "File Tracker Unified");
    if (activity) snprintf(title + len, sizeof(title) - len, " \u2014 %s", activity);
    gtk_window_set_title(GTK_WINDOW(w->window), title);
}

// Ignore list for scanner
char *ignore_list[MAX_IGNORES];
int ignore_dir_only[MAX_IGNORES];  // pattern had a trailing '/': matches directories only
int ignore_anchored[MAX_IGNORES];  // pattern contains a '/': matched against the path below the scan root
int ignore_count = 0;

// ============================================================================
// UTILITY FUNCTIONS
// ============================================================================

void get_timestamp(char *buffer, size_t size) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(buffer, size, "%Y-%m-%d %H:%M:%S", t);
}

// Formats n with ',' thousands separators (e.g. 1,234,567) regardless of the process locale
static const char *format_count(long long n, char *buffer, size_t buf_size) {
    char digits[32];
    int len = snprintf(digits, sizeof(digits), "%lld", n < 0 ? -n : n);
    size_t pos = 0;
    if (n < 0 && pos + 1 < buf_size) buffer[pos++] = '-';
    for (int i = 0; i < len && pos + 1 < buf_size; i++) {
        if (i > 0 && (len - i) % 3 == 0 && pos + 1 < buf_size) buffer[pos++] = ',';
        if (pos + 1 < buf_size) buffer[pos++] = digits[i];
    }
    buffer[pos] = '\0';
    return buffer;
}

void format_size(long long size, char *buffer, size_t buf_size) {
    if (size < 1024) {
        snprintf(buffer, buf_size, "%lld B", size);
    } else if (size < 1024 * 1024) {
        snprintf(buffer, buf_size, "%.1f KB", size / 1024.0);
    } else if (size < 1024 * 1024 * 1024) {
        snprintf(buffer, buf_size, "%.1f MB", size / (1024.0 * 1024.0));
    } else {
        snprintf(buffer, buf_size, "%.1f GB", size / (1024.0 * 1024.0 * 1024.0));
    }
}

void load_ignore_list() {
    const char *home = getenv("HOME");
    char ignore_path[MAX_PATH];
    snprintf(ignore_path, sizeof(ignore_path), "%s/.rsync-ignore", home);

    FILE *f = fopen(ignore_path, "r");
    if (!f) return;

    // rsync-style: blank lines and '#' comments are skipped, wildcards are allowed, a
    // trailing '/' limits the pattern to directories and a pattern containing '/' (e.g. a
    // leading one) is anchored to the scan root
    char line[256];
    while (fgets(line, sizeof(line), f) && ignore_count < MAX_IGNORES) {
        size_t len = strcspn(line, "\r\n");
        while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t')) len--;
        line[len] = 0;
        if (len == 0 || line[0] == '#') continue;

        int dir_only = 0;
        if (line[len - 1] == '/') {
            line[--len] = 0;
            dir_only = 1;
            if (len == 0) continue;
        }
        const char *pattern = line;
        int anchored = (strchr(pattern, '/') != NULL);
        while (*pattern == '/') pattern++;
        if (*pattern == 0) continue;

        ignore_dir_only[ignore_count] = dir_only;
        ignore_anchored[ignore_count] = anchored;
        ignore_list[ignore_count++] = strdup(pattern);
    }
    fclose(f);
}

// Path of path below root, without a leading '/'
static const char *path_below_root(const char *root, const char *path) {
    size_t root_len = strlen(root);
    const char *rel = strncmp(path, root, root_len) == 0 ? path + root_len : path;
    while (*rel == '/') rel++;
    return rel;
}

// rel_path is the entry's path below the scan root
int is_ignored(const char *rel_path, int is_dir) {
    const char *slash = strrchr(rel_path, '/');
    const char *name = slash ? slash + 1 : rel_path;
    for (int i = 0; i < ignore_count; i++) {
        if (ignore_dir_only[i] && !is_dir) continue;
        if (ignore_anchored[i] ? fnmatch(ignore_list[i], rel_path, FNM_PATHNAME) == 0
                               : fnmatch(ignore_list[i], name, 0) == 0) return 1;
    }
    return 0;
}

// True if path, or any directory it is inside (below root), is ignored
static int path_is_ignored(const char *root, const char *path) {
    char rel[MAX_PATH];
    snprintf(rel, sizeof(rel), "%s", path_below_root(root, path));
    for (char *p = rel; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        int ignored = is_ignored(rel, 1);
        *p = '/';
        if (ignored) return 1;
    }
    return is_ignored(rel, 0);
}

// Returns 0 with errno set when the file cannot be read
int compute_sha256(const char *path, char *output_buffer) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;

    EVP_MD_CTX *mdctx = EVP_MD_CTX_new();
    const EVP_MD *md = EVP_sha256();
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int hash_len;

    EVP_DigestInit_ex(mdctx, md, NULL);

    unsigned char buffer[8192];
    size_t bytes;
    while ((bytes = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        EVP_DigestUpdate(mdctx, buffer, bytes);
    }

    // A read error must not pass for the checksum of a shorter file: it would look like corruption
    int read_errno = errno;
    int failed = ferror(file);
    fclose(file);
    if (failed) {
        EVP_MD_CTX_free(mdctx);
        errno = read_errno;
        return 0;
    }

    EVP_DigestFinal_ex(mdctx, hash, &hash_len);
    EVP_MD_CTX_free(mdctx);

    for (unsigned int i = 0; i < hash_len; i++) {
        sprintf(output_buffer + (i * 2), "%02x", hash[i]);
    }
    output_buffer[hash_len * 2] = '\0';

    return 1;
}

// ==== Drive Tracking Integration ====

int get_drive_stats(const char *path, long long *capacity, long long *available, long long *used) {
    struct statfs fs_stats;
    if (statfs(path, &fs_stats) != 0) {
        return 0;
    }

    *capacity = (long long)fs_stats.f_blocks * fs_stats.f_bsize;
    *available = (long long)fs_stats.f_bavail * fs_stats.f_bsize;
    *used = *capacity - (*available + (long long)(fs_stats.f_bfree - fs_stats.f_bavail) * fs_stats.f_bsize);

    return 1;
}

// Opens drives.db. It is shared by every running copy of the app and by the CLI, so wait up to
// 30 seconds (as the CLI does) when another process is writing to it instead of failing
static int open_drives_db(sqlite3 **db, char *err, size_t err_size) {
    char drives_db_path[MAX_PATH];
    snprintf(drives_db_path, sizeof(drives_db_path), "%s/drives.db", db_dir_path);

    *db = NULL;
    if (sqlite3_open(drives_db_path, db) != SQLITE_OK) {
        snprintf(err, err_size, "cannot open %s: %s", drives_db_path, *db ? sqlite3_errmsg(*db) : "out of memory");
        if (*db) sqlite3_close(*db);
        *db = NULL;
        return 0;
    }
    sqlite3_busy_timeout(*db, 30000);

    // Initialize drives schema if needed
    const char *create_table =
        "CREATE TABLE IF NOT EXISTS drives ("
        "drive_id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "drive_name TEXT NOT NULL UNIQUE,"
        "capacity INTEGER,"
        "space_available INTEGER,"
        "space_used INTEGER,"
        "description TEXT,"
        "last_updated TEXT,"
        "last_verified TEXT,"
        "storage_container TEXT"
        ");";
    sqlite3_exec(*db, create_table, 0, 0, 0);
    return 1;
}

// 1 if the drive is in drives.db, 0 if not, -1 on error (message in err)
int drive_exists_in_tracker(const char *drive_name, char *err, size_t err_size) {
    sqlite3 *drives_db;
    if (!open_drives_db(&drives_db, err, err_size)) return -1;

    sqlite3_stmt *stmt;
    int exists = -1;
    if (sqlite3_prepare_v2(drives_db, "SELECT COUNT(*) FROM drives WHERE drive_name = ?;", -1, &stmt, 0) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, drive_name, -1, SQLITE_STATIC);
        if (sqlite3_step(stmt) == SQLITE_ROW) exists = sqlite3_column_int(stmt, 0) > 0;
        sqlite3_finalize(stmt);
    }
    if (exists < 0) snprintf(err, err_size, "cannot read drives.db: %s", sqlite3_errmsg(drives_db));

    sqlite3_close(drives_db);
    return exists;
}

// Returns 1 on success, 0 on failure (message in err)
int add_drive_to_tracker(const char *drive_name, const char *source_path, char *err, size_t err_size) {
    sqlite3 *drives_db;
    if (!open_drives_db(&drives_db, err, err_size)) return 0;

    // Try to get drive stats
    long long capacity = 0, available = 0, used = 0;
    int has_stats = get_drive_stats(source_path, &capacity, &available, &used);

    char timestamp[64];
    get_timestamp(timestamp, sizeof(timestamp));

    const char *insert_sql = has_stats ?
        "INSERT INTO drives (drive_name, capacity, space_available, space_used, description, last_updated) "
        "VALUES (?, ?, ?, ?, ?, ?);" :
        "INSERT INTO drives (drive_name, description, last_updated) VALUES (?, ?, ?);";

    int ok = 0;
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(drives_db, insert_sql, -1, &stmt, 0) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, drive_name, -1, SQLITE_STATIC);

        if (has_stats) {
            sqlite3_bind_int64(stmt, 2, capacity);
            sqlite3_bind_int64(stmt, 3, available);
            sqlite3_bind_int64(stmt, 4, used);
            sqlite3_bind_text(stmt, 5, "Auto-added by file_tracker", -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 6, timestamp, -1, SQLITE_STATIC);
        } else {
            sqlite3_bind_text(stmt, 2, "Auto-added by file_tracker", -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 3, timestamp, -1, SQLITE_STATIC);
        }

        ok = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }
    if (!ok) snprintf(err, err_size, "cannot add drive '%s' to drives.db: %s", drive_name, sqlite3_errmsg(drives_db));

    sqlite3_close(drives_db);
    return ok;
}

// Returns 1 on success (including when the drive's space cannot be read, so there is nothing
// to update), 0 on failure (message in err)
int update_drive_stats(const char *drive_name, const char *source_path, char *err, size_t err_size) {
    // Get drive stats
    long long capacity = 0, available = 0, used = 0;
    if (!get_drive_stats(source_path, &capacity, &available, &used)) return 1;

    sqlite3 *drives_db;
    if (!open_drives_db(&drives_db, err, err_size)) return 0;

    char timestamp[64];
    get_timestamp(timestamp, sizeof(timestamp));

    const char *update_sql =
        "UPDATE drives SET capacity = ?, space_available = ?, space_used = ?, last_updated = ? "
        "WHERE drive_name = ?;";

    int ok = 0;
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(drives_db, update_sql, -1, &stmt, 0) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, capacity);
        sqlite3_bind_int64(stmt, 2, available);
        sqlite3_bind_int64(stmt, 3, used);
        sqlite3_bind_text(stmt, 4, timestamp, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 5, drive_name, -1, SQLITE_STATIC);
        ok = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }
    if (!ok) snprintf(err, err_size, "cannot update drive '%s' in drives.db: %s", drive_name, sqlite3_errmsg(drives_db));

    sqlite3_close(drives_db);
    return ok;
}

// Registers the scanned drive, or refreshes its space figures. Returns 1 on success,
// 0 on failure (message in err)
int auto_add_or_update_drive(const char *db_path, const char *source_path, char *err, size_t err_size) {
    // Extract drive name from db_path
    // db_path format: <db_dir_path>/DriveName.db
    char *last_slash = strrchr(db_path, '/');
    if (!last_slash) return 1;

    char drive_name[256];
    strncpy(drive_name, last_slash + 1, sizeof(drive_name) - 1);
    drive_name[sizeof(drive_name) - 1] = '\0';

    // Remove .db extension
    char *dot = strrchr(drive_name, '.');
    if (dot && strcmp(dot, ".db") == 0) {
        *dot = '\0';
    }

    // Check if drive already exists - if so, update; if not, add
    int exists = drive_exists_in_tracker(drive_name, err, err_size);
    if (exists < 0) return 0;
    return exists ? update_drive_stats(drive_name, source_path, err, err_size)
                  : add_drive_to_tracker(drive_name, source_path, err, err_size);
}

// Volumes hidden from all volume lists
static int is_excluded_volume(const char *name) {
    return fnmatch("com.apple.TimeMachine*", name, 0) == 0 ||
           fnmatch("mbp_backup", name, 0) == 0 ||
           fnmatch("Macintosh HD", name, 0) == 0;
}

// Refreshes space figures for every tracked drive that is mounted. Returns the number updated;
// *failed counts drives whose update failed, and err holds the last error message
int update_all_mounted_drives(int *failed, char *err, size_t err_size) {
    *failed = 0;
    DIR *dir = opendir("/Volumes");
    if (!dir) return 0;

    int updated_count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        if (is_excluded_volume(entry->d_name)) continue;

        char full_path[MAX_PATH];
        snprintf(full_path, sizeof(full_path), "/Volumes/%s", entry->d_name);

        struct stat sb;
        if (stat(full_path, &sb) == 0 && S_ISDIR(sb.st_mode)) {
            // Check if this drive is in the database
            int exists = drive_exists_in_tracker(entry->d_name, err, err_size);
            if (exists < 0 ||
                (exists && !update_drive_stats(entry->d_name, full_path, err, err_size))) {
                (*failed)++;
            } else if (exists) {
                updated_count++;
            }
        }
    }
    closedir(dir);
    return updated_count;
}

void refresh_all_database_combos(AppWindow *w);
void drives_refresh_list(AppWindow *w);
void logs_refresh_databases(AppWindow *w);
void treeview_show_run(AppWindow *w, const char *db_file, sqlite3_int64 run_id);
void app_window_show_page(AppWindow *w, const char *id);
void locator_refresh_databases(AppWindow *w);
void dupe_refresh_databases(AppWindow *w);
void summary_refresh_databases(AppWindow *w);
void refresh_database_lists_everywhere(void);
static void app_window_detach(AppWindow *w);

// ============================================================================
// TAB 1: FILE LOCATOR (Simplified - most commonly used)
// ============================================================================


void locator_search_database(const char *dbname, const char *db_path, const char *filename,
                              int by_checksum, int partial, GtkListStore *store, char *first_checksum, int *count) {
    sqlite3 *db;
    sqlite3_stmt *stmt;

    struct stat st;
    if (stat(db_path, &st) != 0) return;
    if (sqlite3_open(db_path, &db) != SQLITE_OK) return;

    char sql[512];
    if (by_checksum) {
        // Checksums are hex; compare case-insensitively
        snprintf(sql, sizeof(sql),
                 "SELECT full_path, size, last_modified, owner, checksum FROM files "
                 "WHERE lower(checksum) %s lower(?);",
                 partial ? "LIKE" : "=");
    } else {
        snprintf(sql, sizeof(sql),
                 "SELECT full_path, size, last_modified, owner, checksum FROM files WHERE file_name %s ?;",
                 partial ? "LIKE" : "=");
    }

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return;
    }

    char pattern[MAX_PATH];
    if (partial) {
        snprintf(pattern, sizeof(pattern), "%%%s%%", filename);
        sqlite3_bind_text(stmt, 1, pattern, -1, SQLITE_STATIC);
    } else {
        sqlite3_bind_text(stmt, 1, filename, -1, SQLITE_STATIC);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        (*count)++;
        const char *checksum = (const char *)sqlite3_column_text(stmt, 4);

        if (first_checksum[0] == '\0' && checksum) {
            strncpy(first_checksum, checksum, HASH_SIZE - 1);
        }

        int match = (checksum && strcmp(first_checksum, checksum) == 0);
        char size_str[64];
        format_size(sqlite3_column_int64(stmt, 1), size_str, sizeof(size_str));

        time_t mtime = sqlite3_column_int64(stmt, 2);
        struct tm *tm_info = localtime(&mtime);
        char time_str[64];
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);

        GtkTreeIter iter;
        gtk_list_store_append(store, &iter);
        gtk_list_store_set(store, &iter,
                          0, dbname,
                          1, sqlite3_column_text(stmt, 0),
                          2, size_str,
                          3, time_str,
                          4, sqlite3_column_text(stmt, 3),
                          5, match ? "✓" : "⚠",
                          6, checksum ? checksum : "",
                          -1);
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
}

void on_locator_search_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    int by_checksum = gtk_combo_box_get_active(GTK_COMBO_BOX(w->locator_mode_combo)) == 1;
    char search_text[MAX_PATH];
    snprintf(search_text, sizeof(search_text), "%s",
             gtk_editable_get_text(GTK_EDITABLE(w->locator_search_entry)));
    if (by_checksum) g_strstrip(search_text);
    if (strlen(search_text) == 0) {
        gtk_label_set_text(GTK_LABEL(w->locator_status_label),
                           by_checksum ? "Enter a checksum to search" : "Enter a filename to search");
        return;
    }

    GtkListStore *store = GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(w->locator_results_tree)));
    gtk_list_store_clear(store);

    char first_checksum[HASH_SIZE] = "";
    int count = 0;
    int partial = gtk_check_button_get_active(GTK_CHECK_BUTTON(w->locator_partial_check));
    char *selected_db = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(w->locator_db_combo));

    gtk_label_set_text(GTK_LABEL(w->locator_status_label), "Searching...");

    if (selected_db && strcmp(selected_db, "All Databases") == 0) {
        DIR *dir = opendir(db_dir_path);
        if (dir) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                size_t len = strlen(entry->d_name);
                if (len > 3 && strcmp(entry->d_name + len - 3, ".db") == 0) {
                    char db_path[MAX_PATH];
                    snprintf(db_path, sizeof(db_path), "%s/%s", db_dir_path, entry->d_name);
                    locator_search_database(entry->d_name, db_path, search_text, by_checksum, partial, store, first_checksum, &count);
                }
            }
            closedir(dir);
        }
    } else if (selected_db) {
        char db_path[MAX_PATH];
        snprintf(db_path, sizeof(db_path), "%s/%s", db_dir_path, selected_db);
        locator_search_database(selected_db, db_path, search_text, by_checksum, partial, store, first_checksum, &count);
    }

    if (selected_db) g_free(selected_db);

    char status[256];
    snprintf(status, sizeof(status), "Found %d file%s", count, count == 1 ? "" : "s");
    gtk_label_set_text(GTK_LABEL(w->locator_status_label), status);
}

static void on_locator_mode_changed(GtkComboBox *combo, gpointer user_data) {
    AppWindow *w = user_data;
    int by_checksum = gtk_combo_box_get_active(combo) == 1;
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->locator_search_entry),
                                   by_checksum ? "Enter SHA-256 checksum..." : "Enter filename...");
}

GtkWidget *create_locator_tab(AppWindow *w) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);

    // Search controls
    GtkWidget *search_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    GtkWidget *label = gtk_label_new("Search by:");
    gtk_widget_set_size_request(label, 70, -1);

    w->locator_mode_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->locator_mode_combo), "File Name");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->locator_mode_combo), "Checksum");
    gtk_combo_box_set_active(GTK_COMBO_BOX(w->locator_mode_combo), 0);
    g_signal_connect(w->locator_mode_combo, "changed", G_CALLBACK(on_locator_mode_changed), w);

    w->locator_search_entry = gtk_entry_new();
    gtk_widget_set_hexpand(w->locator_search_entry, TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->locator_search_entry), "Enter filename...");

    w->locator_partial_check = gtk_check_button_new_with_label("Partial");

    w->locator_db_combo = gtk_combo_box_text_new();
    gtk_widget_set_size_request(w->locator_db_combo, 200, -1);

    GtkWidget *search_btn = gtk_button_new_with_label("Search");
    gtk_widget_add_css_class(search_btn, "suggested-action");
    g_signal_connect(search_btn, "clicked", G_CALLBACK(on_locator_search_clicked), w);

    gtk_box_append(GTK_BOX(search_box), label);
    gtk_box_append(GTK_BOX(search_box), w->locator_mode_combo);
    gtk_box_append(GTK_BOX(search_box), w->locator_search_entry);
    gtk_box_append(GTK_BOX(search_box), w->locator_partial_check);
    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    gtk_widget_set_tooltip_text(refresh_btn, "Reload the database list");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(locator_refresh_databases), w);

    gtk_box_append(GTK_BOX(search_box), w->locator_db_combo);
    gtk_box_append(GTK_BOX(search_box), search_btn);
    gtk_box_append(GTK_BOX(search_box), refresh_btn);
    gtk_box_append(GTK_BOX(box), search_box);

    // Results
    GtkListStore *store = gtk_list_store_new(7, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                             G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                             G_TYPE_STRING);
    w->locator_results_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);

    const char *titles[] = {"Database", "Path", "Size", "Modified", "Owner", "✓", "Checksum"};
    for (int i = 0; i < 7; i++) {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(titles[i], renderer, "text", i, NULL);
        gtk_tree_view_column_set_resizable(column, TRUE);
        if (i == 1) gtk_tree_view_column_set_expand(column, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(w->locator_results_tree), column);
    }

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), w->locator_results_tree);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);

    w->locator_status_label = gtk_label_new("Ready");
    gtk_label_set_xalign(GTK_LABEL(w->locator_status_label), 0.0);
    gtk_widget_add_css_class(w->locator_status_label, "dim-label");
    gtk_box_append(GTK_BOX(box), w->locator_status_label);

    return box;
}

// Writes s as a quoted CSV field, doubling any embedded quotes
static void csv_field(FILE *fp, const char *s) {
    fputc('"', fp);
    for (; s && *s; s++) {
        if (*s == '"') fputc('"', fp);
        fputc(*s, fp);
    }
    fputc('"', fp);
}

// ============================================================================
// TAB 2: DRIVES MANAGER
// ============================================================================


void on_drives_update_mounted_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    int failed;
    char err[512] = "";
    int count = update_all_mounted_drives(&failed, err, sizeof(err));
    drives_refresh_list(w);

    char message[1024];
    if (failed > 0) {
        snprintf(message, sizeof(message),
                "Updated %d mounted drive%s; %d could not be updated.\n\n%s",
                count, count == 1 ? "" : "s", failed, err);
    } else if (count > 0) {
        snprintf(message, sizeof(message),
                "Updated capacity and available space for %d mounted drive%s",
                count, count == 1 ? "" : "s");
    } else {
        snprintf(message, sizeof(message),
                "No tracked drives are currently mounted");
    }

    GtkAlertDialog *alert = gtk_alert_dialog_new("%s", message);
    gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
    g_object_unref(alert);
}

// Most recent scan with checksum verification enabled, and the number of files in the
// most recent run (-1 if unknown), from the drive's own DB
static void drives_db_stats(const char *drive_name, char *out, size_t out_size, long long *file_count) {
    snprintf(out, out_size, "Never");
    *file_count = -1;

    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s/%s.db", db_dir_path, drive_name);
    if (access(path, F_OK) != 0) {
        snprintf(out, out_size, "No database");
        return;
    }

    sqlite3 *db = NULL;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return;
    }
    sqlite3_busy_timeout(db, 1000);

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, "SELECT MAX(last_checksum_verify_date) FROM meta "
                               "WHERE last_checksum_verify_date IS NOT NULL;", -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *val = (const char *)sqlite3_column_text(stmt, 0);
            if (val && *val) snprintf(out, out_size, "%s", val);
        }
        sqlite3_finalize(stmt);
    }
    // Same total as the Summary tab: ignored files are not counted
    if (sqlite3_prepare_v2(db, "SELECT COALESCE(num_unchanged,0) + COALESCE(num_changed,0) + COALESCE(num_new,0) + "
                               "COALESCE(num_missing,0) + COALESCE(num_errors,0) FROM meta ORDER BY id DESC LIMIT 1;",
                           -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) *file_count = sqlite3_column_int64(stmt, 0);
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);
}

static void drives_files_cell_data(GtkTreeViewColumn *column, GtkCellRenderer *renderer,
                                   GtkTreeModel *model, GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    gint64 count;
    gtk_tree_model_get(model, iter, 6, &count, -1);
    char text[32] = "";
    if (count >= 0) snprintf(text, sizeof(text), "%'lld", (long long)count);
    g_object_set(renderer, "text", text, NULL);
}

void drives_refresh_list(AppWindow *w) {
    char drives_db[MAX_PATH];
    snprintf(drives_db, sizeof(drives_db), "%s/drives.db", db_dir_path);

    GtkListStore *store = GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(w->drives_tree)));
    gtk_list_store_clear(store);

    sqlite3 *db;
    if (sqlite3_open(drives_db, &db) != SQLITE_OK) return;

    const char *sql = "SELECT drive_id, drive_name, storage_container, space_available, description "
                     "FROM drives ORDER BY drive_name;";
    sqlite3_stmt *stmt;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            long long available = sqlite3_column_int64(stmt, 3);
            char avail_str[64];
            format_size(available, avail_str, sizeof(avail_str));

            const char *location = (const char *)sqlite3_column_text(stmt, 2);

            const char *drive_name = (const char *)sqlite3_column_text(stmt, 1);
            char checksum_scan[64];
            long long file_count;
            drives_db_stats(drive_name ? drive_name : "", checksum_scan, sizeof(checksum_scan), &file_count);

            GtkTreeIter iter;
            gtk_list_store_append(store, &iter);
            gtk_list_store_set(store, &iter,
                              0, sqlite3_column_int64(stmt, 0),
                              1, sqlite3_column_text(stmt, 1),
                              2, location ? location : "",
                              3, avail_str,
                              4, sqlite3_column_text(stmt, 4),
                              5, checksum_scan,
                              6, (gint64)file_count,
                              7, (gint64)available,
                              -1);
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);
}

void on_drives_add_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    const char *name = gtk_editable_get_text(GTK_EDITABLE(w->drives_name_entry));
    if (strlen(name) == 0) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Please enter a drive name");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    const char *location = gtk_editable_get_text(GTK_EDITABLE(w->drives_location_entry));

    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->drives_desc_text));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    char *desc = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);

    char drives_db[MAX_PATH];
    snprintf(drives_db, sizeof(drives_db), "%s/drives.db", db_dir_path);

    sqlite3 *db;
    if (sqlite3_open(drives_db, &db) == SQLITE_OK) {
        const char *create_sql = "CREATE TABLE IF NOT EXISTS drives ("
            "drive_id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "drive_name TEXT NOT NULL UNIQUE, "
            "capacity INTEGER, "
            "space_available INTEGER, "
            "space_used INTEGER, "
            "description TEXT, "
            "last_updated TEXT, "
            "last_verified TEXT, "
            "storage_container TEXT);";
        sqlite3_exec(db, create_sql, 0, 0, 0);

        char timestamp[64];
        get_timestamp(timestamp, sizeof(timestamp));

        const char *insert_sql = "INSERT INTO drives (drive_name, storage_container, description, last_updated) VALUES (?, ?, ?, ?);";
        sqlite3_stmt *stmt;
        if (sqlite3_prepare_v2(db, insert_sql, -1, &stmt, 0) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 2, location, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 3, desc, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 4, timestamp, -1, SQLITE_STATIC);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        sqlite3_close(db);
    }

    g_free(desc);
    gtk_editable_set_text(GTK_EDITABLE(w->drives_name_entry), "");
    gtk_editable_set_text(GTK_EDITABLE(w->drives_location_entry), "");
    gtk_text_buffer_set_text(buffer, "", -1);
    gtk_editable_set_editable(GTK_EDITABLE(w->drives_name_entry), TRUE);
    w->selected_drive_id = -1;
    drives_refresh_list(w);
}

static void drives_show_message(AppWindow *w, const char *msg) {
    GtkAlertDialog *alert = gtk_alert_dialog_new("%s", msg);
    gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
    g_object_unref(alert);
}

typedef struct {
    AppWindow *w;
    sqlite3_int64 drive_id;
    char name[256];
} DriveDeleteRequest;

static void drives_delete_finish(GObject *source, GAsyncResult *result, gpointer user_data) {
    DriveDeleteRequest *req = user_data;
    AppWindow *w = req->w;
    GError *error = NULL;
    // Buttons: 0 = Cancel, 1 = Remove Drive Only, 2 = Delete Drive and Database
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, &error);
    if (error) {
        g_error_free(error);
        choice = 0;
    }

    if (choice == 1 || choice == 2) {
        char drives_db[MAX_PATH];
        snprintf(drives_db, sizeof(drives_db), "%s/drives.db", db_dir_path);

        sqlite3 *db;
        if (sqlite3_open(drives_db, &db) == SQLITE_OK) {
            sqlite3_busy_timeout(db, 2000);
            sqlite3_stmt *stmt;
            if (sqlite3_prepare_v2(db, "DELETE FROM drives WHERE drive_id = ?;", -1, &stmt, 0) == SQLITE_OK) {
                sqlite3_bind_int64(stmt, 1, req->drive_id);
                sqlite3_step(stmt);
                sqlite3_finalize(stmt);
            }
            sqlite3_close(db);
        }

        int failed = 0;
        if (choice == 2 && req->name[0] != '\0') {
            static const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
            for (int i = 0; i < 4; i++) {
                char path[MAX_PATH];
                snprintf(path, sizeof(path), "%s/%s.db%s", db_dir_path, req->name, suffixes[i]);
                if (unlink(path) != 0 && errno != ENOENT) failed = 1;
            }
        }

        w->selected_drive_id = -1;
        refresh_database_lists_everywhere();

        if (failed) drives_show_message(w, "The drive was removed, but the database file could not be deleted");
    }
    g_free(req);
}

void on_drives_delete_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->selected_drive_id < 0) {
        drives_show_message(w, "Please select a drive to delete");
        return;
    }

    DriveDeleteRequest *req = g_new0(DriveDeleteRequest, 1);
    req->w = w;
    req->drive_id = w->selected_drive_id;
    snprintf(req->name, sizeof(req->name), "%s", gtk_editable_get_text(GTK_EDITABLE(w->drives_name_entry)));

    char msg[400];
    snprintf(msg, sizeof(msg), "Delete drive '%s'?", req->name);
    char detail[600];
    snprintf(detail, sizeof(detail),
             "\"Remove Drive Only\" removes it from the Drives list and keeps its database (%s.db) and scan history.\n\n"
             "\"Delete Drive and Database\" also permanently deletes the database file. This cannot be undone.",
             req->name);

    GtkAlertDialog *alert = gtk_alert_dialog_new("%s", msg);
    gtk_alert_dialog_set_detail(alert, detail);
    const char *buttons[] = {"Cancel", "Remove Drive Only", "Delete Drive and Database", NULL};
    gtk_alert_dialog_set_buttons(alert, buttons);
    gtk_alert_dialog_set_cancel_button(alert, 0);
    gtk_alert_dialog_set_default_button(alert, 0);
    gtk_alert_dialog_choose(alert, GTK_WINDOW(w->window), NULL, drives_delete_finish, req);
    g_object_unref(alert);
}

void on_drives_update_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->selected_drive_id < 0) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Please select a drive to update");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    const char *location = gtk_editable_get_text(GTK_EDITABLE(w->drives_location_entry));

    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->drives_desc_text));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    char *desc = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);

    char drives_db[MAX_PATH];
    snprintf(drives_db, sizeof(drives_db), "%s/drives.db", db_dir_path);

    sqlite3 *db;
    if (sqlite3_open(drives_db, &db) == SQLITE_OK) {
        char timestamp[64];
        get_timestamp(timestamp, sizeof(timestamp));

        const char *update_sql = "UPDATE drives SET storage_container = ?, description = ?, last_updated = ? WHERE drive_id = ?;";
        sqlite3_stmt *stmt;
        if (sqlite3_prepare_v2(db, update_sql, -1, &stmt, 0) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, location, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 2, desc, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 3, timestamp, -1, SQLITE_STATIC);
            sqlite3_bind_int64(stmt, 4, w->selected_drive_id);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        sqlite3_close(db);
    }

    g_free(desc);

    GtkAlertDialog *alert = gtk_alert_dialog_new("Drive information updated");
    gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
    g_object_unref(alert);

    drives_refresh_list(w);
}

void on_drives_selection_changed(GtkTreeSelection *selection, gpointer user_data) {
    AppWindow *w = user_data;

    GtkTreeModel *model;
    GtkTreeIter iter;

    if (gtk_tree_selection_get_selected(selection, &model, &iter)) {
        char *name, *location, *description;

        gtk_tree_model_get(model, &iter,
                          0, &w->selected_drive_id,
                          1, &name,
                          2, &location,
                          4, &description,
                          -1);

        // Populate fields with selected drive's data
        gtk_editable_set_text(GTK_EDITABLE(w->drives_name_entry), name ? name : "");
        gtk_editable_set_text(GTK_EDITABLE(w->drives_location_entry), location ? location : "");

        GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->drives_desc_text));
        gtk_text_buffer_set_text(buffer, description ? description : "", -1);

        // Make name field read-only when editing existing drive
        gtk_editable_set_editable(GTK_EDITABLE(w->drives_name_entry), FALSE);

        g_free(name);
        g_free(location);
        g_free(description);
    } else {
        w->selected_drive_id = -1;
        // Clear fields and make name editable again for adding new drives
        gtk_editable_set_text(GTK_EDITABLE(w->drives_name_entry), "");
        gtk_editable_set_text(GTK_EDITABLE(w->drives_location_entry), "");
        GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->drives_desc_text));
        gtk_text_buffer_set_text(buffer, "", -1);
        gtk_editable_set_editable(GTK_EDITABLE(w->drives_name_entry), TRUE);
    }
}

// ---- Rename drive: renames <old>.db to <new>.db and re-keys the drives.db entry ----

// Renames a file plus any SQLite sidecar files. Returns 0 on success; on failure nothing is left renamed.
static int drives_rename_db_files(const char *old_base, const char *new_base) {
    static const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
    for (int i = 0; i < 4; i++) {
        char from[MAX_PATH], to[MAX_PATH];
        snprintf(from, sizeof(from), "%s%s", old_base, suffixes[i]);
        snprintf(to, sizeof(to), "%s%s", new_base, suffixes[i]);
        if (access(from, F_OK) != 0) continue;
        if (rename(from, to) != 0) {
            // Undo the ones already moved
            for (int j = 0; j < i; j++) {
                char f2[MAX_PATH], t2[MAX_PATH];
                snprintf(f2, sizeof(f2), "%s%s", old_base, suffixes[j]);
                snprintf(t2, sizeof(t2), "%s%s", new_base, suffixes[j]);
                if (access(t2, F_OK) == 0) rename(t2, f2);
            }
            return -1;
        }
    }
    return 0;
}

// Returns NULL on success or an error message
static const char *drives_do_rename(sqlite3_int64 drive_id, const char *old_name, const char *new_name) {
    if (new_name[0] == '\0') return "Enter a new drive name";
    if (strcmp(old_name, new_name) == 0) return "The new name is the same as the current name";
    if (strchr(new_name, '/') || new_name[0] == '.' || strlen(new_name) > 200)
        return "Invalid name: it cannot contain '/', start with '.', or exceed 200 characters";
    if (strcmp(new_name, "drives") == 0) return "'drives' is reserved";

    char old_base[MAX_PATH], new_base[MAX_PATH], new_db[MAX_PATH], drives_path[MAX_PATH];
    snprintf(old_base, sizeof(old_base), "%s/%s.db", db_dir_path, old_name);
    snprintf(new_base, sizeof(new_base), "%s/%s.db", db_dir_path, new_name);
    snprintf(new_db, sizeof(new_db), "%s", new_base);
    snprintf(drives_path, sizeof(drives_path), "%s/drives.db", db_dir_path);

    if (access(new_db, F_OK) == 0) return "A database with that name already exists";

    int had_db = access(old_base, F_OK) == 0;
    if (had_db && drives_rename_db_files(old_base, new_base) != 0)
        return "Could not rename the database file";

    sqlite3 *db = NULL;
    const char *err = NULL;
    if (sqlite3_open(drives_path, &db) != SQLITE_OK) {
        err = "Could not open the drives database";
    } else {
        sqlite3_busy_timeout(db, 2000);
        char timestamp[64];
        get_timestamp(timestamp, sizeof(timestamp));
        sqlite3_stmt *stmt;
        if (sqlite3_prepare_v2(db, "UPDATE drives SET drive_name = ?, last_updated = ? WHERE drive_id = ?;",
                               -1, &stmt, NULL) != SQLITE_OK) {
            err = "Could not update the drives database";
        } else {
            sqlite3_bind_text(stmt, 1, new_name, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 2, timestamp, -1, SQLITE_STATIC);
            sqlite3_bind_int64(stmt, 3, drive_id);
            if (sqlite3_step(stmt) != SQLITE_DONE) err = "That drive name is already in use";
            sqlite3_finalize(stmt);
        }
    }
    if (db) sqlite3_close(db);

    if (err && had_db) drives_rename_db_files(new_base, old_base);  // roll back
    return err;
}

typedef struct {
    AppWindow *w;
    GtkWidget *window;
    GtkWidget *entry;
    sqlite3_int64 drive_id;
    char old_name[256];
} RenameDialog;

static void on_rename_cancel(GtkButton *button, gpointer user_data) {
    (void)button;
    RenameDialog *rd = user_data;
    gtk_window_destroy(GTK_WINDOW(rd->window));
}

static void on_rename_destroy(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    g_free(user_data);
}

static void on_rename_ok(GtkButton *button, gpointer user_data) {
    (void)button;
    RenameDialog *rd = user_data;
    AppWindow *w = rd->w;
    char new_name[256];
    snprintf(new_name, sizeof(new_name), "%s", gtk_editable_get_text(GTK_EDITABLE(rd->entry)));
    g_strstrip(new_name);

    const char *err = drives_do_rename(rd->drive_id, rd->old_name, new_name);
    if (err) {
        drives_show_message(w, err);
        return;
    }

    char msg[600];
    snprintf(msg, sizeof(msg), "Renamed '%s' to '%s'. All scan history was kept.\n\n"
             "To keep scanning this drive into the same database, set the Scanner's database name to '%s'.",
             rd->old_name, new_name, new_name);
    gtk_window_destroy(GTK_WINDOW(rd->window));

    w->selected_drive_id = -1;
    refresh_database_lists_everywhere();
    drives_show_message(w, msg);
}

void on_drives_rename_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->selected_drive_id < 0) {
        drives_show_message(w, "Please select a drive to rename");
        return;
    }

    RenameDialog *rd = g_new0(RenameDialog, 1);
    rd->w = w;
    rd->drive_id = w->selected_drive_id;
    snprintf(rd->old_name, sizeof(rd->old_name), "%s", gtk_editable_get_text(GTK_EDITABLE(w->drives_name_entry)));

    rd->window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(rd->window), "Rename Drive");
    gtk_window_set_transient_for(GTK_WINDOW(rd->window), GTK_WINDOW(w->window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(rd->window), TRUE);
    gtk_window_set_modal(GTK_WINDOW(rd->window), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(rd->window), 400, -1);
    g_signal_connect(rd->window, "destroy", G_CALLBACK(on_rename_destroy), rd);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);

    char prompt[400];
    snprintf(prompt, sizeof(prompt), "New name for '%s'.\nThe database is renamed and all its history is kept.", rd->old_name);
    GtkWidget *label = gtk_label_new(prompt);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);

    rd->entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(rd->entry), rd->old_name);
    gtk_entry_set_activates_default(GTK_ENTRY(rd->entry), TRUE);

    GtkWidget *btn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btn_box, GTK_ALIGN_END);
    GtkWidget *cancel_btn = gtk_button_new_with_label("Cancel");
    GtkWidget *ok_btn = gtk_button_new_with_label("Rename");
    gtk_widget_add_css_class(ok_btn, "suggested-action");
    g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_rename_cancel), rd);
    g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_rename_ok), rd);
    gtk_box_append(GTK_BOX(btn_box), cancel_btn);
    gtk_box_append(GTK_BOX(btn_box), ok_btn);

    gtk_box_append(GTK_BOX(vbox), label);
    gtk_box_append(GTK_BOX(vbox), rd->entry);
    gtk_box_append(GTK_BOX(vbox), btn_box);
    gtk_window_set_child(GTK_WINDOW(rd->window), vbox);
    gtk_window_set_default_widget(GTK_WINDOW(rd->window), ok_btn);
    gtk_window_present(GTK_WINDOW(rd->window));
    gtk_editable_select_region(GTK_EDITABLE(rd->entry), 0, -1);
}

// ---- Export: saves the drives table, in its current sort order, as CSV ----

static void on_drives_export_response(GObject *source, GAsyncResult *result, gpointer user_data) {
    AppWindow *w = user_data;

    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (!file) return;

    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (!path) return;

    FILE *fp = fopen(path, "w");
    if (!fp) {
        char msg[MAX_PATH + 64];
        snprintf(msg, sizeof(msg), "Could not create %s: %s", path, strerror(errno));
        drives_show_message(w, msg);
        g_free(path);
        return;
    }

    fprintf(fp, "ID,Name,Location,Available,Available (bytes),Description,Last Checksum Scan,Files (Last Run)\n");

    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(w->drives_tree));
    GtkTreeIter iter;
    long count = 0;
    for (gboolean valid = gtk_tree_model_get_iter_first(model, &iter); valid;
         valid = gtk_tree_model_iter_next(model, &iter)) {
        gint64 id, file_count, available;
        char *name, *location, *avail_str, *desc, *checksum_scan;
        gtk_tree_model_get(model, &iter,
                           0, &id, 1, &name, 2, &location, 3, &avail_str,
                           4, &desc, 5, &checksum_scan, 6, &file_count, 7, &available, -1);

        fprintf(fp, "%lld,", (long long)id);
        csv_field(fp, name);
        fputc(',', fp);
        csv_field(fp, location);
        fputc(',', fp);
        csv_field(fp, avail_str);
        fprintf(fp, ",%lld,", (long long)available);
        csv_field(fp, desc);
        fputc(',', fp);
        csv_field(fp, checksum_scan);
        fputc(',', fp);
        if (file_count >= 0) fprintf(fp, "%lld", (long long)file_count);
        fputc('\n', fp);
        count++;

        g_free(name);
        g_free(location);
        g_free(avail_str);
        g_free(desc);
        g_free(checksum_scan);
    }

    int write_failed = ferror(fp);
    if (fclose(fp) != 0) write_failed = 1;

    char msg[MAX_PATH + 64];
    if (write_failed) snprintf(msg, sizeof(msg), "Error writing %s", path);
    else snprintf(msg, sizeof(msg), "Exported %ld drive%s to %s", count, count == 1 ? "" : "s", path);
    drives_show_message(w, msg);
    g_free(path);
}

void on_drives_export_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Drives to CSV");
    gtk_file_dialog_set_initial_name(dialog, "drives.csv");
    gtk_file_dialog_save(dialog, GTK_WINDOW(w->window), NULL, on_drives_export_response, w);
    g_object_unref(dialog);
}

// ---- Export Contents: saves the selected drive's file index (its <name>.db files table) as CSV ----

typedef struct {
    AppWindow *w;
    char name[256];
} DriveContentsExport;

// Writes epoch seconds as local time; empty when unknown
static void csv_time_field(FILE *fp, sqlite3_stmt *stmt, int col) {
    if (sqlite3_column_type(stmt, col) == SQLITE_NULL) return;
    time_t t = sqlite3_column_int64(stmt, col);
    struct tm *tm_info = localtime(&t);
    char buf[64] = "";
    if (tm_info) strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm_info);
    csv_field(fp, buf);
}

// 1 if table has the named column (older databases lack some)
static int table_has_column(sqlite3 *db, const char *table, const char *column) {
    char sql[128];
    snprintf(sql, sizeof(sql), "PRAGMA table_info(%s)", table);
    int found = 0;
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *col = (const char *)sqlite3_column_text(stmt, 1);
            if (col && strcmp(col, column) == 0) found = 1;
        }
        sqlite3_finalize(stmt);
    }
    return found;
}

// Opens a drive database read-only for export. Returns 1 on success, 0 with a message in err.
static int file_list_open(const char *db_path, sqlite3 **db, char *err, size_t err_size) {
    *db = NULL;
    if (sqlite3_open_v2(db_path, db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        snprintf(err, err_size, "Could not open %s: %s", db_path, *db ? sqlite3_errmsg(*db) : "out of memory");
        if (*db) sqlite3_close(*db);
        *db = NULL;
        return 0;
    }
    sqlite3_busy_timeout(*db, 5000);
    return 1;
}

// Writes the rows of sql as a file list CSV. sql selects full_path, file_name, size, mtime,
// created, owner, checksum, status (NULL file_name is taken from the path); run_id, when > 0,
// is bound to its first parameter. Returns the number of files written, or -1 with a message in err.
static long file_list_write_csv(sqlite3 *db, const char *sql, sqlite3_int64 run_id, const char *status_header,
                                const char *out_path, char *err, size_t err_size) {
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        snprintf(err, err_size, "Could not read the database: %s", sqlite3_errmsg(db));
        return -1;
    }
    if (run_id > 0) sqlite3_bind_int64(stmt, 1, run_id);

    FILE *fp = fopen(out_path, "w");
    if (!fp) {
        snprintf(err, err_size, "Could not create %s: %s", out_path, strerror(errno));
        sqlite3_finalize(stmt);
        return -1;
    }

    fprintf(fp, "Full Path,File Name,Size (bytes),Last Modified,Created,Owner,Checksum,%s\n", status_header);
    long count = 0;
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *full_path = (const char *)sqlite3_column_text(stmt, 0);
        const char *file_name = (const char *)sqlite3_column_text(stmt, 1);
        if (!file_name && full_path) {
            const char *slash = strrchr(full_path, '/');
            file_name = slash ? slash + 1 : full_path;
        }
        csv_field(fp, full_path);
        fputc(',', fp);
        csv_field(fp, file_name);
        fputc(',', fp);
        if (sqlite3_column_type(stmt, 2) != SQLITE_NULL) fprintf(fp, "%lld", (long long)sqlite3_column_int64(stmt, 2));
        fputc(',', fp);
        csv_time_field(fp, stmt, 3);
        fputc(',', fp);
        csv_time_field(fp, stmt, 4);
        fputc(',', fp);
        csv_field(fp, (const char *)sqlite3_column_text(stmt, 5));
        fputc(',', fp);
        csv_field(fp, (const char *)sqlite3_column_text(stmt, 6));
        fputc(',', fp);
        csv_field(fp, (const char *)sqlite3_column_text(stmt, 7));
        fputc('\n', fp);
        count++;
    }
    if (rc != SQLITE_DONE) snprintf(err, err_size, "Error reading the database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(stmt);

    int write_failed = ferror(fp);
    if (fclose(fp) != 0) write_failed = 1;
    if (write_failed) snprintf(err, err_size, "Error writing %s", out_path);
    return (rc != SQLITE_DONE || write_failed) ? -1 : count;
}

// Exports the files currently recorded for the drive (MISSING rows excluded), sorted by path.
// Returns the number of files written, or -1 with a message in err.
static long drives_export_contents(const char *drive_name, const char *out_path, char *err, size_t err_size) {
    char db_path[MAX_PATH];
    snprintf(db_path, sizeof(db_path), "%s/%s.db", db_dir_path, drive_name);
    if (access(db_path, F_OK) != 0) {
        snprintf(err, err_size, "Drive '%s' has no database (%s.db). Scan it with \"Update Database\" enabled first.",
                 drive_name, drive_name);
        return -1;
    }

    sqlite3 *db;
    if (!file_list_open(db_path, &db, err, err_size)) return -1;

    // Older databases have no status column; every row in them is current
    int has_status = table_has_column(db, "files", "status");

    // files.status only marks MISSING files; each file's UNCHANGED/CHANGED/NEW status is in
    // run_logs. Index the most recent run's log by path (in the temp database, which is
    // writable on a read-only connection) so it can be joined to files.
    int has_last_run = sqlite3_exec(db,
        "CREATE TEMP TABLE last_run (full_path TEXT PRIMARY KEY, status TEXT) WITHOUT ROWID;"
        "INSERT OR REPLACE INTO temp.last_run (full_path, status) "
        "SELECT full_path, status FROM run_logs WHERE run_id = (SELECT MAX(id) FROM meta) ORDER BY id;",
        NULL, NULL, NULL) == SQLITE_OK;

    char sql[512];
    snprintf(sql, sizeof(sql),
             "SELECT f.full_path, f.file_name, f.size, f.last_modified, f.created, f.owner, f.checksum, %s "
             "FROM files f %s %s ORDER BY f.full_path;",
             has_last_run ? "r.status" : "NULL",
             has_last_run ? "LEFT JOIN temp.last_run r ON r.full_path = f.full_path" : "",
             has_status ? "WHERE f.status IS NULL OR f.status != 'MISSING'" : "");
    long count = file_list_write_csv(db, sql, 0, "Status (Last Run)", out_path, err, err_size);
    sqlite3_close(db);
    return count;
}

static void on_drives_export_contents_response(GObject *source, GAsyncResult *result, gpointer user_data) {
    DriveContentsExport *req = user_data;
    AppWindow *w = req->w;

    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    char *path = file ? g_file_get_path(file) : NULL;
    if (file) g_object_unref(file);
    if (path) {
        char err[MAX_PATH + 256] = "";
        long count = drives_export_contents(req->name, path, err, sizeof(err));

        char msg[MAX_PATH + 512];
        if (count < 0) snprintf(msg, sizeof(msg), "%s", err);
        else snprintf(msg, sizeof(msg), "Exported %'ld file%s on '%s' to %s",
                      count, count == 1 ? "" : "s", req->name, path);
        drives_show_message(w, msg);
        g_free(path);
    }
    g_free(req);
}

void on_drives_export_contents_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->selected_drive_id < 0) {
        drives_show_message(w, "Please select a drive to export its contents");
        return;
    }

    // Copy the name now: the selection may change while the save dialog is open
    DriveContentsExport *req = g_new0(DriveContentsExport, 1);
    req->w = w;
    snprintf(req->name, sizeof(req->name), "%s", gtk_editable_get_text(GTK_EDITABLE(w->drives_name_entry)));

    char initial[300];
    snprintf(initial, sizeof(initial), "%s_contents.csv", req->name);

    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Drive Contents to CSV");
    gtk_file_dialog_set_initial_name(dialog, initial);
    gtk_file_dialog_save(dialog, GTK_WINDOW(w->window), NULL, on_drives_export_contents_response, req);
    g_object_unref(dialog);
}

GtkWidget *create_drives_tab(AppWindow *w) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);

    // Add drive controls
    GtkWidget *add_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    GtkWidget *name_label = gtk_label_new("Drive:");
    gtk_widget_set_size_request(name_label, 50, -1);

    w->drives_name_entry = gtk_entry_new();
    gtk_widget_set_hexpand(w->drives_name_entry, TRUE);

    GtkWidget *location_label = gtk_label_new("Location:");
    w->drives_location_entry = gtk_entry_new();
    gtk_widget_set_hexpand(w->drives_location_entry, TRUE);

    GtkWidget *add_btn = gtk_button_new_with_label("Add");
    gtk_widget_add_css_class(add_btn, "suggested-action");
    g_signal_connect(add_btn, "clicked", G_CALLBACK(on_drives_add_clicked), w);

    GtkWidget *update_btn = gtk_button_new_with_label("Update");
    g_signal_connect(update_btn, "clicked", G_CALLBACK(on_drives_update_clicked), w);

    GtkWidget *rename_btn = gtk_button_new_with_label("Rename");
    g_signal_connect(rename_btn, "clicked", G_CALLBACK(on_drives_rename_clicked), w);

    GtkWidget *del_btn = gtk_button_new_with_label("Delete");
    gtk_widget_add_css_class(del_btn, "destructive-action");
    g_signal_connect(del_btn, "clicked", G_CALLBACK(on_drives_delete_clicked), w);

    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(drives_refresh_list), w);

    GtkWidget *update_mounted_btn = gtk_button_new_with_label("Update Mounted Drives");
    g_signal_connect(update_mounted_btn, "clicked", G_CALLBACK(on_drives_update_mounted_clicked), w);

    GtkWidget *export_btn = gtk_button_new_with_label("Export to CSV");
    g_signal_connect(export_btn, "clicked", G_CALLBACK(on_drives_export_clicked), w);
    gtk_widget_set_tooltip_text(export_btn, "Save the drives table as CSV");

    GtkWidget *export_contents_btn = gtk_button_new_with_label("Export Contents");
    g_signal_connect(export_contents_btn, "clicked", G_CALLBACK(on_drives_export_contents_clicked), w);
    gtk_widget_set_tooltip_text(export_contents_btn,
        "Save the file list recorded for the selected drive (from its last database update) as CSV");

    gtk_box_append(GTK_BOX(add_box), name_label);
    gtk_box_append(GTK_BOX(add_box), w->drives_name_entry);
    gtk_box_append(GTK_BOX(add_box), location_label);
    gtk_box_append(GTK_BOX(add_box), w->drives_location_entry);
    gtk_box_append(GTK_BOX(add_box), add_btn);
    gtk_box_append(GTK_BOX(add_box), update_btn);
    gtk_box_append(GTK_BOX(add_box), rename_btn);
    gtk_box_append(GTK_BOX(add_box), del_btn);
    gtk_box_append(GTK_BOX(add_box), refresh_btn);
    gtk_box_append(GTK_BOX(add_box), update_mounted_btn);
    gtk_box_append(GTK_BOX(add_box), export_btn);
    gtk_box_append(GTK_BOX(add_box), export_contents_btn);
    gtk_box_append(GTK_BOX(box), add_box);

    // Description
    GtkWidget *desc_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *desc_label = gtk_label_new("Description:");
    gtk_label_set_xalign(GTK_LABEL(desc_label), 0.0);
    w->drives_desc_text = gtk_text_view_new();
    gtk_widget_set_size_request(w->drives_desc_text, -1, 60);
    GtkWidget *desc_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(desc_scroll), w->drives_desc_text);
    gtk_box_append(GTK_BOX(desc_box), desc_label);
    gtk_box_append(GTK_BOX(desc_box), desc_scroll);
    gtk_box_append(GTK_BOX(box), desc_box);

    // Drives list
    // Column 7 (not displayed) holds the available bytes so the Available column sorts numerically
    GtkListStore *store = gtk_list_store_new(8, G_TYPE_INT64, G_TYPE_STRING, G_TYPE_STRING,
                                             G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64,
                                             G_TYPE_INT64);
    w->drives_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);

    const char *titles[] = {"ID", "Name", "Location", "Available", "Description", "Last Checksum Scan"};
    for (int i = 0; i < 6; i++) {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(titles[i], renderer, "text", i, NULL);
        gtk_tree_view_column_set_resizable(column, TRUE);
        if (i == 4) gtk_tree_view_column_set_expand(column, TRUE);
        gtk_tree_view_column_set_sort_column_id(column, i == 3 ? 7 : i);
        gtk_tree_view_append_column(GTK_TREE_VIEW(w->drives_tree), column);
    }

    // Files in the last run; stored as a number so it sorts numerically
    GtkCellRenderer *files_renderer = gtk_cell_renderer_text_new();
    g_object_set(files_renderer, "xalign", 1.0, NULL);
    GtkTreeViewColumn *files_column = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(files_column, "Files (Last Run)");
    gtk_tree_view_column_pack_start(files_column, files_renderer, TRUE);
    gtk_tree_view_column_set_cell_data_func(files_column, files_renderer, drives_files_cell_data, NULL, NULL);
    gtk_tree_view_column_set_resizable(files_column, TRUE);
    gtk_tree_view_column_set_sort_column_id(files_column, 6);
    gtk_tree_view_append_column(GTK_TREE_VIEW(w->drives_tree), files_column);

    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->drives_tree));
    g_signal_connect(selection, "changed", G_CALLBACK(on_drives_selection_changed), w);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), w->drives_tree);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);

    return box;
}

// ============================================================================
// TAB 3: SUMMARY VIEWER (Simplified)
// ============================================================================


// Summary run list columns: 0-7 are ID, Date and counts (3, Changed, leaves out CORRUPT files), then the
// run's CORRUPT count (shown after Changed) and its color level (not shown)
enum { SUM_COL_CORRUPT = 8, SUM_COL_LEVEL, SUM_N_COLS };
enum { SUM_LEVEL_NONE, SUM_LEVEL_WARNING, SUM_LEVEL_PROBLEM };  // as the Logs tab's Scan Runs list
static void treeview_ensure_run_index(const char *db_path);
static const char *ft_yellow(void);
static const char *ft_green(void);
#define FT_RED  "#ff3b30"  // status colors: see ft_status_color()

void summary_load_runs(AppWindow *w) {
    char *db_name = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(w->summary_db_combo));
    if (!db_name || strlen(db_name) == 0) return;

    char db_path[MAX_PATH];
    snprintf(db_path, sizeof(db_path), "%s/%s", db_dir_path, db_name);

    GtkListStore *store = GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(w->summary_tree)));
    gtk_list_store_clear(store);

    treeview_ensure_run_index(db_path);  // for the per-run CORRUPT count
    sqlite3 *db;
    if (sqlite3_open(db_path, &db) != SQLITE_OK) {
        g_free(db_name);
        return;
    }

    const char *sql = "SELECT id, COALESCE(last_checksum_verify_date, last_date_verify) as date, "
                     "num_unchanged, num_changed, num_new, num_missing, num_ignored, num_errors "
                     "FROM meta ORDER BY id DESC LIMIT 10;";
    sqlite3_stmt *stmt;
    // Older databases may lack run_logs: no corrupt counts then
    sqlite3_stmt *corrupt_stmt = NULL;
    sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM run_logs WHERE run_id = ? AND status = 'CORRUPT'", -1, &corrupt_stmt, NULL);

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            int corrupt = 0;
            if (corrupt_stmt) {
                sqlite3_bind_int64(corrupt_stmt, 1, sqlite3_column_int64(stmt, 0));
                if (sqlite3_step(corrupt_stmt) == SQLITE_ROW) corrupt = sqlite3_column_int(corrupt_stmt, 0);
                sqlite3_reset(corrupt_stmt);
            }
            // Red: corrupt or error entries. Gold: changed (written) or missing files
            int changed = sqlite3_column_int(stmt, 3) - corrupt;  // meta's num_changed includes CORRUPT
            int level = corrupt > 0 || sqlite3_column_int(stmt, 7) > 0 ? SUM_LEVEL_PROBLEM
                      : changed > 0 || sqlite3_column_int(stmt, 5) > 0 ? SUM_LEVEL_WARNING : SUM_LEVEL_NONE;
            GtkTreeIter iter;
            gtk_list_store_append(store, &iter);
            gtk_list_store_set(store, &iter,
                              0, sqlite3_column_int(stmt, 0),
                              1, sqlite3_column_text(stmt, 1),
                              2, sqlite3_column_int(stmt, 2),
                              3, changed,
                              4, sqlite3_column_int(stmt, 4),
                              5, sqlite3_column_int(stmt, 5),
                              6, sqlite3_column_int(stmt, 6),
                              7, sqlite3_column_int(stmt, 7),
                              SUM_COL_CORRUPT, corrupt, SUM_COL_LEVEL, level,
                              -1);
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_finalize(corrupt_stmt);
    sqlite3_close(db);
    g_free(db_name);
}

void on_summary_run_selected(GtkTreeSelection *selection, gpointer user_data) {
    AppWindow *w = user_data;

    GtkTreeModel *model;
    GtkTreeIter iter;

    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) return;

    int run_id, unch, chg, new, miss, ign, err, corrupt;
    char *date;
    gtk_tree_model_get(model, &iter, 0, &run_id, 1, &date, 2, &unch, 3, &chg,
                      4, &new, 5, &miss, 6, &ign, 7, &err, SUM_COL_CORRUPT, &corrupt, -1);

    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->summary_details_text));
    GtkTextTagTable *tags = gtk_text_buffer_get_tag_table(buffer);
    GtkTextTag *red = gtk_text_tag_table_lookup(tags, "red");
    if (!red) red = gtk_text_buffer_create_tag(buffer, "red", "foreground", FT_RED, NULL);
    GtkTextTag *yellow = gtk_text_tag_table_lookup(tags, "yellow");
    if (!yellow) yellow = gtk_text_buffer_create_tag(buffer, "yellow", NULL);
    g_object_set(yellow, "foreground", ft_yellow(), NULL);  // follows the current appearance
    GtkTextTag *green = gtk_text_tag_table_lookup(tags, "green");
    if (!green) green = gtk_text_buffer_create_tag(buffer, "green", NULL);
    g_object_set(green, "foreground", ft_green(), NULL);

    char line[256];
    gtk_text_buffer_set_text(buffer, "", -1);
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer, &end);
    snprintf(line, sizeof(line), "Run #%d - %s\n\n", run_id, date ? date : "");
    gtk_text_buffer_insert(buffer, &end, line, -1);
    // Same colors as the Logs tab: corrupt and error red, changed and missing yellow, new green;
    // a count is colored only when it is not zero
    struct { const char *name; int count; GtkTextTag *tag; const char *meaning; } rows[] = {
        {"Unchanged", unch, NULL, NULL},
        {"Changed", chg, yellow, "written: the modification date changed"},
        {"Corrupt", corrupt, red, "contents differ, modification date did not"},
        {"New", new, green, NULL}, {"Missing", miss, yellow, NULL},
        {"Ignored", ign, NULL, NULL}, {"Errors", err, red, NULL},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(rows); i++) {
        char label[16];
        snprintf(label, sizeof(label), "%s:", rows[i].name);
        if (rows[i].meaning) snprintf(line, sizeof(line), "%-10s %'-10d (%s)\n", label, rows[i].count, rows[i].meaning);
        else snprintf(line, sizeof(line), "%-10s %'d\n", label, rows[i].count);
        if (rows[i].tag && rows[i].count > 0) gtk_text_buffer_insert_with_tags(buffer, &end, line, -1, rows[i].tag, NULL);
        else gtk_text_buffer_insert(buffer, &end, line, -1);
    }
    snprintf(line, sizeof(line), "\nTotal:     %'d", unch + chg + corrupt + new + miss + err);
    gtk_text_buffer_insert(buffer, &end, line, -1);
    g_free(date);
}

// Colors a run's row like the Logs tab's Scan Runs list (read at draw time, so it follows Light/Dark)
static void summary_row_color(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                              GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    int level = SUM_LEVEL_NONE;
    gtk_tree_model_get(model, iter, SUM_COL_LEVEL, &level, -1);
    const char *color = level == SUM_LEVEL_PROBLEM ? FT_RED : level == SUM_LEVEL_WARNING ? ft_yellow() : NULL;
    g_object_set(renderer, "foreground", color, "foreground-set", color != NULL, NULL);
}

GtkWidget *create_summary_tab(AppWindow *w) {
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);

    // Left: Run list
    GtkWidget *left_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(left_box, 600, -1);
    gtk_widget_set_margin_start(left_box, 8);
    gtk_widget_set_margin_end(left_box, 8);
    gtk_widget_set_margin_top(left_box, 8);
    gtk_widget_set_margin_bottom(left_box, 8);

    GtkWidget *db_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *db_label = gtk_label_new("Database:");
    w->summary_db_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(w->summary_db_combo, TRUE);
    g_signal_connect_swapped(w->summary_db_combo, "changed", G_CALLBACK(summary_load_runs), w);
    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    gtk_widget_set_tooltip_text(refresh_btn, "Reload the database list and scan runs");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(summary_refresh_databases), w);
    gtk_box_append(GTK_BOX(db_box), db_label);
    gtk_box_append(GTK_BOX(db_box), w->summary_db_combo);
    gtk_box_append(GTK_BOX(db_box), refresh_btn);
    gtk_box_append(GTK_BOX(left_box), db_box);

    GtkListStore *store = gtk_list_store_new(SUM_N_COLS, G_TYPE_INT, G_TYPE_STRING, G_TYPE_INT,
                                             G_TYPE_INT, G_TYPE_INT, G_TYPE_INT, G_TYPE_INT, G_TYPE_INT,
                                             G_TYPE_INT, G_TYPE_INT);
    w->summary_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);

    const struct { const char *title; int model_col; const char *tooltip; } columns[] = {
        {"ID", 0, NULL}, {"Date", 1, NULL}, {"Unch", 2, NULL},
        {"Chg", 3, "Changed: files that were written (their modification date changed)"},
        {"Corrupt", SUM_COL_CORRUPT, "Contents differ (checksum or size) although the modification date did not change: possible bit rot"},
        {"New", 4, NULL}, {"Miss", 5, NULL}, {"Ign", 6, NULL}, {"Err", 7, NULL},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(columns); i++) {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(columns[i].title, renderer, "text",
                                                                             columns[i].model_col, NULL);
        gtk_tree_view_column_set_cell_data_func(column, renderer, summary_row_color, NULL, NULL);
        gtk_tree_view_column_set_resizable(column, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(w->summary_tree), column);
        if (columns[i].tooltip) gtk_widget_set_tooltip_text(gtk_tree_view_column_get_button(column), columns[i].tooltip);
    }

    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->summary_tree));
    g_signal_connect(selection, "changed", G_CALLBACK(on_summary_run_selected), w);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), w->summary_tree);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(left_box), scroll);

    gtk_paned_set_start_child(GTK_PANED(paned), left_box);

    // Right: Details, wide enough for the notes beside Changed and Corrupt; extra width goes to the run list
    GtkWidget *right_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(right_box, 530, -1);
    gtk_widget_set_margin_start(right_box, 8);
    gtk_widget_set_margin_end(right_box, 8);
    gtk_widget_set_margin_top(right_box, 8);
    gtk_widget_set_margin_bottom(right_box, 8);

    GtkWidget *details_label = gtk_label_new("Run Details");
    gtk_widget_add_css_class(details_label, "heading");
    gtk_label_set_xalign(GTK_LABEL(details_label), 0.0);
    gtk_box_append(GTK_BOX(right_box), details_label);

    w->summary_details_text = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->summary_details_text), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->summary_details_text), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->summary_details_text), GTK_WRAP_WORD_CHAR);

    GtkWidget *details_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(details_scroll), w->summary_details_text);
    gtk_widget_set_vexpand(details_scroll, TRUE);
    gtk_box_append(GTK_BOX(right_box), details_scroll);

    gtk_paned_set_end_child(GTK_PANED(paned), right_box);
    gtk_paned_set_resize_end_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(paned), FALSE);

    return paned;
}

// ============================================================================
// TAB 4: LOGS VIEWER
// ============================================================================



void logs_format_run_identifier(char *buffer, size_t size, const char *db_name, const char *run_date, sqlite3_int64 id) {
    if (run_date) {
        char formatted_date[64];
        strncpy(formatted_date, run_date, sizeof(formatted_date) - 1);
        formatted_date[sizeof(formatted_date) - 1] = '\0';
        for (char *p = formatted_date; *p; p++) {
            if (*p == ' ' || *p == ':') *p = '-';
        }
        snprintf(buffer, size, "%s-%s", db_name, formatted_date);
    } else {
        snprintf(buffer, size, "%s-unknown-%lld", db_name, id);
    }
}

static gint compare_db_file_names(gconstpointer a, gconstpointer b) {
    return g_ascii_strcasecmp(*(const char **)a, *(const char **)b);
}

// Returns the drive database file names (e.g. "MyDrive.db") in db_dir_path,
// excluding drives.db, sorted alphabetically (case-insensitive).
// Caller frees with g_ptr_array_unref(). Returns NULL if the directory can't be opened.
GPtrArray *list_database_files() {
    DIR *dir = opendir(db_dir_path);
    if (!dir) return NULL;

    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        size_t len = strlen(entry->d_name);
        if (len > 3 && strcmp(entry->d_name + len - 3, ".db") == 0 &&
            strcmp(entry->d_name, "drives.db") != 0) {
            g_ptr_array_add(files, g_strdup(entry->d_name));
        }
    }
    closedir(dir);

    g_ptr_array_sort(files, compare_db_file_names);
    return files;
}

// Refills a database combo from files (".db" names, or plain names when strip_ext is set),
// after an optional first_item such as "All Databases". The previous selection is kept when
// it still exists, otherwise the first entry is selected. Selecting emits "changed", so tabs
// that load runs on that signal reload them.
static void refill_database_combo(GtkWidget *combo, GPtrArray *files, const char *first_item, gboolean strip_ext) {
    char *previous = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(combo));
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(combo));

    int index = 0, active = 0;
    if (first_item) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), first_item);
        index++;
    }
    for (guint i = 0; i < files->len; i++, index++) {
        const char *file_name = g_ptr_array_index(files, i);
        char name[256];
        snprintf(name, sizeof(name), "%.*s", (int)(strlen(file_name) - (strip_ext ? 3 : 0)), file_name);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), name);
        if (previous && strcmp(previous, name) == 0) active = index;
    }
    if (index > 0) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), active);
    g_free(previous);
}

// ---- Status colors, shared by the TreeView and the Logs list ----
// Red: CORRUPT and ERROR. Yellow: CHANGED (written, not corrupt) and MISSING. Green: NEW.
static int app_dark_mode;  // the system appearance, kept by app_apply_color_scheme()
static const char *ft_yellow(void) {
    return app_dark_mode ? "#ffd60a" : "#9a7300";  // system yellow is unreadable on white; use a dark gold there
}
static const char *ft_green(void) {
    return app_dark_mode ? "#30d158" : "#248a3d";  // macOS system green (dark) / its darker, readable variant
}

// Color for a file's status (run_logs or TreeView status: "CHANGED: ..." counts as CHANGED), or NULL
static const char *ft_status_color(const char *status) {
    if (!status || !status[0]) return NULL;
    if (strcmp(status, "CORRUPT") == 0 || g_str_has_prefix(status, "ERROR")) return FT_RED;
    if (g_str_has_prefix(status, "CHANGED") || strcmp(status, "MISSING") == 0) return ft_yellow();
    if (strcmp(status, "NEW") == 0) return ft_green();
    return NULL;
}

// ---- Drive column: a Finder-style list of the drive databases, beside the app's sidebar ----
// Used by the Logs and TreeView tabs. Each row carries its database file name ("Name.db") as "db-file".

// The drive columns take over the room the tab list gives up when it collapses
#define DRIVE_COLUMN_WIDTH 190      // until the user drags the divider
#define DRIVE_COLUMN_MIN_WIDTH 120
#define DRIVE_COLUMN_MAX_WIDTH 2000 // sanity limit for the settings file
#define SIDEBAR_WIDTH 210
#define SIDEBAR_COLLAPSED_WIDTH 44  // one icon plus row and list padding (.ft-sidebar-collapsed)
#define SIDEBAR_FREED_WIDTH (SIDEBAR_WIDTH - SIDEBAR_COLLAPSED_WIDTH)

// The widths the user dragged the columns to: ~/.config/file_tracker/settings.ini, group [drive-columns],
// one key per tab. They are the widths with the sidebar expanded, and apply to windows opened later.
static char *settings_file_path(void) {
    return g_build_filename(g_get_user_config_dir(), "file_tracker", "settings.ini", NULL);
}

static int drive_column_saved_width(const char *key) {
    GKeyFile *settings = g_key_file_new();
    char *path = settings_file_path();
    int width = 0;
    if (g_key_file_load_from_file(settings, path, G_KEY_FILE_NONE, NULL))
        width = g_key_file_get_integer(settings, "drive-columns", key, NULL);
    g_free(path);
    g_key_file_free(settings);
    return width >= DRIVE_COLUMN_MIN_WIDTH && width <= DRIVE_COLUMN_MAX_WIDTH ? width : DRIVE_COLUMN_WIDTH;
}

static void drive_column_save_width(const char *key, int width) {
    GKeyFile *settings = g_key_file_new();
    char *path = settings_file_path();
    char *folder = g_path_get_dirname(path);
    GError *error = NULL;
    g_key_file_load_from_file(settings, path, G_KEY_FILE_KEEP_COMMENTS, NULL);  // keep the other settings
    g_key_file_set_integer(settings, "drive-columns", key, width);
    g_mkdir_with_parents(folder, 0755);
    if (!g_key_file_save_to_file(settings, path, &error)) {
        g_printerr("Could not save the drive column width: %s\n", error->message);
        g_error_free(error);
    }
    g_free(folder);
    g_free(path);
    g_key_file_free(settings);
}

// Saves the width when the mouse button is released after a drag. Watching the button, not the divider's
// position, keeps a small window or the sidebar button from replacing the width the user chose.
static gboolean on_drive_column_event(GtkEventController *controller, GdkEvent *event, gpointer data) {
    AppWindow *w = data;
    GtkWidget *paned = gtk_event_controller_get_widget(controller);
    GdkEventType type = gdk_event_get_event_type(event);
    if (type != GDK_BUTTON_PRESS && type != GDK_BUTTON_RELEASE) return FALSE;
    int position = gtk_paned_get_position(GTK_PANED(paned));
    if (type == GDK_BUTTON_PRESS) {
        g_object_set_data(G_OBJECT(paned), "press-position", GINT_TO_POINTER(position));
    } else if (position != GPOINTER_TO_INT(g_object_get_data(G_OBJECT(paned), "press-position"))) {
        int width = position - (w->sidebar_collapsed ? SIDEBAR_FREED_WIDTH : 0);
        drive_column_save_width(g_object_get_data(G_OBJECT(paned), "settings-key"), MAX(width, DRIVE_COLUMN_MIN_WIDTH));
    }
    return FALSE;
}

// Puts a drive column beside the rest of its tab, with a divider that can be dragged. key: its settings key
static GtkWidget *drive_column_paned_new(AppWindow *w, GtkWidget *drives, GtkWidget *content, const char *key) {
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_size_request(drives, DRIVE_COLUMN_MIN_WIDTH, -1);
    gtk_paned_set_start_child(GTK_PANED(paned), drives);
    gtk_paned_set_resize_start_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_end_child(GTK_PANED(paned), content);
    gtk_paned_set_shrink_end_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_position(GTK_PANED(paned), drive_column_saved_width(key) + (w->sidebar_collapsed ? SIDEBAR_FREED_WIDTH : 0));

    g_object_set_data(G_OBJECT(paned), "settings-key", (gpointer)key);
    GtkEventController *events = gtk_event_controller_legacy_new();
    gtk_event_controller_set_propagation_phase(events, GTK_PHASE_CAPTURE);
    g_signal_connect(events, "event", G_CALLBACK(on_drive_column_event), w);
    gtk_widget_add_controller(paned, events);
    return paned;
}

// The sidebar collapsed or expanded: the column takes over the freed room, or gives it back
static void drive_column_shift(GtkWidget *paned, int by) {
    int width = gtk_paned_get_position(GTK_PANED(paned)) + by;
    gtk_paned_set_position(GTK_PANED(paned), MAX(width, DRIVE_COLUMN_MIN_WIDTH));
}

// Builds the column ("Drives" heading over the list); *list_out gets the GtkListBox
static GtkWidget *drive_column_new(GtkWidget **list_out, GCallback on_selected, AppWindow *w) {
    GtkWidget *drives = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(drives, "ft-sidebar");
    gtk_widget_add_css_class(drives, "ft-drive-list");
    GtkWidget *heading = gtk_label_new("Drives");
    gtk_widget_add_css_class(heading, "ft-sidebar-heading");
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_box_append(GTK_BOX(drives), heading);

    GtkWidget *list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_BROWSE);
    g_signal_connect(list, "row-selected", on_selected, w);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(drives), scroll);
    *list_out = list;
    return drives;
}

static void treeview_ensure_run_index(const char *db_path);

// TRUE when the drive's latest scan run logged CORRUPT or ERROR entries
static gboolean drive_last_run_has_problem(const char *db_file) {
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s/%s", db_dir_path, db_file);
    treeview_ensure_run_index(path);  // keeps the run_logs lookup fast
    sqlite3 *db = NULL;
    gboolean problem = FALSE;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK) {
        sqlite3_stmt *stmt;
        if (sqlite3_prepare_v2(db, "SELECT 1 FROM run_logs WHERE run_id = (SELECT MAX(id) FROM meta) "
                                   "AND status IN ('CORRUPT', 'ERROR') LIMIT 1", -1, &stmt, NULL) == SQLITE_OK) {
            problem = sqlite3_step(stmt) == SQLITE_ROW;
            sqlite3_finalize(stmt);
        }
    }
    if (db) sqlite3_close(db);
    return problem;
}

// Drive names are red while their latest run has corrupt or error entries
static void drive_row_update_status(GtkListBoxRow *row) {
    const char *file = g_object_get_data(G_OBJECT(row), "db-file");
    GtkWidget *label = g_object_get_data(G_OBJECT(row), "name-label");
    if (!file || !label) return;
    if (drive_last_run_has_problem(file)) gtk_widget_add_css_class(label, "ft-drive-problem");
    else gtk_widget_remove_css_class(label, "ft-drive-problem");
}

static void drive_list_update_status(GtkWidget *list) {
    if (!list) return;
    for (GtkWidget *row = gtk_widget_get_first_child(list); row; row = gtk_widget_get_next_sibling(row)) {
        if (GTK_IS_LIST_BOX_ROW(row)) drive_row_update_status(GTK_LIST_BOX_ROW(row));
    }
}

// After a scan, every window recolors its drive columns
static void drive_lists_update_status_everywhere(void) {
    for (GList *l = app_windows; l; l = l->next) {
        AppWindow *w = l->data;
        drive_list_update_status(w->logs_drive_list);
        drive_list_update_status(w->treeview_drive_list);
    }
}

// Refills the list with the drive databases. Returns the row for selected_file, else the first
// row (NULL when there are none); the caller selects it.
static GtkListBoxRow *drive_list_fill(GtkListBox *list, const char *selected_file) {
    GPtrArray *files = list_database_files();
    gtk_list_box_remove_all(list);

    GtkListBoxRow *select = NULL;
    for (guint i = 0; files && i < files->len; i++) {
        const char *file = g_ptr_array_index(files, i);
        char *name = g_strndup(file, strlen(file) - 3);  // drop ".db"
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_box_append(GTK_BOX(box), gtk_image_new_from_icon_name("drive-harddisk-symbolic"));
        GtkWidget *label = gtk_label_new(name);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(label), 1);  // the column's width decides, not the name
        gtk_widget_set_hexpand(label, TRUE);
        gtk_widget_set_tooltip_text(label, name);
        gtk_box_append(GTK_BOX(box), label);
        g_free(name);

        GtkWidget *row = gtk_list_box_row_new();
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        g_object_set_data_full(G_OBJECT(row), "db-file", g_strdup(file), g_free);
        g_object_set_data(G_OBJECT(row), "name-label", label);
        drive_row_update_status(GTK_LIST_BOX_ROW(row));
        gtk_list_box_append(list, row);
        if (!select || (selected_file && strcmp(file, selected_file) == 0)) select = GTK_LIST_BOX_ROW(row);
    }
    if (files) g_ptr_array_unref(files);
    return select;
}

static void logs_clear(AppWindow *w);

// Refills the drive list, keeping the selected drive when it still exists (otherwise the
// first drive), and reloads its runs
void logs_refresh_databases(AppWindow *w) {
    const char *slash = strrchr(w->logs_current_db_path, '/');
    char *selected = g_strdup(slash ? slash + 1 : "");
    GtkListBoxRow *select = drive_list_fill(GTK_LIST_BOX(w->logs_drive_list), selected);
    g_free(selected);

    // Clear first so selecting the row (same drive or not) always reloads the runs
    w->logs_current_db_path[0] = '\0';
    if (select) gtk_list_box_select_row(GTK_LIST_BOX(w->logs_drive_list), select);
    else logs_clear(w);
}

// Empties the runs list, run details, note and log
static void logs_clear(AppWindow *w) {
    w->logs_selected_run_id = 0;
    GtkListBox *list = GTK_LIST_BOX(w->logs_runs_list);
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(list))) != NULL) {
        gtk_list_box_remove(list, child);
    }
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_run_info_text)), "", -1);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_note_text)), "", -1);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_text)), "", -1);
}

// db_file is the drive database's file name ("Name.db")
void logs_load_runs(AppWindow *w, const char *db_file) {
    if (!db_file || strlen(db_file) == 0) return;

    snprintf(w->logs_current_db_path, sizeof(w->logs_current_db_path), "%s/%s", db_dir_path, db_file);
    logs_clear(w);
    GtkListBox *list = GTK_LIST_BOX(w->logs_runs_list);

    if (access(w->logs_current_db_path, F_OK) != 0) return;
    treeview_ensure_run_index(w->logs_current_db_path);  // the per-run CORRUPT/ERROR check below uses it

    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) return;

    // Runs with CORRUPT or ERROR entries are listed in red (older databases may lack run_logs: no check)
    sqlite3_stmt *problem_stmt = NULL;
    sqlite3_prepare_v2(db, "SELECT 1 FROM run_logs WHERE run_id = ? AND status IN ('CORRUPT', 'ERROR') LIMIT 1",
                       -1, &problem_stmt, NULL);

    const char *query =
        "SELECT id, COALESCE(last_checksum_verify_date, last_date_verify) as run_date, "
        "verify_machine, num_unchanged, num_changed, num_new, num_missing, num_ignored, "
        "update_mode, note FROM meta ORDER BY id DESC";

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        sqlite3_int64 id = sqlite3_column_int64(stmt, 0);
        const char *run_date = (const char *)sqlite3_column_text(stmt, 1);
        const char *machine = (const char *)sqlite3_column_text(stmt, 2);
        int unchanged = sqlite3_column_int(stmt, 3);
        int changed = sqlite3_column_int(stmt, 4);
        int new = sqlite3_column_int(stmt, 5);
        int missing = sqlite3_column_int(stmt, 6);
        int ignored = sqlite3_column_int(stmt, 7);
        const char *update_mode = (const char *)sqlite3_column_text(stmt, 8);
        const char *note = (const char *)sqlite3_column_text(stmt, 9);

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_margin_start(row, 8);
        gtk_widget_set_margin_end(row, 8);
        gtk_widget_set_margin_top(row, 6);
        gtk_widget_set_margin_bottom(row, 6);

        GtkWidget *date_label = gtk_label_new(run_date ? run_date : "Unknown");
        gtk_label_set_xalign(GTK_LABEL(date_label), 0.0);
        gtk_widget_add_css_class(date_label, "heading");
        gtk_box_append(GTK_BOX(row), date_label);

        char stats[256];
        snprintf(stats, sizeof(stats), "U:%d C:%d N:%d M:%d I:%d on %s%s%s",
                unchanged, changed, new, missing, ignored,
                machine ? machine : "N/A",
                update_mode && strcmp(update_mode, "OFF") == 0 ? " [RO]" : "",
                note && strlen(note) > 0 ? " 📝" : "");

        GtkWidget *stats_label = gtk_label_new(stats);
        gtk_label_set_xalign(GTK_LABEL(stats_label), 0.0);
        gtk_widget_add_css_class(stats_label, "dim-label");
        gtk_box_append(GTK_BOX(row), stats_label);

        // Red: corrupt or error entries. Gold: changed or missing files
        gboolean problem = FALSE;
        if (problem_stmt) {
            sqlite3_bind_int64(problem_stmt, 1, id);
            problem = sqlite3_step(problem_stmt) == SQLITE_ROW;
            sqlite3_reset(problem_stmt);
        }
        if (problem) gtk_widget_add_css_class(row, "ft-run-problem");
        else if (changed > 0 || missing > 0) gtk_widget_add_css_class(row, "ft-run-warning");

        g_object_set_data(G_OBJECT(row), "run_id", GINT_TO_POINTER((gint)id));
        gtk_list_box_append(list, row);
    }

    sqlite3_finalize(problem_stmt);
    sqlite3_finalize(stmt);
    sqlite3_close(db);
}

void logs_load_details(AppWindow *w) {
    if (w->logs_selected_run_id == 0) return;

    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) return;

    const char *query =
        "SELECT COALESCE(last_checksum_verify_date, last_date_verify) as run_date, "
        "verify_machine, num_unchanged, num_changed, num_new, num_missing, num_ignored, num_errors, "
        "update_mode, note, last_checksum_verify_date FROM meta WHERE id = ?";

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return;
    }

    sqlite3_bind_int64(stmt, 1, w->logs_selected_run_id);

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *run_date = (const char *)sqlite3_column_text(stmt, 0);
        const char *machine = (const char *)sqlite3_column_text(stmt, 1);
        int unchanged = sqlite3_column_int(stmt, 2);
        int changed = sqlite3_column_int(stmt, 3);
        int new = sqlite3_column_int(stmt, 4);
        int missing = sqlite3_column_int(stmt, 5);
        int ignored = sqlite3_column_int(stmt, 6);
        int errors = sqlite3_column_int(stmt, 7);
        const char *update_mode = (const char *)sqlite3_column_text(stmt, 8);
        const char *note = (const char *)sqlite3_column_text(stmt, 9);
        const char *checksum_date = (const char *)sqlite3_column_text(stmt, 10);

        // Corrupt files are counted in num_changed; run_logs tells them apart
        int corrupt = 0;
        sqlite3_stmt *cs;
        if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM run_logs WHERE run_id = ? AND status = 'CORRUPT'", -1, &cs, NULL) == SQLITE_OK) {
            sqlite3_bind_int64(cs, 1, w->logs_selected_run_id);
            if (sqlite3_step(cs) == SQLITE_ROW) corrupt = sqlite3_column_int(cs, 0);
            sqlite3_finalize(cs);
        }
        char corrupt_line[96] = "";
        if (corrupt > 0) snprintf(corrupt_line, sizeof(corrupt_line), "  Corrupt: %'d (possible bit rot)\n", corrupt);

        // The run's note, its later lines indented under the first
        GString *note_line = g_string_new("Note: ");
        if (note && note[0]) {
            for (const char *c = note; *c; c++) {
                if (*c == '\n') g_string_append(note_line, "\n      ");
                else g_string_append_c(note_line, *c);
            }
        } else {
            g_string_append(note_line, "--");
        }
        g_string_append_c(note_line, '\n');

        size_t info_size = 640 + note_line->len;
        char *info = g_malloc(info_size);
        snprintf(info, info_size,
                "Run Date: %s\n"
                "Machine: %s\n"
                "Mode: %s\n"
                "Checksum: %s\n"
                "%s"
                "Legend: U/C/N/M/I/E\n\n"
                "Unchanged: %'d\n"
                "Changed:   %'d\n"
                "%s"
                "New:       %'d\n"
                "Missing:   %'d\n"
                "Ignored:   %'d\n"
                "Errors:    %'d\n",
                run_date ? run_date : "Unknown",
                machine ? machine : "N/A",
                update_mode ? update_mode : "N/A",
                checksum_date ? "Verified" : "Not Verified",
                note_line->str,
                unchanged, changed, corrupt_line, new, missing, ignored, errors);
        g_string_free(note_line, TRUE);

        GtkTextBuffer *info_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_run_info_text));
        gtk_text_buffer_set_text(info_buffer, info, -1);
        g_free(info);

        GtkTextBuffer *note_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_note_text));
        gtk_text_buffer_set_text(note_buffer, note ? note : "", -1);
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
}

// Builds SQL WHERE fragment from the Logs filter checkboxes. Returns 0 if none selected.
static int logs_build_status_filter(AppWindow *w, char *status_filter) {
    int any_filter = 0;


    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_all_check))) {
        strcpy(status_filter, "1=1");
        any_filter = 1;
    } else {
        int first = 1;
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_new_check))) {
            strcat(status_filter, "status = 'NEW'");
            first = 0;
            any_filter = 1;
        }
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_changed_check))) {
            if (!first) strcat(status_filter, " OR ");
            strcat(status_filter, "status LIKE 'CHANGED%'");
            first = 0;
            any_filter = 1;
        }
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_corrupt_check))) {
            if (!first) strcat(status_filter, " OR ");
            strcat(status_filter, "status = 'CORRUPT'");
            first = 0;
            any_filter = 1;
        }
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_missing_check))) {
            if (!first) strcat(status_filter, " OR ");
            strcat(status_filter, "status = 'MISSING'");
            first = 0;
            any_filter = 1;
        }
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_unchanged_check))) {
            if (!first) strcat(status_filter, " OR ");
            strcat(status_filter, "status = 'UNCHANGED'");
            first = 0;
            any_filter = 1;
        }
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_ignored_check))) {
            if (!first) strcat(status_filter, " OR ");
            strcat(status_filter, "status = 'IGNORED'");
            first = 0;
            any_filter = 1;
        }
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->logs_filter_errors_check))) {
            if (!first) strcat(status_filter, " OR ");
            strcat(status_filter, "status = 'ERROR'");
            any_filter = 1;
        }
    }

    return any_filter;
}

void logs_load_logs(AppWindow *w) {
    if (w->logs_selected_run_id == 0) return;

    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) return;

    char status_filter[512] = "";
    int any_filter = logs_build_status_filter(w, status_filter);

    if (!any_filter) {
        GtkTextBuffer *logs_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_text));
        gtk_text_buffer_set_text(logs_buffer, "No filters selected. Select at least one filter or 'All'.", -1);
        sqlite3_close(db);
        return;
    }

    char query[1024];
    snprintf(query, sizeof(query),
             "SELECT status, full_path FROM run_logs WHERE run_id = ? AND (%s) ORDER BY id",
             status_filter);

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return;
    }

    sqlite3_bind_int64(stmt, 1, w->logs_selected_run_id);

    // Lines are colored like the TreeView: red for CORRUPT/ERROR, yellow for CHANGED/MISSING, green for NEW.
    // Remember which lines need a color and tag them after the text is in (one set_text is fast).
    GString *text = g_string_new("");
    GArray *red = g_array_new(FALSE, FALSE, sizeof(int)), *yellow = g_array_new(FALSE, FALSE, sizeof(int));
    GArray *green = g_array_new(FALSE, FALSE, sizeof(int));
    int line = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *status = (const char *)sqlite3_column_text(stmt, 0);
        const char *path = (const char *)sqlite3_column_text(stmt, 1);
        g_string_append_printf(text, "[%-18s] %s\n", status ? status : "", path ? path : "");
        const char *color = ft_status_color(status);
        if (color) g_array_append_val(strcmp(color, FT_RED) == 0 ? red : strcmp(color, ft_yellow()) == 0 ? yellow : green, line);
        line++;
    }

    GtkTextBuffer *logs_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_text));
    gtk_text_buffer_set_text(logs_buffer, text->str, -1);
    g_string_free(text, TRUE);

    GtkTextTagTable *tags = gtk_text_buffer_get_tag_table(logs_buffer);
    GtkTextTag *red_tag = gtk_text_tag_table_lookup(tags, "ft-red");
    GtkTextTag *yellow_tag = gtk_text_tag_table_lookup(tags, "ft-yellow");
    if (!red_tag) red_tag = gtk_text_buffer_create_tag(logs_buffer, "ft-red", NULL);
    if (!yellow_tag) yellow_tag = gtk_text_buffer_create_tag(logs_buffer, "ft-yellow", NULL);
    GtkTextTag *green_tag = gtk_text_tag_table_lookup(tags, "ft-green");
    if (!green_tag) green_tag = gtk_text_buffer_create_tag(logs_buffer, "ft-green", NULL);
    g_object_set(red_tag, "foreground", FT_RED, NULL);
    g_object_set(yellow_tag, "foreground", ft_yellow(), NULL);  // follows the current appearance
    g_object_set(green_tag, "foreground", ft_green(), NULL);
    GArray *lines[3] = {red, yellow, green};
    GtkTextTag *line_tags[3] = {red_tag, yellow_tag, green_tag};
    for (int k = 0; k < 3; k++) {
        for (guint i = 0; i < lines[k]->len; i++) {
            GtkTextIter start, end;
            gtk_text_buffer_get_iter_at_line(logs_buffer, &start, g_array_index(lines[k], int, i));
            end = start;
            gtk_text_iter_forward_to_line_end(&end);
            gtk_text_buffer_apply_tag(logs_buffer, line_tags[k], &start, &end);
        }
        g_array_free(lines[k], TRUE);
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
}

static void logs_alert(AppWindow *w, const char *msg) {
    GtkAlertDialog *alert = gtk_alert_dialog_new("%s", msg);
    gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
    g_object_unref(alert);
}

static void on_logs_export_response(GObject *source, GAsyncResult *result, gpointer user_data) {
    AppWindow *w = user_data;

    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (!file) return;

    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (!path) return;

    char status_filter[512] = "";
    if (!logs_build_status_filter(w, status_filter)) {
        logs_alert(w, "No filters selected. Select at least one filter or 'All'.");
        g_free(path);
        return;
    }

    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) {
        logs_alert(w, "Failed to open database");
        g_free(path);
        return;
    }

    char query[1024];
    snprintf(query, sizeof(query),
             "SELECT status, full_path FROM run_logs WHERE run_id = ? AND (%s) ORDER BY id",
             status_filter);

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, NULL) != SQLITE_OK) {
        logs_alert(w, "Failed to query logs");
        sqlite3_close(db);
        g_free(path);
        return;
    }
    sqlite3_bind_int64(stmt, 1, w->logs_selected_run_id);

    FILE *fp = fopen(path, "w");
    if (!fp) {
        logs_alert(w, "Failed to create export file");
        sqlite3_finalize(stmt);
        sqlite3_close(db);
        g_free(path);
        return;
    }

    fprintf(fp, "Status,Full Path\n");
    long count = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        csv_field(fp, (const char *)sqlite3_column_text(stmt, 0));
        fputc(',', fp);
        csv_field(fp, (const char *)sqlite3_column_text(stmt, 1));
        fputc('\n', fp);
        count++;
    }
    fclose(fp);
    sqlite3_finalize(stmt);
    sqlite3_close(db);

    char msg[MAX_PATH + 64];
    snprintf(msg, sizeof(msg), "Exported %ld log records to %s", count, path);
    logs_alert(w, msg);
    g_free(path);
}

void on_logs_export_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->logs_selected_run_id == 0) {
        logs_alert(w, "Please select a run to export");
        return;
    }

    char name[64];
    snprintf(name, sizeof(name), "run_%lld_logs.csv", (long long)w->logs_selected_run_id);

    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Logs to CSV");
    gtk_file_dialog_set_initial_name(dialog, name);
    gtk_file_dialog_save(dialog, GTK_WINDOW(w->window), NULL, on_logs_export_response, w);
    g_object_unref(dialog);
}

// ---- Export Contents: saves the selected run's files, with size, times and checksum, as CSV ----

typedef struct {
    AppWindow *w;
    char db_path[MAX_PATH];
    sqlite3_int64 run_id;
    char status_filter[512];
} RunContentsExport;

// Exports the run's log entries matching status_filter, sorted by path. Size, modified time
// and checksum are the values recorded by the run; entries logged without them (MISSING,
// IGNORED, ERROR) use the file's last recorded values. Created and owner come from the
// files table. Returns the number of files written, or -1 with a message in err.
static long logs_export_run_contents(const char *db_path, sqlite3_int64 run_id, const char *status_filter,
                                     const char *out_path, char *err, size_t err_size) {
    sqlite3 *db;
    if (!file_list_open(db_path, &db, err, err_size)) return -1;

    // Older run_logs tables may lack size/mtime (then the files table's values are used) or checksum
    int has_mtime = table_has_column(db, "run_logs", "size") && table_has_column(db, "run_logs", "mtime");
    int has_checksum = table_has_column(db, "run_logs", "checksum");
    const char *logged = has_mtime ? "l.mtime > 0" : "0";

    char sql[1536];
    snprintf(sql, sizeof(sql),
             "SELECT l.full_path, f.file_name, "
             "CASE WHEN %s THEN l.size ELSE f.size END, "
             "CASE WHEN %s THEN l.mtime ELSE f.last_modified END, "
             "f.created, f.owner, "
             "CASE WHEN %s THEN %s ELSE f.checksum END, "
             "l.status "
             "FROM (SELECT * FROM run_logs WHERE run_id = ? AND (%s)) l "
             "LEFT JOIN files f ON f.full_path = l.full_path "
             "ORDER BY l.full_path;",
             logged, logged, logged, has_checksum ? "NULLIF(l.checksum, '')" : "NULL", status_filter);
    long count = file_list_write_csv(db, sql, run_id, "Status", out_path, err, err_size);
    sqlite3_close(db);
    return count;
}

static void on_logs_export_contents_response(GObject *source, GAsyncResult *result, gpointer user_data) {
    RunContentsExport *req = user_data;

    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    char *path = file ? g_file_get_path(file) : NULL;
    if (file) g_object_unref(file);
    if (path) {
        char err[MAX_PATH + 256] = "";
        long count = logs_export_run_contents(req->db_path, req->run_id, req->status_filter, path, err, sizeof(err));

        char msg[MAX_PATH + 512];
        if (count < 0) snprintf(msg, sizeof(msg), "%s", err);
        else snprintf(msg, sizeof(msg), "Exported %'ld file%s from run #%lld to %s",
                      count, count == 1 ? "" : "s", (long long)req->run_id, path);
        logs_alert(req->w, msg);
        g_free(path);
    }
    g_free(req);
}

void on_logs_export_contents_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->logs_selected_run_id == 0) {
        logs_alert(w, "Please select a run to export");
        return;
    }

    // Capture the run and filter now: they may change while the save dialog is open
    RunContentsExport *req = g_new0(RunContentsExport, 1);
    req->w = w;
    snprintf(req->db_path, sizeof(req->db_path), "%s", w->logs_current_db_path);
    req->run_id = w->logs_selected_run_id;
    if (!logs_build_status_filter(w, req->status_filter)) {
        logs_alert(w, "No filters selected. Select at least one filter or 'All'.");
        g_free(req);
        return;
    }

    // Default name: <database>_run_<id>_contents.csv
    const char *base = strrchr(req->db_path, '/');
    base = base ? base + 1 : req->db_path;
    char name[MAX_PATH];
    snprintf(name, sizeof(name), "%.*s_run_%lld_contents.csv",
             (int)(strlen(base) > 3 ? strlen(base) - 3 : strlen(base)), base, (long long)req->run_id);

    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Export Run Contents to CSV");
    gtk_file_dialog_set_initial_name(dialog, name);
    gtk_file_dialog_save(dialog, GTK_WINDOW(w->window), NULL, on_logs_export_contents_response, req);
    g_object_unref(dialog);
}

static void on_logs_drive_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box;
    AppWindow *w = user_data;
    if (!row) return;  // the list is being refilled
    const char *file = g_object_get_data(G_OBJECT(row), "db-file");
    if (!file) return;
    const char *slash = strrchr(w->logs_current_db_path, '/');
    if (slash && strcmp(slash + 1, file) == 0) return;  // already showing this drive
    logs_load_runs(w, file);
}

void on_logs_run_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    AppWindow *w = user_data;
    (void)box;
    if (!row) return;

    GtkWidget *row_widget = gtk_list_box_row_get_child(GTK_LIST_BOX_ROW(row));
    w->logs_selected_run_id = (sqlite3_int64)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row_widget), "run_id"));

    logs_load_details(w);
    logs_load_logs(w);
}

// The filters are one radio group (All, New, Changed, ...): selecting one clears the others.
// "toggled" fires for the button turned off too, so reload only for the one turned on.
void on_logs_filter_toggled(GtkCheckButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    if (!gtk_check_button_get_active(button)) return;
    logs_load_logs(w);
}

// Shows the selected run's files in the TreeView, as that run found them
static void on_logs_open_treeview_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    AppWindow *w = user_data;
    const char *slash = strrchr(w->logs_current_db_path, '/');
    if (w->logs_selected_run_id == 0 || !slash) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Please select a run to open");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }
    char *db_file = g_strdup(slash + 1);
    treeview_show_run(w, db_file, w->logs_selected_run_id);
    g_free(db_file);
}

void on_logs_save_note_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->logs_selected_run_id == 0) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Please select a run to update");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    // Get note text
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->logs_note_text));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    char *note = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);

    // Open database
    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Failed to open database");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        g_free(note);
        return;
    }

    // Update note in database
    const char *update_sql = "UPDATE meta SET note = ? WHERE id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, update_sql, -1, &stmt, 0) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, note, -1, SQLITE_STATIC);
        sqlite3_bind_int64(stmt, 2, w->logs_selected_run_id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_close(db);
    g_free(note);
    logs_load_details(w);  // Run Information shows the note too

    GtkAlertDialog *alert = gtk_alert_dialog_new("Note saved successfully");
    gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
    g_object_unref(alert);
}

void on_logs_delete_confirmed(GObject *source, GAsyncResult *result, gpointer user_data);

void on_logs_delete_run_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    if (w->logs_selected_run_id == 0) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Please select a run to delete");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    // Open database
    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Failed to open database");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    // Get run info for confirmation message
    char run_info[256] = "this run";
    const char *query = "SELECT last_date_verify FROM meta WHERE id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, w->logs_selected_run_id);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *date = (const char *)sqlite3_column_text(stmt, 0);
            if (date) {
                snprintf(run_info, sizeof(run_info), "Run #%lld from %s", w->logs_selected_run_id, date);
            }
        }
        sqlite3_finalize(stmt);
    }

    sqlite3_close(db);

    // Confirm deletion
    char message[512];
    snprintf(message, sizeof(message),
            "Delete %s?\n\nThis will remove:\n"
            "• Run metadata from the database\n"
            "• All log entries for this run\n\n"
            "This action cannot be undone.",
            run_info);

    GtkAlertDialog *confirm = gtk_alert_dialog_new("%s", message);
    gtk_alert_dialog_set_buttons(confirm, (const char *[]){"Cancel", "Delete", NULL});
    gtk_alert_dialog_set_cancel_button(confirm, 0);
    gtk_alert_dialog_set_default_button(confirm, 0);

    // Use async API to get response
    g_object_set_data(G_OBJECT(confirm), "run_id", GINT_TO_POINTER((int)w->logs_selected_run_id));
    gtk_alert_dialog_choose(confirm, GTK_WINDOW(w->window), NULL,
                           (GAsyncReadyCallback)on_logs_delete_confirmed, w);
}

void on_logs_delete_confirmed(GObject *source, GAsyncResult *result, gpointer user_data) {
    AppWindow *w = user_data;

    GtkAlertDialog *dialog = GTK_ALERT_DIALOG(source);
    int response = gtk_alert_dialog_choose_finish(dialog, result, NULL);

    if (response != 1) {  // Not "Delete" button
        g_object_unref(dialog);
        return;
    }

    sqlite3_int64 run_id = (sqlite3_int64)GPOINTER_TO_INT(g_object_get_data(source, "run_id"));
    g_object_unref(dialog);

    // Open database
    sqlite3 *db;
    if (sqlite3_open(w->logs_current_db_path, &db) != SQLITE_OK) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Failed to open database");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    // Delete run_logs entries first (foreign key constraint)
    const char *delete_logs_sql = "DELETE FROM run_logs WHERE run_id = ?";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, delete_logs_sql, -1, &stmt, 0) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, run_id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Delete meta entry
    const char *delete_meta_sql = "DELETE FROM meta WHERE id = ?";
    if (sqlite3_prepare_v2(db, delete_meta_sql, -1, &stmt, 0) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, run_id);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_close(db);

    // Reload the drive's runs (clears the selection, details and log)
    const char *slash = strrchr(w->logs_current_db_path, '/');
    if (slash) {
        char *db_file = g_strdup(slash + 1);
        logs_load_runs(w, db_file);
        g_free(db_file);
    }

    GtkAlertDialog *alert = gtk_alert_dialog_new("Run deleted successfully");
    gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
    g_object_unref(alert);
}

// ---- Log list right-click: Copy Name / Copy Path, added to the text view's own menu ----
// Log lines are "[STATUS] /full/path" (see logs_load_logs()); the status never contains ']'.

// Enables or disables one of a menu's actions
static void menu_action_set_enabled(GSimpleActionGroup *group, const char *name, gboolean enabled) {
    GAction *action = group ? g_action_map_lookup_action(G_ACTION_MAP(group), name) : NULL;
    if (action) g_simple_action_set_enabled(G_SIMPLE_ACTION(action), enabled);
}

static void logs_set_copy_enabled(AppWindow *w, gboolean enabled) {
    menu_action_set_enabled(w->logs_menu_actions, "copy-name", enabled);
    menu_action_set_enabled(w->logs_menu_actions, "copy-path", enabled);
    menu_action_set_enabled(w->logs_menu_actions, "copy-checksum", enabled && w->logs_menu_checksum[0]);
}

// The checksum the selected run logged for path (missing files and quick scans log none)
static void logs_lookup_checksum(AppWindow *w, const char *path) {
    w->logs_menu_checksum[0] = '\0';
    sqlite3 *db = NULL;
    if (w->logs_selected_run_id &&
        sqlite3_open_v2(w->logs_current_db_path, &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK) {
        sqlite3_stmt *stmt;
        if (sqlite3_prepare_v2(db, "SELECT checksum FROM run_logs WHERE run_id = ? AND full_path = ? "
                                   "AND checksum IS NOT NULL AND checksum != '' LIMIT 1", -1, &stmt, NULL) == SQLITE_OK) {
            sqlite3_bind_int64(stmt, 1, w->logs_selected_run_id);
            sqlite3_bind_text(stmt, 2, path, -1, SQLITE_STATIC);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                g_strlcpy(w->logs_menu_checksum, (const char *)sqlite3_column_text(stmt, 0), sizeof(w->logs_menu_checksum));
            }
            sqlite3_finalize(stmt);
        }
    }
    if (db) sqlite3_close(db);
}

// Remembers the path on the log line at (x, y) in logs_text's coordinates, and enables the copy items
static void logs_pick_line(AppWindow *w, double x, double y) {
    w->logs_menu_path[0] = '\0';
    w->logs_menu_checksum[0] = '\0';
    GtkTextView *view = GTK_TEXT_VIEW(w->logs_text);
    int bx, by;
    gtk_text_view_window_to_buffer_coords(view, GTK_TEXT_WINDOW_WIDGET, (int)x, (int)y, &bx, &by);
    GtkTextIter start, end;
    if (gtk_text_view_get_iter_at_location(view, &start, bx, by)) {
        gtk_text_iter_set_line_offset(&start, 0);
        end = start;
        if (!gtk_text_iter_ends_line(&end)) gtk_text_iter_forward_to_line_end(&end);
        char *line = gtk_text_iter_get_text(&start, &end);
        const char *close = line[0] == '[' ? strstr(line, "] ") : NULL;
        if (close && close[2] == '/') g_strlcpy(w->logs_menu_path, close + 2, sizeof(w->logs_menu_path));
        g_free(line);
    }
    if (w->logs_menu_path[0]) logs_lookup_checksum(w, w->logs_menu_path);
    logs_set_copy_enabled(w, w->logs_menu_path[0] != '\0');
}

// Runs before the text view opens its menu (right-click, or Control-click on macOS)
static void on_logs_text_pressed(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)n_press;
    guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
    GdkModifierType mods = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(gesture));
    if (button != GDK_BUTTON_SECONDARY && !(button == GDK_BUTTON_PRIMARY && (mods & GDK_CONTROL_MASK))) return;
    logs_pick_line(user_data, x, y);
}

static void on_logs_copy_name(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action; (void)param;
    AppWindow *w = user_data;
    if (!w->logs_menu_path[0]) return;
    char *name = g_path_get_basename(w->logs_menu_path);
    gdk_clipboard_set_text(gtk_widget_get_clipboard(w->window), name);
    g_free(name);
}

static void on_logs_copy_path(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action; (void)param;
    AppWindow *w = user_data;
    if (w->logs_menu_path[0]) gdk_clipboard_set_text(gtk_widget_get_clipboard(w->window), w->logs_menu_path);
}

static void on_logs_copy_checksum(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action; (void)param;
    AppWindow *w = user_data;
    if (w->logs_menu_checksum[0]) gdk_clipboard_set_text(gtk_widget_get_clipboard(w->window), w->logs_menu_checksum);
}

static void logs_add_context_menu(AppWindow *w) {
    static const GActionEntry entries[] = {
        { .name = "copy-name", .activate = on_logs_copy_name },
        { .name = "copy-path", .activate = on_logs_copy_path },
        { .name = "copy-checksum", .activate = on_logs_copy_checksum },
    };
    GSimpleActionGroup *group = g_simple_action_group_new();
    g_action_map_add_action_entries(G_ACTION_MAP(group), entries, G_N_ELEMENTS(entries), w);
    // The text view's menu is its own child, so it finds actions inserted on the text view
    gtk_widget_insert_action_group(w->logs_text, "logs", G_ACTION_GROUP(group));
    g_object_unref(group);
    w->logs_menu_actions = group;
    logs_set_copy_enabled(w, FALSE);

    GMenu *menu = g_menu_new();
    GMenu *section = g_menu_new();
    g_menu_append(section, "Copy Name", "logs.copy-name");
    g_menu_append(section, "Copy Path", "logs.copy-path");
    g_menu_append(section, "Copy Checksum", "logs.copy-checksum");
    g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
    g_object_unref(section);
    gtk_text_view_set_extra_menu(GTK_TEXT_VIEW(w->logs_text), G_MENU_MODEL(menu));
    g_object_unref(menu);

    // Capture phase: sees the click before the text view opens its menu; doesn't claim it
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
    g_signal_connect(click, "pressed", G_CALLBACK(on_logs_text_pressed), w);
    gtk_widget_add_controller(w->logs_text, GTK_EVENT_CONTROLLER(click));
}

GtkWidget *create_logs_tab(AppWindow *w) {
    // Far left, beside the app's sidebar: the drives, as in the TreeView
    GtkWidget *drives = drive_column_new(&w->logs_drive_list, G_CALLBACK(on_logs_drive_selected), w);
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    GtkWidget *tab = drive_column_paned_new(w, drives, paned, "logs");
    w->logs_drives_paned = tab;
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);

    // Middle: the drive's runs
    GtkWidget *left_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(left_box, 200, -1);  // gives way to a wider drive column
    gtk_widget_set_margin_start(left_box, 8);
    gtk_widget_set_margin_end(left_box, 8);
    gtk_widget_set_margin_top(left_box, 8);
    gtk_widget_set_margin_bottom(left_box, 8);

    GtkWidget *runs_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *runs_label = gtk_label_new("Scan Runs:");
    gtk_label_set_xalign(GTK_LABEL(runs_label), 0.0);
    gtk_widget_set_hexpand(runs_label, TRUE);
    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    gtk_widget_set_tooltip_text(refresh_btn, "Reload the drive list and the selected drive's scan runs");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(logs_refresh_databases), w);
    gtk_box_append(GTK_BOX(runs_box), runs_label);
    gtk_box_append(GTK_BOX(runs_box), refresh_btn);
    gtk_box_append(GTK_BOX(left_box), runs_box);

    w->logs_runs_list = gtk_list_box_new();
    g_signal_connect(w->logs_runs_list, "row-activated", G_CALLBACK(on_logs_run_selected), w);
    GtkWidget *runs_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(runs_scroll), w->logs_runs_list);
    gtk_widget_set_vexpand(runs_scroll, TRUE);
    gtk_box_append(GTK_BOX(left_box), runs_scroll);

    GtkWidget *delete_btn = gtk_button_new_with_label("Delete Selected Run");
    gtk_widget_add_css_class(delete_btn, "destructive-action");
    g_signal_connect(delete_btn, "clicked", G_CALLBACK(on_logs_delete_run_clicked), w);
    gtk_box_append(GTK_BOX(left_box), delete_btn);

    gtk_paned_set_start_child(GTK_PANED(paned), left_box);

    // Right: Run details and logs
    GtkWidget *right_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(right_box, 8);
    gtk_widget_set_margin_end(right_box, 8);
    gtk_widget_set_margin_top(right_box, 8);
    gtk_widget_set_margin_bottom(right_box, 8);

    // Run info
    GtkWidget *info_label = gtk_label_new("Run Information:");
    gtk_label_set_xalign(GTK_LABEL(info_label), 0.0);
    w->logs_run_info_text = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->logs_run_info_text), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->logs_run_info_text), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->logs_run_info_text), GTK_WRAP_WORD_CHAR);  // long notes
    GtkWidget *info_scroll = gtk_scrolled_window_new();
    gtk_widget_set_size_request(info_scroll, -1, 220);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(info_scroll), w->logs_run_info_text);
    gtk_box_append(GTK_BOX(right_box), info_label);
    gtk_box_append(GTK_BOX(right_box), info_scroll);

    // Note
    GtkWidget *note_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *note_label = gtk_label_new("Note:");
    gtk_label_set_xalign(GTK_LABEL(note_label), 0.0);
    GtkWidget *note_hint = gtk_label_new("Edit the selected run's note below, then Save Note");
    gtk_widget_add_css_class(note_hint, "dim-label");
    gtk_label_set_xalign(GTK_LABEL(note_hint), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(note_hint), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(note_hint, TRUE);

    GtkWidget *save_note_btn = gtk_button_new_with_label("Save Note");
    gtk_widget_add_css_class(save_note_btn, "suggested-action");
    g_signal_connect(save_note_btn, "clicked", G_CALLBACK(on_logs_save_note_clicked), w);

    gtk_box_append(GTK_BOX(note_box), note_label);
    gtk_box_append(GTK_BOX(note_box), save_note_btn);
    gtk_box_append(GTK_BOX(note_box), note_hint);

    w->logs_note_text = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->logs_note_text), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->logs_note_text), GTK_WRAP_WORD);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(w->logs_note_text), 6);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(w->logs_note_text), 4);
    GtkWidget *note_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(note_scroll), TRUE);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(note_scroll), 60);  // ~3 lines
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(note_scroll), w->logs_note_text);
    gtk_box_append(GTK_BOX(right_box), note_box);
    gtk_box_append(GTK_BOX(right_box), note_scroll);

    // Filters
    GtkWidget *filter_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *filter_label = gtk_label_new("Filters:");

    w->logs_filter_all_check = gtk_check_button_new_with_label("All");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->logs_filter_all_check), TRUE);
    g_signal_connect(w->logs_filter_all_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_new_check = gtk_check_button_new_with_label("New");
    g_signal_connect(w->logs_filter_new_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_changed_check = gtk_check_button_new_with_label("Changed");
    g_signal_connect(w->logs_filter_changed_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_corrupt_check = gtk_check_button_new_with_label("Corrupt");
    gtk_widget_set_tooltip_text(w->logs_filter_corrupt_check, "Contents (checksum or size) changed although the date did not (possible bit rot)");
    g_signal_connect(w->logs_filter_corrupt_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_missing_check = gtk_check_button_new_with_label("Missing");
    g_signal_connect(w->logs_filter_missing_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_unchanged_check = gtk_check_button_new_with_label("Unchanged");
    g_signal_connect(w->logs_filter_unchanged_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_ignored_check = gtk_check_button_new_with_label("Ignored");
    g_signal_connect(w->logs_filter_ignored_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    w->logs_filter_errors_check = gtk_check_button_new_with_label("Errors");
    g_signal_connect(w->logs_filter_errors_check, "toggled", G_CALLBACK(on_logs_filter_toggled), w);

    // One filter at a time: grouping turns the check buttons into radio buttons
    GtkWidget *logs_filter_others[] = {
        w->logs_filter_new_check, w->logs_filter_changed_check, w->logs_filter_corrupt_check,
        w->logs_filter_missing_check, w->logs_filter_unchanged_check, w->logs_filter_ignored_check,
        w->logs_filter_errors_check,
    };
    for (size_t i = 0; i < G_N_ELEMENTS(logs_filter_others); i++)
        gtk_check_button_set_group(GTK_CHECK_BUTTON(logs_filter_others[i]), GTK_CHECK_BUTTON(w->logs_filter_all_check));

    gtk_box_append(GTK_BOX(filter_box), filter_label);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_all_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_new_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_changed_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_corrupt_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_missing_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_unchanged_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_ignored_check);
    gtk_box_append(GTK_BOX(filter_box), w->logs_filter_errors_check);

    gtk_box_append(GTK_BOX(right_box), filter_box);

    // Logs, with the run's actions on its heading row (the filter row alone is wide enough)
    GtkWidget *logs_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *export_btn = gtk_button_new_with_label("Export");
    g_signal_connect(export_btn, "clicked", G_CALLBACK(on_logs_export_clicked), w);
    gtk_widget_set_tooltip_text(export_btn, "Save the status and path of the files matching the filter as CSV");
    gtk_box_append(GTK_BOX(logs_box), export_btn);

    GtkWidget *export_contents_btn = gtk_button_new_with_label("Export Contents");
    g_signal_connect(export_contents_btn, "clicked", G_CALLBACK(on_logs_export_contents_clicked), w);
    gtk_widget_set_tooltip_text(export_contents_btn,
        "Save the files matching the filter, with size, dates, owner and checksum, as CSV");
    gtk_box_append(GTK_BOX(logs_box), export_contents_btn);

    GtkWidget *open_tree_btn = gtk_button_new_with_label("Open in TreeView");
    g_signal_connect(open_tree_btn, "clicked", G_CALLBACK(on_logs_open_treeview_clicked), w);
    gtk_widget_set_tooltip_text(open_tree_btn, "Browse the selected run's files in the TreeView, as that run found them");
    gtk_box_append(GTK_BOX(logs_box), open_tree_btn);

    GtkWidget *logs_label = gtk_label_new("Logs:");
    gtk_label_set_xalign(GTK_LABEL(logs_label), 0.0);
    gtk_widget_set_hexpand(logs_label, TRUE);
    gtk_box_prepend(GTK_BOX(logs_box), logs_label);
    w->logs_text = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->logs_text), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->logs_text), TRUE);
    gtk_widget_set_vexpand(w->logs_text, TRUE);
    logs_add_context_menu(w);
    GtkWidget *logs_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(logs_scroll), w->logs_text);
    gtk_widget_set_vexpand(logs_scroll, TRUE);
    gtk_box_append(GTK_BOX(right_box), logs_box);
    gtk_box_append(GTK_BOX(right_box), logs_scroll);

    gtk_paned_set_end_child(GTK_PANED(paned), right_box);
    gtk_paned_set_shrink_end_child(GTK_PANED(paned), FALSE);  // never clip the controls off the right edge
    gtk_paned_set_position(GTK_PANED(paned), 370);

    return tab;
}

// ============================================================================
// TAB 5: FULL FILE SCANNER
// ============================================================================

// One run log line, kept until the scan saves its log. The status and path strings live in
// ScannerContext.log_strings (packed at their real length), so an entry costs ~100 bytes plus the path.
typedef struct {
    const char *status;
    const char *path;
    char checksum[HASH_SIZE];
    long long size;
    long long mtime;
} ScanLogEntry;

struct ScannerContext {
    AppWindow *win;  // window that started the scan; progress and results are shown there
    char scan_path[MAX_PATH];
    char db_path[MAX_PATH];
    char db_name[256];
    int enable_checksum;
    int update_mode;
    char note[1024];
    sqlite3 *db;
    sqlite3_int64 run_id;
    int unchanged, changed, new_files, missing, ignored, errors;
    int corrupt;  // checksum or size differs, date does not (bit rot); counted in meta.num_changed
    int checksums_added;  // UNCHANGED files whose record had no checksum until this scan
    dev_t scan_dev;       // device of scan_path when the scan started, to notice a disconnected drive
    int root_lost;        // scan_path became unavailable during the scan
    int total_files;
    int should_stop;
    ScanLogEntry *log_buffer;
    GStringChunk *log_strings;  // status and path text of log_buffer's entries
    int log_count;
    int log_capacity;
    GThread *scan_thread;
    int num_workers;
    GThreadPool *pool;
    GMutex lock;  // guards db, counters, log_buffer and error_log while workers are running
    ErrorLog error_log;     // text file of this run's errors and corruption, created by the first one
    char drive_error[512];  // set when the drive's drives.db entry could not be added or updated
    char open_error[512];   // set when the scan path itself could not be opened
    GString *activity;      // finishing steps done so far, shown in Results (scanner thread only)
    gint64 step_start;      // when the current finishing step began
    gint64 last_post;       // throttles the step's progress updates
    gint64 last_commit;     // the scan's writes are committed about once a second (scanner_maybe_commit)
};

// Most files queued for the workers before the directory walk pauses
#define SCANNER_MAX_QUEUED 1000

// The scan's database writes run in a transaction that is committed about once a second: one
// disk sync per second instead of one per file, while other windows still see progress and can
// write (Accept, notes) between commits. A crash loses at most the last second's writes.
// Caller holds ctx->lock while workers are running.
static void scanner_begin(ScannerContext *ctx) {
    if (sqlite3_get_autocommit(ctx->db)) sqlite3_exec(ctx->db, "BEGIN TRANSACTION", 0, 0, 0);
    ctx->last_commit = g_get_monotonic_time();
}

static void scanner_commit(ScannerContext *ctx) {
    // A failed COMMIT (busy past the timeout) leaves the transaction open; the next one retries
    if (!sqlite3_get_autocommit(ctx->db)) sqlite3_exec(ctx->db, "COMMIT", 0, 0, 0);
}

static void scanner_maybe_commit(ScannerContext *ctx) {
    if (g_get_monotonic_time() - ctx->last_commit < G_USEC_PER_SEC) return;
    scanner_commit(ctx);
    scanner_begin(ctx);
}



void scanner_log_message(ScannerContext *ctx, const char *status, const char *path, const char *checksum, long long size, long long mtime) {
    if (ctx->log_count >= ctx->log_capacity) {
        ctx->log_capacity = ctx->log_capacity == 0 ? 1024 : ctx->log_capacity * 2;
        ctx->log_buffer = realloc(ctx->log_buffer, ctx->log_capacity * sizeof(ScanLogEntry));
    }
    if (!ctx->log_strings) ctx->log_strings = g_string_chunk_new(1 << 20);
    ctx->log_buffer[ctx->log_count].status = g_string_chunk_insert_const(ctx->log_strings, status);  // few distinct values
    ctx->log_buffer[ctx->log_count].path = g_string_chunk_insert(ctx->log_strings, path);
    strncpy(ctx->log_buffer[ctx->log_count].checksum, checksum ? checksum : "", HASH_SIZE - 1);
    ctx->log_buffer[ctx->log_count].checksum[HASH_SIZE - 1] = '\0';
    ctx->log_buffer[ctx->log_count].size = size;
    ctx->log_buffer[ctx->log_count].mtime = mtime;
    ctx->log_count++;
    // Every file is logged under ctx->lock, so this is where the scan's writes get committed
    if (ctx->db) scanner_maybe_commit(ctx);
}

// Counts and logs a file or folder that could not be processed. Caller holds ctx->lock.
static void scanner_log_error(ScannerContext *ctx, const char *path, int err) {
    ctx->errors++;
    scanner_log_message(ctx, "ERROR", path, "", 0, 0);
    error_log_error(&ctx->error_log, path, strerror(err));
}

gboolean scanner_update_progress(gpointer data) {
    ScannerContext *ctx = (ScannerContext *)data;
    AppWindow *w = ctx->win;
    int processed = ctx->unchanged + ctx->changed + ctx->corrupt + ctx->new_files + ctx->missing + ctx->errors;

    if (ctx->total_files > 0) {
        gtk_progress_bar_set_fraction(w->scanner_progress_bar, (double)processed / ctx->total_files);
    }

    char status[512], n[9][32];
    snprintf(status, sizeof(status),
             "Processed: %s/%s | Unch: %s | Chg: %s | Corrupt: %s | New: %s | Miss: %s | Ign: %s | Err: %s",
             format_count(processed, n[0], sizeof(n[0])), format_count(ctx->total_files, n[1], sizeof(n[1])),
             format_count(ctx->unchanged, n[2], sizeof(n[2])), format_count(ctx->changed, n[3], sizeof(n[3])),
             format_count(ctx->corrupt, n[8], sizeof(n[8])),
             format_count(ctx->new_files, n[4], sizeof(n[4])), format_count(ctx->missing, n[5], sizeof(n[5])),
             format_count(ctx->ignored, n[6], sizeof(n[6])), format_count(ctx->errors, n[7], sizeof(n[7])));
    gtk_label_set_text(GTK_LABEL(w->scanner_status_label), status);
    return G_SOURCE_REMOVE;
}

typedef struct {
    AppWindow *w;
    char *filename;
} ScannerCurrentFile;

gboolean scanner_update_current_file(gpointer data) {
    ScannerCurrentFile *update = data;
    gtk_label_set_text(GTK_LABEL(update->w->scanner_current_file_label), update->filename);
    g_free(update->filename);
    g_free(update);
    return G_SOURCE_REMOVE;
}

// Shows filename as the file being scanned, from any thread
static void scanner_post_current_file(ScannerContext *ctx, const char *filename) {
    ScannerCurrentFile *update = g_new(ScannerCurrentFile, 1);
    update->w = ctx->win;
    update->filename = g_strdup(filename);
    g_idle_add(scanner_update_current_file, update);
}

gboolean scanner_scan_completed(gpointer data);

// ---- Finishing steps: after the last file, the scan still checks for missing files and saves
// its log. Results shows each step, its progress and how long it took. Scanner thread only.
typedef struct {
    AppWindow *w;
    char *text;
} ScannerActivity;

static gboolean scanner_show_activity(gpointer data) {
    ScannerActivity *a = data;
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(a->w->scanner_results_text)), a->text, -1);
    g_free(a->text);
    g_free(a);
    return G_SOURCE_REMOVE;
}

// Shows the finished steps plus current (NULL: none). force FALSE posts at most 4 times a second.
static void scanner_post_activity(ScannerContext *ctx, const char *current, gboolean force) {
    gint64 now = g_get_monotonic_time();
    if (!force && now - ctx->last_post < G_USEC_PER_SEC / 4) return;
    ctx->last_post = now;
    ScannerActivity *a = g_new(ScannerActivity, 1);
    a->w = ctx->win;
    a->text = g_strdup_printf("Finishing the scan...\n\n%s%s%s", ctx->activity->str,
                              current ? "\u2192 " : "", current ? current : "");
    g_idle_add(scanner_show_activity, a);
}

static void scanner_step_begin(ScannerContext *ctx, const char *text) {
    ctx->step_start = g_get_monotonic_time();
    scanner_post_activity(ctx, text, TRUE);
}

// Progress of the current step, e.g. "Saving the run log: 1,234 of 5,678 entries"
static void scanner_step_progress(ScannerContext *ctx, const char *fmt, ...) G_GNUC_PRINTF(2, 3);
static void scanner_step_progress(ScannerContext *ctx, const char *fmt, ...) {
    if (g_get_monotonic_time() - ctx->last_post < G_USEC_PER_SEC / 4) return;
    va_list ap;
    va_start(ap, fmt);
    char *text = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    scanner_post_activity(ctx, text, FALSE);
    g_free(text);
}

// Records the finished step with its duration
static void scanner_step_done(ScannerContext *ctx, const char *text) {
    double secs = (g_get_monotonic_time() - ctx->step_start) / (double)G_USEC_PER_SEC;
    g_string_append_printf(ctx->activity, "\u2713 %s (%.1f s)\n", text, secs);
    scanner_post_activity(ctx, NULL, TRUE);
}

// Older databases have no files.status column; add it so files can be marked MISSING
static void scanner_ensure_status_column(sqlite3 *db) {
    sqlite3_stmt *stmt;
    int has_status = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA table_info(files)", -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *col = (const char *)sqlite3_column_text(stmt, 1);
            if (col && strcmp(col, "status") == 0) has_status = 1;
        }
        sqlite3_finalize(stmt);
    }
    if (!has_status) sqlite3_exec(db, "ALTER TABLE files ADD COLUMN status TEXT;", 0, 0, 0);
}

// FALSE when the drive was disconnected since the scan started: every file would look MISSING
static gboolean scanner_root_present(const ScannerContext *ctx) {
    struct stat sb;
    return stat(ctx->scan_path, &sb) == 0 && S_ISDIR(sb.st_mode) && sb.st_dev == ctx->scan_dev;
}

static void scanner_report_root_lost(ScannerContext *ctx) {
    ctx->root_lost = 1;
    ctx->errors++;
    scanner_log_message(ctx, "ERROR", ctx->scan_path, "", 0, 0);
    error_log_error(&ctx->error_log, ctx->scan_path,
                    "The folder is no longer available (drive disconnected?). Missing files were not checked for");
    g_idle_add(scanner_update_progress, ctx);
}

// Files recorded under the scan path that are gone from disk. In update mode they are marked
// MISSING in the files table; rows already marked MISSING are skipped so they are reported once.
static void scanner_find_missing(ScannerContext *ctx) {
    if (!scanner_root_present(ctx)) {
        scanner_report_root_lost(ctx);
        return;
    }
    int log_count_before = ctx->log_count;

    char prefix[MAX_PATH];
    size_t len = strlen(ctx->scan_path);
    snprintf(prefix, sizeof(prefix), "%s%s", ctx->scan_path, (len > 0 && ctx->scan_path[len - 1] == '/') ? "" : "/");

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(ctx->db,
            "SELECT id, full_path FROM files WHERE substr(full_path, 1, length(?1)) = ?1 "
            "AND (status IS NULL OR status != 'MISSING')", -1, &stmt, NULL) != SQLITE_OK) return;
    sqlite3_bind_text(stmt, 1, prefix, -1, SQLITE_STATIC);

    // Collect ids first; the files table is modified after the query has finished
    sqlite3_int64 *ids = NULL;
    int id_count = 0, id_capacity = 0;
    long checked = 0;
    char n[2][32];
    scanner_step_begin(ctx, "Checking the database for missing files...");
    while (!ctx->should_stop && sqlite3_step(stmt) == SQLITE_ROW) {
        checked++;
        scanner_step_progress(ctx, "Checking the database for missing files: %s entries checked, %s missing",
                              format_count(checked, n[0], sizeof(n[0])), format_count(id_count, n[1], sizeof(n[1])));
        const char *path = (const char *)sqlite3_column_text(stmt, 1);
        struct stat sb;
        if (!path || stat(path, &sb) == 0 || errno != ENOENT) continue;
        // Entries recorded before an ignore pattern matched them are not reported as missing
        if (path_is_ignored(ctx->scan_path, path)) continue;

        ctx->missing++;
        scanner_log_message(ctx, "MISSING", path, "", 0, 0);
        if (id_count >= id_capacity) {
            id_capacity = id_capacity == 0 ? 64 : id_capacity * 2;
            ids = realloc(ids, id_capacity * sizeof(sqlite3_int64));
        }
        ids[id_count++] = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    if (id_count > 0 && !scanner_root_present(ctx)) {
        // Disconnected during the check: the files found missing probably are not
        free(ids);
        ctx->missing = 0;
        ctx->log_count = log_count_before;
        scanner_report_root_lost(ctx);
        return;
    }
    char done[160];
    snprintf(done, sizeof(done), "Checked %s database entries for missing files: %s missing",
             format_count(checked, n[0], sizeof(n[0])), format_count(id_count, n[1], sizeof(n[1])));
    scanner_step_done(ctx, done);

    if (ctx->update_mode && id_count > 0) {
        scanner_step_begin(ctx, "Marking missing files in the database...");
        sqlite3_stmt *up;
        if (sqlite3_prepare_v2(ctx->db, "UPDATE files SET status = 'MISSING' WHERE id = ?", -1, &up, NULL) == SQLITE_OK) {
            for (int i = 0; i < id_count; i++) {
                sqlite3_bind_int64(up, 1, ids[i]);
                sqlite3_step(up);
                sqlite3_reset(up);
                scanner_maybe_commit(ctx);
            }
            sqlite3_finalize(up);
        }
        snprintf(done, sizeof(done), "Marked %s missing files", format_count(id_count, n[1], sizeof(n[1])));
        scanner_step_done(ctx, done);
    }
    free(ids);
    g_idle_add(scanner_update_progress, ctx);
}

void scanner_process_ignored_file(ScannerContext *ctx, const char *filepath, const char *filename) {
    struct stat sb;

    // Always log ignored files, even if they can't be stat'd or aren't regular files
    scanner_log_message(ctx, "IGNORED", filepath, "", 0, 0);

    if (stat(filepath, &sb) != 0 || !S_ISREG(sb.st_mode)) {
        ctx->ignored++;
        g_idle_add(scanner_update_progress, ctx);
        return;
    }

    if (ctx->update_mode) {
        // Check if file already exists in database
        sqlite3_stmt *check_stmt;
        if (sqlite3_prepare_v2(ctx->db, "SELECT id FROM files WHERE full_path = ? LIMIT 1", -1, &check_stmt, 0) == SQLITE_OK) {
            sqlite3_bind_text(check_stmt, 1, filepath, -1, SQLITE_STATIC);
            int exists = (sqlite3_step(check_stmt) == SQLITE_ROW);
            sqlite3_finalize(check_stmt);

            if (!exists) {
                // Add to files table without checksum
                sqlite3_stmt *ins;
                if (sqlite3_prepare_v2(ctx->db, "INSERT INTO files (file_name, full_path, size, created, last_modified, owner, checksum) VALUES (?, ?, ?, ?, ?, ?, ?)", -1, &ins, NULL) == SQLITE_OK) {
                    struct passwd *pw = getpwuid(sb.st_uid);
                    sqlite3_bind_text(ins, 1, filename, -1, SQLITE_STATIC);
                    sqlite3_bind_text(ins, 2, filepath, -1, SQLITE_STATIC);
                    sqlite3_bind_int64(ins, 3, sb.st_size);
                    sqlite3_bind_int64(ins, 4, sb.st_ctime);
                    sqlite3_bind_int64(ins, 5, sb.st_mtime);
                    sqlite3_bind_text(ins, 6, pw ? pw->pw_name : "unknown", -1, SQLITE_STATIC);
                    sqlite3_bind_text(ins, 7, "", -1, SQLITE_STATIC);  // Empty checksum
                    sqlite3_step(ins);
                    sqlite3_finalize(ins);
                }
            }
        }
    }

    ctx->ignored++;
    g_idle_add(scanner_update_progress, ctx);
}

static void scanner_update_file_row(ScannerContext *ctx, const char *filepath, const struct stat *sb, const char *checksum) {
    sqlite3_stmt *up;
    // New contents were written (the date or size changed), so an earlier CORRUPT mark no longer applies
    sqlite3_prepare_v2(ctx->db, "UPDATE files SET size=?, last_modified=?, checksum=?, "
                       "status = CASE WHEN status = 'CORRUPT' THEN NULL ELSE status END WHERE full_path=?", -1, &up, NULL);
    sqlite3_bind_int64(up, 1, sb->st_size);
    sqlite3_bind_int64(up, 2, sb->st_mtime);
    sqlite3_bind_text(up, 3, checksum, -1, SQLITE_STATIC);
    sqlite3_bind_text(up, 4, filepath, -1, SQLITE_STATIC);
    sqlite3_step(up);
    sqlite3_finalize(up);
}

// Caller holds ctx->lock. status NULL clears the mark.
static void scanner_set_file_status(ScannerContext *ctx, const char *filepath, const char *status) {
    sqlite3_stmt *up;
    if (sqlite3_prepare_v2(ctx->db, "UPDATE files SET status = ? WHERE full_path = ?", -1, &up, NULL) != SQLITE_OK) return;
    if (status) sqlite3_bind_text(up, 1, status, -1, SQLITE_STATIC);
    else sqlite3_bind_null(up, 1);
    sqlite3_bind_text(up, 2, filepath, -1, SQLITE_STATIC);
    sqlite3_step(up);
    sqlite3_finalize(up);
}

// Runs on a worker thread. The database, counters and run log are shared, so they are only
// touched while holding ctx->lock; checksums are computed outside it so workers hash in parallel.
void scanner_process_file(ScannerContext *ctx, const char *filepath, const char *filename) {
    if (ctx->should_stop) return;

    scanner_post_current_file(ctx, filename);

    char log_mesg[256];

    struct stat sb;
    if (stat(filepath, &sb) != 0 || !S_ISREG(sb.st_mode)) return;

    // An unreadable file is an error, whatever the database says about it
    char checksum[HASH_SIZE] = "";
    int has_checksum = 0;
    if (ctx->enable_checksum) {
        has_checksum = compute_sha256(filepath, checksum);
        if (!has_checksum) {
            int err = errno;
            g_mutex_lock(&ctx->lock);
            scanner_log_error(ctx, filepath, err);
            g_mutex_unlock(&ctx->lock);
            g_idle_add(scanner_update_progress, ctx);
            return;
        }
    }

    long long db_size = 0, db_mtime = 0;
    char db_checksum[HASH_SIZE] = "";
    int found, reappeared = 0, was_corrupt = 0;

    g_mutex_lock(&ctx->lock);
    sqlite3_stmt *stmt;
    sqlite3_prepare_v2(ctx->db, "SELECT size, last_modified, checksum, status FROM files WHERE full_path = ?", -1, &stmt, NULL);
    sqlite3_bind_text(stmt, 1, filepath, -1, SQLITE_STATIC);
    found = (sqlite3_step(stmt) == SQLITE_ROW);
    if (found) {
        const char *db_status = (const char *)sqlite3_column_text(stmt, 3);
        // A file previously marked MISSING that is back on disk is treated as new
        reappeared = db_status && strcmp(db_status, "MISSING") == 0;
        was_corrupt = db_status && strcmp(db_status, "CORRUPT") == 0;
        db_size = sqlite3_column_int64(stmt, 0);
        db_mtime = sqlite3_column_int64(stmt, 1);
        const char *c = (const char *)sqlite3_column_text(stmt, 2);
        if (c) g_strlcpy(db_checksum, c, sizeof(db_checksum));
    }
    sqlite3_finalize(stmt);
    g_mutex_unlock(&ctx->lock);

    if (found && !reappeared) {
        int size_diff = db_size != sb.st_size;
        int time_diff = db_mtime != sb.st_mtime;
        int verified = ctx->enable_checksum && has_checksum && strlen(db_checksum) > 0;
        int sum_diff = verified && strcmp(db_checksum, checksum) != 0;

        if (!time_diff && (size_diff || sum_diff)) {
            // The contents changed but the modification time did not, so nothing wrote to the file
            // the normal way: bit rot or silent corruption. Keep the stored (original) size and
            // checksum so the damage stays detectable, and mark the file.
            g_mutex_lock(&ctx->lock);
            ctx->corrupt++;
            scanner_log_message(ctx, "CORRUPT", filepath, has_checksum ? checksum : db_checksum, sb.st_size, sb.st_mtime);
            error_log_corrupt(&ctx->error_log, filepath, db_size, sb.st_size, db_checksum, checksum, sb.st_mtime);
            if (ctx->update_mode && !was_corrupt) scanner_set_file_status(ctx, filepath, "CORRUPT");
            g_mutex_unlock(&ctx->lock);

        } else if (!verified && !time_diff && was_corrupt) {
            // Marked CORRUPT earlier and not re-checked now (mtime-only scan): still corrupt
            g_mutex_lock(&ctx->lock);
            ctx->corrupt++;
            scanner_log_message(ctx, "CORRUPT", filepath, db_checksum, sb.st_size, sb.st_mtime);
            error_log_corrupt(&ctx->error_log, filepath, db_size, sb.st_size, db_checksum, checksum, sb.st_mtime);
            g_mutex_unlock(&ctx->lock);

        } else if (sum_diff) {
            // The modification time changed (otherwise the file is CORRUPT above)
            snprintf(log_mesg, sizeof(log_mesg), size_diff ? "CHANGED: CheckSum, Date-Time, File-Size"
                                                           : "CHANGED: CheckSum, Date-Time");
            g_mutex_lock(&ctx->lock);
            ctx->changed++;
            scanner_log_message(ctx, log_mesg, filepath, checksum, sb.st_size, sb.st_mtime);
            if (ctx->update_mode) scanner_update_file_row(ctx, filepath, &sb, checksum);
            g_mutex_unlock(&ctx->lock);

        } else if (time_diff) {
            snprintf(log_mesg, sizeof(log_mesg), size_diff ? "CHANGED: Date-Time, File-Size" : "CHANGED: Date-Time");

            // Always store a checksum that matches the new content
            char new_checksum[HASH_SIZE];
            g_strlcpy(new_checksum, checksum, sizeof(new_checksum));
            char reason[256] = "";
            if (ctx->update_mode && !has_checksum && !compute_sha256(filepath, new_checksum)) {
                snprintf(reason, sizeof(reason), "Changed file could not be read, no checksum stored: %s", strerror(errno));
            }

            g_mutex_lock(&ctx->lock);
            if (reason[0]) error_log_error(&ctx->error_log, filepath, reason);
            ctx->changed++;
            scanner_log_message(ctx, log_mesg, filepath, checksum, sb.st_size, sb.st_mtime);
            if (ctx->update_mode) scanner_update_file_row(ctx, filepath, &sb, new_checksum);
            g_mutex_unlock(&ctx->lock);
        } else {
            g_mutex_lock(&ctx->lock);
            ctx->unchanged++;
            // Recorded without a checksum (added by a quick scan): store one now, or a same-size
            // corruption of the file could never be detected
            int add_checksum = has_checksum && !db_checksum[0];
            scanner_log_message(ctx, "UNCHANGED", filepath, add_checksum ? checksum : db_checksum, sb.st_size, sb.st_mtime);
            sqlite3_stmt *up;
            if (ctx->update_mode && add_checksum &&
                sqlite3_prepare_v2(ctx->db, "UPDATE files SET checksum = ? WHERE full_path = ?", -1, &up, NULL) == SQLITE_OK) {
                sqlite3_bind_text(up, 1, checksum, -1, SQLITE_STATIC);
                sqlite3_bind_text(up, 2, filepath, -1, SQLITE_STATIC);
                if (sqlite3_step(up) == SQLITE_DONE) ctx->checksums_added++;
                sqlite3_finalize(up);
            }
            // A CORRUPT file whose contents match the original checksum again was restored
            if (ctx->update_mode && was_corrupt) scanner_set_file_status(ctx, filepath, NULL);
            g_mutex_unlock(&ctx->lock);
        }
    } else {
        g_mutex_lock(&ctx->lock);
        ctx->new_files++;
        scanner_log_message(ctx, "NEW", filepath, checksum, sb.st_size, sb.st_mtime);
        if (ctx->update_mode && reappeared) {
            sqlite3_stmt *up;
            sqlite3_prepare_v2(ctx->db, "UPDATE files SET size=?, last_modified=?, checksum=?, status=NULL WHERE full_path=?", -1, &up, NULL);
            sqlite3_bind_int64(up, 1, sb.st_size);
            sqlite3_bind_int64(up, 2, sb.st_mtime);
            sqlite3_bind_text(up, 3, checksum, -1, SQLITE_STATIC);
            sqlite3_bind_text(up, 4, filepath, -1, SQLITE_STATIC);
            sqlite3_step(up);
            sqlite3_finalize(up);
        } else if (ctx->update_mode) {
            sqlite3_stmt *ins;
            sqlite3_prepare_v2(ctx->db, "INSERT INTO files (file_name, full_path, size, created, last_modified, owner, checksum) VALUES (?, ?, ?, ?, ?, ?, ?)", -1, &ins, NULL);
            sqlite3_bind_text(ins, 1, filename, -1, SQLITE_STATIC);
            sqlite3_bind_text(ins, 2, filepath, -1, SQLITE_STATIC);
            sqlite3_bind_int64(ins, 3, sb.st_size);
            sqlite3_bind_int64(ins, 4, sb.st_ctime);
            sqlite3_bind_int64(ins, 5, sb.st_mtime);
            struct passwd *pw = getpwuid(sb.st_uid);
            sqlite3_bind_text(ins, 6, pw ? pw->pw_name : "unknown", -1, SQLITE_STATIC);
            sqlite3_bind_text(ins, 7, checksum, -1, SQLITE_STATIC);
            sqlite3_step(ins);
            sqlite3_finalize(ins);
        }
        g_mutex_unlock(&ctx->lock);
    }

    g_idle_add(scanner_update_progress, ctx);
}

static void scanner_worker_func(gpointer data, gpointer user_data) {
    char *filepath = (char *)data;
    const char *slash = strrchr(filepath, '/');
    scanner_process_file((ScannerContext *)user_data, filepath, slash ? slash + 1 : filepath);
    g_free(filepath);
}

void scanner_scan_directory(ScannerContext *ctx, const char *dirpath) {
    if (ctx->should_stop) return;

    DIR *dir = opendir(dirpath);
    if (!dir) {
        // Record unreadable directories (e.g. macOS denied access to the volume) as errors
        // rather than silently scanning nothing
        int err = errno;
        g_mutex_lock(&ctx->lock);
        scanner_log_error(ctx, dirpath, err);
        if (strcmp(dirpath, ctx->scan_path) == 0) {
            snprintf(ctx->open_error, sizeof(ctx->open_error), "%s", strerror(err));
        }
        g_mutex_unlock(&ctx->lock);
        g_idle_add(scanner_update_progress, ctx);
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (ctx->should_stop) break;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        char filepath[MAX_PATH];
        int path_len = snprintf(filepath, sizeof(filepath), "%s/%s", dirpath, entry->d_name);
        if (path_len < 0 || (size_t)path_len >= sizeof(filepath)) {
            g_mutex_lock(&ctx->lock);
            scanner_log_error(ctx, dirpath, ENAMETOOLONG);
            g_mutex_unlock(&ctx->lock);
            continue;
        }

        struct stat sb;
        int stat_ok = (stat(filepath, &sb) == 0);
        int stat_errno = errno;

        if (is_ignored(path_below_root(ctx->scan_path, filepath), stat_ok && S_ISDIR(sb.st_mode))) {
            // Process ignored files to record them in database
            g_mutex_lock(&ctx->lock);
            if (stat_ok && S_ISREG(sb.st_mode)) {
                scanner_process_ignored_file(ctx, filepath, entry->d_name);
            } else {
                // Log non-regular ignored files (directories, symlinks, etc.)
                scanner_log_message(ctx, "IGNORED", filepath, "", 0, 0);
                ctx->ignored++;
            }
            g_mutex_unlock(&ctx->lock);
            continue;
        }

        if (stat_ok) {
            if (S_ISDIR(sb.st_mode)) {
                scanner_scan_directory(ctx, filepath);
            } else if (S_ISREG(sb.st_mode)) {
                // Keep the queue bounded so the walk doesn't buffer the whole drive in memory
                while (g_thread_pool_unprocessed(ctx->pool) > SCANNER_MAX_QUEUED && !ctx->should_stop) {
                    g_usleep(1000);
                }
                g_thread_pool_push(ctx->pool, g_strdup(filepath), NULL);
            }
        } else if (stat_errno != ENOENT) {
            // Dangling symlinks are skipped; anything else (e.g. permissions) is an error
            g_mutex_lock(&ctx->lock);
            scanner_log_error(ctx, filepath, stat_errno);
            g_mutex_unlock(&ctx->lock);
        }
    }
    closedir(dir);
}

int scanner_count_files(const char *root, const char *dirpath) {
    int count = 0;
    DIR *dir = opendir(dirpath);
    if (!dir) return 0;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char filepath[MAX_PATH];
        snprintf(filepath, sizeof(filepath), "%s/%s", dirpath, entry->d_name);
        struct stat sb;
        if (stat(filepath, &sb) == 0) {
            if (is_ignored(path_below_root(root, filepath), S_ISDIR(sb.st_mode))) continue;
            if (S_ISDIR(sb.st_mode)) count += scanner_count_files(root, filepath);
            else if (S_ISREG(sb.st_mode)) count++;
        }
    }
    closedir(dir);
    return count;
}

gpointer scanner_thread_func(gpointer data) {
    ScannerContext *ctx = (ScannerContext *)data;

    error_log_init(&ctx->error_log, ctx->scan_path, ctx->db_path, ctx->enable_checksum, ctx->update_mode);

    // Don't touch the database when the folder can't be read (drive not connected, access denied).
    // Checked here rather than in the Start Scan handler: macOS may ask for permission meanwhile
    struct stat root;
    DIR *dir = opendir(ctx->scan_path);
    if (!dir || fstat(dirfd(dir), &root) != 0) {
        snprintf(ctx->open_error, sizeof(ctx->open_error), "%s", strerror(errno));
        if (dir) closedir(dir);
        ctx->errors++;
        error_log_error(&ctx->error_log, ctx->scan_path, ctx->open_error);
        error_log_finish(&ctx->error_log, 0, FALSE);
        g_idle_add(scanner_scan_completed, ctx);
        return NULL;
    }
    closedir(dir);
    ctx->scan_dev = root.st_dev;

    if (sqlite3_open(ctx->db_path, &ctx->db) != SQLITE_OK) {
        error_log_error(&ctx->error_log, ctx->db_path, sqlite3_errmsg(ctx->db));
        error_log_finish(&ctx->error_log, 0, FALSE);
        g_idle_add(scanner_scan_completed, ctx);
        return NULL;
    }

    sqlite3_exec(ctx->db, "CREATE TABLE IF NOT EXISTS files (id INTEGER PRIMARY KEY, file_name TEXT, full_path TEXT UNIQUE, size INTEGER, created INTEGER, last_modified INTEGER, owner TEXT, checksum TEXT, keywords TEXT, status TEXT);", 0, 0, 0);
    scanner_ensure_status_column(ctx->db);
    sqlite3_exec(ctx->db, "CREATE TABLE IF NOT EXISTS meta (id INTEGER PRIMARY KEY AUTOINCREMENT, last_checksum_verify_date TEXT, last_date_verify TEXT, verify_machine TEXT, num_unchanged INTEGER, num_changed INTEGER, num_new INTEGER, num_missing INTEGER, num_ignored INTEGER, num_errors INTEGER, update_mode TEXT, note TEXT);", 0, 0, 0);
    sqlite3_exec(ctx->db, "CREATE TABLE IF NOT EXISTS run_logs (id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER, status TEXT, full_path TEXT, checksum TEXT, size INTEGER, mtime INTEGER, FOREIGN KEY(run_id) REFERENCES meta(id));", 0, 0, 0);
    sqlite3_exec(ctx->db, "CREATE INDEX IF NOT EXISTS idx_run_logs_run_status ON run_logs(run_id, status);", 0, 0, 0);
    sqlite3_busy_timeout(ctx->db, 30000);  // other windows may be reading or writing this database
    scanner_begin(ctx);

    scanner_post_current_file(ctx, "Counting files...");
    ctx->total_files = scanner_count_files(ctx->scan_path, ctx->scan_path);

    // This thread walks the tree; the pool's workers stat, hash and record each file
    ctx->pool = g_thread_pool_new(scanner_worker_func, ctx, ctx->num_workers, TRUE, NULL);
    scanner_scan_directory(ctx, ctx->scan_path);
    ctx->activity = g_string_new(NULL);
    scanner_step_begin(ctx, "Waiting for the last files to be checked...");
    g_thread_pool_free(ctx->pool, FALSE, TRUE);  // waits for queued files to finish
    ctx->pool = NULL;
    scanner_step_done(ctx, "Checked the last files");

    scanner_find_missing(ctx);

    // Always create meta record for all scans (both update and read-only)
    char timestamp[64], hostname[256];
    get_timestamp(timestamp, sizeof(timestamp));
    gethostname(hostname, sizeof(hostname));

    sqlite3_stmt *stmt;
    sqlite3_prepare_v2(ctx->db, "INSERT INTO meta (last_checksum_verify_date, last_date_verify, verify_machine, num_unchanged, num_changed, num_new, num_missing, num_ignored, num_errors, update_mode, note) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", -1, &stmt, 0);
    sqlite3_bind_text(stmt, 1, ctx->enable_checksum ? timestamp : NULL, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, timestamp, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, hostname, -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 4, ctx->unchanged);
    sqlite3_bind_int(stmt, 5, ctx->changed + ctx->corrupt);  // meta has no corrupt column; run_logs has the CORRUPT rows
    sqlite3_bind_int(stmt, 6, ctx->new_files);
    sqlite3_bind_int(stmt, 7, ctx->missing);
    sqlite3_bind_int(stmt, 8, ctx->ignored);
    sqlite3_bind_int(stmt, 9, ctx->errors);
    sqlite3_bind_text(stmt, 10, ctx->update_mode ? "ON" : "OFF", -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 11, ctx->note, -1, SQLITE_STATIC);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    ctx->run_id = sqlite3_last_insert_rowid(ctx->db);

    if (ctx->log_count > 0) {
        char n[2][32], done[160];
        format_count(ctx->log_count, n[1], sizeof(n[1]));
        scanner_step_begin(ctx, "Saving the run log...");
        sqlite3_stmt *log_stmt;
        sqlite3_prepare_v2(ctx->db, "INSERT INTO run_logs (run_id, status, full_path, checksum, size, mtime) VALUES (?, ?, ?, ?, ?, ?)", -1, &log_stmt, 0);
        for (int i = 0; i < ctx->log_count; i++) {
            scanner_step_progress(ctx, "Saving the run log: %s of %s entries", format_count(i, n[0], sizeof(n[0])), n[1]);
            sqlite3_bind_int64(log_stmt, 1, ctx->run_id);
            sqlite3_bind_text(log_stmt, 2, ctx->log_buffer[i].status, -1, SQLITE_STATIC);
            sqlite3_bind_text(log_stmt, 3, ctx->log_buffer[i].path, -1, SQLITE_STATIC);
            sqlite3_bind_text(log_stmt, 4, ctx->log_buffer[i].checksum, -1, SQLITE_STATIC);
            sqlite3_bind_int64(log_stmt, 5, ctx->log_buffer[i].size);
            sqlite3_bind_int64(log_stmt, 6, ctx->log_buffer[i].mtime);
            sqlite3_step(log_stmt);
            sqlite3_reset(log_stmt);
            scanner_maybe_commit(ctx);
        }
        sqlite3_finalize(log_stmt);
        snprintf(done, sizeof(done), "Saved the run log: %s entries", n[1]);
        scanner_step_done(ctx, done);
        free(ctx->log_buffer);
        ctx->log_buffer = NULL;
        if (ctx->log_strings) g_string_chunk_free(ctx->log_strings);
        ctx->log_strings = NULL;
    }

    scanner_step_begin(ctx, "Committing to the database...");
    scanner_commit(ctx);
    scanner_step_done(ctx, "Committed to the database");

    // Auto-add or update drive in drive tracker (only in update mode)
    if (ctx->update_mode) {
        scanner_step_begin(ctx, "Updating the drive's entry...");
        if (!auto_add_or_update_drive(ctx->db_path, ctx->scan_path, ctx->drive_error, sizeof(ctx->drive_error))) {
            g_printerr("file_tracker_unified: %s\n", ctx->drive_error);
        }
        scanner_step_done(ctx, "Updated the drive's entry");
    }

    error_log_finish(&ctx->error_log, ctx->run_id, ctx->should_stop);

    g_idle_add(scanner_scan_completed, ctx);
    return NULL;
}

gboolean scanner_scan_completed(gpointer data) {
    ScannerContext *ctx = (ScannerContext *)data;
    AppWindow *w = ctx->win;

    gtk_widget_set_sensitive(w->scanner_start_button, TRUE);
    gtk_widget_set_sensitive(w->scanner_stop_button, FALSE);
    gtk_widget_set_sensitive(w->scanner_path_entry, TRUE);
    gtk_widget_set_sensitive(w->scanner_db_entry, TRUE);
    gtk_widget_set_sensitive(w->scanner_workers_spin, TRUE);
    gtk_progress_bar_set_fraction(w->scanner_progress_bar, 1.0);
    drive_lists_update_status_everywhere();

    char results[3072], n[8][32];
    int len = snprintf(results, sizeof(results),
             "%s\n\nPath: %s\nDatabase: %s\nMode: %s\nChecksum: %s\nWorkers: %d\n\n"
             "Unchanged: %s\nChanged: %s\nCorrupt: %s\nNew: %s\nMissing: %s\nIgnored: %s\nErrors: %s\n\n"
             "Total: %s files",
             ctx->open_error[0] ? "Scan Failed" : "Scan Complete!",
             ctx->scan_path, ctx->db_name,
             ctx->update_mode ? "Update" : "Read-only",
             ctx->enable_checksum ? "Enabled" : "Disabled",
             ctx->num_workers,
             format_count(ctx->unchanged, n[0], sizeof(n[0])), format_count(ctx->changed, n[1], sizeof(n[1])),
             format_count(ctx->corrupt, n[7], sizeof(n[7])),
             format_count(ctx->new_files, n[2], sizeof(n[2])), format_count(ctx->missing, n[3], sizeof(n[3])),
             format_count(ctx->ignored, n[4], sizeof(n[4])), format_count(ctx->errors, n[5], sizeof(n[5])),
             format_count((long long)ctx->unchanged + ctx->changed + ctx->corrupt + ctx->new_files + ctx->missing + ctx->errors,
                          n[6], sizeof(n[6])));
    if (ctx->checksums_added > 0 && len >= 0 && (size_t)len < sizeof(results)) {
        len += snprintf(results + len, sizeof(results) - len,
                 "\n\nChecksums added: %s (files recorded without one by an earlier quick scan)",
                 format_count(ctx->checksums_added, n[7], sizeof(n[7])));
    }
    if (ctx->root_lost && len >= 0 && (size_t)len < sizeof(results)) {
        len += snprintf(results + len, sizeof(results) - len,
                 "\n\nError: the folder became unavailable during the scan (drive disconnected?). The scan is "
                 "incomplete and missing files were not checked for. Reconnect the drive and scan again.");
    }
    if (ctx->corrupt > 0 && len >= 0 && (size_t)len < sizeof(results)) {
        len += snprintf(results + len, sizeof(results) - len,
                 "\n\nWARNING: %s file%s changed (checksum or size) although the modification date is "
                 "unchanged (possible bit rot). %s",
                 format_count(ctx->corrupt, n[7], sizeof(n[7])), ctx->corrupt == 1 ? "" : "s",
                 ctx->update_mode ? "They are marked CORRUPT and their original checksums and sizes are kept."
                                  : "Run an update scan to mark them CORRUPT in the database.");
    }
    if (ctx->open_error[0] && len >= 0 && (size_t)len < sizeof(results)) {
        len += snprintf(results + len, sizeof(results) - len,
                 "\n\nError: could not read %s (%s). No files were scanned and the database was not changed.%s",
                 ctx->scan_path, ctx->open_error,
                 strncmp(ctx->scan_path, "/Volumes/", 9) == 0
                     ? "\nmacOS may have denied access: allow File Tracker Unified under System Settings > "
                       "Privacy & Security > Files and Folders > Removable Volumes, then scan again."
                     : "");
    }
    if (ctx->drive_error[0] && len >= 0 && (size_t)len < sizeof(results)) {
        snprintf(results + len, sizeof(results) - len,
                 "\n\nWarning: the scan results were saved, but the drive's entry in the Drives tab "
                 "was not updated (%s). Click \"Update Mounted Drives\" on the Drives tab to retry.",
                 ctx->drive_error);
    }

    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_results_text));
    gtk_text_buffer_set_text(buffer, results, -1);
    if (ctx->error_log.path[0] || ctx->error_log.open_error[0]) {
        GtkTextIter end;
        char *text = ctx->error_log.open_error[0]
            ? g_strdup_printf("\n\nWarning: the errors and corruption file was not saved (%s).", ctx->error_log.open_error)
            : g_strdup_printf("\n\nErrors and corruption are listed in:\n%s", ctx->error_log.path);
        gtk_text_buffer_get_end_iter(buffer, &end);
        gtk_text_buffer_insert(buffer, &end, text, -1);
        g_free(text);
    }
    if (ctx->activity && ctx->activity->len > 0) {
        // Keep the finishing steps and their times below the results
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(buffer, &end);
        gtk_text_buffer_insert(buffer, &end, "\n\nFinishing steps:\n", -1);
        gtk_text_buffer_insert(buffer, &end, ctx->activity->str, -1);
    }

    if (ctx->db) sqlite3_close(ctx->db);

    // Queuing this was the scan thread's last step. Progress updates it queued earlier have
    // already run, so the context can be freed
    g_thread_join(ctx->scan_thread);
    g_mutex_clear(&ctx->lock);
    free(ctx->log_buffer);
    if (ctx->log_strings) g_string_chunk_free(ctx->log_strings);
    if (ctx->activity) g_string_free(ctx->activity, TRUE);
    g_free(ctx);
    w->current_scanner_scan = NULL;
    app_window_set_title(w, NULL);

    // The window was closed during the scan and kept open until the scan stopped
    if (w->close_after_scan) {
        app_window_detach(w);
        gtk_window_destroy(GTK_WINDOW(w->window));
    }
    return G_SOURCE_REMOVE;
}

void scanner_refresh_volumes(AppWindow *w) {
    GtkListBox *list = GTK_LIST_BOX(w->scanner_volumes_list);
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(list))) != NULL) {
        gtk_list_box_remove(list, child);
    }

    DIR *dir = opendir("/Volumes");
    if (!dir) return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        if (is_excluded_volume(entry->d_name)) continue;

        char full_path[MAX_PATH];
        snprintf(full_path, sizeof(full_path), "/Volumes/%s", entry->d_name);

        struct stat sb;
        if (stat(full_path, &sb) == 0 && S_ISDIR(sb.st_mode)) {
            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            gtk_widget_set_margin_start(row, 8);
            gtk_widget_set_margin_end(row, 8);
            gtk_widget_set_margin_top(row, 6);
            gtk_widget_set_margin_bottom(row, 6);

            GtkWidget *name_label = gtk_label_new(entry->d_name);
            gtk_label_set_xalign(GTK_LABEL(name_label), 0.0);
            gtk_widget_add_css_class(name_label, "heading");
            gtk_box_append(GTK_BOX(row), name_label);

            struct statfs fs_stats;
            if (statfs(full_path, &fs_stats) == 0) {
                long long cap = (long long)fs_stats.f_blocks * fs_stats.f_bsize;
                long long avail = (long long)fs_stats.f_bavail * fs_stats.f_bsize;
                char info[128];
                snprintf(info, sizeof(info), "%.1f GB total, %.1f GB free",
                        cap / (1024.0 * 1024.0 * 1024.0), avail / (1024.0 * 1024.0 * 1024.0));
                GtkWidget *info_label = gtk_label_new(info);
                gtk_label_set_xalign(GTK_LABEL(info_label), 0.0);
                gtk_widget_add_css_class(info_label, "dim-label");
                gtk_box_append(GTK_BOX(row), info_label);
            }

            g_object_set_data_full(G_OBJECT(row), "volume_path", g_strdup(full_path), g_free);
            gtk_list_box_append(list, row);
        }
    }
    closedir(dir);
}

void on_scanner_volume_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    AppWindow *w = user_data;
    (void)box;
    if (!row) return;

    GtkWidget *row_widget = gtk_list_box_row_get_child(GTK_LIST_BOX_ROW(row));
    const char *volume_path = g_object_get_data(G_OBJECT(row_widget), "volume_path");

    if (volume_path) {
        gtk_editable_set_text(GTK_EDITABLE(w->scanner_path_entry), volume_path);
        char *vol_name = strrchr(volume_path, '/');
        if (vol_name) gtk_editable_set_text(GTK_EDITABLE(w->scanner_db_entry), vol_name + 1);
    }
}

void on_scanner_start_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    const char *path = gtk_editable_get_text(GTK_EDITABLE(w->scanner_path_entry));
    const char *db_name = gtk_editable_get_text(GTK_EDITABLE(w->scanner_db_entry));

    if (strlen(path) == 0) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Please select a directory to scan");
        gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
        g_object_unref(alert);
        return;
    }

    w->current_scanner_scan = g_new0(ScannerContext, 1);
    w->current_scanner_scan->win = w;
    strncpy(w->current_scanner_scan->scan_path, path, sizeof(w->current_scanner_scan->scan_path) - 1);

    if (strlen(db_name) > 0) {
        strncpy(w->current_scanner_scan->db_name, db_name, sizeof(w->current_scanner_scan->db_name) - 1);
    } else {
        char *base = strrchr(path, '/');
        strncpy(w->current_scanner_scan->db_name, base ? base + 1 : path, sizeof(w->current_scanner_scan->db_name) - 1);
    }

    snprintf(w->current_scanner_scan->db_path, sizeof(w->current_scanner_scan->db_path),
             "%s/%s.db", db_dir_path, w->current_scanner_scan->db_name);

    w->current_scanner_scan->enable_checksum = gtk_check_button_get_active(GTK_CHECK_BUTTON(w->scanner_checksum_check));
    w->current_scanner_scan->update_mode = gtk_check_button_get_active(GTK_CHECK_BUTTON(w->scanner_update_check));
    w->current_scanner_scan->num_workers = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w->scanner_workers_spin));
    g_mutex_init(&w->current_scanner_scan->lock);

    GtkTextBuffer *note_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_note_text));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(note_buffer, &start, &end);
    char *note = gtk_text_buffer_get_text(note_buffer, &start, &end, FALSE);
    strncpy(w->current_scanner_scan->note, note, sizeof(w->current_scanner_scan->note) - 1);
    g_free(note);

    gtk_widget_set_sensitive(w->scanner_start_button, FALSE);
    gtk_widget_set_sensitive(w->scanner_stop_button, TRUE);
    gtk_widget_set_sensitive(w->scanner_path_entry, FALSE);
    gtk_widget_set_sensitive(w->scanner_db_entry, FALSE);
    gtk_widget_set_sensitive(w->scanner_workers_spin, FALSE);
    gtk_progress_bar_set_fraction(w->scanner_progress_bar, 0.0);
    gtk_label_set_text(GTK_LABEL(w->scanner_status_label), "Initializing...");

    // Clear results from any previous run
    gtk_label_set_text(GTK_LABEL(w->scanner_current_file_label), "");
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->scanner_results_text)), "", -1);

    char activity[300];
    snprintf(activity, sizeof(activity), "Scanning %s", w->current_scanner_scan->db_name);
    app_window_set_title(w, activity);

    w->current_scanner_scan->scan_thread = g_thread_new("scanner", scanner_thread_func, w->current_scanner_scan);
}

void on_scanner_stop_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;
    if (w->current_scanner_scan) {
        w->current_scanner_scan->should_stop = 1;
        gtk_label_set_text(GTK_LABEL(w->scanner_status_label), "Stopping...");
    }
}

GtkWidget *create_scanner_tab(AppWindow *w) {
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);

    // Left: Volumes
    GtkWidget *left_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(left_box, 300, -1);
    gtk_widget_set_margin_start(left_box, 8);
    gtk_widget_set_margin_end(left_box, 8);
    gtk_widget_set_margin_top(left_box, 8);
    gtk_widget_set_margin_bottom(left_box, 8);

    GtkWidget *vol_header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *vol_label = gtk_label_new("Volumes");
    gtk_widget_add_css_class(vol_label, "heading");
    gtk_label_set_xalign(GTK_LABEL(vol_label), 0.0);
    gtk_widget_set_hexpand(vol_label, TRUE);
    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(scanner_refresh_volumes), w);
    gtk_box_append(GTK_BOX(vol_header), vol_label);
    gtk_box_append(GTK_BOX(vol_header), refresh_btn);
    gtk_box_append(GTK_BOX(left_box), vol_header);

    w->scanner_volumes_list = gtk_list_box_new();
    g_signal_connect(w->scanner_volumes_list, "row-activated", G_CALLBACK(on_scanner_volume_selected), w);
    GtkWidget *vol_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(vol_scroll), w->scanner_volumes_list);
    gtk_widget_set_vexpand(vol_scroll, TRUE);
    gtk_box_append(GTK_BOX(left_box), vol_scroll);

    gtk_paned_set_start_child(GTK_PANED(paned), left_box);

    // Right: Controls
    GtkWidget *right_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(right_box, 16);
    gtk_widget_set_margin_end(right_box, 16);
    gtk_widget_set_margin_top(right_box, 16);
    gtk_widget_set_margin_bottom(right_box, 16);

    // Path
    GtkWidget *path_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *path_label = gtk_label_new("Path:");
    gtk_widget_set_size_request(path_label, 80, -1);
    w->scanner_path_entry = gtk_entry_new();
    gtk_widget_set_hexpand(w->scanner_path_entry, TRUE);
    gtk_box_append(GTK_BOX(path_box), path_label);
    gtk_box_append(GTK_BOX(path_box), w->scanner_path_entry);
    gtk_box_append(GTK_BOX(right_box), path_box);

    // Database
    GtkWidget *db_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *db_label = gtk_label_new("Database:");
    gtk_widget_set_size_request(db_label, 80, -1);
    w->scanner_db_entry = gtk_entry_new();
    gtk_widget_set_hexpand(w->scanner_db_entry, TRUE);
    gtk_box_append(GTK_BOX(db_box), db_label);
    gtk_box_append(GTK_BOX(db_box), w->scanner_db_entry);
    gtk_box_append(GTK_BOX(right_box), db_box);

    // Options
    GtkWidget *opts_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    w->scanner_checksum_check = gtk_check_button_new_with_label("Verify Checksums");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->scanner_checksum_check), TRUE);  // on by default: only it catches bit rot
    w->scanner_update_check = gtk_check_button_new_with_label("Update Database");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->scanner_update_check), TRUE);
    gtk_box_append(GTK_BOX(opts_box), w->scanner_checksum_check);
    gtk_box_append(GTK_BOX(opts_box), w->scanner_update_check);
    GtkWidget *workers_label = gtk_label_new("Workers:");
    w->scanner_workers_spin = gtk_spin_button_new_with_range(1, MAX(2 * (int)g_get_num_processors(), 2), 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->scanner_workers_spin), 1);
    gtk_widget_set_tooltip_text(w->scanner_workers_spin,
        "Number of files processed in parallel. Keep at 1 for spinning hard drives; "
        "higher values speed up checksum scans on SSD/NVMe drives.");
    GtkWidget *workers_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(workers_box), workers_label);
    gtk_box_append(GTK_BOX(workers_box), w->scanner_workers_spin);
    gtk_box_append(GTK_BOX(opts_box), workers_box);
    gtk_box_append(GTK_BOX(right_box), opts_box);

    // Note
    GtkWidget *note_label = gtk_label_new("Note:");
    gtk_label_set_xalign(GTK_LABEL(note_label), 0.0);
    w->scanner_note_text = gtk_text_view_new();
    gtk_widget_set_size_request(w->scanner_note_text, -1, 50);
    GtkWidget *note_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(note_scroll), w->scanner_note_text);
    gtk_box_append(GTK_BOX(right_box), note_label);
    gtk_box_append(GTK_BOX(right_box), note_scroll);

    // Buttons
    GtkWidget *btn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btn_box, GTK_ALIGN_CENTER);
    w->scanner_start_button = gtk_button_new_with_label("Start Scan");
    gtk_widget_add_css_class(w->scanner_start_button, "suggested-action");
    gtk_widget_set_size_request(w->scanner_start_button, 120, -1);
    g_signal_connect(w->scanner_start_button, "clicked", G_CALLBACK(on_scanner_start_clicked), w);
    w->scanner_stop_button = gtk_button_new_with_label("Stop");
    gtk_widget_add_css_class(w->scanner_stop_button, "destructive-action");
    gtk_widget_set_size_request(w->scanner_stop_button, 120, -1);
    gtk_widget_set_sensitive(w->scanner_stop_button, FALSE);
    g_signal_connect(w->scanner_stop_button, "clicked", G_CALLBACK(on_scanner_stop_clicked), w);
    gtk_box_append(GTK_BOX(btn_box), w->scanner_start_button);
    gtk_box_append(GTK_BOX(btn_box), w->scanner_stop_button);
    gtk_box_append(GTK_BOX(right_box), btn_box);

    gtk_box_append(GTK_BOX(right_box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    // Progress
    w->scanner_progress_bar = GTK_PROGRESS_BAR(gtk_progress_bar_new());
    gtk_widget_set_size_request(GTK_WIDGET(w->scanner_progress_bar), -1, 24);
    gtk_box_append(GTK_BOX(right_box), GTK_WIDGET(w->scanner_progress_bar));

    // Status
    w->scanner_status_label = gtk_label_new("Ready");
    gtk_label_set_xalign(GTK_LABEL(w->scanner_status_label), 0.0);
    gtk_box_append(GTK_BOX(right_box), w->scanner_status_label);

    // Current file
    w->scanner_current_file_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(w->scanner_current_file_label), 0.0);
    gtk_widget_add_css_class(w->scanner_current_file_label, "dim-label");
    gtk_label_set_ellipsize(GTK_LABEL(w->scanner_current_file_label), PANGO_ELLIPSIZE_START);
    gtk_box_append(GTK_BOX(right_box), w->scanner_current_file_label);

    // Results
    GtkWidget *results_label = gtk_label_new("Results:");
    gtk_label_set_xalign(GTK_LABEL(results_label), 0.0);
    w->scanner_results_text = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->scanner_results_text), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->scanner_results_text), TRUE);
    GtkWidget *results_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(results_scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(results_scroll), w->scanner_results_text);
    gtk_box_append(GTK_BOX(right_box), results_label);
    gtk_box_append(GTK_BOX(right_box), results_scroll);

    gtk_paned_set_end_child(GTK_PANED(paned), right_box);
    gtk_paned_set_position(GTK_PANED(paned), 320);

    return paned;
}

// ============================================================================
// TAB: DUPE FINDER
// ============================================================================

enum {
    DUPE_MODE_SEARCH = 0,          // Search by a given file name or checksum
    DUPE_MODE_SAME_NAME,           // Every file whose name appears more than once
    DUPE_MODE_SAME_NAME_CHECKSUM   // Every file whose name and checksum both appear more than once
};


// Builds a GLOB pattern from a user file name: '*' stays a wildcard, while GLOB's other
// metacharacters (? and [) are bracketed so they match literally.
static void dupe_name_to_glob(const char *name, char *out, size_t out_size) {
    size_t n = 0;
    for (const char *c = name; *c && n + 4 < out_size; c++) {
        if (*c == '?' || *c == '[') {
            out[n++] = '[';
            out[n++] = *c;
            out[n++] = ']';
        } else {
            out[n++] = *c;
        }
    }
    out[n] = '\0';
}

// Drive name is the database name without ".db"
static void dupe_drive_name(const char *db_file, char *out, size_t out_size) {
    snprintf(out, out_size, "%s", db_file);
    size_t len = strlen(out);
    if (len > 3 && strcmp(out + len - 3, ".db") == 0) out[len - 3] = '\0';
}

// File checksums are not stamped individually; report the drive's latest scan run
// with checksum verification enabled. schema is "main" or an attached database name.
static void dupe_latest_checksum_date(sqlite3 *db, const char *schema, char *out, size_t out_size) {
    snprintf(out, out_size, "Never");
    char sql[256];
    snprintf(sql, sizeof(sql), "SELECT MAX(last_checksum_verify_date) FROM %s.meta "
                               "WHERE last_checksum_verify_date IS NOT NULL;", schema);
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *val = (const char *)sqlite3_column_text(stmt, 0);
            if (val && *val) snprintf(out, out_size, "%s", val);
        }
        sqlite3_finalize(stmt);
    }
}

// Adds every present file in one database that matches the name/checksum. Returns rows added.
static int dupe_search_database(const char *db_file, const char *db_path, const char *value,
                                int by_checksum, GtkListStore *store) {
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 1000);

    char drive_name[256];
    dupe_drive_name(db_file, drive_name, sizeof(drive_name));
    char scan_date[64];
    dupe_latest_checksum_date(db, "main", scan_date, sizeof(scan_date));

    sqlite3_stmt *stmt;
    const char *match = by_checksum ? "lower(checksum) = lower(?1)" : "file_name GLOB ?1";
    char sql[512];
    // Skip files no longer on disk; older databases may lack the status column
    snprintf(sql, sizeof(sql),
             "SELECT file_name, checksum, full_path FROM files WHERE %s "
             "AND (status IS NULL OR status != 'MISSING') ORDER BY full_path;", match);
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        snprintf(sql, sizeof(sql),
                 "SELECT file_name, checksum, full_path FROM files WHERE %s ORDER BY full_path;", match);
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
            sqlite3_close(db);
            return 0;
        }
    }
    char glob[MAX_PATH * 3];
    if (by_checksum) {
        snprintf(glob, sizeof(glob), "%s", value);
    } else {
        dupe_name_to_glob(value, glob, sizeof(glob));
    }
    sqlite3_bind_text(stmt, 1, glob, -1, SQLITE_STATIC);

    int count = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *checksum = (const char *)sqlite3_column_text(stmt, 1);
        GtkTreeIter iter;
        gtk_list_store_append(store, &iter);
        gtk_list_store_set(store, &iter,
                          0, sqlite3_column_text(stmt, 0),
                          1, drive_name,
                          2, checksum ? checksum : "",
                          3, sqlite3_column_text(stmt, 2),
                          4, (checksum && *checksum) ? scan_date : "Never",
                          -1);
        count++;
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return count;
}

// Copies the present files of one database into the in-memory all_files table,
// so duplicates can be grouped across drives. Returns 1 on success.
static int dupe_collect_database(sqlite3 *mem, const char *db_file, const char *db_path) {
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(mem, "ATTACH DATABASE ?1 AS src;", -1, &stmt, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(stmt, 1, db_path, -1, SQLITE_STATIC);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return 0;

    char drive_name[256];
    dupe_drive_name(db_file, drive_name, sizeof(drive_name));
    char scan_date[64];
    dupe_latest_checksum_date(mem, "src", scan_date, sizeof(scan_date));

    const char *insert =
        "INSERT INTO all_files (file_name, drive, checksum, full_path, scan_date) "
        "SELECT file_name, ?1, COALESCE(checksum, ''), full_path, "
        "CASE WHEN checksum IS NULL OR checksum = '' THEN 'Never' ELSE ?2 END FROM src.files";
    char sql[512];
    // Skip files no longer on disk; older databases may lack the status column
    snprintf(sql, sizeof(sql), "%s WHERE status IS NULL OR status != 'MISSING';", insert);
    int ok = 0;
    if (sqlite3_prepare_v2(mem, sql, -1, &stmt, NULL) != SQLITE_OK) {
        snprintf(sql, sizeof(sql), "%s;", insert);
        if (sqlite3_prepare_v2(mem, sql, -1, &stmt, NULL) != SQLITE_OK) stmt = NULL;
    }
    if (stmt) {
        sqlite3_bind_text(stmt, 1, drive_name, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 2, scan_date, -1, SQLITE_STATIC);
        ok = sqlite3_step(stmt) == SQLITE_DONE;
        sqlite3_finalize(stmt);
    }
    sqlite3_exec(mem, "DETACH DATABASE src;", NULL, NULL, NULL);
    return ok;
}

// Lists every file whose name (and, if with_checksum, checksum) is shared with at least one
// other file across the given databases. Sets *groups and *drives; returns rows added.
static int dupe_find_groups(char **db_files, int with_checksum, GtkListStore *store,
                            int *groups, int *drives) {
    *groups = 0;
    *drives = 0;
    sqlite3 *mem = NULL;
    if (sqlite3_open(":memory:", &mem) != SQLITE_OK) {
        if (mem) sqlite3_close(mem);
        return 0;
    }
    sqlite3_busy_timeout(mem, 1000);
    sqlite3_exec(mem, "CREATE TABLE all_files (file_name TEXT, drive TEXT, checksum TEXT, "
                      "full_path TEXT, scan_date TEXT);", NULL, NULL, NULL);

    sqlite3_exec(mem, "BEGIN TRANSACTION;", NULL, NULL, NULL);
    for (int i = 0; db_files[i]; i++) {
        char db_path[MAX_PATH];
        snprintf(db_path, sizeof(db_path), "%s/%s", db_dir_path, db_files[i]);
        dupe_collect_database(mem, db_files[i], db_path);
    }
    sqlite3_exec(mem, "COMMIT;", NULL, NULL, NULL);

    const char *sql;
    if (with_checksum) {
        // Files without a checksum can't be confirmed identical, so they are left out
        sqlite3_exec(mem, "CREATE INDEX idx_all_name_ck ON all_files(file_name, lower(checksum));",
                     NULL, NULL, NULL);
        sql = "SELECT a.file_name, a.drive, a.checksum, a.full_path, a.scan_date, "
              "a.file_name || '/' || lower(a.checksum) FROM all_files a "
              "JOIN (SELECT file_name, lower(checksum) AS ck FROM all_files WHERE checksum != '' "
              "      GROUP BY file_name, lower(checksum) HAVING COUNT(*) > 1) g "
              "ON a.file_name = g.file_name AND lower(a.checksum) = g.ck "
              "ORDER BY a.file_name, lower(a.checksum), a.drive, a.full_path;";
    } else {
        sqlite3_exec(mem, "CREATE INDEX idx_all_name ON all_files(file_name);", NULL, NULL, NULL);
        sql = "SELECT a.file_name, a.drive, a.checksum, a.full_path, a.scan_date, a.file_name "
              "FROM all_files a "
              "JOIN (SELECT file_name FROM all_files GROUP BY file_name HAVING COUNT(*) > 1) g "
              "ON a.file_name = g.file_name "
              "ORDER BY a.file_name, a.drive, a.full_path;";
    }

    sqlite3_stmt *stmt;
    int count = 0;
    if (sqlite3_prepare_v2(mem, sql, -1, &stmt, NULL) == SQLITE_OK) {
        GHashTable *seen_drives = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        char *last_key = NULL;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *drive = (const char *)sqlite3_column_text(stmt, 1);
            const char *key = (const char *)sqlite3_column_text(stmt, 5);
            if (!last_key || strcmp(last_key, key) != 0) {
                g_free(last_key);
                last_key = g_strdup(key);
                (*groups)++;
            }
            if (!g_hash_table_contains(seen_drives, drive)) {
                g_hash_table_add(seen_drives, g_strdup(drive));
            }
            GtkTreeIter iter;
            gtk_list_store_append(store, &iter);
            gtk_list_store_set(store, &iter,
                              0, sqlite3_column_text(stmt, 0),
                              1, drive,
                              2, sqlite3_column_text(stmt, 2),
                              3, sqlite3_column_text(stmt, 3),
                              4, sqlite3_column_text(stmt, 4),
                              -1);
            count++;
        }
        *drives = g_hash_table_size(seen_drives);
        g_free(last_key);
        g_hash_table_destroy(seen_drives);
        sqlite3_finalize(stmt);
    }
    sqlite3_close(mem);
    return count;
}

// Returns a NULL-terminated list of the database file names the "In:" combo selects.
// In the duplicate-group modes the checkboxes pick the databases instead of the combo.
static char **dupe_selected_databases(AppWindow *w, int mode) {
    GPtrArray *files = g_ptr_array_new();
    char *selected_db;
    if (mode == DUPE_MODE_SEARCH) {
        selected_db = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(w->dupe_db_combo));
    } else if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->dupe_db_all_check))) {
        selected_db = g_strdup("All Databases");
    } else {
        selected_db = NULL;
        for (GtkWidget *c = gtk_widget_get_first_child(w->dupe_db_check_box); c; c = gtk_widget_get_next_sibling(c)) {
            if (gtk_check_button_get_active(GTK_CHECK_BUTTON(c))) {
                g_ptr_array_add(files, g_strdup(gtk_check_button_get_label(GTK_CHECK_BUTTON(c))));
            }
        }
    }
    if (selected_db && strcmp(selected_db, "All Databases") == 0) {
        DIR *dir = opendir(db_dir_path);
        if (dir) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                size_t len = strlen(entry->d_name);
                if (len > 3 && strcmp(entry->d_name + len - 3, ".db") == 0 &&
                    strcmp(entry->d_name, "drives.db") != 0) {
                    g_ptr_array_add(files, g_strdup(entry->d_name));
                }
            }
            closedir(dir);
        }
    } else if (selected_db) {
        g_ptr_array_add(files, g_strdup(selected_db));
    }
    g_free(selected_db);
    g_ptr_array_add(files, NULL);
    return (char **)g_ptr_array_free(files, FALSE);
}

void on_dupe_search_clicked(GtkButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    (void)button;

    int mode = gtk_combo_box_get_active(GTK_COMBO_BOX(w->dupe_mode_combo));
    int by_checksum = gtk_combo_box_get_active(GTK_COMBO_BOX(w->dupe_search_by_combo)) == 1;
    char value[MAX_PATH];
    if (mode == DUPE_MODE_SEARCH) {
        snprintf(value, sizeof(value), "%s", gtk_editable_get_text(GTK_EDITABLE(w->dupe_search_entry)));
        if (by_checksum) g_strstrip(value);
        if (value[0] == '\0') {
            gtk_label_set_text(GTK_LABEL(w->dupe_status_label),
                               by_checksum ? "Enter a checksum to search" : "Enter a file name to search");
            return;
        }
    }

    // Detach the model while filling it; a large result set fills much faster unsorted and unbound
    GtkListStore *store = GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(w->dupe_results_tree)));
    g_object_ref(store);
    gtk_tree_view_set_model(GTK_TREE_VIEW(w->dupe_results_tree), NULL);
    gtk_list_store_clear(store);
    gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(store),
                                         GTK_TREE_SORTABLE_UNSORTED_SORT_COLUMN_ID, GTK_SORT_ASCENDING);

    char **db_files = dupe_selected_databases(w, mode);
    if (!db_files[0]) {
        g_strfreev(db_files);
        gtk_tree_view_set_model(GTK_TREE_VIEW(w->dupe_results_tree), GTK_TREE_MODEL(store));
        g_object_unref(store);
        gtk_label_set_text(GTK_LABEL(w->dupe_status_label), "Select at least one database");
        return;
    }
    int count = 0, drives = 0, groups = 0;
    char status[256];

    if (mode == DUPE_MODE_SEARCH) {
        for (int i = 0; db_files[i]; i++) {
            char db_path[MAX_PATH];
            snprintf(db_path, sizeof(db_path), "%s/%s", db_dir_path, db_files[i]);
            int n = dupe_search_database(db_files[i], db_path, value, by_checksum, store);
            if (n > 0) drives++;
            count += n;
        }
        if (count == 0) {
            snprintf(status, sizeof(status), "No matching files found");
        } else if (count == 1) {
            snprintf(status, sizeof(status), "Found 1 file - no duplicates");
        } else {
            snprintf(status, sizeof(status), "Found %d copies on %d drive%s", count, drives, drives == 1 ? "" : "s");
        }
    } else {
        int with_checksum = mode == DUPE_MODE_SAME_NAME_CHECKSUM;
        count = dupe_find_groups(db_files, with_checksum, store, &groups, &drives);
        if (count == 0) {
            snprintf(status, sizeof(status), "No duplicate files found");
        } else {
            snprintf(status, sizeof(status), "Found %d files in %d duplicate group%s on %d drive%s",
                     count, groups, groups == 1 ? "" : "s", drives, drives == 1 ? "" : "s");
        }
    }
    g_strfreev(db_files);

    gtk_tree_view_set_model(GTK_TREE_VIEW(w->dupe_results_tree), GTK_TREE_MODEL(store));
    g_object_unref(store);
    gtk_label_set_text(GTK_LABEL(w->dupe_status_label), status);
}

static void on_dupe_search_by_changed(GtkComboBox *combo, gpointer user_data) {
    AppWindow *w = user_data;
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->dupe_search_entry),
                                   gtk_combo_box_get_active(combo) == 1 ? "Enter SHA-256 checksum..." : "File name (* matches any characters)...");
}

// The search fields only apply to the search mode; the duplicate-group modes need no input
static void on_dupe_mode_changed(GtkComboBox *combo, gpointer user_data) {
    AppWindow *w = user_data;
    gboolean searching = gtk_combo_box_get_active(combo) == DUPE_MODE_SEARCH;
    gtk_widget_set_visible(w->dupe_search_by_label, searching);
    gtk_widget_set_visible(w->dupe_search_by_combo, searching);
    gtk_widget_set_visible(w->dupe_search_entry, searching);
    gtk_widget_set_visible(w->dupe_search_filler, !searching);
    gtk_widget_set_visible(w->dupe_db_combo, searching);
    gtk_widget_set_visible(w->dupe_db_multi_button, !searching);
}

// Shows the database selection on the button: "All Databases", one name, or a count
static void dupe_update_db_multi_label(AppWindow *w) {
    const char *label = "All Databases";
    char buf[300];
    if (!gtk_check_button_get_active(GTK_CHECK_BUTTON(w->dupe_db_all_check))) {
        int n = 0;
        const char *only = NULL;
        for (GtkWidget *c = gtk_widget_get_first_child(w->dupe_db_check_box); c; c = gtk_widget_get_next_sibling(c)) {
            if (gtk_check_button_get_active(GTK_CHECK_BUTTON(c))) {
                n++;
                only = gtk_check_button_get_label(GTK_CHECK_BUTTON(c));
            }
        }
        if (n == 0) {
            label = "Select Databases...";
        } else if (n == 1) {
            snprintf(buf, sizeof(buf), "%s", only);
            label = buf;
        } else {
            snprintf(buf, sizeof(buf), "%d Databases", n);
            label = buf;
        }
    }
    gtk_menu_button_set_label(GTK_MENU_BUTTON(w->dupe_db_multi_button), label);
}

// "All Databases" overrides the individual checkboxes, so they are disabled while it is on
static void on_dupe_db_all_toggled(GtkCheckButton *check, gpointer user_data) {
    AppWindow *w = user_data;
    gtk_widget_set_sensitive(w->dupe_db_check_box, !gtk_check_button_get_active(check));
    dupe_update_db_multi_label(w);
}

static void on_dupe_db_check_toggled(GtkCheckButton *check, gpointer user_data) {
    AppWindow *w = user_data;
    (void)check;
    dupe_update_db_multi_label(w);
}

// Rebuilds the database checkboxes from the given ".db" file names, keeping earlier selections
static void dupe_refresh_db_checks(AppWindow *w, GPtrArray *files) {
    GHashTable *checked = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GtkWidget *c;
    while ((c = gtk_widget_get_first_child(w->dupe_db_check_box)) != NULL) {
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(c))) {
            g_hash_table_add(checked, g_strdup(gtk_check_button_get_label(GTK_CHECK_BUTTON(c))));
        }
        gtk_box_remove(GTK_BOX(w->dupe_db_check_box), c);
    }
    for (guint i = 0; i < files->len; i++) {
        const char *file_name = g_ptr_array_index(files, i);
        GtkWidget *check = gtk_check_button_new_with_label(file_name);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), g_hash_table_contains(checked, file_name));
        g_signal_connect(check, "toggled", G_CALLBACK(on_dupe_db_check_toggled), w);
        gtk_box_append(GTK_BOX(w->dupe_db_check_box), check);
    }
    g_hash_table_destroy(checked);
    dupe_update_db_multi_label(w);
}

GtkWidget *create_dupefinder_tab(AppWindow *w) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);

    GtkWidget *search_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    w->dupe_mode_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->dupe_mode_combo), "Search By File Name / Checksum");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->dupe_mode_combo), "All Files With Matching Names");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->dupe_mode_combo), "All Files With Matching Name + Checksum");
    gtk_combo_box_set_active(GTK_COMBO_BOX(w->dupe_mode_combo), DUPE_MODE_SEARCH);
    g_signal_connect(w->dupe_mode_combo, "changed", G_CALLBACK(on_dupe_mode_changed), w);

    w->dupe_search_by_label = gtk_label_new("Search by:");

    w->dupe_search_by_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->dupe_search_by_combo), "File Name");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w->dupe_search_by_combo), "File Checksum");
    gtk_combo_box_set_active(GTK_COMBO_BOX(w->dupe_search_by_combo), 0);
    g_signal_connect(w->dupe_search_by_combo, "changed", G_CALLBACK(on_dupe_search_by_changed), w);

    w->dupe_search_entry = gtk_entry_new();
    gtk_widget_set_hexpand(w->dupe_search_entry, TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(w->dupe_search_entry), "File name (* matches any characters)...");
    g_signal_connect(w->dupe_search_entry, "activate", G_CALLBACK(on_dupe_search_clicked), w);

    w->dupe_search_filler = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(w->dupe_search_filler, TRUE);
    gtk_widget_set_visible(w->dupe_search_filler, FALSE);

    w->dupe_db_combo = gtk_combo_box_text_new();
    gtk_widget_set_size_request(w->dupe_db_combo, 200, -1);

    // Duplicate-group modes: pick one or more databases, or All, from a checkbox popover
    GtkWidget *popover_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(popover_box, 6);
    gtk_widget_set_margin_end(popover_box, 6);
    gtk_widget_set_margin_top(popover_box, 6);
    gtk_widget_set_margin_bottom(popover_box, 6);
    w->dupe_db_all_check = gtk_check_button_new_with_label("All Databases");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->dupe_db_all_check), TRUE);
    g_signal_connect(w->dupe_db_all_check, "toggled", G_CALLBACK(on_dupe_db_all_toggled), w);
    gtk_box_append(GTK_BOX(popover_box), w->dupe_db_all_check);
    gtk_box_append(GTK_BOX(popover_box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    w->dupe_db_check_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_sensitive(w->dupe_db_check_box, FALSE);
    GtkWidget *check_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(check_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(check_scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(check_scroll), 400);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(check_scroll), w->dupe_db_check_box);
    gtk_box_append(GTK_BOX(popover_box), check_scroll);
    GtkWidget *popover = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(popover), popover_box);

    w->dupe_db_multi_button = gtk_menu_button_new();
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(w->dupe_db_multi_button), popover);
    gtk_menu_button_set_label(GTK_MENU_BUTTON(w->dupe_db_multi_button), "All Databases");
    gtk_widget_set_size_request(w->dupe_db_multi_button, 200, -1);
    gtk_widget_set_visible(w->dupe_db_multi_button, FALSE);

    GtkWidget *search_btn = gtk_button_new_with_label("Find Duplicates");
    gtk_widget_add_css_class(search_btn, "suggested-action");
    g_signal_connect(search_btn, "clicked", G_CALLBACK(on_dupe_search_clicked), w);

    gtk_box_append(GTK_BOX(search_box), gtk_label_new("Mode:"));
    gtk_box_append(GTK_BOX(search_box), w->dupe_mode_combo);
    gtk_box_append(GTK_BOX(search_box), w->dupe_search_by_label);
    gtk_box_append(GTK_BOX(search_box), w->dupe_search_by_combo);
    gtk_box_append(GTK_BOX(search_box), w->dupe_search_entry);
    gtk_box_append(GTK_BOX(search_box), w->dupe_search_filler);
    gtk_box_append(GTK_BOX(search_box), gtk_label_new("In:"));
    gtk_box_append(GTK_BOX(search_box), w->dupe_db_combo);
    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    gtk_widget_set_tooltip_text(refresh_btn, "Reload the database list");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(dupe_refresh_databases), w);

    gtk_box_append(GTK_BOX(search_box), w->dupe_db_multi_button);
    gtk_box_append(GTK_BOX(search_box), search_btn);
    gtk_box_append(GTK_BOX(search_box), refresh_btn);
    gtk_box_append(GTK_BOX(box), search_box);

    GtkListStore *store = gtk_list_store_new(5, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                             G_TYPE_STRING, G_TYPE_STRING);
    w->dupe_results_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);

    const char *titles[] = {"File Name", "Drive", "Checksum", "Full Path", "Last Checksum Calculation"};
    for (int i = 0; i < 5; i++) {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(titles[i], renderer, "text", i, NULL);
        gtk_tree_view_column_set_resizable(column, TRUE);
        gtk_tree_view_column_set_sort_column_id(column, i);
        if (i == 3) gtk_tree_view_column_set_expand(column, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(w->dupe_results_tree), column);
    }

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), w->dupe_results_tree);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(box), scroll);

    w->dupe_status_label = gtk_label_new("Ready");
    gtk_label_set_xalign(GTK_LABEL(w->dupe_status_label), 0.0);
    gtk_widget_add_css_class(w->dupe_status_label, "dim-label");
    gtk_box_append(GTK_BOX(box), w->dupe_status_label);

    return box;
}

// ============================================================================
// TAB 7: ABOUT
// ============================================================================

GtkWidget *create_about_tab() {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_start(box, 32);
    gtk_widget_set_margin_end(box, 32);
    gtk_widget_set_margin_top(box, 32);
    gtk_widget_set_margin_bottom(box, 32);
    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);

    GtkWidget *title = gtk_label_new("File Tracker Unified");
    gtk_widget_add_css_class(title, "title-1");
    gtk_box_append(GTK_BOX(box), title);

    GtkWidget *version = gtk_label_new("Version " FT_VERSION);
    gtk_widget_add_css_class(version, "dim-label");
    gtk_box_append(GTK_BOX(box), version);

    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    GtkWidget *desc = gtk_label_new(
        "Unified application combining:\n\n"
        "• File Locator - Search files across databases\n"
        "• DupeFinder - Find duplicate files by name, checksum, or both\n"
        "• Drives Manager - Track and manage storage drives\n"
        "• Summary Viewer - View scan run statistics\n"
        "• Logs Viewer - View detailed run logs with filters\n"
        "• File Scanner - Full file scanning with progress tracking\n\n"
        "Complete File Tracker functionality\n"
        "in one convenient application.");
    gtk_label_set_justify(GTK_LABEL(desc), GTK_JUSTIFY_CENTER);
    gtk_box_append(GTK_BOX(box), desc);

    GtkWidget *license = gtk_label_new("Copyright © 2026 Dennis Metzger\nReleased under the MIT License");
    gtk_label_set_justify(GTK_LABEL(license), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(license, "dim-label");
    gtk_box_append(GTK_BOX(box), license);

    return box;
}

// ============================================================================
// TAB: TREEVIEW (Finder-like browser of one database's file index)
// ============================================================================

// Folders are loaded lazily: each folder row gets a placeholder child, replaced by the
// folder's contents the first time it is expanded. A folder's size, item count, date and
// status summarize every file below it.
enum {
    TV_COL_NAME,
    TV_COL_ICON,
    TV_COL_IS_DIR,
    TV_COL_SIZE,         // bytes; for folders the total of all files below
    TV_COL_MTIME,        // epoch seconds; for folders the newest file below
    TV_COL_COUNT,        // files below a folder (1 for a file)
    TV_COL_STATUS,       // file status, or a folder's summary such as "2 changed, 1 missing"
    TV_COL_STATUS_RANK,  // 0 = fine, 1 = new, 2 = changed, 3 = missing/error: for color and sorting
    TV_COL_PATH,         // full path (folders without a trailing '/')
    TV_COL_PLACEHOLDER,  // TRUE for the "Loading..." child of a folder not yet expanded
    TV_COL_ID,           // files.id, 0 for folders
    TV_N_COLS
};

static int treeview_open_db(AppWindow *w, sqlite3 **db) {
    char err[512];
    if (!w->treeview_db_path[0] || !file_list_open(w->treeview_db_path, db, err, sizeof(err))) return 0;
    return 1;
}

// Files the drive's most recent scan logged with a status matching cond (run_logs columns).
// Uses the run_logs(run_id, status) index; the IN list is built once per statement.
#define TV_LAST_RUN(cond) \
    "full_path IN (SELECT full_path FROM run_logs WHERE run_id = (SELECT MAX(id) FROM meta) AND " cond ")"
#define TV_RUN_NEW      TV_LAST_RUN("status = 'NEW'")
#define TV_RUN_CHANGED  TV_LAST_RUN("status >= 'CHANGED' AND status < 'CHANGEE'")  // "CHANGED: ..." (index-friendly LIKE)
#define TV_RUN_MISSING  TV_LAST_RUN("status = 'MISSING'")
#define TV_RUN_UNCHANGED TV_LAST_RUN("status = 'UNCHANGED'")

// Status column expression: the file's own mark (MISSING, CORRUPT), else its status in the most
// recent scan (NEW, CHANGED, or MISSING when that scan was read-only). Databases from before the
// status column, or without any runs, lack one or both sources.
static const char *treeview_status_expr(AppWindow *w) {
    if (w->treeview_run_id) return "status";  // the run's log carries each file's status (treeview_build_source)
    if (w->treeview_has_status && w->treeview_has_runs)
        return "CASE WHEN COALESCE(status, '') <> '' THEN status WHEN " TV_RUN_NEW " THEN 'NEW' WHEN " TV_RUN_CHANGED
               " THEN 'CHANGED' WHEN " TV_RUN_MISSING " THEN 'MISSING' ELSE '' END";
    if (w->treeview_has_runs)
        return "CASE WHEN " TV_RUN_NEW " THEN 'NEW' WHEN " TV_RUN_CHANGED " THEN 'CHANGED' WHEN " TV_RUN_MISSING
               " THEN 'MISSING' ELSE '' END";
    return w->treeview_has_status ? "COALESCE(status, '')" : "''";
}

enum { TV_FILTER_UNCHANGED, TV_FILTER_NEW, TV_FILTER_MODIFIED, TV_FILTER_DELETED, TV_FILTER_MISSING, TV_FILTER_CORRUPT, TV_N_FILTERS };
G_STATIC_ASSERT(TV_N_FILTERS == G_N_ELEMENTS(((AppWindow *)0)->treeview_filter_toggles));

// Builds w->treeview_filter, the extra condition on the files the tree shows: the files matching
// any of the Show only filters, or (none on) everything but MISSING files when Show Missing Files
// is off
static void treeview_build_filter(AppWindow *w) {
    const char *current[TV_N_FILTERS] = {
        w->treeview_has_runs ? TV_RUN_UNCHANGED : "0",
        w->treeview_has_runs ? TV_RUN_NEW : "0",
        w->treeview_has_runs ? TV_RUN_CHANGED : "0",
        w->treeview_has_runs ? TV_RUN_MISSING : "0",          // Deleted: went missing in the latest scan
        w->treeview_has_status ? "status = 'MISSING'" : "0",  // Missing: every file marked MISSING
        w->treeview_has_status ? "status = 'CORRUPT'" : "0",
    };
    // A scan run's view: the statuses that run logged (Deleted and Missing are both its MISSING files)
    static const char *run[TV_N_FILTERS] = {
        "status = ''", "status = 'NEW'", "status = 'CHANGED'", "status = 'MISSING'", "status = 'MISSING'",
        "status = 'CORRUPT'",
    };
    const char **conds = w->treeview_run_id ? run : current;
    GString *sql = g_string_new(NULL);
    for (int i = 0; i < TV_N_FILTERS; i++) {
        if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w->treeview_filter_toggles[i]))) continue;
        g_string_append(sql, sql->len ? " OR " : "AND (");
        g_string_append(sql, conds[i]);
    }
    w->treeview_filtering = sql->len > 0;
    if (w->treeview_filtering) g_string_append(sql, ")");
    else if ((w->treeview_has_status || w->treeview_run_id) &&
             !gtk_check_button_get_active(GTK_CHECK_BUTTON(w->treeview_missing_check)))
        g_string_append(sql, "AND status IS NOT 'MISSING'");
    snprintf(w->treeview_filter, sizeof(w->treeview_filter), "%s", sql->str);
    g_string_free(sql, TRUE);
}

void treeview_load(AppWindow *w);

// The Show only buttons (All, New, ...) are mutually exclusive; selecting one reloads the tree
// Idle callback: if no Show only button is selected (the selected one was switched off), select
// All, which reloads the tree. data is a reference on the window, so its AppWindow stays valid.
static gboolean treeview_filter_ensure_selected(gpointer data) {
    AppWindow *w = g_object_get_data(G_OBJECT(data), "app-window");
    if (!w || !g_list_find(app_windows, w)) return G_SOURCE_REMOVE;
    gboolean any = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w->treeview_filter_all));
    for (int i = 0; i < TV_N_FILTERS; i++)
        any |= gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w->treeview_filter_toggles[i]));
    if (!any) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->treeview_filter_all), TRUE);
    return G_SOURCE_REMOVE;
}

static void on_treeview_filter_toggled(GtkToggleButton *button, gpointer user_data) {
    AppWindow *w = user_data;
    if (w->treeview_filter_updating) return;
    if (!gtk_toggle_button_get_active(button)) {
        // The buttons form one group: selecting one first deselects the other, which toggles
        // too. Once that switch is over, make sure one button is still selected.
        g_idle_add_full(G_PRIORITY_HIGH_IDLE, treeview_filter_ensure_selected,
                        g_object_ref(w->window), g_object_unref);
        return;
    }
    treeview_load(w);
}

// Selects All without reloading the tree. Returns TRUE if another filter was selected.
static gboolean treeview_reset_filter(AppWindow *w) {
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w->treeview_filter_all))) return FALSE;
    w->treeview_filter_updating = TRUE;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->treeview_filter_all), TRUE);
    w->treeview_filter_updating = FALSE;
    return TRUE;
}

static const char *treeview_filter_sql(AppWindow *w) {
    return w->treeview_filter;
}

// What the tree's queries read, in place of a table name (see treeview_build_source)
static const char *treeview_source(AppWindow *w) {
    return w->treeview_source[0] ? w->treeview_source : "files";
}

// Builds w->treeview_source: the files table, or for a scan run that run's log with the files
// table's columns (id, full_path, size, last_modified, created, owner, keywords, checksum, status).
// Status is the run's: NEW, CHANGED, CORRUPT, MISSING, ERROR, or '' for UNCHANGED; IGNORED entries
// are left out. Older logs lack size/mtime/checksum, and MISSING/ERROR entries are logged without
// them: those come from the files table (the file's last recorded values).
static void treeview_build_source(AppWindow *w, sqlite3 *db) {
    if (!w->treeview_run_id) {
        snprintf(w->treeview_source, sizeof(w->treeview_source), "files");
        return;
    }
    int has_mtime = table_has_column(db, "run_logs", "size") && table_has_column(db, "run_logs", "mtime");
    int has_checksum = table_has_column(db, "run_logs", "checksum");
    const char *logged = has_mtime ? "l.mtime > 0" : "0";
    snprintf(w->treeview_source, sizeof(w->treeview_source),
             "(SELECT l.id AS id, l.full_path AS full_path, "
             "CASE WHEN %s THEN l.size ELSE f.size END AS size, "
             "CASE WHEN %s THEN l.mtime ELSE f.last_modified END AS last_modified, "
             "f.created AS created, f.owner AS owner, f.keywords AS keywords, "
             "COALESCE(%s, f.checksum) AS checksum, "
             "CASE WHEN l.status >= 'CHANGED' AND l.status < 'CHANGEE' THEN 'CHANGED' "  // "CHANGED: ..."
             "     WHEN l.status = 'UNCHANGED' THEN '' ELSE l.status END AS status "
             "FROM run_logs l LEFT JOIN files f ON f.full_path = l.full_path "
             "WHERE l.run_id = %lld AND l.status <> 'IGNORED')",
             logged, logged, has_checksum ? "NULLIF(l.checksum, '')" : "NULL", (long long)w->treeview_run_id);
}

// The New/Modified/Deleted lookups need run_logs indexed by run; older databases lack the
// index, so add it once (needs write access; without it the lookups are just slower)
static void treeview_ensure_run_index(const char *db_path) {
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK) {
        sqlite3_busy_timeout(db, 2000);
        sqlite3_exec(db, "CREATE INDEX IF NOT EXISTS idx_run_logs_run_status ON run_logs(run_id, status)", NULL, NULL, NULL);
        // A scan run's tree reads one folder of the run's log at a time
        sqlite3_exec(db, "CREATE INDEX IF NOT EXISTS idx_run_logs_run_path ON run_logs(run_id, full_path)", NULL, NULL, NULL);
    }
    if (db) sqlite3_close(db);
}

static int treeview_status_rank(const char *status) {
    if (!status || !status[0] || strcmp(status, "UNCHANGED") == 0 || strcmp(status, "IGNORED") == 0) return 0;
    if (strcmp(status, "NEW") == 0) return 1;
    if (strcmp(status, "CHANGED") == 0) return 2;
    return 3;  // CORRUPT, MISSING, ERROR
}

// Folder Status text (e.g. "1 corrupt, 2 missing") and its color rank
static int treeview_folder_status(const long long counts[5], char *status, size_t size) {
    static const char *labels[] = {"corrupt", "changed", "new", "missing", "error"};  // order of counts
    size_t len = 0;
    status[0] = '\0';
    for (int i = 0; i < 5; i++) {
        if (counts[i] <= 0) continue;
        char num[32];
        len += snprintf(status + len, size - len, "%s%s %s", len ? ", " : "",
                        format_count(counts[i], num, sizeof(num)), labels[i]);
        if (len >= size) break;
    }
    return (counts[0] || counts[3] || counts[4]) ? 3 : counts[1] ? 2 : counts[2] ? 1 : 0;
}

// Adds the files and folders directly inside dir (a full path without trailing '/', "" for the
// filesystem root) below parent (NULL for the top level). Returns the number of rows added.
static int treeview_add_children(AppWindow *w, sqlite3 *db, GtkTreeStore *store, GtkTreeIter *parent, const char *dir) {
    char *lo = g_strdup_printf("%s/", dir);
    char *hi = g_strdup_printf("%s0", dir);  // '0' follows '/', so [lo, hi) is everything below dir
    char *sql = g_strdup_printf(
        "SELECT CASE WHEN p > 0 THEN substr(rest, 1, p - 1) ELSE rest END AS name, p > 0 AS is_dir, "
        "  SUM(COALESCE(size, 0)), COUNT(*), MAX(last_modified), "
        "  SUM(st = 'NEW'), SUM(st = 'CHANGED'), SUM(st = 'MISSING'), SUM(st = 'ERROR'), MAX(id), MAX(st), "
        "  SUM(st = 'CORRUPT') "
        "FROM (SELECT id, size, last_modified, st, rest, instr(rest, '/') AS p "
        "      FROM (SELECT id, size, last_modified, %s AS st, substr(full_path, ?1) AS rest "
        "            FROM %s WHERE full_path >= ?2 AND full_path < ?3 %s)) "
        "WHERE name <> '' "
        "GROUP BY name, is_dir ORDER BY name COLLATE NOCASE",
        treeview_status_expr(w), treeview_source(w), treeview_filter_sql(w));

    int added = 0;
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, g_utf8_strlen(lo, -1) + 1);  // substr() counts characters
        sqlite3_bind_text(stmt, 2, lo, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 3, hi, -1, SQLITE_STATIC);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *name = (const char *)sqlite3_column_text(stmt, 0);
            gboolean is_dir = sqlite3_column_int(stmt, 1);
            long long n_new = sqlite3_column_int64(stmt, 5), n_changed = sqlite3_column_int64(stmt, 6);
            long long n_missing = sqlite3_column_int64(stmt, 7), n_error = sqlite3_column_int64(stmt, 8);
            char *path = g_strdup_printf("%s%s", lo, name ? name : "");

            char status[160] = "";
            int rank;
            if (is_dir) {
                const long long counts[5] = {sqlite3_column_int64(stmt, 11), n_changed, n_new, n_missing, n_error};
                rank = treeview_folder_status(counts, status, sizeof(status));
            } else {
                const char *st = (const char *)sqlite3_column_text(stmt, 10);
                snprintf(status, sizeof(status), "%s", st ? st : "");
                rank = treeview_status_rank(st);
            }

            GtkTreeIter iter;
            gtk_tree_store_insert_with_values(store, &iter, parent, -1,
                                              TV_COL_NAME, name,
                                              TV_COL_ICON, is_dir ? "folder" : "text-x-generic",
                                              TV_COL_IS_DIR, is_dir,
                                              TV_COL_SIZE, (gint64)sqlite3_column_int64(stmt, 2),
                                              TV_COL_MTIME, (gint64)sqlite3_column_int64(stmt, 4),
                                              TV_COL_COUNT, (gint64)sqlite3_column_int64(stmt, 3),
                                              TV_COL_STATUS, status,
                                              TV_COL_STATUS_RANK, rank,
                                              TV_COL_PATH, path,
                                              TV_COL_PLACEHOLDER, FALSE,
                                              TV_COL_ID, (gint64)(is_dir ? 0 : sqlite3_column_int64(stmt, 9)),
                                              -1);
            if (is_dir) {
                GtkTreeIter child;
                gtk_tree_store_insert_with_values(store, &child, &iter, -1,
                                                  TV_COL_NAME, "Loading…", TV_COL_PLACEHOLDER, TRUE, -1);
            }
            g_free(path);
            added++;
        }
        sqlite3_finalize(stmt);
    }
    g_free(sql);
    g_free(lo);
    g_free(hi);
    return added;
}

// Fills the store with the folders and files directly inside the scanned root
static int treeview_populate(AppWindow *w, sqlite3 *db, GtkTreeStore *store, GtkTreeIter *parent, const char *dir) {
    // Insert unsorted, then let the view sort once
    GtkTreeSortable *sortable = GTK_TREE_SORTABLE(store);
    int sort_id;
    GtkSortType order;
    gboolean sorted = gtk_tree_sortable_get_sort_column_id(sortable, &sort_id, &order);
    if (sorted) gtk_tree_sortable_set_sort_column_id(sortable, GTK_TREE_SORTABLE_UNSORTED_SORT_COLUMN_ID, order);
    int added = treeview_add_children(w, db, store, parent, dir);
    if (sorted) gtk_tree_sortable_set_sort_column_id(sortable, sort_id, order);
    return added;
}

// Loads the contents of the folder at iter if it still has its placeholder
static void treeview_load_folder(AppWindow *w, sqlite3 *db, GtkTreeModel *model, GtkTreeIter *iter) {
    GtkTreeIter child;
    if (!gtk_tree_model_iter_children(model, &child, iter)) return;
    gboolean placeholder = FALSE;
    gtk_tree_model_get(model, &child, TV_COL_PLACEHOLDER, &placeholder, -1);
    if (!placeholder) return;  // already loaded

    char *dir = NULL;
    gtk_tree_model_get(model, iter, TV_COL_PATH, &dir, -1);
    if (dir) treeview_populate(w, db, GTK_TREE_STORE(model), iter, dir);
    g_free(dir);
    // The placeholder is the first child (rows are inserted unsorted after it, then sorted;
    // find it again rather than trusting its position)
    if (gtk_tree_model_iter_children(model, &child, iter)) {
        do {
            gtk_tree_model_get(model, &child, TV_COL_PLACEHOLDER, &placeholder, -1);
            if (placeholder) {
                gtk_tree_store_remove(GTK_TREE_STORE(model), &child);
                break;
            }
        } while (gtk_tree_model_iter_next(model, &child));
    }
}

static gboolean on_treeview_test_expand_row(GtkTreeView *view, GtkTreeIter *iter, GtkTreePath *path, gpointer user_data) {
    (void)path;
    AppWindow *w = user_data;
    sqlite3 *db;
    if (treeview_open_db(w, &db)) {
        treeview_load_folder(w, db, gtk_tree_view_get_model(view), iter);
        sqlite3_close(db);
    }
    return FALSE;  // allow expanding
}

// Loads every folder below parent (NULL: the whole tree)
static void treeview_load_all_folders(AppWindow *w, sqlite3 *db, GtkTreeModel *model, GtkTreeIter *parent) {
    GtkTreeIter it;
    if (!gtk_tree_model_iter_children(model, &it, parent)) return;
    do {
        gboolean is_dir = FALSE;
        gtk_tree_model_get(model, &it, TV_COL_IS_DIR, &is_dir, -1);
        if (!is_dir) continue;
        treeview_load_folder(w, db, model, &it);
        treeview_load_all_folders(w, db, model, &it);
    } while (gtk_tree_model_iter_next(model, &it));
}

// A filtered tree opens all its folders so the matching files are in view, unless there are
// too many of them to open at once
#define TREEVIEW_FILTER_EXPAND_LIMIT 5000  // matching files

static void treeview_open_filtered_tree(AppWindow *w, sqlite3 *db) {
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(w->treeview_tree));
    // Sort once at the end rather than after every folder (treeview_populate skips sorting
    // while the store is unsorted)
    GtkTreeSortable *sortable = GTK_TREE_SORTABLE(model);
    int sort_id;
    GtkSortType order;
    gboolean sorted = gtk_tree_sortable_get_sort_column_id(sortable, &sort_id, &order);
    if (sorted) gtk_tree_sortable_set_sort_column_id(sortable, GTK_TREE_SORTABLE_UNSORTED_SORT_COLUMN_ID, order);
    treeview_load_all_folders(w, db, model, NULL);
    if (sorted) gtk_tree_sortable_set_sort_column_id(sortable, sort_id, order);
    gtk_tree_view_expand_all(GTK_TREE_VIEW(w->treeview_tree));
}

// Longest common directory of all paths in the database: the common prefix of the smallest and
// largest path, cut back to a '/'. Returns "" when the files share only "/".
static char *treeview_find_root(AppWindow *w, sqlite3 *db, long long *n_files, long long *total_size) {
    char *sql = g_strdup_printf("SELECT MIN(full_path), MAX(full_path), COUNT(*), SUM(COALESCE(size, 0)) FROM %s WHERE 1 %s",
                                treeview_source(w), treeview_filter_sql(w));
    char *root = NULL;
    *n_files = 0;
    *total_size = 0;
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            const char *a = (const char *)sqlite3_column_text(stmt, 0);
            const char *b = (const char *)sqlite3_column_text(stmt, 1);
            size_t n = 0;
            while (a[n] && a[n] == b[n]) n++;
            // A lone file, or paths sharing a whole name: the root is the folder holding it
            if (a[n] == '\0' && b[n] == '\0') n = strlen(a);
            while (n > 0 && a[n - 1] != '/') n--;
            if (n > 0) n--;  // drop the '/' itself
            root = g_strndup(a, n);
            *n_files = sqlite3_column_int64(stmt, 2);
            *total_size = sqlite3_column_int64(stmt, 3);
        }
        sqlite3_finalize(stmt);
    }
    g_free(sql);
    return root;
}

static void treeview_set_details(AppWindow *w, const char *text) {
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->treeview_details_text)), text, -1);
}

static void treeview_format_time(gint64 t, char *buf, size_t size) {
    time_t tt = (time_t)t;
    struct tm *tm_info = t > 0 ? localtime(&tt) : NULL;
    if (!tm_info || !strftime(buf, size, "%Y-%m-%d %H:%M:%S", tm_info)) snprintf(buf, size, "--");
}

// Shows where the drive is kept: the Location of the drive with the database's name in drives.db
static void treeview_show_location(AppWindow *w, const char *db_file) {
    char *text = NULL;
    if (db_file && db_file[0]) {
        size_t len = strlen(db_file);
        char *drive_name = g_strndup(db_file, len > 3 && strcmp(db_file + len - 3, ".db") == 0 ? len - 3 : len);
        char err[512];
        sqlite3 *db;
        if (open_drives_db(&db, err, sizeof(err))) {
            sqlite3_stmt *stmt;
            if (sqlite3_prepare_v2(db, "SELECT storage_container FROM drives WHERE drive_name = ?", -1, &stmt, NULL) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, drive_name, -1, SQLITE_STATIC);
                if (sqlite3_step(stmt) == SQLITE_ROW) {
                    const char *loc = (const char *)sqlite3_column_text(stmt, 0);
                    text = g_strdup_printf("Location: %s", loc && loc[0] ? loc : "not set (Drives tab)");
                } else {
                    text = g_strdup("Location: drive not tracked on the Drives tab");
                }
                sqlite3_finalize(stmt);
            }
            sqlite3_close(db);
        }
        g_free(drive_name);
    }
    gtk_label_set_text(GTK_LABEL(w->treeview_location_label), text ? text : "");
    g_free(text);
}

// Shows how many files on the drive are marked CORRUPT (regardless of the filters)
static void treeview_update_corrupt_count(AppWindow *w, sqlite3 *db) {
    long long n = 0;
    sqlite3_stmt *stmt;
    // A scan run: the files that run found corrupt
    if (db && w->treeview_run_id &&
        sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM run_logs WHERE run_id = ? AND status = 'CORRUPT'", -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, w->treeview_run_id);
        if (sqlite3_step(stmt) == SQLITE_ROW) n = sqlite3_column_int64(stmt, 0);
        sqlite3_finalize(stmt);
    } else if (db && !w->treeview_run_id && w->treeview_has_status &&
        sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM files WHERE status = 'CORRUPT'", -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) n = sqlite3_column_int64(stmt, 0);
        sqlite3_finalize(stmt);
    }
    char num[32];
    const char *suffix = w->treeview_run_id ? " in this run" : "";
    char *text = !db ? g_strdup("")
               : n == 0 ? g_strdup_printf("No corrupt files%s", suffix)
               : g_strdup_printf("%s corrupt file%s%s", format_count(n, num, sizeof(num)), n == 1 ? "" : "s", suffix);
    gtk_label_set_text(GTK_LABEL(w->treeview_corrupt_label), text);
    g_free(text);
    if (n > 0) {
        gtk_widget_add_css_class(w->treeview_corrupt_label, "ft-corrupt-count");
        gtk_widget_remove_css_class(w->treeview_corrupt_label, "dim-label");
    } else {
        gtk_widget_remove_css_class(w->treeview_corrupt_label, "ft-corrupt-count");
        gtk_widget_add_css_class(w->treeview_corrupt_label, "dim-label");
    }
}

void treeview_load(AppWindow *w) {
    GtkTreeStore *store = GTK_TREE_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(w->treeview_tree)));
    gtk_tree_store_clear(store);
    treeview_set_details(w, "");
    gtk_widget_set_sensitive(w->treeview_reveal_button, FALSE);
    gtk_widget_set_sensitive(w->treeview_accept_button, FALSE);
    w->treeview_db_path[0] = '\0';
    treeview_update_corrupt_count(w, NULL);
    w->treeview_filtering = FALSE;
    w->treeview_filter[0] = '\0';
    w->treeview_source[0] = '\0';

    const char *db_name = w->treeview_db_file;
    treeview_show_location(w, db_name);
    if (!db_name[0]) {
        gtk_label_set_text(GTK_LABEL(w->treeview_root_label), "No drive selected");
        return;
    }
    snprintf(w->treeview_db_path, sizeof(w->treeview_db_path), "%s/%s", db_dir_path, db_name);
    gtk_widget_set_cursor_from_name(w->window, "wait");
    treeview_ensure_run_index(w->treeview_db_path);
    gtk_widget_set_cursor(w->window, NULL);

    sqlite3 *db;
    if (!treeview_open_db(w, &db)) {
        gtk_label_set_text(GTK_LABEL(w->treeview_root_label), "Could not open the database");
        w->treeview_db_path[0] = '\0';
        return;
    }
    if (!table_has_column(db, "files", "full_path")) {
        gtk_label_set_text(GTK_LABEL(w->treeview_root_label), "This database has no file index yet");
        sqlite3_close(db);
        return;
    }
    w->treeview_has_status = table_has_column(db, "files", "status");
    w->treeview_has_runs = table_has_column(db, "run_logs", "full_path") && table_has_column(db, "meta", "id");
    if (!w->treeview_has_runs) w->treeview_run_id = 0;
    treeview_build_source(w, db);
    treeview_build_filter(w);
    gboolean filtering = w->treeview_filtering;
    gtk_widget_set_sensitive(w->treeview_missing_check, !filtering);  // the filters decide which files show
    treeview_update_corrupt_count(w, db);

    long long n_files, total_size;
    char *root = treeview_find_root(w, db, &n_files, &total_size);
    if (!root) {
        gtk_label_set_text(GTK_LABEL(w->treeview_root_label),
                           filtering ? "No files match the selected filters"
                           : w->treeview_run_id ? "No files in this scan run" : "No files in this database");
        sqlite3_close(db);
        return;
    }
    // Start at the root of the drive, like Finder: /Volumes/<name> for an external
    // volume, "/" for the startup disk, whatever folder the scans covered
    if (g_str_has_prefix(root, "/Volumes/")) {
        char *end = strchr(root + strlen("/Volumes/"), '/');
        if (end) *end = '\0';
    } else {
        root[0] = '\0';
    }
    snprintf(w->treeview_root, sizeof(w->treeview_root), "%s", root);
    g_free(root);

    gtk_widget_set_cursor_from_name(w->window, "wait");
    treeview_populate(w, db, store, NULL, w->treeview_root);
    if (filtering && n_files <= TREEVIEW_FILTER_EXPAND_LIMIT) treeview_open_filtered_tree(w, db);
    gtk_widget_set_cursor(w->window, NULL);
    sqlite3_close(db);

    char count[32], size[32];
    format_size(total_size, size, sizeof(size));
    char run[64] = "";
    if (w->treeview_run_id) snprintf(run, sizeof(run), " — as of scan run %lld", (long long)w->treeview_run_id);
    char *text = g_strdup_printf("%s — %s %sfile%s, %s%s", w->treeview_root[0] ? w->treeview_root : "/",
                                 format_count(n_files, count, sizeof(count)), filtering ? "matching " : "",
                                 n_files == 1 ? "" : "s", size, run);
    gtk_label_set_text(GTK_LABEL(w->treeview_root_label), text);
    g_free(text);
}

// Refills the Run list with "Current files" and the drive's scan runs (newest first), selecting
// run_id when the drive has it (otherwise Current files). Sets w->treeview_run_id; doesn't reload.
static void treeview_fill_runs(AppWindow *w, sqlite3_int64 run_id) {
    GtkComboBoxText *combo = GTK_COMBO_BOX_TEXT(w->treeview_run_combo);
    w->treeview_run_updating = TRUE;
    gtk_combo_box_text_remove_all(combo);
    gtk_combo_box_text_append(combo, "0", "Current files");
    w->treeview_run_id = 0;

    char path[MAX_PATH], err[512];
    sqlite3 *db;
    snprintf(path, sizeof(path), "%s/%s", db_dir_path, w->treeview_db_file);
    if (w->treeview_db_file[0] && file_list_open(path, &db, err, sizeof(err))) {
        sqlite3_stmt *stmt;
        if (table_has_column(db, "meta", "id") && table_has_column(db, "run_logs", "full_path") &&
            sqlite3_prepare_v2(db, "SELECT id, COALESCE(last_checksum_verify_date, last_date_verify), update_mode, note "
                                   "FROM meta ORDER BY id DESC", -1, &stmt, NULL) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                sqlite3_int64 id = sqlite3_column_int64(stmt, 0);
                const char *date = (const char *)sqlite3_column_text(stmt, 1);
                const char *mode = (const char *)sqlite3_column_text(stmt, 2);
                const char *note = (const char *)sqlite3_column_text(stmt, 3);
                char id_str[32];
                snprintf(id_str, sizeof(id_str), "%lld", (long long)id);
                char *label = g_strdup_printf("Run %lld — %s%s%s%.40s", (long long)id, date ? date : "unknown date",
                                              mode && strcmp(mode, "OFF") == 0 ? " [RO]" : "",
                                              note && note[0] ? " — " : "", note ? note : "");
                gtk_combo_box_text_append(combo, id_str, label);
                g_free(label);
                if (id == run_id) w->treeview_run_id = id;
            }
            sqlite3_finalize(stmt);
        }
        sqlite3_close(db);
    }
    char active[32];
    snprintf(active, sizeof(active), "%lld", (long long)w->treeview_run_id);
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo), active);
    w->treeview_run_updating = FALSE;
}

static void on_treeview_run_changed(GtkComboBox *combo, gpointer user_data) {
    AppWindow *w = user_data;
    if (w->treeview_run_updating) return;
    const char *id = gtk_combo_box_get_active_id(combo);
    w->treeview_run_id = id ? g_ascii_strtoll(id, NULL, 10) : 0;
    treeview_load(w);
}

// Shows the drive database db_file ("Name.db"), unfiltered, at run_id (0: its current files)
static void treeview_open_drive(AppWindow *w, const char *db_file, sqlite3_int64 run_id) {
    snprintf(w->treeview_db_file, sizeof(w->treeview_db_file), "%s", db_file);
    treeview_reset_filter(w);  // a drive opens unfiltered
    treeview_fill_runs(w, run_id);
    treeview_load(w);
}

static void on_treeview_drive_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box;
    AppWindow *w = user_data;
    if (!row) return;  // the list is being refilled
    const char *file = g_object_get_data(G_OBJECT(row), "db-file");
    if (!file || strcmp(file, w->treeview_db_file) == 0) return;
    treeview_open_drive(w, file, 0);  // a drive opens at its current files
}

// Refills the drive list, keeping the selected drive (and its run) when it still exists
// (otherwise the first drive), and reloads the tree
void treeview_refresh_databases(AppWindow *w) {
    GtkListBox *list = GTK_LIST_BOX(w->treeview_drive_list);
    char *previous = g_strdup(w->treeview_db_file);
    GtkListBoxRow *select = drive_list_fill(list, previous);
    const char *file = select ? g_object_get_data(G_OBJECT(select), "db-file") : NULL;
    sqlite3_int64 run_id = file && strcmp(file, previous) == 0 ? w->treeview_run_id : 0;
    g_free(previous);

    if (!file) {
        w->treeview_db_file[0] = '\0';
        treeview_fill_runs(w, 0);
        treeview_load(w);
        return;
    }
    // Mark the drive as shown first, so selecting its row doesn't open it a second time
    snprintf(w->treeview_db_file, sizeof(w->treeview_db_file), "%s", file);
    gtk_list_box_select_row(list, select);
    treeview_open_drive(w, file, run_id);
}

// Opens the TreeView on a drive's scan run (from the Logs tab)
void treeview_show_run(AppWindow *w, const char *db_file, sqlite3_int64 run_id) {
    GtkListBox *list = GTK_LIST_BOX(w->treeview_drive_list);
    for (int i = 0;; i++) {
        GtkListBoxRow *row = gtk_list_box_get_row_at_index(list, i);
        if (!row) break;
        const char *file = g_object_get_data(G_OBJECT(row), "db-file");
        if (file && strcmp(file, db_file) == 0) {
            snprintf(w->treeview_db_file, sizeof(w->treeview_db_file), "%s", db_file);
            gtk_list_box_select_row(list, row);
            break;
        }
    }
    treeview_open_drive(w, db_file, run_id);
    app_window_show_page(w, "treeview");
}

static void on_treeview_selection_changed(GtkTreeSelection *selection, gpointer user_data) {
    AppWindow *w = user_data;
    GtkTreeModel *model;
    GtkTreeIter iter;
    gtk_widget_set_sensitive(w->treeview_accept_button, FALSE);
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) {
        treeview_set_details(w, "");
        gtk_widget_set_sensitive(w->treeview_reveal_button, FALSE);
        return;
    }

    char *name = NULL, *path = NULL, *status = NULL;
    gboolean is_dir = FALSE, placeholder = FALSE;
    gint64 size = 0, mtime = 0, count = 0, id = 0;
    gtk_tree_model_get(model, &iter, TV_COL_NAME, &name, TV_COL_PATH, &path, TV_COL_STATUS, &status,
                       TV_COL_IS_DIR, &is_dir, TV_COL_PLACEHOLDER, &placeholder, TV_COL_SIZE, &size,
                       TV_COL_MTIME, &mtime, TV_COL_COUNT, &count, TV_COL_ID, &id, -1);
    if (placeholder || !path) {
        treeview_set_details(w, "");
        gtk_widget_set_sensitive(w->treeview_reveal_button, FALSE);
        g_free(name); g_free(path); g_free(status);
        return;
    }

    GString *text = g_string_new(NULL);
    gboolean corrupt = FALSE;
    char size_str[32], bytes[32], date[64], num[32];
    format_size(size, size_str, sizeof(size_str));
    format_count(size, bytes, sizeof(bytes));

    if (is_dir) {
        treeview_format_time(mtime, date, sizeof(date));
        g_string_append_printf(text, "Folder:        %s\nPath:          %s\n\n", name, path);
        g_string_append_printf(text, "Files:         %s\n", format_count(count, num, sizeof(num)));
        g_string_append_printf(text, "Total Size:    %s (%s bytes)\n", size_str, bytes);
        g_string_append_printf(text, "Newest File:   %s\n", date);
        g_string_append_printf(text, "%s     %s\n", w->treeview_run_id ? "This Run:" : "Last Run:",
                               status && status[0] ? status : "all unchanged");
    } else {
        g_string_append_printf(text, "File:          %s\nPath:          %s\n\n", name, path);
        if (w->treeview_run_id)
            g_string_append_printf(text, "As of:         scan run %lld (size, date, checksum and status it logged)\n",
                                   (long long)w->treeview_run_id);
        sqlite3 *db;
        if (treeview_open_db(w, &db)) {
            char *sql = g_strdup_printf("SELECT size, created, last_modified, owner, checksum, keywords, %s "
                                        "FROM %s WHERE id = ?", treeview_status_expr(w), treeview_source(w));
            sqlite3_stmt *stmt;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int64(stmt, 1, id);
                if (sqlite3_step(stmt) == SQLITE_ROW) {
                    const char *owner = (const char *)sqlite3_column_text(stmt, 3);
                    const char *checksum = (const char *)sqlite3_column_text(stmt, 4);
                    const char *keywords = (const char *)sqlite3_column_text(stmt, 5);
                    const char *st = (const char *)sqlite3_column_text(stmt, 6);
                    char created[64];
                    treeview_format_time(sqlite3_column_int64(stmt, 1), created, sizeof(created));
                    treeview_format_time(sqlite3_column_int64(stmt, 2), date, sizeof(date));
                    g_string_append_printf(text, "Size:          %s (%s bytes)\n", size_str, bytes);
                    g_string_append_printf(text, "Created:       %s\n", created);
                    g_string_append_printf(text, "Modified:      %s\n", date);
                    g_string_append_printf(text, "Owner:         %s\n", owner && owner[0] ? owner : "--");
                    g_string_append_printf(text, "Status:        %s\n", st && st[0] ? st : "--");
                    g_string_append_printf(text, "SHA-256:       %s\n", checksum && checksum[0] ? checksum : "--");
                    if (keywords && keywords[0]) g_string_append_printf(text, "Keywords:      %s\n", keywords);
                    corrupt = st && strcmp(st, "CORRUPT") == 0;
                    if (corrupt) {
                        g_string_append(text,
                            "\nCORRUPT: a scan found a different size or contents that no "
                            "longer match this SHA-256 (the original), although the "
                            "file's date did not change - possible bit rot. Restore the file "
                            "from a backup; the next checksum scan clears the mark when "
                            "the contents match again. If the current contents are "
                            "good, use Accept Current Contents.\n");
                    }
                }
                sqlite3_finalize(stmt);
            }
            g_free(sql);
            sqlite3_close(db);
        }
    }

    gboolean on_disk = g_file_test(path, G_FILE_TEST_EXISTS);
    g_string_append_printf(text, "\nOn disk:       %s\n", on_disk ? "yes" : "no (drive not mounted, or the item is gone)");
    treeview_set_details(w, text->str);
    gtk_widget_set_sensitive(w->treeview_reveal_button, on_disk);
    gtk_widget_set_sensitive(w->treeview_accept_button, corrupt && on_disk && !w->treeview_run_id);  // current files only

    g_string_free(text, TRUE);
    g_free(name); g_free(path); g_free(status);
}

// ---- Accept Current Contents: store the file's present checksum and clear its CORRUPT mark ----

typedef struct {
    AppWindow *w;          // kept alive by the window reference below
    GtkWidget *window;
    char *db_path;
    char *path;
    gint64 id;
    char error[512];
} TreeviewAccept;

static void treeview_accept_free(TreeviewAccept *req) {
    g_object_unref(req->window);
    g_free(req->db_path);
    g_free(req->path);
    g_free(req);
}

// Worker thread: hash the file (it can be large) and update its row
static void treeview_accept_thread(GTask *task, gpointer source, gpointer task_data, GCancellable *cancellable) {
    (void)source; (void)cancellable;
    TreeviewAccept *req = task_data;
    struct stat sb;
    char checksum[HASH_SIZE] = "";
    if (stat(req->path, &sb) != 0 || !compute_sha256(req->path, checksum)) {
        snprintf(req->error, sizeof(req->error), "Could not read %s: %s", req->path, g_strerror(errno));
        g_task_return_boolean(task, FALSE);
        return;
    }
    sqlite3 *db;
    if (sqlite3_open_v2(req->db_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        snprintf(req->error, sizeof(req->error), "Could not open %s: %s", req->db_path, db ? sqlite3_errmsg(db) : "out of memory");
        if (db) sqlite3_close(db);
        g_task_return_boolean(task, FALSE);
        return;
    }
    sqlite3_busy_timeout(db, 30000);  // a scan may be writing
    sqlite3_stmt *up;
    int ok = sqlite3_prepare_v2(db, "UPDATE files SET checksum = ?, size = ?, last_modified = ?, status = NULL "
                                    "WHERE id = ? AND status = 'CORRUPT'", -1, &up, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(up, 1, checksum, -1, SQLITE_STATIC);
        sqlite3_bind_int64(up, 2, sb.st_size);
        sqlite3_bind_int64(up, 3, sb.st_mtime);
        sqlite3_bind_int64(up, 4, req->id);
        ok = sqlite3_step(up) == SQLITE_DONE;
        sqlite3_finalize(up);
    }
    if (!ok) snprintf(req->error, sizeof(req->error), "Could not update the database: %s", sqlite3_errmsg(db));
    sqlite3_close(db);
    g_task_return_boolean(task, ok);
}

// Recomputes the totals and Status of every folder above iter
static void treeview_refresh_ancestors(AppWindow *w, GtkTreeIter *iter) {
    GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(w->treeview_tree));
    sqlite3 *db;
    if (!treeview_open_db(w, &db)) return;
    char *sql = g_strdup_printf(
        "SELECT SUM(COALESCE(size, 0)), COUNT(*), MAX(last_modified), SUM(st = 'CORRUPT'), SUM(st = 'CHANGED'), "
        "  SUM(st = 'NEW'), SUM(st = 'MISSING'), SUM(st = 'ERROR') "
        "FROM (SELECT size, last_modified, %s AS st FROM %s WHERE full_path >= ?1 AND full_path < ?2 %s)",
        treeview_status_expr(w), treeview_source(w), treeview_filter_sql(w));
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        GtkTreeIter child = *iter, parent;
        while (gtk_tree_model_iter_parent(model, &parent, &child)) {
            char *dir = NULL;
            gtk_tree_model_get(model, &parent, TV_COL_PATH, &dir, -1);
            char *lo = g_strdup_printf("%s/", dir), *hi = g_strdup_printf("%s0", dir);
            sqlite3_bind_text(stmt, 1, lo, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 2, hi, -1, SQLITE_STATIC);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                long long counts[5];
                for (int i = 0; i < 5; i++) counts[i] = sqlite3_column_int64(stmt, 3 + i);
                char status[160];
                int rank = treeview_folder_status(counts, status, sizeof(status));
                gtk_tree_store_set(GTK_TREE_STORE(model), &parent,
                                   TV_COL_SIZE, (gint64)sqlite3_column_int64(stmt, 0),
                                   TV_COL_COUNT, (gint64)sqlite3_column_int64(stmt, 1),
                                   TV_COL_MTIME, (gint64)sqlite3_column_int64(stmt, 2),
                                   TV_COL_STATUS, status, TV_COL_STATUS_RANK, rank, -1);
            }
            sqlite3_reset(stmt);
            g_free(lo); g_free(hi); g_free(dir);
            child = parent;
        }
        sqlite3_finalize(stmt);
    }
    g_free(sql);
    sqlite3_close(db);
}

// Finds the row of the file with this id among the loaded rows
static gboolean treeview_find_file(GtkTreeModel *model, GtkTreeIter *parent, gint64 id, GtkTreeIter *found) {
    GtkTreeIter it;
    if (!gtk_tree_model_iter_children(model, &it, parent)) return FALSE;
    do {
        gint64 row_id = 0;
        gboolean is_dir = FALSE;
        gtk_tree_model_get(model, &it, TV_COL_ID, &row_id, TV_COL_IS_DIR, &is_dir, -1);
        if (!is_dir && row_id == id) { *found = it; return TRUE; }
        if (is_dir && treeview_find_file(model, &it, id, found)) return TRUE;
    } while (gtk_tree_model_iter_next(model, &it));
    return FALSE;
}

static void on_treeview_accept_done(GObject *source, GAsyncResult *result, gpointer user_data) {
    (void)source; (void)user_data;
    TreeviewAccept *req = g_task_get_task_data(G_TASK(result));
    AppWindow *w = req->w;
    gboolean ok = g_task_propagate_boolean(G_TASK(result), NULL);

    // The window may have been closed while hashing; only touch it while it is open
    if (g_list_find(app_windows, w)) {
        gtk_widget_set_cursor(w->window, NULL);
        if (!ok) {
            GtkAlertDialog *alert = gtk_alert_dialog_new("Could not accept the current contents");
            gtk_alert_dialog_set_detail(alert, req->error);
            gtk_alert_dialog_show(alert, GTK_WINDOW(w->window));
            g_object_unref(alert);
        } else if (strcmp(req->db_path, w->treeview_db_path) == 0 && w->treeview_filtering) {
            treeview_load(w);  // the file is no longer CORRUPT, so it may leave the filtered tree
        } else if (strcmp(req->db_path, w->treeview_db_path) == 0) {
            sqlite3 *db;
            if (treeview_open_db(w, &db)) {
                treeview_update_corrupt_count(w, db);
                sqlite3_close(db);
            }
            GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(w->treeview_tree));
            GtkTreeIter iter;
            if (treeview_find_file(model, NULL, req->id, &iter)) {
                struct stat sb;
                if (stat(req->path, &sb) == 0) {
                    gtk_tree_store_set(GTK_TREE_STORE(model), &iter, TV_COL_SIZE, (gint64)sb.st_size,
                                       TV_COL_MTIME, (gint64)sb.st_mtime, -1);
                }
                gtk_tree_store_set(GTK_TREE_STORE(model), &iter, TV_COL_STATUS, "", TV_COL_STATUS_RANK, 0, -1);
                treeview_refresh_ancestors(w, &iter);
            }
            on_treeview_selection_changed(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->treeview_tree)), w);
        }
    }
    treeview_accept_free(req);
}

static void on_treeview_accept_confirmed(GObject *source, GAsyncResult *result, gpointer user_data) {
    TreeviewAccept *req = user_data;
    int button = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);
    if (button != 1 || !g_list_find(app_windows, req->w)) {
        treeview_accept_free(req);
        return;
    }
    gtk_widget_set_cursor_from_name(req->w->window, "wait");
    gtk_widget_set_sensitive(req->w->treeview_accept_button, FALSE);
    GTask *task = g_task_new(NULL, NULL, on_treeview_accept_done, NULL);
    g_task_set_task_data(task, req, NULL);
    g_task_run_in_thread(task, treeview_accept_thread);
    g_object_unref(task);  // the running task keeps itself alive until on_treeview_accept_done
}

static void on_treeview_accept_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    AppWindow *w = user_data;
    GtkTreeModel *model;
    GtkTreeIter iter;
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->treeview_tree));
    if (!gtk_tree_selection_get_selected(selection, &model, &iter) || !w->treeview_db_path[0]) return;

    TreeviewAccept *req = g_new0(TreeviewAccept, 1);
    req->w = w;
    req->window = g_object_ref(w->window);  // keeps w valid until the request is freed
    req->db_path = g_strdup(w->treeview_db_path);
    gtk_tree_model_get(model, &iter, TV_COL_PATH, &req->path, TV_COL_ID, &req->id, -1);

    char *name = g_path_get_basename(req->path);
    char *message = g_strdup_printf("Accept the current contents of “%s”?", name);
    GtkAlertDialog *dialog = gtk_alert_dialog_new("%s", message);
    gtk_alert_dialog_set_detail(dialog,
        "The original checksum is replaced by the checksum of the file as it is now, and the CORRUPT mark "
        "is cleared. Do this only if you know the current contents are good; to undo bit rot, restore the "
        "file from a backup instead.");
    const char *buttons[] = {"Cancel", "Accept", NULL};
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(w->window), NULL, on_treeview_accept_confirmed, req);
    g_object_unref(dialog);
    g_free(message);
    g_free(name);
}

static void treeview_reveal_path(const char *path) {
#ifdef __APPLE__
    char *argv[] = {"/usr/bin/open", "-R", (char *)path, NULL};
    g_spawn_async(NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
#else
    char *dir = g_path_get_dirname(path);
    char *uri = g_filename_to_uri(dir, NULL, NULL);
    if (uri) g_app_info_launch_default_for_uri(uri, NULL, NULL);
    g_free(uri);
    g_free(dir);
#endif
}

static void on_treeview_reveal_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    AppWindow *w = user_data;
    GtkTreeModel *model;
    GtkTreeIter iter;
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->treeview_tree));
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) return;
    char *path = NULL;
    gtk_tree_model_get(model, &iter, TV_COL_PATH, &path, -1);
    if (path && g_file_test(path, G_FILE_TEST_EXISTS)) treeview_reveal_path(path);
    g_free(path);
}

// ---- Right-click (or Control-click) menu on a row: copy its name or full path to the clipboard ----
static void treeview_copy_text(AppWindow *w, const char *text) {
    if (text && text[0]) gdk_clipboard_set_text(gtk_widget_get_clipboard(w->window), text);
}

static void on_treeview_copy_name(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action; (void)param;
    AppWindow *w = user_data;
    treeview_copy_text(w, w->treeview_menu_name);
}

static void on_treeview_copy_path(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action; (void)param;
    AppWindow *w = user_data;
    treeview_copy_text(w, w->treeview_menu_path);
}

static void on_treeview_copy_checksum(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action; (void)param;
    AppWindow *w = user_data;
    treeview_copy_text(w, w->treeview_menu_checksum);
}

// The file's checksum as the tree shows it: the current files (a CORRUPT file's original checksum)
// or the selected run's log. id is files.id; 0 (a folder) has none.
static void treeview_lookup_checksum(AppWindow *w, gint64 id) {
    w->treeview_menu_checksum[0] = '\0';
    sqlite3 *db;
    if (id <= 0 || !treeview_open_db(w, &db)) return;
    char *sql = g_strdup_printf("SELECT checksum FROM %s WHERE id = ?", treeview_source(w));
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, id);
        if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0)) {
            g_strlcpy(w->treeview_menu_checksum, (const char *)sqlite3_column_text(stmt, 0), sizeof(w->treeview_menu_checksum));
        }
        sqlite3_finalize(stmt);
    }
    g_free(sql);
    sqlite3_close(db);
}

static void on_treeview_right_click(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)n_press;
    AppWindow *w = user_data;
    // macOS: Control-click is a right-click
    guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
    GdkModifierType mods = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(gesture));
    if (button != GDK_BUTTON_SECONDARY && !(button == GDK_BUTTON_PRIMARY && (mods & GDK_CONTROL_MASK))) return;

    GtkTreeView *view = GTK_TREE_VIEW(w->treeview_tree);
    int bx, by;
    gtk_tree_view_convert_widget_to_bin_window_coords(view, (int)x, (int)y, &bx, &by);
    GtkTreePath *tree_path = NULL;
    if (!gtk_tree_view_get_path_at_pos(view, bx, by, &tree_path, NULL, NULL, NULL)) return;

    GtkTreeModel *model = gtk_tree_view_get_model(view);
    GtkTreeIter iter;
    char *name = NULL, *path = NULL;
    gboolean placeholder = FALSE;
    gint64 id = 0;
    if (gtk_tree_model_get_iter(model, &iter, tree_path)) {
        gtk_tree_model_get(model, &iter, TV_COL_NAME, &name, TV_COL_PATH, &path, TV_COL_PLACEHOLDER, &placeholder,
                           TV_COL_ID, &id, -1);
    }
    if (!placeholder && path && path[0]) {
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(view), tree_path);  // the menu acts on this row
        g_strlcpy(w->treeview_menu_name, name ? name : "", sizeof(w->treeview_menu_name));
        g_strlcpy(w->treeview_menu_path, path, sizeof(w->treeview_menu_path));
        treeview_lookup_checksum(w, id);
        menu_action_set_enabled(w->treeview_menu_actions, "copy-checksum", w->treeview_menu_checksum[0] != '\0');
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
        // The menu's parent is the box around the tree, so point at the click in its coordinates
        graphene_point_t in_tree = GRAPHENE_POINT_INIT((float)x, (float)y), in_box;
        if (!gtk_widget_compute_point(w->treeview_tree, gtk_widget_get_parent(w->treeview_context_menu),
                                      &in_tree, &in_box)) in_box = in_tree;
        GdkRectangle at = { (int)in_box.x, (int)in_box.y, 1, 1 };
        gtk_popover_set_pointing_to(GTK_POPOVER(w->treeview_context_menu), &at);
        gtk_popover_popup(GTK_POPOVER(w->treeview_context_menu));
    }
    g_free(name);
    g_free(path);
    gtk_tree_path_free(tree_path);
}

// parent: a plain container around the tree (GtkTreeView itself can't hold extra children: GTK
// warns about its CSS nodes). The container unparents the menu when it is disposed.
static void treeview_add_context_menu(AppWindow *w, GtkWidget *parent) {
    static const GActionEntry entries[] = {
        { .name = "copy-name", .activate = on_treeview_copy_name },
        { .name = "copy-path", .activate = on_treeview_copy_path },
        { .name = "copy-checksum", .activate = on_treeview_copy_checksum },
    };
    GSimpleActionGroup *group = g_simple_action_group_new();
    g_action_map_add_action_entries(G_ACTION_MAP(group), entries, G_N_ELEMENTS(entries), w);
    // On the menu's parent: the menu finds its actions by walking up from itself, not via the tree
    gtk_widget_insert_action_group(parent, "tv", G_ACTION_GROUP(group));
    g_object_unref(group);
    w->treeview_menu_actions = group;

    GMenu *menu = g_menu_new();
    g_menu_append(menu, "Copy Name", "tv.copy-name");
    g_menu_append(menu, "Copy Path", "tv.copy-path");
    g_menu_append(menu, "Copy Checksum", "tv.copy-checksum");
    w->treeview_context_menu = gtk_popover_menu_new_from_model(G_MENU_MODEL(menu));
    g_object_unref(menu);
    gtk_popover_set_has_arrow(GTK_POPOVER(w->treeview_context_menu), FALSE);
    gtk_widget_set_halign(w->treeview_context_menu, GTK_ALIGN_START);
    gtk_widget_set_parent(w->treeview_context_menu, parent);

    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);  // any button: right, or Control + left
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
    g_signal_connect(click, "pressed", G_CALLBACK(on_treeview_right_click), w);
    gtk_widget_add_controller(w->treeview_tree, GTK_EVENT_CONTROLLER(click));
}

// Double-click: open or close a folder, reveal a file in Finder
static void on_treeview_row_activated(GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column, gpointer user_data) {
    (void)column;
    AppWindow *w = user_data;
    GtkTreeModel *model = gtk_tree_view_get_model(view);
    GtkTreeIter iter;
    if (!gtk_tree_model_get_iter(model, &iter, path)) return;
    gboolean is_dir = FALSE;
    gtk_tree_model_get(model, &iter, TV_COL_IS_DIR, &is_dir, -1);
    if (is_dir) {
        if (gtk_tree_view_row_expanded(view, path)) gtk_tree_view_collapse_row(view, path);
        else gtk_tree_view_expand_row(view, path, FALSE);
    } else {
        on_treeview_reveal_clicked(NULL, w);
    }
}

static void on_treeview_collapse_all_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    AppWindow *w = user_data;
    gtk_tree_view_collapse_all(GTK_TREE_VIEW(w->treeview_tree));
}

// CORRUPT files are highlighted across the whole row (tinted background, warning icon, bold red
// name); folders holding one show their name in red so the way to it is easy to follow
typedef enum { TV_HL_NONE, TV_HL_FOLDER, TV_HL_FILE } TreeviewHighlight;

static TreeviewHighlight treeview_row_highlight(GtkTreeModel *model, GtkTreeIter *iter) {
    char *status = NULL;
    gboolean is_dir = FALSE, placeholder = FALSE;
    gtk_tree_model_get(model, iter, TV_COL_STATUS, &status, TV_COL_IS_DIR, &is_dir, TV_COL_PLACEHOLDER, &placeholder, -1);
    TreeviewHighlight hl = TV_HL_NONE;
    if (!placeholder && status) {
        if (!is_dir && strcmp(status, "CORRUPT") == 0) hl = TV_HL_FILE;
        else if (is_dir && strstr(status, " corrupt")) hl = TV_HL_FOLDER;
    }
    g_free(status);
    return hl;
}

static void treeview_set_row_background(GtkCellRenderer *renderer, TreeviewHighlight hl) {
    static const GdkRGBA corrupt_bg = {1.0f, 0.231f, 0.188f, 0.22f};  // #ff3b30, translucent for light and dark
    g_object_set(renderer, "cell-background-rgba", &corrupt_bg, "cell-background-set", hl == TV_HL_FILE, NULL);
}

static void treeview_name_cell(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                               GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    char *name = NULL;
    char *status = NULL;
    gboolean is_dir = FALSE, placeholder = FALSE;
    gtk_tree_model_get(model, iter, TV_COL_NAME, &name, TV_COL_STATUS, &status, TV_COL_IS_DIR, &is_dir,
                       TV_COL_PLACEHOLDER, &placeholder, -1);
    TreeviewHighlight hl = treeview_row_highlight(model, iter);
    // Files: red when corrupt or in error, yellow when changed or missing, green when new.
    // Folders: red when they hold a corrupt file.
    const char *color = placeholder ? NULL : is_dir ? (hl == TV_HL_FOLDER ? FT_RED : NULL) : ft_status_color(status);
    g_object_set(renderer, "text", name ? name : "",
                 "weight", hl == TV_HL_FILE ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL,
                 "foreground", color, "foreground-set", color != NULL, NULL);
    treeview_set_row_background(renderer, hl);
    g_free(name);
    g_free(status);
}

static void treeview_icon_cell(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                               GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    char *icon = NULL;
    gtk_tree_model_get(model, iter, TV_COL_ICON, &icon, -1);
    TreeviewHighlight hl = treeview_row_highlight(model, iter);
    g_object_set(renderer, "icon-name", hl == TV_HL_FILE ? "dialog-warning-symbolic" : icon, NULL);
    treeview_set_row_background(renderer, hl);
    g_free(icon);
}

static void treeview_size_cell(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                               GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    gboolean placeholder;
    gint64 size;
    gtk_tree_model_get(model, iter, TV_COL_PLACEHOLDER, &placeholder, TV_COL_SIZE, &size, -1);
    char buf[32] = "";
    if (!placeholder) format_size(size, buf, sizeof(buf));
    g_object_set(renderer, "text", buf, NULL);
    treeview_set_row_background(renderer, treeview_row_highlight(model, iter));
}

static void treeview_items_cell(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                                GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    gboolean placeholder, is_dir;
    gint64 count;
    gtk_tree_model_get(model, iter, TV_COL_PLACEHOLDER, &placeholder, TV_COL_IS_DIR, &is_dir, TV_COL_COUNT, &count, -1);
    char buf[32] = "";
    if (!placeholder) {
        if (is_dir) format_count(count, buf, sizeof(buf));
        else snprintf(buf, sizeof(buf), "--");
    }
    g_object_set(renderer, "text", buf, NULL);
    treeview_set_row_background(renderer, treeview_row_highlight(model, iter));
}

static void treeview_date_cell(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                               GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    gboolean placeholder;
    gint64 mtime;
    gtk_tree_model_get(model, iter, TV_COL_PLACEHOLDER, &placeholder, TV_COL_MTIME, &mtime, -1);
    char buf[64] = "";
    if (!placeholder) treeview_format_time(mtime, buf, sizeof(buf));
    g_object_set(renderer, "text", buf, NULL);
    treeview_set_row_background(renderer, treeview_row_highlight(model, iter));
}

// Problems stand out: corrupt/error red, changed/missing yellow, new green (ft_status_color). A folder's
// summary ("1 corrupt, 2 missing") takes the color of its worst part.
static void treeview_status_cell(GtkTreeViewColumn *column, GtkCellRenderer *renderer, GtkTreeModel *model,
                                 GtkTreeIter *iter, gpointer data) {
    (void)column; (void)data;
    char *status = NULL;
    gboolean is_dir = FALSE;
    gtk_tree_model_get(model, iter, TV_COL_STATUS, &status, TV_COL_IS_DIR, &is_dir, -1);
    const char *color = NULL;
    if (status && is_dir) {
        color = strstr(status, " corrupt") || strstr(status, " error") ? FT_RED
              : strstr(status, " changed") || strstr(status, " missing") ? ft_yellow()
              : strstr(status, " new") ? ft_green() : NULL;
    } else if (status) {
        color = ft_status_color(status);
    }
    TreeviewHighlight hl = treeview_row_highlight(model, iter);
    g_object_set(renderer, "text", status ? status : "", "foreground", color,
                 "foreground-set", color != NULL, "weight", hl == TV_HL_FILE ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL, NULL);
    treeview_set_row_background(renderer, hl);
    g_free(status);
}

static gint treeview_sort_name(GtkTreeModel *model, GtkTreeIter *a, GtkTreeIter *b, gpointer data) {
    (void)data;
    char *na = NULL, *nb = NULL;
    gtk_tree_model_get(model, a, TV_COL_NAME, &na, -1);
    gtk_tree_model_get(model, b, TV_COL_NAME, &nb, -1);
    char *ka = g_utf8_collate_key_for_filename(na ? na : "", -1);
    char *kb = g_utf8_collate_key_for_filename(nb ? nb : "", -1);
    gint result = strcmp(ka, kb);
    g_free(ka); g_free(kb); g_free(na); g_free(nb);
    return result;
}

static gint treeview_sort_int64(GtkTreeModel *model, GtkTreeIter *a, GtkTreeIter *b, gpointer data) {
    int col = GPOINTER_TO_INT(data);
    gint64 va = 0, vb = 0;
    gtk_tree_model_get(model, a, col, &va, -1);
    gtk_tree_model_get(model, b, col, &vb, -1);
    return va < vb ? -1 : va > vb;
}

GtkWidget *create_treeview_tab(AppWindow *w) {
    // Far left, beside the app's sidebar: the drives, like Finder's Locations
    GtkWidget *drives = drive_column_new(&w->treeview_drive_list, G_CALLBACK(on_treeview_drive_selected), w);
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    GtkWidget *tab = drive_column_paned_new(w, drives, paned, "treeview");
    w->treeview_drives_paned = tab;
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_resize_end_child(GTK_PANED(paned), FALSE);

    // Middle: options and the folder tree
    GtkWidget *left_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(left_box, 540, -1);  // gives way to a wider drive column
    gtk_widget_set_margin_start(left_box, 8);
    gtk_widget_set_margin_end(left_box, 8);
    gtk_widget_set_margin_top(left_box, 8);
    gtk_widget_set_margin_bottom(left_box, 8);

    GtkWidget *db_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    // Run: the drive's current files, or the files as one scan run logged them
    gtk_box_append(GTK_BOX(db_box), gtk_label_new("Run:"));
    w->treeview_run_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(w->treeview_run_combo), "0", "Current files");
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(w->treeview_run_combo), "0");
    gtk_widget_set_tooltip_text(w->treeview_run_combo,
        "Current files: the drive's file index now. A scan run: the files as that run found them, "
        "with the status it logged (read-only)");
    g_signal_connect(w->treeview_run_combo, "changed", G_CALLBACK(on_treeview_run_changed), w);
    // A run's long note is shortened rather than taking width from the drive column
    GList *run_cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(w->treeview_run_combo));
    if (run_cells) g_object_set(run_cells->data, "ellipsize", PANGO_ELLIPSIZE_END, "width-chars", 14, NULL);
    g_list_free(run_cells);
    gtk_box_append(GTK_BOX(db_box), w->treeview_run_combo);

    w->treeview_missing_check = gtk_check_button_new_with_label("Show Missing Files");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->treeview_missing_check), TRUE);
    gtk_widget_set_tooltip_text(w->treeview_missing_check, "Include files the last scan could not find");
    gtk_widget_set_hexpand(w->treeview_missing_check, TRUE);
    g_signal_connect_swapped(w->treeview_missing_check, "toggled", G_CALLBACK(treeview_load), w);
    gtk_box_append(GTK_BOX(db_box), w->treeview_missing_check);

    w->treeview_corrupt_label = gtk_label_new("");
    gtk_widget_set_tooltip_text(w->treeview_corrupt_label,
        "Files on this drive marked CORRUPT: contents changed although the date did not (possible bit rot)");

    GtkWidget *collapse_btn = gtk_button_new_with_label("Collapse All");
    g_signal_connect(collapse_btn, "clicked", G_CALLBACK(on_treeview_collapse_all_clicked), w);
    gtk_box_append(GTK_BOX(db_box), collapse_btn);

    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    gtk_widget_set_tooltip_text(refresh_btn, "Reload the drive list and the selected drive");
    g_signal_connect_swapped(refresh_btn, "clicked", G_CALLBACK(treeview_refresh_databases), w);
    gtk_box_append(GTK_BOX(db_box), refresh_btn);
    gtk_box_append(GTK_BOX(left_box), db_box);

    // Show only: one of All (every file) or a filter; the buttons are a group, like radio buttons
    GtkWidget *filter_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *filter_label = gtk_label_new("Show only:");
    gtk_widget_add_css_class(filter_label, "dim-label");
    gtk_box_append(GTK_BOX(filter_box), filter_label);
    GtkWidget *filter_group = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(filter_group, "linked");
    gtk_widget_add_css_class(filter_group, "ft-filters");
    w->treeview_filter_all = gtk_toggle_button_new_with_label("All");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->treeview_filter_all), TRUE);
    gtk_widget_set_tooltip_text(w->treeview_filter_all, "Show every file");
    g_signal_connect(w->treeview_filter_all, "toggled", G_CALLBACK(on_treeview_filter_toggled), w);
    gtk_box_append(GTK_BOX(filter_group), w->treeview_filter_all);
    static const struct { const char *label, *tooltip; } filters[TV_N_FILTERS] = {
        {"Unchanged", "Files the most recent scan (or the chosen Run) found unchanged"},
        {"New",      "Files the most recent scan (or the chosen Run) found for the first time"},
        {"Modified", "Files the most recent scan (or the chosen Run) found changed (written: date or size differs)"},
        {"Deleted",  "Files that went missing in the most recent scan (or the chosen Run)"},
        {"Missing",  "Every file marked MISSING, whenever it disappeared (for a Run: the files it found missing)"},
        {"Corrupt",  "Files marked CORRUPT: contents changed although the date did not (possible bit rot)"},
    };
    for (int i = 0; i < TV_N_FILTERS; i++) {
        w->treeview_filter_toggles[i] = gtk_toggle_button_new_with_label(filters[i].label);
        gtk_widget_set_tooltip_text(w->treeview_filter_toggles[i], filters[i].tooltip);
        gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(w->treeview_filter_toggles[i]), GTK_TOGGLE_BUTTON(w->treeview_filter_all));
        g_signal_connect(w->treeview_filter_toggles[i], "toggled", G_CALLBACK(on_treeview_filter_toggled), w);
        gtk_box_append(GTK_BOX(filter_group), w->treeview_filter_toggles[i]);
    }
    gtk_box_append(GTK_BOX(filter_box), filter_group);
    gtk_box_append(GTK_BOX(left_box), filter_box);

    // Where the drive is kept, then the scanned folder with its totals
    GtkWidget *info_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    w->treeview_location_label = gtk_label_new("");
    gtk_widget_add_css_class(w->treeview_location_label, "heading");
    gtk_label_set_xalign(GTK_LABEL(w->treeview_location_label), 0);
    gtk_label_set_selectable(GTK_LABEL(w->treeview_location_label), TRUE);
    gtk_widget_set_tooltip_text(w->treeview_location_label, "Where the drive is stored, as set on the Drives tab");
    gtk_box_append(GTK_BOX(info_box), w->treeview_location_label);

    w->treeview_root_label = gtk_label_new("");
    gtk_widget_add_css_class(w->treeview_root_label, "dim-label");
    gtk_label_set_xalign(GTK_LABEL(w->treeview_root_label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(w->treeview_root_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_selectable(GTK_LABEL(w->treeview_root_label), TRUE);
    gtk_widget_set_hexpand(w->treeview_root_label, TRUE);
    gtk_box_append(GTK_BOX(info_box), w->treeview_root_label);
    gtk_box_append(GTK_BOX(info_box), w->treeview_corrupt_label);
    gtk_box_append(GTK_BOX(left_box), info_box);

    GtkTreeStore *store = gtk_tree_store_new(TV_N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_BOOLEAN,
                                             G_TYPE_INT64, G_TYPE_INT64, G_TYPE_INT64, G_TYPE_STRING,
                                             G_TYPE_INT, G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_INT64);
    GtkTreeSortable *sortable = GTK_TREE_SORTABLE(store);
    gtk_tree_sortable_set_sort_func(sortable, TV_COL_NAME, treeview_sort_name, NULL, NULL);
    gtk_tree_sortable_set_sort_func(sortable, TV_COL_SIZE, treeview_sort_int64, GINT_TO_POINTER(TV_COL_SIZE), NULL);
    gtk_tree_sortable_set_sort_func(sortable, TV_COL_MTIME, treeview_sort_int64, GINT_TO_POINTER(TV_COL_MTIME), NULL);
    gtk_tree_sortable_set_sort_func(sortable, TV_COL_COUNT, treeview_sort_int64, GINT_TO_POINTER(TV_COL_COUNT), NULL);
    gtk_tree_sortable_set_sort_column_id(sortable, TV_COL_NAME, GTK_SORT_ASCENDING);

    w->treeview_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);
    gtk_tree_view_set_enable_tree_lines(GTK_TREE_VIEW(w->treeview_tree), FALSE);
    gtk_tree_view_set_search_column(GTK_TREE_VIEW(w->treeview_tree), TV_COL_NAME);

    // Name: icon + text, like Finder's list view
    GtkTreeViewColumn *name_col = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(name_col, "Name");
    GtkCellRenderer *icon_renderer = gtk_cell_renderer_pixbuf_new();
    gtk_tree_view_column_pack_start(name_col, icon_renderer, FALSE);
    gtk_tree_view_column_set_cell_data_func(name_col, icon_renderer, treeview_icon_cell, NULL, NULL);
    GtkCellRenderer *name_renderer = gtk_cell_renderer_text_new();
    g_object_set(name_renderer, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, NULL);
    gtk_tree_view_column_pack_start(name_col, name_renderer, TRUE);
    gtk_tree_view_column_set_cell_data_func(name_col, name_renderer, treeview_name_cell, NULL, NULL);
    gtk_tree_view_column_set_resizable(name_col, TRUE);
    gtk_tree_view_column_set_expand(name_col, TRUE);
    gtk_tree_view_column_set_min_width(name_col, 260);
    gtk_tree_view_column_set_sort_column_id(name_col, TV_COL_NAME);
    gtk_tree_view_append_column(GTK_TREE_VIEW(w->treeview_tree), name_col);
    gtk_tree_view_set_expander_column(GTK_TREE_VIEW(w->treeview_tree), name_col);

    struct { const char *title; GtkTreeCellDataFunc func; int sort_col; float xalign; } cols[] = {
        {"Date Modified", treeview_date_cell,   TV_COL_MTIME,       0.0f},
        {"Size",          treeview_size_cell,   TV_COL_SIZE,        1.0f},
        {"Files",         treeview_items_cell,  TV_COL_COUNT,       1.0f},
        {"Status",        treeview_status_cell, TV_COL_STATUS_RANK, 0.0f},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(cols); i++) {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        g_object_set(renderer, "xalign", cols[i].xalign, NULL);
        GtkTreeViewColumn *column = gtk_tree_view_column_new();
        gtk_tree_view_column_set_title(column, cols[i].title);
        gtk_tree_view_column_pack_start(column, renderer, TRUE);
        gtk_tree_view_column_set_cell_data_func(column, renderer, cols[i].func, NULL, NULL);
        gtk_tree_view_column_set_resizable(column, TRUE);
        gtk_tree_view_column_set_sort_column_id(column, cols[i].sort_col);
        gtk_tree_view_append_column(GTK_TREE_VIEW(w->treeview_tree), column);
    }

    g_signal_connect(w->treeview_tree, "test-expand-row", G_CALLBACK(on_treeview_test_expand_row), w);
    g_signal_connect(w->treeview_tree, "row-activated", G_CALLBACK(on_treeview_row_activated), w);
    treeview_add_context_menu(w, left_box);
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->treeview_tree));
    g_signal_connect(selection, "changed", G_CALLBACK(on_treeview_selection_changed), w);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), w->treeview_tree);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(left_box), scroll);
    gtk_paned_set_start_child(GTK_PANED(paned), left_box);

    // Right: details of the selected file or folder
    GtkWidget *right_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(right_box, 320, -1);
    gtk_widget_set_margin_start(right_box, 8);
    gtk_widget_set_margin_end(right_box, 8);
    gtk_widget_set_margin_top(right_box, 8);
    gtk_widget_set_margin_bottom(right_box, 8);

    GtkWidget *details_label = gtk_label_new("Info");
    gtk_widget_add_css_class(details_label, "heading");
    gtk_label_set_xalign(GTK_LABEL(details_label), 0.0);
    gtk_box_append(GTK_BOX(right_box), details_label);

    w->treeview_details_text = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(w->treeview_details_text), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->treeview_details_text), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->treeview_details_text), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(w->treeview_details_text), 6);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(w->treeview_details_text), 6);
    GtkWidget *details_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(details_scroll), w->treeview_details_text);
    gtk_widget_set_vexpand(details_scroll, TRUE);
    gtk_box_append(GTK_BOX(right_box), details_scroll);

    w->treeview_reveal_button = gtk_button_new_with_label("Show in Finder");
    gtk_widget_set_tooltip_text(w->treeview_reveal_button, "Reveal the selected item in Finder (its drive must be mounted)");
    gtk_widget_set_sensitive(w->treeview_reveal_button, FALSE);
    gtk_widget_set_halign(w->treeview_reveal_button, GTK_ALIGN_END);
    g_signal_connect(w->treeview_reveal_button, "clicked", G_CALLBACK(on_treeview_reveal_clicked), w);

    w->treeview_accept_button = gtk_button_new_with_label("Accept Current Contents");
    gtk_widget_set_tooltip_text(w->treeview_accept_button,
        "For a CORRUPT file: store the checksum of its current contents and clear the mark");
    gtk_widget_set_sensitive(w->treeview_accept_button, FALSE);
    g_signal_connect(w->treeview_accept_button, "clicked", G_CALLBACK(on_treeview_accept_clicked), w);

    GtkWidget *action_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(action_box, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(action_box), w->treeview_accept_button);
    gtk_box_append(GTK_BOX(action_box), w->treeview_reveal_button);
    gtk_box_append(GTK_BOX(right_box), action_box);

    gtk_paned_set_end_child(GTK_PANED(paned), right_box);
    gtk_paned_set_shrink_end_child(GTK_PANED(paned), FALSE);  // never clip Info or its buttons off the right edge
    return tab;
}

// ============================================================================
// MAIN WINDOW SETUP
// ============================================================================

void locator_refresh_databases(AppWindow *w) {
    GPtrArray *files = list_database_files();
    if (!files) return;
    refill_database_combo(w->locator_db_combo, files, "All Databases", FALSE);
    g_ptr_array_unref(files);
}

void dupe_refresh_databases(AppWindow *w) {
    GPtrArray *files = list_database_files();
    if (!files) return;
    refill_database_combo(w->dupe_db_combo, files, "All Databases", FALSE);
    dupe_refresh_db_checks(w, files);
    g_ptr_array_unref(files);
}

void summary_refresh_databases(AppWindow *w) {
    GPtrArray *files = list_database_files();
    if (!files) return;
    refill_database_combo(w->summary_db_combo, files, NULL, FALSE);
    g_ptr_array_unref(files);
}

void refresh_all_database_combos(AppWindow *w) {
    locator_refresh_databases(w);
    dupe_refresh_databases(w);
    summary_refresh_databases(w);
    treeview_refresh_databases(w);
}

// After a drive database is deleted or renamed, every open window drops or renames it in its lists
void refresh_database_lists_everywhere(void) {
    for (GList *l = app_windows; l; l = l->next) {
        AppWindow *w = l->data;
        drives_refresh_list(w);
        refresh_all_database_combos(w);
        logs_refresh_databases(w);
    }
}

// ============================================================================
// WINDOWS
// ============================================================================

static GtkApplication *the_app;

static void app_window_new(GtkApplication *app);

// Drops every signal handler that points at w, so nothing touches w while the window's
// widgets are being torn down
static void app_window_disconnect_handlers(GtkWidget *widget, AppWindow *w) {
    g_signal_handlers_disconnect_matched(widget, G_SIGNAL_MATCH_DATA, 0, 0, NULL, NULL, w);
    if (GTK_IS_TREE_VIEW(widget)) {
        g_signal_handlers_disconnect_matched(gtk_tree_view_get_selection(GTK_TREE_VIEW(widget)),
                                             G_SIGNAL_MATCH_DATA, 0, 0, NULL, NULL, w);
    }
    for (GtkWidget *c = gtk_widget_get_first_child(widget); c; c = gtk_widget_get_next_sibling(c)) {
        app_window_disconnect_handlers(c, w);
    }
}

// Removes w from the open windows before its window goes away. w itself is freed with the window.
static void app_window_detach(AppWindow *w) {
    app_windows = g_list_remove(app_windows, w);
    app_window_disconnect_handlers(w->window, w);
}

static void on_close_with_scan_response(GObject *source, GAsyncResult *result, gpointer user_data) {
    AppWindow *w = user_data;
    // Buttons: 0 = Cancel, 1 = Stop Scan and Close
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);
    w->close_prompt_open = FALSE;
    if (choice != 1 || !w->current_scanner_scan) return;

    // The scan stops at the next file; scanner_scan_completed() then closes the window
    w->close_after_scan = TRUE;
    w->current_scanner_scan->should_stop = 1;
    gtk_label_set_text(GTK_LABEL(w->scanner_status_label), "Stopping...");
}

static gboolean on_app_window_close_request(GtkWindow *window, gpointer user_data) {
    (void)window;
    AppWindow *w = user_data;

    if (w->current_scanner_scan) {
        if (!w->close_after_scan && !w->close_prompt_open) {
            w->close_prompt_open = TRUE;
            GtkAlertDialog *alert = gtk_alert_dialog_new("A scan is running in this window");
            gtk_alert_dialog_set_detail(alert, "Stop the scan and close the window? "
                                               "The files checked so far are saved as a run.");
            gtk_alert_dialog_set_buttons(alert, (const char *[]){"Cancel", "Stop Scan and Close", NULL});
            gtk_alert_dialog_set_cancel_button(alert, 0);
            gtk_alert_dialog_set_default_button(alert, 0);
            gtk_alert_dialog_choose(alert, GTK_WINDOW(w->window), NULL, on_close_with_scan_response, w);
            g_object_unref(alert);
        }
        return TRUE;  // stay open until the scan has stopped
    }

    app_window_detach(w);
    return FALSE;
}

// Lowest window number not in use, so closing window 2 lets the next new window reuse "2"
static int app_window_next_number(void) {
    for (int n = 1; ; n++) {
        gboolean used = FALSE;
        for (GList *l = app_windows; l && !used; l = l->next) {
            used = ((AppWindow *)l->data)->number == n;
        }
        if (!used) return n;
    }
}

// ----------------------------------------------------------------------------
// Layout: a sidebar of sections on the left, the selected section on the right
// (the same shape as photo-meta's window), styled to look like a native macOS app.
// ----------------------------------------------------------------------------

typedef struct {
    const char *id;
    const char *title;
    const char *subtitle;
    const char *icon;
    GtkWidget *(*build)(AppWindow *w);
} AppPage;

static GtkWidget *create_about_page(AppWindow *w) { (void)w; return create_about_tab(); }

// Sidebar order: alphabetical by title, with About last. Keep it sorted when adding a section.
static const AppPage app_pages[] = {
    { "drives",   "Drives",       "Storage drives and their capacity",           "drive-harddisk-symbolic",       create_drives_tab },
    { "dupes",    "DupeFinder",   "Find duplicate files by name or checksum",    "edit-copy-symbolic",            create_dupefinder_tab },
    { "locator",  "File Locator", "Search for files across drive databases",     "system-search-symbolic",        create_locator_tab },
    { "scanner",  "File Scanner", "Scan a volume and verify its checksums",      "media-playback-start-symbolic", create_scanner_tab },
    { "logs",     "Logs",         "Per-file results of each scan run",           "document-open-recent-symbolic", create_logs_tab },
    { "summary",  "Summary",      "Scan history and statistics",                 "x-office-spreadsheet-symbolic", create_summary_tab },
    { "treeview", "TreeView",     "Browse a database's files like Finder",       "view-list-symbolic",            create_treeview_tab },
    { "about",    "About",        "File Tracker Unified",                        "help-about-symbolic",           create_about_page },
};

static const char *app_css =
    /* macOS system colors (light, then dark below) */
    "@define-color ft_accent #007aff;\n"
    "@define-color ft_sidebar_bg #e8e6ea;\n"
    "@define-color ft_content_bg #ffffff;\n"
    "@define-color ft_label rgba(0,0,0,0.85);\n"
    "@define-color ft_secondary rgba(0,0,0,0.50);\n"
    "@define-color ft_separator rgba(0,0,0,0.10);\n"
    "@define-color ft_control_bg #ffffff;\n"
    "@define-color ft_control_border rgba(0,0,0,0.14);\n"
    "@define-color ft_row_alt rgba(0,0,0,0.03);\n"
    "@define-color ft_hover rgba(0,0,0,0.05);\n"
    "@define-color ft_sidebar_sel rgba(0,0,0,0.10);\n"
    "@define-color ft_red #ff3b30;\n"
    "@define-color ft_yellow #9a7300;\n"
    "@media (prefers-color-scheme: dark) {\n"
    "  @define-color ft_accent #0a84ff;\n"
    "  @define-color ft_sidebar_bg #3a3a3c;\n"
    "  @define-color ft_content_bg #1e1e1e;\n"
    "  @define-color ft_label rgba(255,255,255,0.85);\n"
    "  @define-color ft_secondary rgba(255,255,255,0.55);\n"
    "  @define-color ft_separator rgba(255,255,255,0.10);\n"
    "  @define-color ft_control_bg rgba(255,255,255,0.10);\n"
    "  @define-color ft_control_border rgba(255,255,255,0.08);\n"
    "  @define-color ft_row_alt rgba(255,255,255,0.04);\n"
    "  @define-color ft_hover rgba(255,255,255,0.06);\n"
    "  @define-color ft_sidebar_sel rgba(255,255,255,0.12);\n"
    "  @define-color ft_yellow #ffd60a;\n"
    "}\n"
    "window, dialog, popover > contents {\n"
    "  font-family: -apple-system, 'SF Pro Text', 'Helvetica Neue', sans-serif; font-size: 13px;\n"
    "}\n"
    "window.ft-main { background: @ft_content_bg; color: @ft_label; }\n"
    ".dim-label { color: @ft_secondary; opacity: 1; }\n"
    ".heading { font-weight: 600; font-size: 13px; }\n"
    ".title-1 { font-weight: 700; font-size: 26px; }\n"

    /* Sidebar */
    ".ft-sidebar { background: @ft_sidebar_bg; }\n"
    ".ft-sidebar headerbar { background: transparent; box-shadow: none; border: none; min-height: 52px; }\n"
    ".ft-sidebar list { background: transparent; padding: 0 10px; }\n"
    ".ft-sidebar list row { border-radius: 6px; padding: 5px 8px; margin: 1px 0; color: @ft_label; }\n"
    ".ft-sidebar list row:hover { background: @ft_hover; }\n"
    ".ft-sidebar list row:selected { background: @ft_sidebar_sel; color: @ft_label; }\n"
    ".ft-sidebar list row image { color: @ft_accent; }\n"
    ".ft-sidebar .ft-sidebar-heading { font-size: 11px; font-weight: 600; color: @ft_secondary; margin: 0 18px 4px 18px; }\n"
    ".ft-drive-list .ft-sidebar-heading { margin-top: 14px; }\n"
    ".ft-sidebar-collapsed list { padding: 0 6px; }\n"
    ".ft-corrupt-count { color: #ff3b30; font-weight: bold; }\n"
    /* Logs › Scan Runs: same colors as ft_status_color() */
    ".ft-run-problem label { color: @ft_red; }\n"
    ".ft-run-warning label { color: @ft_yellow; }\n"
    ".ft-drive-list label.ft-drive-problem { color: @ft_red; }\n"
    ".ft-filters button:checked { background: @ft_accent; color: white; border-color: @ft_accent; }\n"
    ".ft-filters button:checked:hover { background: shade(@ft_accent, 1.08); }\n"
    ".ft-sidebar-collapsed headerbar { min-width: 0; padding: 0; }\n"
    ".ft-sidebar .ft-sidebar-footer { font-size: 11px; color: @ft_secondary; margin: 12px 18px; }\n"
    ".ft-divider { background: @ft_separator; min-width: 1px; min-height: 1px; }\n"

    /* Page header: bold title like photo-meta's "Metadata" */
    ".ft-page-header { min-height: 52px; padding: 0 24px; }\n"
    ".ft-page-title { font-size: 15px; font-weight: 700; color: @ft_label; }\n"
    ".ft-page-subtitle { font-size: 12px; color: @ft_secondary; }\n"

    /* Controls */
    "button { border-radius: 6px; padding: 3px 12px; min-height: 22px; background: @ft_control_bg;"
    "  border: 1px solid @ft_control_border; box-shadow: 0 0.5px 1px rgba(0,0,0,0.08); color: @ft_label; }\n"
    "button:hover { background: shade(@ft_control_bg, 0.97); }\n"
    "button.suggested-action { background: @ft_accent; color: white; border-color: transparent; }\n"
    "button.suggested-action:hover { background: shade(@ft_accent, 1.08); }\n"
    "button.destructive-action { color: #ff3b30; }\n"
    "button.flat, .ft-sidebar headerbar button { background: transparent; border: none; box-shadow: none; }\n"
    "entry, spinbutton, dropdown > button, combobox > box > button {\n"
    "  border-radius: 6px; background: @ft_control_bg; border: 1px solid @ft_control_border; box-shadow: none; }\n"
    "entry:focus-within, spinbutton:focus-within { outline: 3px solid alpha(@ft_accent, 0.45); outline-offset: 0; }\n"
    "checkbutton check:checked, checkbutton radio:checked { background: @ft_accent; border-color: @ft_accent; color: white; }\n"
    "progressbar trough { min-height: 6px; border-radius: 3px; }\n"
    "progressbar progress { min-height: 6px; border-radius: 3px; background: @ft_accent; }\n"

    /* Tables: inset, rounded, alternating rows (NSTableView inset style) */
    "scrolledwindow:not(.ft-plain) { border-radius: 8px; border: 1px solid @ft_separator; background: @ft_content_bg; }\n"
    "treeview.view, textview, textview text { background: @ft_content_bg; color: @ft_label; }\n"
    "treeview.view:selected, treeview.view:selected:focus { background: @ft_accent; color: white; border-radius: 0; }\n"
    "treeview.view header button { background: @ft_content_bg; border: none; border-bottom: 1px solid @ft_separator;"
    "  border-radius: 0; box-shadow: none; font-weight: 500; font-size: 12px; color: @ft_secondary; padding: 4px 8px; }\n"
    "notebook > header { background: transparent; border: none; }\n"
    "notebook > header tab { border-radius: 6px; padding: 3px 12px; min-height: 0; }\n"
    "notebook > header tab:checked { background: @ft_sidebar_sel; box-shadow: none; }\n"
    "notebook > stack { background: transparent; }\n"
    "paned > separator { background-color: transparent; background-image: image(@ft_separator); }\n";

static GtkCssProvider *app_css_provider;

// GTK on macOS doesn't follow the system appearance by itself; mirror it into GTK's
// color scheme so the built-in theme and the "prefers-color-scheme: dark" rules above apply
static void app_apply_color_scheme(int dark) {
    GtkInterfaceColorScheme scheme = dark ? GTK_INTERFACE_COLOR_SCHEME_DARK : GTK_INTERFACE_COLOR_SCHEME_LIGHT;
    g_object_set(gtk_settings_get_default(),
                 "gtk-interface-color-scheme", scheme,
                 "gtk-application-prefer-dark-theme", dark,
                 NULL);
    if (app_css_provider) g_object_set(app_css_provider, "prefers-color-scheme", scheme, NULL);
    app_dark_mode = dark;  // the TreeView and Logs pick their yellow from it
}

static void app_install_style(void) {
    app_css_provider = gtk_css_provider_new();
    gtk_css_provider_load_from_string(app_css_provider, app_css);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(app_css_provider),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
#ifdef __APPLE__
    app_apply_color_scheme(macos_dark_mode());
    macos_watch_appearance(app_apply_color_scheme);
#endif
}

static void on_sidebar_row_selected(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box;
    AppWindow *w = user_data;
    if (!row) return;
    const AppPage *page = &app_pages[gtk_list_box_row_get_index(row)];
    gtk_stack_set_visible_child_name(GTK_STACK(w->main_stack), page->id);
    gtk_label_set_text(GTK_LABEL(w->page_title), page->title);
    gtk_label_set_text(GTK_LABEL(w->page_subtitle), page->subtitle);
    // Entering the TreeView shows its drive unfiltered
    if (strcmp(page->id, "treeview") == 0 && w->treeview_filter_all && treeview_reset_filter(w)) treeview_load(w);
}

// Shows the section with this id (app_pages), as if picked in the sidebar
void app_window_show_page(AppWindow *w, const char *id) {
    for (size_t i = 0; i < G_N_ELEMENTS(app_pages); i++) {
        if (strcmp(app_pages[i].id, id) != 0) continue;
        GtkListBoxRow *row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(w->nav), (int)i);
        if (row) gtk_list_box_select_row(GTK_LIST_BOX(w->nav), row);
        return;
    }
}

// Collapsed, the sidebar shows only the section icons (names in their tooltips) and the
// TreeView's drive list gets the room
static void app_window_set_sidebar_collapsed(AppWindow *w, gboolean collapsed) {
    if (collapsed != w->sidebar_collapsed) {
        int by = collapsed ? SIDEBAR_FREED_WIDTH : -SIDEBAR_FREED_WIDTH;
        drive_column_shift(w->logs_drives_paned, by);
        drive_column_shift(w->treeview_drives_paned, by);
    }
    w->sidebar_collapsed = collapsed;
    gtk_widget_set_size_request(w->sidebar, collapsed ? SIDEBAR_COLLAPSED_WIDTH : SIDEBAR_WIDTH, -1);
    if (collapsed) gtk_widget_add_css_class(w->sidebar, "ft-sidebar-collapsed");
    else gtk_widget_remove_css_class(w->sidebar, "ft-sidebar-collapsed");
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(w->sidebar_bar), !collapsed);
    gtk_widget_set_visible(w->header_controls, collapsed);
    gtk_widget_set_visible(w->sidebar_heading, !collapsed);
    gtk_widget_set_visible(w->sidebar_footer, !collapsed);
    for (int i = 0;; i++) {
        GtkListBoxRow *row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(w->nav), i);
        if (!row) break;
        GtkWidget *box = gtk_list_box_row_get_child(row);
        gtk_widget_set_halign(box, collapsed ? GTK_ALIGN_CENTER : GTK_ALIGN_FILL);
        gtk_widget_set_visible(gtk_widget_get_last_child(box), !collapsed);  // the name
    }
}

static void on_toggle_sidebar_action(GSimpleAction *action, GVariant *parameter, gpointer user_data) {
    (void)action; (void)parameter;
    AppWindow *w = user_data;
    app_window_set_sidebar_collapsed(w, !w->sidebar_collapsed);
}

static GtkWidget *app_window_build_layout(AppWindow *w) {
    gtk_widget_add_css_class(w->window, "ft-main");
    // The window's real title bar is replaced by the sidebar and page header below;
    // the sidebar's header bar keeps the native traffic-light buttons
    GtkWidget *no_titlebar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_visible(no_titlebar, FALSE);
    gtk_window_set_titlebar(GTK_WINDOW(w->window), no_titlebar);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    // Sidebar
    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(sidebar, "ft-sidebar");
    gtk_widget_set_size_request(sidebar, SIDEBAR_WIDTH, -1);
    w->sidebar = sidebar;

    GtkWidget *sidebar_bar = gtk_header_bar_new();
    gtk_header_bar_set_use_native_controls(GTK_HEADER_BAR(sidebar_bar), TRUE);
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(sidebar_bar), TRUE);
    gtk_header_bar_set_decoration_layout(GTK_HEADER_BAR(sidebar_bar), "close,minimize,maximize:");
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(sidebar_bar), gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
    gtk_box_append(GTK_BOX(sidebar), sidebar_bar);
    w->sidebar_bar = sidebar_bar;

    GtkWidget *heading = gtk_label_new("File Tracker");
    gtk_widget_add_css_class(heading, "ft-sidebar-heading");
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_box_append(GTK_BOX(sidebar), heading);
    w->sidebar_heading = heading;

    GtkWidget *nav = gtk_list_box_new();
    w->nav = nav;
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(nav), GTK_SELECTION_BROWSE);
    gtk_widget_set_vexpand(nav, TRUE);
    gtk_box_append(GTK_BOX(sidebar), nav);

    GtkWidget *footer = gtk_label_new("Checksums: SHA-256");
    gtk_widget_add_css_class(footer, "ft-sidebar-footer");
    gtk_label_set_xalign(GTK_LABEL(footer), 0);
    gtk_box_append(GTK_BOX(sidebar), footer);
    w->sidebar_footer = footer;

    GtkWidget *divider = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(divider, "ft-divider");

    // Content: page header + pages
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(content, TRUE);

    GtkWidget *header_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(header_box, "ft-page-header");
    // The collapsed sidebar is too narrow for the traffic lights, so they move here
    w->header_controls = gtk_window_controls_new(GTK_PACK_START);
    gtk_window_controls_set_use_native_controls(GTK_WINDOW_CONTROLS(w->header_controls), TRUE);
    gtk_window_controls_set_decoration_layout(GTK_WINDOW_CONTROLS(w->header_controls), "close,minimize,maximize:");
    gtk_widget_set_valign(w->header_controls, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(w->header_controls, FALSE);
    gtk_box_append(GTK_BOX(header_box), w->header_controls);
    GtkWidget *sidebar_toggle = gtk_button_new_from_icon_name("sidebar-show-symbolic");
    gtk_widget_add_css_class(sidebar_toggle, "flat");
    gtk_widget_set_valign(sidebar_toggle, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(sidebar_toggle, "Collapse or expand the sidebar (⌃⌘S)");
    gtk_actionable_set_action_name(GTK_ACTIONABLE(sidebar_toggle), "win.toggle-sidebar");
    gtk_box_append(GTK_BOX(header_box), sidebar_toggle);
    w->page_title = gtk_label_new("");
    gtk_widget_add_css_class(w->page_title, "ft-page-title");
    w->page_subtitle = gtk_label_new("");
    gtk_widget_add_css_class(w->page_subtitle, "ft-page-subtitle");
    gtk_widget_set_valign(w->page_title, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(w->page_subtitle, GTK_ALIGN_BASELINE_CENTER);
    gtk_box_append(GTK_BOX(header_box), w->page_title);
    gtk_box_append(GTK_BOX(header_box), w->page_subtitle);
    // Shown on every page so it is clear which databases the window works with
    char *db_folder_text = g_strdup_printf("Databases: %s", db_dir_path);
    w->db_folder_label = gtk_label_new(db_folder_text);
    g_free(db_folder_text);
    gtk_widget_add_css_class(w->db_folder_label, "ft-page-subtitle");
    gtk_label_set_ellipsize(GTK_LABEL(w->db_folder_label), PANGO_ELLIPSIZE_START);
    gtk_label_set_xalign(GTK_LABEL(w->db_folder_label), 1);
    gtk_label_set_selectable(GTK_LABEL(w->db_folder_label), TRUE);
    gtk_widget_set_hexpand(w->db_folder_label, TRUE);
    gtk_widget_set_valign(w->db_folder_label, GTK_ALIGN_BASELINE_CENTER);
    gtk_widget_set_tooltip_text(w->db_folder_label,
                                getenv("File_Tracker_DB_PATH") && getenv("File_Tracker_DB_PATH")[0] ? "Set by the File_Tracker_DB_PATH environment variable"
                                                                             : "Default folder (File_Tracker_DB_PATH is not set)");
    gtk_box_append(GTK_BOX(header_box), w->db_folder_label);
    GtkWidget *header = gtk_window_handle_new();  // drag the window by its header, as with a title bar
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(header), header_box);
    gtk_box_append(GTK_BOX(content), header);

    GtkWidget *header_rule = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(header_rule, "ft-divider");
    gtk_box_append(GTK_BOX(content), header_rule);

    w->main_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(w->main_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(w->main_stack), 120);
    gtk_widget_set_vexpand(w->main_stack, TRUE);
    gtk_box_append(GTK_BOX(content), w->main_stack);

    for (size_t i = 0; i < G_N_ELEMENTS(app_pages); i++) {
        const AppPage *page = &app_pages[i];
        gtk_stack_add_named(GTK_STACK(w->main_stack), page->build(w), page->id);

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_tooltip_text(row, page->title);
        gtk_box_append(GTK_BOX(row), gtk_image_new_from_icon_name(page->icon));
        GtkWidget *name = gtk_label_new(page->title);
        gtk_label_set_xalign(GTK_LABEL(name), 0);
        gtk_box_append(GTK_BOX(row), name);
        gtk_list_box_append(GTK_LIST_BOX(nav), row);
    }

    g_signal_connect(nav, "row-selected", G_CALLBACK(on_sidebar_row_selected), w);
    // Open on the TreeView, wherever it sits in the sorted list
    int start_page = 0;
    for (size_t i = 0; i < G_N_ELEMENTS(app_pages); i++) {
        if (strcmp(app_pages[i].id, "treeview") == 0) start_page = (int)i;
    }
    gtk_list_box_select_row(GTK_LIST_BOX(nav), gtk_list_box_get_row_at_index(GTK_LIST_BOX(nav), start_page));

    gtk_box_append(GTK_BOX(root), sidebar);
    gtk_box_append(GTK_BOX(root), divider);
    gtk_box_append(GTK_BOX(root), content);
    return root;
}

static void app_window_new(GtkApplication *app) {
    AppWindow *w = g_new0(AppWindow, 1);
    w->selected_drive_id = -1;
    w->number = app_window_next_number();
    app_windows = g_list_append(app_windows, w);

    w->window = gtk_application_window_new(app);
    g_object_set_data_full(G_OBJECT(w->window), "app-window", w, g_free);
    g_signal_connect(w->window, "close-request", G_CALLBACK(on_app_window_close_request), w);
    app_window_set_title(w, NULL);
    gtk_window_set_default_size(GTK_WINDOW(w->window), 1440, 800);

    gtk_window_set_child(GTK_WINDOW(w->window), app_window_build_layout(w));
    const GActionEntry win_actions[] = {
        { .name = "toggle-sidebar", .activate = on_toggle_sidebar_action },
    };
    g_action_map_add_action_entries(G_ACTION_MAP(w->window), win_actions, G_N_ELEMENTS(win_actions), w);

    // Initialize scanner volumes list and logs databases
    scanner_refresh_volumes(w);
    logs_refresh_databases(w);
    gtk_window_present(GTK_WINDOW(w->window));

    // Initialize
    refresh_all_database_combos(w);
    drives_refresh_list(w);
}

static void on_new_window_action(GSimpleAction *action, GVariant *parameter, gpointer user_data) {
    (void)action; (void)parameter;
    app_window_new(GTK_APPLICATION(user_data));
}

#ifdef __APPLE__
static void on_dock_new_window(void) {
    app_window_new(the_app);
}
#endif

// Closes every window the normal way, so a window with a running scan asks first.
// The application exits once the last window has closed.
static void on_quit_action(GSimpleAction *action, GVariant *parameter, gpointer user_data) {
    (void)action; (void)parameter; (void)user_data;
    GList *windows = g_list_copy(app_windows);
    for (GList *l = windows; l; l = l->next) {
        gtk_window_close(GTK_WINDOW(((AppWindow *)l->data)->window));
    }
    g_list_free(windows);
}

void startup(GtkApplication *app, gpointer user_data) {
    (void)user_data;

    static const GActionEntry app_actions[] = {
        { .name = "new-window", .activate = on_new_window_action },
        { .name = "quit",       .activate = on_quit_action },
    };
    g_action_map_add_action_entries(G_ACTION_MAP(app), app_actions, G_N_ELEMENTS(app_actions), app);
    gtk_application_set_accels_for_action(app, "app.new-window", (const char *[]){ "<Primary>n", NULL });
    gtk_application_set_accels_for_action(app, "window.close", (const char *[]){ "<Primary>w", NULL });
    gtk_application_set_accels_for_action(app, "app.quit", (const char *[]){ "<Primary>q", NULL });
    gtk_application_set_accels_for_action(app, "win.toggle-sidebar", (const char *[]){ "<Control><Primary>s", NULL });

    // File menu (in the macOS menu bar; inside the window elsewhere)
    GMenu *file_menu = g_menu_new();
    g_menu_append(file_menu, "New Window", "app.new-window");
    g_menu_append(file_menu, "Close Window", "window.close");
    GMenu *menubar = g_menu_new();
    g_menu_append_submenu(menubar, "File", G_MENU_MODEL(file_menu));
    GMenu *view_menu = g_menu_new();
    g_menu_append(view_menu, "Toggle Sidebar", "win.toggle-sidebar");
    g_menu_append_submenu(menubar, "View", G_MENU_MODEL(view_menu));
    g_object_unref(view_menu);
    gtk_application_set_menubar(app, G_MENU_MODEL(menubar));
    g_object_unref(file_menu);
    g_object_unref(menubar);

#ifdef __APPLE__
    // Right-click the Dock icon: macOS lists the open windows, followed by New Window
    macos_install_dock_menu("New Window", on_dock_new_window);
#endif

    app_install_style();
}

// Launching the application (or launching it again on systems where the running copy
// takes over) opens a window
void activate(GtkApplication *app, gpointer user_data) {
    (void)user_data;
    app_window_new(app);
}

#ifdef __APPLE__
// The downloadable app carries GTK's data files (icons, settings schemas) in
// Contents/Resources/share (see make_dmg.sh); point GTK at them before it starts.
// Builds that use Homebrew's files directly have no such folder and are left alone.
static void use_bundled_gtk_data(void) {
    char exe[MAX_PATH];
    uint32_t size = sizeof(exe);
    if (_NSGetExecutablePath(exe, &size) != 0) return;
    char *dir = g_path_get_dirname(exe);  // .../Contents/MacOS
    char *share = g_build_filename(dir, "..", "Resources", "share", NULL);
    if (g_file_test(share, G_FILE_TEST_IS_DIR)) {
        char *schemas = g_build_filename(share, "glib-2.0", "schemas", NULL);
        g_setenv("XDG_DATA_DIRS", share, TRUE);
        g_setenv("GSETTINGS_SCHEMA_DIR", schemas, TRUE);
        g_free(schemas);
    }
    g_free(share);
    g_free(dir);
}
#endif

int main(int argc, char *argv[]) {
    setlocale(LC_NUMERIC, "");
#ifdef __APPLE__
    use_bundled_gtk_data();
#endif

    // Databases live in $File_Tracker_DB_PATH when it is set (a relative path is taken from the current
    // directory), otherwise in ~/db/FileTracker
    const char *db_folder = getenv("File_Tracker_DB_PATH");
    if (db_folder && db_folder[0]) {
        char *abs_folder = g_canonicalize_filename(db_folder, NULL);
        snprintf(db_dir_path, sizeof(db_dir_path), "%s", abs_folder);
        g_free(abs_folder);
    } else {
        const char *home = getenv("HOME");
        if (!home) {
            fprintf(stderr, "Error: HOME not set\n");
            return 1;
        }
        snprintf(db_dir_path, sizeof(db_dir_path), "%s/db/FileTracker", home);
    }

    // Create directory if it doesn't exist
    if (g_mkdir_with_parents(db_dir_path, 0755) != 0) {
        fprintf(stderr, "Warning: cannot create %s: %s\n", db_dir_path, g_strerror(errno));
    }

    load_ignore_list();

    GtkApplication *app = gtk_application_new("com.filetracker.unified", G_APPLICATION_DEFAULT_FLAGS);
    the_app = app;
    g_signal_connect(app, "startup", G_CALLBACK(startup), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);

    int status = g_application_run(G_APPLICATION(app), argc, argv);

    // Cleanup
    for (int i = 0; i < ignore_count; i++) {
        free(ignore_list[i]);
    }

    g_object_unref(app);
    return status;
}
