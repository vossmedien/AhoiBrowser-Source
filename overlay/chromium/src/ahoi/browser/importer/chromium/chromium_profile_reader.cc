// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/chromium/chromium_profile_reader.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/memory/raw_ref.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/gurl.h"

namespace ahoi::importer::chromium {

namespace {

constexpr int64_t kMaxBookmarksFileBytes = 64 * 1024 * 1024;
constexpr int64_t kMaxHistoryFileBytes = 2LL * 1024 * 1024 * 1024;
constexpr int kMaxBookmarkDepth = 64;

using user_data_importer::ImportedBookmarkEntry;

bool IsImportableUrl(const GURL& url) {
  return url.is_valid() &&
         (url.SchemeIsHTTPOrHTTPS() || url.SchemeIs("ftp") ||
          url.SchemeIsFile());
}

// Chromium stores times as decimal microseconds since 1601 (Windows epoch).
base::Time ParseChromiumTime(const std::string* value) {
  int64_t microseconds = 0;
  if (!value || !base::StringToInt64(*value, &microseconds) ||
      microseconds <= 0) {
    return base::Time();
  }
  return base::Time::FromDeltaSinceWindowsEpoch(
      base::Microseconds(microseconds));
}

class BookmarkCollector {
 public:
  explicit BookmarkCollector(std::vector<ImportedBookmarkEntry>* entries)
      : entries_(*entries) {}

  void VisitRoot(const base::DictValue* root, bool in_toolbar,
                 bool name_is_path) {
    if (!root) {
      return;
    }
    std::vector<std::u16string> path;
    if (name_is_path) {
      const std::string* name = root->FindString("name");
      path.push_back(base::UTF8ToUTF16(name ? *name : std::string()));
    }
    VisitChildren(*root, in_toolbar, path, /*depth=*/0);
  }

 private:
  void VisitChildren(const base::DictValue& folder,
                     bool in_toolbar,
                     const std::vector<std::u16string>& path,
                     int depth) {
    const base::ListValue* children = folder.FindList("children");
    if (!children || depth > kMaxBookmarkDepth) {
      return;
    }
    for (const base::Value& child_value : *children) {
      if (entries_->size() >= internal::kMaxBookmarkEntries) {
        return;
      }
      const base::DictValue* child = child_value.GetIfDict();
      const std::string* type = child ? child->FindString("type") : nullptr;
      if (!type) {
        continue;
      }
      const std::string* name = child->FindString("name");
      const std::u16string title =
          base::UTF8ToUTF16(name ? *name : std::string());
      if (*type == "url") {
        const std::string* spec = child->FindString("url");
        const GURL url(spec ? *spec : std::string());
        if (!IsImportableUrl(url)) {
          continue;
        }
        ImportedBookmarkEntry entry;
        entry.in_toolbar = in_toolbar;
        entry.is_folder = false;
        entry.url = url;
        entry.path = path;
        entry.title = title;
        entry.creation_time =
            ParseChromiumTime(child->FindString("date_added"));
        entries_->push_back(std::move(entry));
      } else if (*type == "folder") {
        const base::ListValue* grandchildren = child->FindList("children");
        if (!grandchildren || grandchildren->empty()) {
          ImportedBookmarkEntry entry;
          entry.in_toolbar = in_toolbar;
          entry.is_folder = true;
          entry.path = path;
          entry.title = title;
          entry.creation_time =
              ParseChromiumTime(child->FindString("date_added"));
          entries_->push_back(std::move(entry));
          continue;
        }
        std::vector<std::u16string> child_path = path;
        child_path.push_back(title);
        VisitChildren(*child, in_toolbar, child_path, depth + 1);
      }
    }
  }

