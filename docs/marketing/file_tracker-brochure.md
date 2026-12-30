# Are the files on your archive drives still the files you put there?

File Tracker is a free Mac app that finds silently damaged files on your external drives and archives, while you still have a good copy to restore.

![File Tracker showing one corrupt photo among 333 files](../screenshots/treeview.png)

## How it works

1. **Record.** Scan a drive once. File Tracker stores the size, date and SHA-256 checksum of every file: a fingerprint of its contents.
2. **Verify.** Scan the drive again whenever you like. A full check reads every file and compares it with its fingerprint.
3. **Recover.** See exactly which file is damaged, find an identical copy on another drive, and restore it.

## Damage that doesn't show

Drives lose data quietly. A photo can be damaged on the disk and keep its name, its size and its date, so nothing looks wrong until the day you open it. By then the damaged file may have replaced the good one in your backups.

File Tracker tells the difference between a file you **changed** and a file that went **bad**. If the contents are different but the date is not, nothing wrote to the file in the normal way, and it is marked corrupt.

![Summary counts changed and corrupt files separately](../screenshots/summary.png)

## What you can do

### Find the damaged file

Browse each drive like a Finder window. Damaged files stand out in red, along with the folders they are in.

### Find a good copy

DupeFinder searches all your recorded drives for an identical file, by checksum.

### Search drives on the shelf

Look for any file by name, on every drive you have scanned. The drives don't need to be connected.

### Know where each drive is

Note where every drive is stored, and see when it last had a full check.

### Look back

Every scan is saved with its totals, your note and a result for each file. Export the file results as CSV.

### Check quickly or thoroughly

A quick scan compares sizes and dates. A full scan reads every byte.

## Made for people who keep things

Photographers, videographers, families and anyone with a shelf of drives.

- **It only reads the files it scans.** It never changes, moves or deletes them.
- **Your records stay on your Mac.** There is no account and no subscription.
- **It is open source,** under the MIT License.

File Tracker finds damage; it does not repair or back up files. Keep a second copy of anything you can't replace.

## Get File Tracker

Free download: [github.com/dmetzger57/file_tracker](https://github.com/dmetzger57/file_tracker/releases/latest)

For Apple silicon Macs with macOS 27.3 or later. The app isn't notarized by Apple, so the first time you open it, go to System Settings > Privacy & Security and click Open Anyway.
