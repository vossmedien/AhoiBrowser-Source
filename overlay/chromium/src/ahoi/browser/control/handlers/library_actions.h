// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_LIBRARY_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_LIBRARY_ACTIONS_H_

#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"
#include "base/uuid.h"

class Profile;

namespace ahoi::control::library_actions {

// WP-10 of docs/design/2026-10-29-mcp-control-surface.md: bookmarks, history
// and downloads as UI-free free functions.
//
// Bookmark ids are the identity the sidebar already uses: the node UUID plus its
// storage (`<uuid>/local` or `<uuid>/account`), because BookmarkModel UUIDs are
// only unique per storage. The permanent roots answer the aliases
// `bookmark_bar`, `other`, `mobile`, `account_bookmark_bar`, `account_other` and
// `account_mobile`; a missing `parentId` means `bookmark_bar`. Every mutation
// goes through BookmarkModel, which stays the only persistence and observer
// authority. Downloads use the profile's content::DownloadManager; history uses
// history::HistoryService.
//
// Revision and scope are server state (AC-06, AC-11) and never appear here.
struct BookmarkId {
  base::Uuid uuid;
  bool account = false;

  bool operator==(const BookmarkId&) const = default;
};

std::string FormatBookmarkId(const BookmarkId& id);
std::optional<BookmarkId> ParseBookmarkId(std::string_view text);

// `bookmark.list {parentId?}` -> `{bookmarks}` in model order, which is the
// order the sidebar shelf renders.
ControlResult ListBookmarks(Profile* profile, const ControlParams& params);

// `bookmark.create {title, url?, parentId?, index?, kind?}` ->
// `{ok, bookmarkId}`. `url` is required for a bookmark and limited to http,
// https and about:blank (security review R-13); a folder must not carry one.
ControlResult CreateBookmark(Profile* profile, const ControlParams& params);

// `bookmark.move {bookmarkId, index, parentId?}` -> `{ok}`. `index` keeps
// BookmarkModel::Move() semantics: insert before the child that is at that index
// right now.
ControlResult MoveBookmark(Profile* profile, const ControlParams& params);

// `bookmark.delete {bookmarkId}` -> `{ok}`. The schema does not require
// `confirm` for this tool (docs/CONTROL.md gap 9 records the difference to the
// plan's confirmation list), so none is demanded here.
ControlResult DeleteBookmark(Profile* profile, const ControlParams& params);

// `history.search {query?, from?, to?, limit?}` -> `{entries}`.
//
// HistoryService::QueryHistory() is asynchronous, so this call waits on a nested
// run loop bounded by a fixed budget — the same pattern page_actions uses for
// DevTools round trips. When the backend does not answer within the budget the
// call reports `job_failed` instead of hanging. `from`/`to` accept the schema's
// UTC form only; the optional `transition` member is omitted because
// history::QueryResults carries no transition.
// Answers through `done` on the UI sequence; the history backend is
// asynchronous and the UI thread must not block.
void SearchHistory(Profile* profile, const ControlParams& params,
                   DeferredCompletion done);

// `history.delete {confirm, url | from+to}` -> `{ok, deleted}`. `deleted` is the
// number of visits counted immediately before the deletion: every visit of a
// URL, or the visible visits of a window, whose redirect sources Chromium also
// removes without counting them. Asynchronous, like `history.search`.
void DeleteHistory(Profile* profile,
                   const ControlParams& params,
                   DeferredCompletion done);
// The parameter contract of `history.delete`, checked before any history work.
ControlResult ValidateHistoryDelete(const ControlParams& params);

// `download.list` -> `{downloads}` from the profile's DownloadManager.
ControlResult ListDownloads(Profile* profile, const ControlParams& params);

// `download.pause|resume|cancel|open {downloadId}`. `open` reports the file path
// it handed to the platform.
ControlResult PauseDownload(Profile* profile, const ControlParams& params);
ControlResult ResumeDownload(Profile* profile, const ControlParams& params);
ControlResult CancelDownload(Profile* profile, const ControlParams& params);
ControlResult OpenDownload(Profile* profile, const ControlParams& params);

}  // namespace ahoi::control::library_actions

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_LIBRARY_ACTIONS_H_
