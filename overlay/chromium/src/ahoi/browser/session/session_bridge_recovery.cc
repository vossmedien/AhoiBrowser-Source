// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/session_bridge.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "ahoi/browser/session/tab_tree_recovery.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"

namespace ahoi {
namespace {

enum class SnapshotStatus { kValid, kInvalidGraph, kFailed };

SnapshotStatus ReadSnapshot(
    const base::FilePath& copy,
    tab_tree::TabTreeStore::PersistenceSnapshot* snapshot) {
  using Store = tab_tree::TabTreeStore;
  Store store;
  std::vector<tab_tree::Workspace> workspaces;
  if (!store.Initialize(copy) ||
      store.GetWorkspaces(&workspaces) != Store::Result::kOk ||
      workspaces.empty() ||
      store.ExportPersistenceSnapshot(snapshot) != Store::Result::kOk) {
    return SnapshotStatus::kFailed;
  }
  // Export validates row syntax. Replacing into a fresh store also checks the
  // complete graph, including parent/workspace references and folder cycles.
  Store verifier;
  if (!verifier.InitializeInMemory()) {
    return SnapshotStatus::kFailed;
  }
  const auto result = verifier.ReplacePersistenceSnapshot(*snapshot);
  if (result == Store::Result::kInvalidArgument || result == Store::Result::kCycle) {
    return SnapshotStatus::kInvalidGraph;
  }
  return result == Store::Result::kOk ? SnapshotStatus::kValid
                                       : SnapshotStatus::kFailed;
}

}  // namespace

// static
SessionBridge::TabTreeLoadResult SessionBridge::LoadTabTreeSnapshot(
    const base::FilePath& path) {
  const bool missing = !base::PathExists(path);
  // A crash between quarantine and installation can leave the primary absent.
  // Never create a default tree over retained recovery data.
  if (missing && session::TabTreeRecoveryPoints(path).empty()) {
    return {.status = TabTreeLoadStatus::kMissing};
  }
  base::File::Info source_info;
  if (!missing && (!base::GetFileInfo(path, &source_info) ||
                   source_info.is_directory)) {
    return {.status = TabTreeLoadStatus::kFailed};
  }
  const bool source_is_empty = missing || source_info.size == 0;
  base::ScopedTempDir inspection_directory;
  if (!inspection_directory.CreateUniqueTempDirUnderPath(path.DirName())) {
    return {.status = TabTreeLoadStatus::kFailed};
  }
  const base::FilePath inspected_copy =
      inspection_directory.GetPath().AppendASCII("source.sqlite");
  if (!source_is_empty && !base::CopyFile(path, inspected_copy)) {
    return {.status = TabTreeLoadStatus::kFailed};
  }
  for (const char* suffix : {"-wal", "-shm", "-journal"}) {
    const base::FilePath suffix_path = base::FilePath::FromUTF8Unsafe(suffix);
    const base::FilePath source(path.value() + suffix_path.value());
    const base::FilePath copy(inspected_copy.value() + suffix_path.value());
    if (!source_is_empty && base::PathExists(source) &&
        !base::CopyFile(source, copy)) {
      return {.status = TabTreeLoadStatus::kFailed};
    }
  }
  tab_tree::TabTreeStore::PersistenceSnapshot snapshot;
  using Recovery = session::TabTreeRecoveryResult;
  if (!source_is_empty) {
    const auto status = ReadSnapshot(inspected_copy, &snapshot);
    if (status == SnapshotStatus::kValid) {
      // The closed inspection database includes any replayed journal.
      session::SaveTabTreeRecoveryPoint(inspected_copy, path);
      return {.status = TabTreeLoadStatus::kLoaded,
              .snapshot = std::move(snapshot)};
    }
    if (status == SnapshotStatus::kFailed) {
      const auto diagnosis = session::InspectFailedTree(inspected_copy);
      if (diagnosis == session::FailedTreeInspection::kTooNew) {
        return {.status = TabTreeLoadStatus::kFailed,
                .notice = {.result = Recovery::kTooNewSchema}};
      }
      if (diagnosis != session::FailedTreeInspection::kCorrupt) {
        return {.status = TabTreeLoadStatus::kFailed};
      }
    }
  }

  base::FilePath verified;
  int age_days = 0;
  for (const auto& backup : session::TabTreeRecoveryPoints(path)) {
    base::File::Info info;
    if (!base::GetFileInfo(backup, &info) || info.size <= 0) {
      continue;
    }
    const auto copy = inspection_directory.GetPath().Append(backup.BaseName());
    if (!base::CopyFile(backup, copy)) {
      // A permissions or space failure must not trigger an empty bootstrap.
      return {.status = TabTreeLoadStatus::kFailed};
    }
    if (ReadSnapshot(copy, &snapshot) == SnapshotStatus::kValid) {
      verified = copy;
      age_days = std::max(0, (base::Time::Now() - info.last_modified).InDays());
      break;
    }
  }
  if (missing && verified.empty()) {
    return {.status = TabTreeLoadStatus::kFailed};
  }
  const auto result = session::RestoreTabTreeRecoveryPoint(
      path, verified, /*is_too_new=*/false);
  if (result != Recovery::kRestored) {
    return {.status = result == Recovery::kNoUsableBackup
                          ? TabTreeLoadStatus::kMissing
                          : TabTreeLoadStatus::kFailed,
            .notice = {.result = result}};
  }
  return {.status = TabTreeLoadStatus::kLoaded,
          .notice = {.result = result, .age_days = age_days},
          .snapshot = std::move(snapshot)};
}

}  // namespace ahoi
