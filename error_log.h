// error_log.h - per-run text file of errors and corruption, shared by file_tracker_unified and file_tracker
//
// Copyright (c) 2026 Dennis Metzger
// SPDX-License-Identifier: MIT
//
// ~/data/file_tracker/file_tracker-errors_and_corruption-YYYY-MM-DD-HHMMSS.txt (the run's start time).
// The file is created by the first entry, so a clean run leaves none. Entries are flushed as they
// are written, so they survive a crash. Not thread-safe: the GUI scanner calls it under ctx->lock.

#ifndef ERROR_LOG_H
#define ERROR_LOG_H

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define ERROR_LOG_FOLDER "data/file_tracker"  // below $HOME

typedef struct {
    FILE *file;             // NULL until the first entry
    char path[4096];        // set once the file has been created
    char open_error[256];   // why the file could not be created or written; empty when fine
    time_t start;
    const char *scan_path;  // borrowed from the scan context
    const char *db_path;
    int verify_checksum;
    int update_mode;
    long corrupt, errors;
} ErrorLog;

static void error_log_init(ErrorLog *log, const char *scan_path, const char *db_path,
                           int verify_checksum, int update_mode) {
    memset(log, 0, sizeof(*log));
    log->start = time(NULL);
    log->scan_path = scan_path;
    log->db_path = db_path;
    log->verify_checksum = verify_checksum;
    log->update_mode = update_mode;
}

static void error_log_time(char *buffer, size_t size, const char *format, time_t when) {
    struct tm tm;
    if (!localtime_r(&when, &tm) || strftime(buffer, size, format, &tm) == 0) snprintf(buffer, size, "?");
}

// Creates the file and writes its header if that has not been done. Returns 0 when there is no file
static int error_log_open(ErrorLog *log) {
    if (log->file) return 1;
    if (log->open_error[0]) return 0;  // failed before: don't retry for every entry

    const char *home = getenv("HOME");
    if (!home || !home[0]) {
        snprintf(log->open_error, sizeof(log->open_error), "HOME is not set");
        return 0;
    }

    char folder[2048], stamp[64];
    snprintf(folder, sizeof(folder), "%s/" ERROR_LOG_FOLDER, home);
    for (char *p = folder + 1; *p; p++) {  // mkdir -p; a failure shows up in fopen below
        if (*p != '/') continue;
        *p = '\0';
        mkdir(folder, 0755);
        *p = '/';
    }
    mkdir(folder, 0755);

    // "x": never overwrite the file of another run started in the same second
    error_log_time(stamp, sizeof(stamp), "%Y-%m-%d-%H%M%S", log->start);
    char path[sizeof(log->path)];
    for (int i = 1; i < 100; i++) {
        char suffix[16] = "";
        if (i > 1) snprintf(suffix, sizeof(suffix), "-%d", i);
        snprintf(path, sizeof(path), "%s/file_tracker-errors_and_corruption-%s%s.txt", folder, stamp, suffix);
        log->file = fopen(path, "wx");
        if (log->file || errno != EEXIST) break;
    }
    if (!log->file) {
        snprintf(log->open_error, sizeof(log->open_error), "%s", strerror(errno));
        return 0;
    }
    snprintf(log->path, sizeof(log->path), "%s", path);

    error_log_time(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", log->start);
    fprintf(log->file,
            "File Tracker: errors and corruption\n\n"
            "Started:   %s\nScan path: %s\nDatabase:  %s\nMode:      %s\nChecksums: %s\n\n",
            stamp, log->scan_path, log->db_path,
            log->update_mode ? "Update" : "Read-only", log->verify_checksum ? "Verified" : "Not verified");
    return 1;
}

static void error_log_error(ErrorLog *log, const char *path, const char *reason) {
    log->errors++;
    if (!error_log_open(log)) return;
    fprintf(log->file, "[ERROR] %s\n    Reason:   %s\n", path, reason);
    fflush(log->file);
}

// checksum "" when the scan did not compute one; the recorded values are the database's originals
static void error_log_corrupt(ErrorLog *log, const char *path, long long recorded_size, long long size,
                              const char *recorded_checksum, const char *checksum, time_t mtime) {
    log->corrupt++;
    if (!error_log_open(log)) return;
    char modified[64];
    error_log_time(modified, sizeof(modified), "%Y-%m-%d %H:%M:%S", mtime);
    fprintf(log->file,
            "[CORRUPT] %s\n    Size:     %lld bytes (recorded: %lld)\n    Checksum: %s (recorded: %s)\n"
            "    Modified: %s (unchanged)\n",
            path, size, recorded_size, checksum[0] ? checksum : "not computed",
            recorded_checksum[0] ? recorded_checksum : "none", modified);
    if (size == recorded_size && !checksum[0]) {
        fprintf(log->file, "    Note:     marked CORRUPT by an earlier scan, not re-checked by this one\n");
    }
    fflush(log->file);
}

// Writes the totals and closes the file, if there is one. run_id 0: the run was not recorded
static void error_log_finish(ErrorLog *log, long long run_id, int stopped) {
    if (!log->file) return;
    char stamp[64];
    error_log_time(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", time(NULL));
    fprintf(log->file, "\n%s:  %s\n", stopped ? "Stopped" : "Finished", stamp);
    if (run_id > 0) fprintf(log->file, "Run ID:    %lld\n", run_id);
    fprintf(log->file, "Corrupt:   %ld\nErrors:    %ld\n", log->corrupt, log->errors);
    int failed = ferror(log->file);
    if (fclose(log->file) != 0 || failed) {
        snprintf(log->open_error, sizeof(log->open_error), "the file could not be written completely");
    }
    log->file = NULL;
}

#endif
