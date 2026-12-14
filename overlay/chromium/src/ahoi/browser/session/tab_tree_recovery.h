// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_TAB_TREE_RECOVERY_H_
#define AHOI_BROWSER_SESSION_TAB_TREE_RECOVERY_H_

#include <vector>

#include "base/files/file_path.h"

namespace ahoi::session {

// All operations run before the database is opened for writing. A corrupt
// source is quarantined by rename, never deleted. Newer schemas and filesystem
// failures require the caller to keep persistence disabled.
enum class TabTreeRecoveryResult {
  kNotNeeded,
  kRestored,
  kNoUsableBackup,
  kTooNewSchema,
  kFilesystemError,
};

struct TabTreeRecoveryNotice {
  TabTreeRecoveryResult result = TabTreeRecoveryResult::kNotNeeded;
  int age_days = 0;
};

// Keeps a verified copy in `Ahoi Tab Tree Recovery/`. At most one copy is
// written per calendar day and only the three newest copies are retained.
bool SaveTabTreeRecoveryPoint(const base::FilePath& verified_copy,
                              const base::FilePath& database_path);

// Newest first, so a failed copy never hides the preceding good snapshot.
std::vector<base::FilePath> TabTreeRecoveryPoints(
    const base::FilePath& database_path);

// Diagnose only a disposable copy after the normal load failed. An unknown
// SQLite failure (I/O, full disk, migration) never authorizes replacement.
enum class FailedTreeInspection { kCorrupt, kTooNew, kIndeterminate };
FailedTreeInspection InspectFailedTree(const base::FilePath& copy);

// Moves an unreadable database aside before opening a backup. It never moves a
// database that `is_too_new` identified, because that file belongs to a newer
// Ahoi build. `backup_path` must be a previously verified recovery point.
TabTreeRecoveryResult RestoreTabTreeRecoveryPoint(
    const base::FilePath& database_path,
    const base::FilePath& backup_path,
    bool is_too_new);

}  // namespace ahoi::session

#endif  // AHOI_BROWSER_SESSION_TAB_TREE_RECOVERY_H_