  const base::raw_ref<std::vector<ImportedBookmarkEntry>> entries_;
};

constexpr auto kHistoryFiles = std::to_array<const char*>(
    {"History", "History-journal", "History-wal"});

// Size and modification time of every History file; absent files count.
std::vector<std::optional<base::File::Info>> HistoryStamps(
    const base::FilePath& profile_dir) {
  std::vector<std::optional<base::File::Info>> stamps;
  for (const char* name : kHistoryFiles) {
    base::File::Info info;
    stamps.push_back(base::GetFileInfo(profile_dir.Append(name), &info)
                         ? std::optional<base::File::Info>(info)
                         : std::nullopt);
  }
  return stamps;
}

bool SameStamps(const std::vector<std::optional<base::File::Info>>& a,
                const std::vector<std::optional<base::File::Info>>& b) {
  return std::ranges::equal(
      a, b, [](const std::optional<base::File::Info>& x,
               const std::optional<base::File::Info>& y) {
        return x.has_value() == y.has_value() &&
               (!x || (x->size == y->size &&
                       x->last_modified == y->last_modified));
      });
}

// Copies History with its rollback journal or write-ahead log (in WAL mode
// recent visits live only in History-wal). A running source browser may
// write or checkpoint between the copies, which would pair WAL frames with
// stale pages, so the copy only counts when no source file changed during
// it. Bounded retries; a source that never settles yields no history
// instead of a mixed snapshot.
bool CopyHistorySnapshot(const base::FilePath& profile_dir,
                         const base::FilePath& copy_dir) {
  constexpr int kAttempts = 3;
  for (int attempt = 0; attempt < kAttempts; ++attempt) {
    const auto before = HistoryStamps(profile_dir);
    bool copied = true;
    for (const char* name : kHistoryFiles) {
      const base::FilePath source = profile_dir.Append(name);
      const base::FilePath target = copy_dir.Append(name);
      base::DeleteFile(target);
      if (!base::PathExists(source)) {
        continue;
      }
      if (base::IsLink(source) || !base::CopyFile(source, target)) {
        copied = false;
        break;
      }
    }
    if (copied && SameStamps(before, HistoryStamps(profile_dir))) {
      return true;
    }
  }
  return false;
}

}  // namespace

namespace internal {

std::vector<ImportedBookmarkEntry> ParseChromiumBookmarks(
    std::string_view json) {
  std::vector<ImportedBookmarkEntry> entries;
  std::optional<base::DictValue> root =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const base::DictValue* roots = root ? root->FindDict("roots") : nullptr;
  if (!roots) {
    return entries;
  }
  BookmarkCollector collector(&entries);
  collector.VisitRoot(roots->FindDict("bookmark_bar"), /*in_toolbar=*/true,
                      /*name_is_path=*/true);
  collector.VisitRoot(roots->FindDict("other"), /*in_toolbar=*/false,
                      /*name_is_path=*/false);
  collector.VisitRoot(roots->FindDict("synced"), /*in_toolbar=*/false,
                      /*name_is_path=*/true);
  return entries;
}

}  // namespace internal

std::vector<ImportedBookmarkEntry> ReadChromiumBookmarks(
    const base::FilePath& profile_dir) {
  // A signed-in profile keeps account bookmarks in a second store that the
  // browser shows alongside the local one.
  std::vector<ImportedBookmarkEntry> entries;
  for (const char* name : {"Bookmarks", "AccountBookmarks"}) {
    const base::FilePath path = profile_dir.Append(name);
    std::optional<int64_t> size = base::GetFileSize(path);
    std::string json;
    if (!size.has_value() || *size > kMaxBookmarksFileBytes ||
        base::IsLink(path) || !base::ReadFileToString(path, &json)) {
      continue;
    }
    for (ImportedBookmarkEntry& entry :
         internal::ParseChromiumBookmarks(json)) {
      if (entries.size() >= internal::kMaxBookmarkEntries) {
        return entries;
      }
      entries.push_back(std::move(entry));
    }
  }
  return entries;
}

std::vector<user_data_importer::ImporterURLRow> ReadChromiumHistory(
    const base::FilePath& profile_dir) {
  std::vector<user_data_importer::ImporterURLRow> rows;
  const base::FilePath source = profile_dir.Append("History");
  std::optional<int64_t> size = base::GetFileSize(source);
  base::ScopedTempDir copy_dir;
  if (!size.has_value() || *size > kMaxHistoryFileBytes ||
      base::IsLink(source) || !copy_dir.CreateUniqueTempDir()) {
    return rows;
  }
  if (!CopyHistorySnapshot(profile_dir, copy_dir.GetPath())) {
    return rows;
  }
  const base::FilePath copy = copy_dir.GetPath().Append("History");

  sql::Database database(sql::DatabaseOptions(), "AhoiChromiumImport");
  database.set_error_callback(
      base::BindRepeating([](int /*error*/, sql::Statement* /*statement*/) {}));
  if (!database.Open(copy)) {
    return rows;
  }
  sql::Statement statement(database.GetUniqueStatement(
      "SELECT url, title, visit_count, typed_count, last_visit_time "
      "FROM urls WHERE hidden = 0 AND last_visit_time > 0 "
      "ORDER BY last_visit_time DESC LIMIT ?"));
  if (!statement.is_valid()) {
    return rows;
  }
  statement.BindInt64(0, static_cast<int64_t>(internal::kMaxHistoryRows));
  while (statement.Step()) {
    const GURL url(statement.ColumnString(0));
    if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
      continue;
    }
    user_data_importer::ImporterURLRow row(url);
    row.title = statement.ColumnString16(1);
    row.visit_count = std::max(1, statement.ColumnInt(2));
    row.typed_count = std::max(0, statement.ColumnInt(3));
    row.last_visit = base::Time::FromDeltaSinceWindowsEpoch(
        base::Microseconds(statement.ColumnInt64(4)));
    row.hidden = false;
    rows.push_back(std::move(row));
  }
  return rows;
}

}  // namespace ahoi::importer::chromium
