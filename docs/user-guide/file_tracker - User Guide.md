# File Tracker User Guide

File Tracker tells you whether the files on your archive drives are still the files you put there. It records a fingerprint of every file, then checks the drive against that record whenever you scan it again.

This guide covers the File Tracker Unified app and the `file_tracker` command, version 0.0.5. To build from source, or for the database schema, see the [README](../../README.md).

## Contents

1. [Overview](#1-overview)
2. [Getting started](#2-getting-started)
3. [Workflows](#3-workflows)
4. [Using the app](#4-using-the-app)
5. [Using the command line](#5-using-the-command-line)
6. [Ignoring files](#6-ignoring-files)
7. [Where your data is kept](#7-where-your-data-is-kept)
8. [Troubleshooting](#8-troubleshooting)

---

## 1. Overview

### What it does

Files on stored drives can be damaged without any warning: a disk slowly loses data, or a cable or controller writes the wrong bytes. The damaged file keeps its name and date, so nothing looks wrong until you open it.

File Tracker finds this damage by storing each file's size, modification date and SHA-256 checksum. A checksum is a fingerprint of the contents: if one byte changes, so does the checksum. Later scans compare the drive with the stored record.

File Tracker only reads the files it scans. It does not repair or back them up, so keep a second copy of anything you want to be able to restore.

### Key terms

| Term | Meaning |
|------|---------|
| **Database** | The record for one drive. Each drive has its own |
| **Baseline** | The first scan of a drive, which later scans are compared with |
| **Run** | One scan, saved with its date, totals, note and per-file log |
| **Checksum scan** | A scan that reads every file in full (*Verify Checksums* on). Slow and thorough |
| **Quick scan** | A scan that compares only size and date (*Verify Checksums* off). Fast, but it misses damage that leaves the size the same |

### File statuses

Every scan gives each file one status.

| Status | What it means | What to do |
|--------|---------------|------------|
| **UNCHANGED** | Matches the record | Nothing |
| **NEW** | Not in the record, or back after being missing | Check that you expected it |
| **CHANGED** | The modification date is different, so something wrote to the file | Check that you expected it |
| **CORRUPT** | The contents or size are different but the date is not, so nothing wrote to it in the normal way | [Investigate it](#respond-to-a-corrupt-file) |
| **MISSING** | In the record but no longer on the drive | Check whether you deleted or moved it |
| **ERROR** | Could not be read | [Find out why](#respond-to-errors) |
| **IGNORED** | Matches your [ignore list](#6-ignoring-files) | Nothing |

A renamed or moved file appears as one MISSING file and one NEW file.

### The two scan options

| Option | On | Off |
|--------|----|-----|
| **Verify Checksums** | Reads every file and compares its contents | Compares size and date only |
| **Update Database** | Saves what the scan finds as the new record | Leaves the record alone. The run and its log are still saved |

Both are on when the app opens. With *Update Database* on:

- New files are added to the record, and changed files replace their old entry.
- Missing files are marked, so each is reported once rather than on every scan.
- Corrupt files are marked, and their **original** checksum and size are kept.

> **Tip: add new files with Verify Checksums on.** A quick scan with *Update Database* on records new files without a checksum. The next checksum scan with *Update Database* on adds it, but damage before then that leaves a file's size the same cannot be detected.

---

## 2. Getting started

### Install

1. Download **FileTracker-*version*.dmg** from the [latest release](https://github.com/dmetzger57/file_tracker/releases/latest). It needs an Apple silicon Mac with macOS 27.3 or later.
2. Open it and drag **File Tracker Unified** to Applications.
3. Open the app. The first time, macOS says it can't verify the developer. Go to **System Settings > Privacy & Security** and click **Open Anyway**.

The download does not include the `file_tracker` command. To get that, build from source as described in the [README](../../README.md#quick-start-build-from-source).

### Allow access to external drives

If macOS asks whether File Tracker may access files on a removable volume, allow it. You can change this later under **System Settings > Privacy & Security > Files and Folders**.

### Try it

1. Connect a drive, or pick a small folder to practice on.
2. Follow [Create a baseline](#create-a-baseline).
3. Open **TreeView** and click the drive to see what was recorded.

---

## 3. Workflows

### Suggested routine

| When | What | Verify Checksums | Update Database |
|------|------|:---:|:---:|
| Once per drive | [Create a baseline](#create-a-baseline) | On | On |
| Weekly, or when you connect the drive | [Quick check](#run-a-quick-check) | Off | Off |
| Monthly, and after adding files | [Full check](#run-a-full-check) | On | On |
| After a full check | [Review the results](#review-the-results) | – | – |

Adjust the timing to suit the drive. One that stays on a shelf only needs checking when you take it out.

### Create a baseline

Do this while you are confident the files are good. File Tracker can only tell you what changed after this point.

1. Connect the drive and open **File Scanner**.
2. Click the drive under **Volumes**. If it isn't listed, click **Refresh**. This fills in **Path** and **Database**.
3. Leave **Verify Checksums** and **Update Database** on.
4. Type a note, such as `Initial baseline`.
5. Click **Start Scan**.

Every file is reported as NEW. The drive now appears in the other sections; click **Refresh** there if it doesn't.

### Run a quick check

A quick check finds files that were added, removed or edited, and files whose size changed unexpectedly.

1. In **File Scanner**, click the drive.
2. Turn **Verify Checksums** off and **Update Database** off.
3. Click **Start Scan**.

With *Update Database* off, new files wait for the next full check, which records them with a checksum. Until then, each quick check reports them again.

### Run a full check

Only a full check can find damage that leaves a file's size and date the same.

1. Make sure the drive is connected and listed under **Volumes**.
2. Click the drive. Leave **Verify Checksums** and **Update Database** on.
3. Add a note, such as `Monthly full check`, and click **Start Scan**.
4. When it finishes, look at **Corrupt** and **Errors** in the results.

At about 500 MB/s, a full check of 1 TB on an SSD takes a little over half an hour. Hard drives are slower.

If the results show **Checksums added**, those files had been recorded by a quick scan, and are protected from now on.

Keep the drive connected until the scan finishes. If it is disconnected, the scan reports an error and does not mark the files it can't reach as missing. Reconnect the drive and scan again.

### Review the results

1. **Summary:** select the database, then the run. **Chg** counts files that were written. **Corrupt** counts files that differ although nothing wrote to them.
2. **Logs:** select the drive and the run, then use the **Changed**, **Corrupt**, **Missing** or **Errors** filter to see which files they are.
3. **TreeView:** to see where the affected files are, click **Open in TreeView** in Logs, or open the drive and use the **Show only** buttons.

If the run found errors or corruption, there is also a [text file](#errors-and-corruption-file) listing them.

### Respond to a corrupt file

1. In **TreeView**, open the drive and click **Corrupt** beside **Show only**.
2. Select the file. **Info** shows its original checksum.
3. Open the file (**Show in Finder**) and decide whether it is damaged.

**If it is damaged, restore it:**

1. Find a good copy. In **DupeFinder**, search by **File Checksum** for the original checksum (right-click the file in TreeView > **Copy Checksum**). This finds identical files recorded on your other drives.
2. Copy the good file over the damaged one, keeping its original date. Finder does this, as does `cp -p` in Terminal.
3. Run a full check. The contents match the original checksum again, so the mark clears.

**If you know the contents are correct**, because a program changed the file without updating its date:

1. Select the file in TreeView, with **Run** set to **Current files** and the drive connected.
2. Click **Accept Current Contents** and confirm. This replaces the original checksum and clears the mark.

Several corrupt files on one drive can mean the drive is failing. Copy your data off it before doing anything else.

### Respond to errors

Open the [errors and corruption file](#errors-and-corruption-file) for the reason beside each path.

| Reason | Likely cause |
|--------|--------------|
| Permission denied / Operation not permitted | Your account or macOS privacy settings block access |
| Input/output error | The drive could not read the file. The drive, cable or enclosure may be failing |
| No such file or directory | The file was removed during the scan, or the drive was disconnected |
| File name too long | The path is too long. The folder containing the item is listed |

### Check that two drives hold the same files

1. Run a full check of each drive so both records are current.
2. In **DupeFinder**, choose **All Files With Matching Name + Checksum** and tick both drives.
3. Click **Find Duplicates**. Every file listed has at least one identical copy, which may be on the same drive, so check the **Drive** column.

To check one file, search for its name in **File Locator** across **All Databases**. A ⚠ marks a copy whose checksum differs from the first result.

### Find which drive a file is on

1. Open **File Locator** and leave the database menu set to **All Databases**.
2. Type the file name. Tick **Partial** if you know only part of it.
3. Click **Search**. The drives do not need to be connected.

To see where that drive is stored, look at its **Location** in **Drives**. You need to have [filled it in](#drives).

### Back up your databases

The databases are your only record of what the files should be, so back them up too.

1. Quit File Tracker.
2. Copy the folder `~/db/FileTracker` to another disk. In Finder, use **Go > Go to Folder** to open it.

---

## 4. Using the app

The screenshots show made-up sample drives.

### The window

![TreeView, with the sidebar on the left](../screenshots/treeview.png)

- **Sidebar:** click a section to open it. The app opens on TreeView.
- **Collapse the sidebar:** click the button at the left of the page header, or press ⌃⌘S.
- **Databases:** the folder in use is shown at the top right.
- **Refresh:** each section loads its lists when the app starts. Click **Refresh** to pick up later scans.

| Shortcut | Action |
|----------|--------|
| ⌘N | New window |
| ⌘W | Close window |
| ⌘Q | Quit |
| ⌃⌘S | Collapse or expand the sidebar |

You can scan in one window and browse in another. Do not scan the same database from two windows at once. If you close a window during a scan, you are asked whether to stop the scan first.

**Colors** mean the same thing everywhere: red for corrupt and error, yellow or gold for changed and missing, green for new.

### File Scanner

![File Scanner](../screenshots/file-scanner.png)

| Control | Use |
|---------|-----|
| **Volumes** | Connected drives. Click one to fill in Path and Database. The startup disk and Time Machine drives are not listed |
| **Path** | The folder to scan. You can type any folder |
| **Database** | The name of the record to compare with |
| **Verify Checksums**, **Update Database** | See [The two scan options](#the-two-scan-options) |
| **Workers** | How many files to process at once. Keep it at 1 for hard drives. Raise it to speed up checksum scans on SSDs |
| **Note** | Text saved with the run |
| **Start Scan**, **Stop** | Stopping saves the files checked so far as a run. Missing files are not checked for |

- **Scanning part of a drive:** type the folder in **Path** and the drive's usual name in **Database**. Only files in that folder are checked, including for missing files.
- **Use the same database name every time.** A different name starts a new record in which every file is NEW.

**Results** shows the totals, any warnings, and the path of the errors and corruption file if there is one.

#### Errors and corruption file

A run that finds errors or corrupt files also writes a text file in `~/data/file_tracker`, named after the time the scan started:

```
file_tracker-errors_and_corruption-2026-12-29-112156.txt
```

It gives the reason for each error, and the current and recorded size and checksum of each corrupt file. If there is nothing to report, no file is created.

### TreeView

Browse a drive's files as you would in Finder, whether or not the drive is connected.

**Choose what to see**

- **Drives:** click a drive to open it. To make room for long names, drag the divider beside the list. The app remembers the width.
- **Run:** **Current files** shows the record as it is now. Choose a run to see the files as that scan found them.
- **Show only:** limits the tree to one kind of file.

| Filter | Shows |
|--------|-------|
| **Unchanged**, **New**, **Modified** | Files with that result in the latest scan |
| **Deleted** | Files that went missing in the latest scan |
| **Missing** | Every file marked missing, whenever that happened |
| **Corrupt** | Every file marked corrupt |

- **Show Missing Files:** turn off to hide missing files.
- **Collapse All:** closes every folder.

**Read the tree**

- Folder rows show the totals and problems of everything inside them, such as *1 corrupt, 2 missing*.
- Click a column title to sort.
- A corrupt file's whole row is highlighted, and the folders containing it have red names.

**Work with a file**

- **Info** shows the selected file's details and checksum.
- **Show in Finder**, or a double-click, reveals the file if the drive is connected.
- Right-click for **Copy Name**, **Copy Path** and **Copy Checksum**.
- **Accept Current Contents** is for corrupt files you know are good. See [Respond to a corrupt file](#respond-to-a-corrupt-file).

### Summary

Shows the 10 most recent runs of a database.

![Summary](../screenshots/summary.png)

1. Choose a **Database**.
2. Click a run to see its totals under **Run Details**.

| Column | Counts |
|--------|--------|
| **Unch** | Unchanged files |
| **Chg** | Changed files: their modification date changed |
| **Corrupt** | Files that differ although their modification date did not change |
| **New**, **Miss**, **Ign**, **Err** | New, missing and ignored files, and errors |

The total under Run Details leaves out ignored files.

### Logs

Lists the result for every file in a run.

![Logs](../screenshots/logs.png)

1. Click a drive, then a run under **Scan Runs**. If your drive names are cut off, drag the divider beside the **Drives** list to widen it. The app remembers the width.
2. Choose a filter. Only one applies at a time.

| Control | Use |
|---------|-----|
| **Save Note** | Edit the note of any run, then click this |
| **Export** | Save the status and path of the filtered files as CSV |
| **Export Contents** | The same, with size, dates, owner and checksum |
| **Open in TreeView** | Browse this run as a folder tree |
| **Delete Selected Run** | Permanently delete the run and its log. The record of your files is not affected |

Right-click a line to copy the file's name, path or checksum.

### Drives

Keeps track of your drives and where you store them. A drive is added automatically by its first update scan.

![Drives](../screenshots/drives.png)

**To record where a drive is kept:** select it, type a **Location** such as `Cabinet 2, slot 4` and a **Description**, then click **Update**.

| Button | Use |
|--------|-----|
| **Add** | Add a drive you haven't scanned |
| **Update** | Save changes to the selected drive |
| **Rename** | Rename the drive and its database, keeping its history. Use the new name in File Scanner from then on |
| **Delete** | *Remove Drive Only* keeps the database. *Delete Drive and Database* permanently deletes the record and all its runs |
| **Update Mounted Drives** | Refresh the free space of connected drives |
| **Export to CSV** | Save the list of drives |
| **Export Contents** | Save the selected drive's file list |

**Last Checksum Scan** shows which drives are due for a full check. Click the column title to sort by it.

### File Locator

Finds a file in one database or all of them.

![File Locator](../screenshots/file-locator.png)

1. Choose **File Name** or **Checksum**.
2. Type what to look for. **Partial** matches part of a file name.
3. Choose a database, or **All Databases**, and click **Search**.

The **✓** column compares each result with the first one: ✓ means the checksums match and ⚠ means they differ.

### DupeFinder

Finds copies of files, on one drive or across several.

![DupeFinder](../screenshots/dupefinder.png)

| Mode | Finds |
|------|-------|
| **Search By File Name / Checksum** | Every copy of one file. In a name, `*` stands for any characters, as in `IMG_12*.jpg` |
| **All Files With Matching Names** | Every name that appears more than once. The contents may differ |
| **All Files With Matching Name + Checksum** | True duplicates: same name and same contents |

Choose the mode and the databases, then click **Find Duplicates**. File names are case-sensitive. Missing files are left out. DupeFinder only lists files; it never deletes them.

---

## 5. Using the command line

`file_tracker` runs the same scans from Terminal, using the same databases. It suits scripts and scheduled checks.

```bash
file_tracker -s source_path [-v] [-u] [-n note]
```

| Option | Meaning |
|--------|---------|
| `-s path` | Folder to scan (required) |
| `-v` | Verify checksums |
| `-u` | Update the database |
| `-n note` | Note to save with the run |

Unlike in the app, `-v` and `-u` are **off** unless you add them.

```bash
# Baseline or full check
file_tracker -s /Volumes/Archive -v -u -n "Monthly full check"

# Quick check
file_tracker -s /Volumes/Archive -n "Weekly quick check"
```

It prints one line of totals, a warning if files are corrupt, and the path of the errors and corruption file if there is one:

```
Total: 6 - Processed: 6 - New: 0 - Changed: 2 - Corrupt: 1 - Unchanged: 3 - Missing: 0 - Errors: 0
```

- **The database is named after the last folder in the path.** Scanning `/Volumes/Archive/Photos` uses a database called `Photos`, not `Archive`. To check part of a drive against its usual record, use the app.
- **The exit code is 0 even when problems are found.** In a script, check the totals or look for a new errors and corruption file. Code 1 means the scan could not start, and 130 means it was interrupted.
- If the folder doesn't exist, the command stops without changing anything.

---

## 6. Ignoring files

To skip files such as `.DS_Store`, list them in a text file named `.rsync-ignore` in your home folder, one pattern per line. If you use rsync, it can share the same file.

```
# System files
.DS_Store
._*
/.Spotlight-V100/
/.fseventsd/
```

| Pattern | Skips |
|---------|-------|
| `.DS_Store` | Anything with that name, in any folder |
| `*.tmp` | Names matching the wildcard |
| `Cache/` | Folders with that name, and everything in them |
| `/.Trashes/` | That folder at the top of the scanned folder only |

The list is read when the program starts, so reopen the app after editing it.

---

## 7. Where your data is kept

| What | Where |
|------|-------|
| Drive databases | `~/db/FileTracker/<database name>.db` |
| List of drives | `~/db/FileTracker/drives.db` |
| Errors and corruption files | `~/data/file_tracker/` |
| Widths of the Drives lists | `~/.config/file_tracker/settings.ini` |
| Ignore list | `~/.rsync-ignore` |

`~` is your home folder. To keep the databases elsewhere, set the `File_Tracker_DB_PATH` environment variable; see the [README](../../README.md#database-folder-file_tracker_db_path).

---

## 8. Troubleshooting

**The drive isn't in the Volumes list.**
Check that it appears in Finder, then click **Refresh**. The startup disk and Time Machine drives are never listed, but you can type a path yourself.

**"Could not read /Volumes/…" and no files were scanned.**
Either macOS blocked access or the drive isn't connected. Connect the drive, or check the privacy setting in [Allow access to external drives](#allow-access-to-external-drives), then scan again. The database was not changed.

**Every file is MISSING.**
The files were probably moved to another folder on the drive, or an older version of the app scanned the drive while it wasn't connected. If you didn't move them, restore the database from a [backup](#back-up-your-databases) before you scan again: an update scan would treat the files as NEW and replace their original checksums.

**Every file is NEW, but I've scanned this drive before.**
The **Database** name or the **Path** is different from last time. This also happens if the drive's name has changed, because files are recorded by full path.

**A file has no checksum.**
It was first recorded by a quick scan with *Update Database* on, or it is an ignored file. A [full check](#run-a-full-check) adds the checksum, except for ignored files.

**A file is still CORRUPT after I restored it.**
Run a full check; a quick scan can't confirm the contents. If it is still marked, the copy you restored doesn't match the original checksum either.

**A new scan or drive doesn't show up.**
Click **Refresh** in that section.

**The app's version**
is shown in **About**.
