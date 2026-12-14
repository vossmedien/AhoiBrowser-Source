// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/tab_tree_recovery.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/strings/stringprintf.h"
#include "base/time/time.h"
#include "sql/database.h"
#include "sql/meta_table.h"
#include "sql/sqlite_result_code.h"

namespace ahoi::session {
namespace {

constexpr char kRecoveryDirectory[] = "Ahoi Tab Tree Recovery";

base::FilePath RecoveryDirectory(const base::FilePath& database_path) {
  return database_path.DirName().AppendASCII(kRecoveryDirectory);
}

std::string Timestamp(bool include_time) {
  base::Time::Exploded local;
  base::Time::Now().LocalExplode(&local);
  if (include_time) {
    return base::StringPrintf("%04d%02d%02d-%02d%02d%02d", local.year,
                              local.month, local.day_of_month, local.hour,
                              local.minute, local.second);
  }
  return base::StringPrintf("%04d%02d%02d", local.year, local.month,
                            local.day_of_month);
}

base::FilePath RecoveryPoint(const base::FilePath& database_path) {
  return RecoveryDirectory(database_path)
      .AppendASCII("good-" + Timestamp(false) + ".sqlite");
}

std::vector<base::FilePath> RecoveryPoints(const base::FilePath& database_path) {
  std::vector<base::FilePath> files;
  base::FileEnumerator enumerator(RecoveryDirectory(database_path), false,
                                  base::FileEnumerator::FILES,
                                  FILE_PATH_LITERAL("good-*.sqlite"));
  for (base::FilePath path = enumerator.Next(); !path.empty();
       path = enumerator.Next()) {
    const std::string name = path.BaseName().MaybeAsASCII();
    if (name.size() == 20 && name.find_first_not_of("0123456789", 5) == 13 &&
        !base::IsLink(path)) {
      files.push_back(std::move(path));
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

}  // namespace

bool SaveTabTreeRecoveryPoint(const base::FilePath& verified_copy,
                              const base::FilePath& database_path) {
  if (base::GetFileSize(verified_copy).value_or(0) <= 0 ||
      !base::CreateDirectory(RecoveryDirectory(database_path))) {
    return false;
  }
  const base::FilePath point = RecoveryPoint(database_path);
  // A successful load may happen many times per day. Preserve the first good
  // copy, which is the useful state if a later write corrupts the store.
  if (!base::PathExists(point)) {
    base::FilePath temporary;
    if (!base::CreateTemporaryFileInDir(RecoveryDirectory(database_path),
                                        &temporary) ||
        !base::CopyFile(verified_copy, temporary) ||
        !base::Move(temporary, point)) {
      if (!temporary.empty()) {
        base::DeleteFile(temporary);
      }
      return false;
    }
  }
  std::vector<base::FilePath> points = RecoveryPoints(database_path);
  while (points.size() > 3) {
    // These are independently verified recovery copies. The live database and
    // every unreadable quarantine are intentionally outside this directory.
    if (!base::DeleteFile(points.front())) {
      return false;
    }
    points.erase(points.begin());
  }
  return true;
}

std::vector<base::FilePath> TabTreeRecoveryPoints(
    const base::FilePath& database_path) {
  std::vector<base::FilePath> points = RecoveryPoints(database_path);
  std::reverse(points.begin(), points.end());
  return points;
}

FailedTreeInspection InspectFailedTree(const base::FilePath& copy) {
  using Result = FailedTreeInspection;
  Result diagnosis = Result::kIndeterminate;
  sql::Database database(sql::DatabaseOptions(), "AhoiTabTreeRecovery");
  database.set_error_callback(base::BindRepeating(
      [](Result* result, int error, sql::Statement*) {
        const auto code = sql::ToPrimaryResultCode(sql::ToSqliteResultCode(error));
        if (code == sql::SqliteResultCode::kCorrupt ||
            code == sql::SqliteResultCode::kNotADatabase) {
          *result = Result::kCorrupt;
        }
      },
      &diagnosis));
  if (!database.Open(copy)) {
    return diagnosis;
  }
  sql::MetaTable meta;
  constexpr int version = tab_tree::TabTreeStore::kCurrentSchemaVersion;
  if (meta.Init(&database, version, version) &&
      (meta.GetVersionNumber() > version ||
       meta.GetCompatibleVersionNumber() > version)) {
    return Result::kTooNew;
  }
  std::vector<std::string> messages;
  if (database.FullIntegrityCheck(&messages) && !messages.empty() &&
      (messages.size() != 1 || messages.front() != "ok")) {
    return Result::kCorrupt;
  }
  return diagnosis;
}

TabTreeRecoveryResult RestoreTabTreeRecoveryPoint(
    const base::FilePath& database_path,
    const base::FilePath& backup_path,
    bool is_too_new) {
  if (is_too_new)
    return TabTreeRecoveryResult::kTooNewSchema;
  // Stage a complete copy on the same volume before moving the original.
  base::ScopedTempDir staging;
  base::FilePath staged;
  if (!backup_path.empty()) {
    if (base::GetFileSize(backup_path).value_or(0) <= 0 ||
        !staging.CreateUniqueTempDirUnderPath(database_path.DirName())) {
      return TabTreeRecoveryResult::kFilesystemError;
    }
    staged = staging.GetPath().Append(database_path.BaseName());
    if (!base::CopyFile(backup_path, staged)) {
      return TabTreeRecoveryResult::kFilesystemError;
    }
  }
  base::FilePath quarantine_directory;
  const auto prefix = base::FilePath::FromUTF8Unsafe(
      "Ahoi Tab Tree Unreadable-" + Timestamp(true) + "-");
  if (!base::CreateTemporaryDirInDir(database_path.DirName(), prefix.value(),
                                     &quarantine_directory)) {
    return TabTreeRecoveryResult::kFilesystemError;
  }
  const base::FilePath quarantined =
      quarantine_directory.Append(database_path.BaseName());
  // The fresh directory is allocated exclusively before moving the source.
  // This preserves every original byte without a timestamp collision.
  if (base::PathExists(database_path) &&
      !base::Move(database_path, quarantined)) {
    return TabTreeRecoveryResult::kFilesystemError;
  }
  for (const char* suffix : {"-wal", "-shm", "-journal"}) {
    const base::FilePath suffix_path = base::FilePath::FromUTF8Unsafe(suffix);
    const base::FilePath source(database_path.value() + suffix_path.value());
    const base::FilePath destination(quarantined.value() + suffix_path.value());
    if (base::PathExists(source) && !base::Move(source, destination)) {
      // The primary file is already safely quarantined. Do not restore over a
      // surviving WAL because SQLite could replay it into the restored copy.
      return TabTreeRecoveryResult::kFilesystemError;
    }
  }
  if (staged.empty()) {
    return TabTreeRecoveryResult::kNoUsableBackup;
  }
  if (!base::ReplaceFile(staged, database_path, nullptr)) {
    // Keep the restored target absent rather than replacing the quarantine.
    // The retained bytes remain the authoritative recovery input.
    return TabTreeRecoveryResult::kFilesystemError;
  }
  return TabTreeRecoveryResult::kRestored;
}

}  // namespace ahoi::session
