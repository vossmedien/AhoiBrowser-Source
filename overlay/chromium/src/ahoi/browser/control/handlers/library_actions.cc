// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/library_actions.h"
#include "ahoi/browser/control/control_protocol.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/files/file_path.h"
#include "base/location.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/bookmark_uuids.h"
#include "components/bookmarks/common/bookmark_metrics.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_manager.h"
#include "url/gurl.h"

namespace ahoi::control::library_actions {
namespace {

using bookmarks::BookmarkModel;
using bookmarks::BookmarkNode;

constexpr size_t kMaxBookmarkTitleBytes = 200;

bool IsRootAlias(std::string_view text) {
  return text == "bookmark_bar" || text == "other" || text == "mobile" ||
         text == "account_bookmark_bar" || text == "account_other" ||
         text == "account_mobile";
}

bool IsAddressableBookmarkId(std::string_view text) {
  return IsRootAlias(text) || ParseBookmarkId(text).has_value();
}

const BookmarkNode* ResolveRootAlias(BookmarkModel* model,
                                     std::string_view text) {
  if (text == "bookmark_bar") {
    return model->bookmark_bar_node();
  }
  if (text == "other") {
    return model->other_node();
  }
  if (text == "mobile") {
    return model->mobile_node();
  }
  if (text == "account_bookmark_bar") {
    return model->account_bookmark_bar_node();
  }
  if (text == "account_other") {
    return model->account_other_node();
  }
  if (text == "account_mobile") {
    return model->account_mobile_node();
  }
  return nullptr;
}

bool IsAccountNode(const BookmarkModel* model, const BookmarkNode* node) {
  return model->GetNodeByUuid(
             node->uuid(),
             BookmarkModel::NodeTypeForUuidLookup::kAccountNodes) == node;
}

const BookmarkNode* LookupNode(BookmarkModel* model, std::string_view text) {
  if (IsRootAlias(text)) {
    return ResolveRootAlias(model, text);
  }
  const std::optional<BookmarkId> id = ParseBookmarkId(text);
  if (!id) {
    return nullptr;
  }
  return model->GetNodeByUuid(
      id->uuid,
      id->account
          ? BookmarkModel::NodeTypeForUuidLookup::kAccountNodes
          : BookmarkModel::NodeTypeForUuidLookup::kLocalOrSyncableNodes);
}

// The address of `parent` for a child's `parentId`. Permanent folders answer
// their alias, so the value can be passed straight back as `parentId`.
std::string ParentAddress(const BookmarkModel* model,
                          const BookmarkNode* parent) {
  if (parent == model->bookmark_bar_node()) {
    return "bookmark_bar";
  }
  if (parent == model->other_node()) {
    return "other";
  }
  if (parent == model->mobile_node()) {
    return "mobile";
  }
  if (parent == model->account_bookmark_bar_node()) {
    return "account_bookmark_bar";
  }
  if (parent == model->account_other_node()) {
    return "account_other";
  }
  if (parent == model->account_mobile_node()) {
    return "account_mobile";
  }
  return FormatBookmarkId(
      BookmarkId{parent->uuid(), IsAccountNode(model, parent)});
}

bool IsAncestorOf(const BookmarkNode* candidate, const BookmarkNode* node) {
  for (const BookmarkNode* cursor = node; cursor; cursor = cursor->parent()) {
    if (cursor == candidate) {
      return true;
    }
  }
  return false;
}

ControlResult LookupFailure(std::string_view text, std::string_view what) {
  if (!IsAddressableBookmarkId(text)) {
    return ControlResult::Error(
        "invalid_params", std::string(what) + " '" + std::string(text) +
                              "' is not a bookmark id or a permanent folder");
  }
  return ControlResult::Error("not_found", std::string(what) + " '" +
                                               std::string(text) +
                                               "' does not exist");
}

BookmarkModel* GetLoadedBookmarkModel(Profile* profile, ControlResult* error) {
  if (!profile) {
    *error = ControlResult::Error("internal", "profile is unavailable");
    return nullptr;
  }
  BookmarkModel* model = BookmarkModelFactory::GetForBrowserContext(profile);
  if (!model) {
    *error = ControlResult::Error("internal", "bookmark model is unavailable");
    return nullptr;
  }
  // Before the model finishes loading, permanent folders are absent and a
  // mutation would be replayed onto the loaded tree.
  if (!model->loaded()) {
    *error =
        ControlResult::Error("conflict", "bookmark model is still loading");
    return nullptr;
  }
  return model;
}

int ClampToJsonInt(int64_t value) {
  return static_cast<int>(
      std::clamp<int64_t>(value, 0, std::numeric_limits<int>::max()));
}

std::string_view DownloadStateName(const download::DownloadItem& item) {
  if (item.IsPaused()) {
    return "paused";
  }
  switch (item.GetState()) {
    case download::DownloadItem::IN_PROGRESS:
      return "in_progress";
    case download::DownloadItem::COMPLETE:
      return "completed";
    case download::DownloadItem::CANCELLED:
      return "cancelled";
    case download::DownloadItem::INTERRUPTED:
      return "interrupted";
    case download::DownloadItem::MAX_DOWNLOAD_STATE:
      break;
  }
  return "interrupted";
}

content::DownloadManager* GetDownloadManager(Profile* profile,
                                             ControlResult* error) {
  if (!profile) {
    *error = ControlResult::Error("internal", "profile is unavailable");
    return nullptr;
  }
  content::DownloadManager* manager = profile->GetDownloadManager();
  if (!manager) {
    *error =
        ControlResult::Error("internal", "download manager is unavailable");
  }
  return manager;
}

bool ParseDownloadId(const ControlParams& params,
                     uint32_t* id,
                     ControlResult* error) {
  const std::string* text = params.FindString("downloadId");
  if (!text || text->empty()) {
    *error = ControlResult::Error("invalid_params", "downloadId is required");
    return false;
  }
  if (!base::StringToUint(*text, id)) {
    *error = ControlResult::Error("invalid_params",
                                  "downloadId must be a decimal number");
    return false;
  }
  return true;
}

download::DownloadItem* FindDownload(content::DownloadManager* manager,
                                     uint32_t id) {
  content::DownloadManager::DownloadVector downloads;
  manager->GetAllDownloads(&downloads);
  for (download::DownloadItem* item : downloads) {
    if (item && item->GetId() == id) {
      return item;
    }
  }
  return nullptr;
}

}  // namespace

std::string FormatBookmarkId(const BookmarkId& id) {
  return id.uuid.AsLowercaseString() + (id.account ? "/account" : "/local");
}

std::optional<BookmarkId> ParseBookmarkId(std::string_view text) {
  const size_t separator = text.rfind('/');
  if (separator == std::string_view::npos || separator + 1 >= text.size()) {
    return std::nullopt;
  }
  const std::string_view suffix = text.substr(separator + 1);
  if (suffix != "local" && suffix != "account") {
    return std::nullopt;
  }
  const base::Uuid uuid = base::Uuid::ParseLowercase(text.substr(0, separator));
  // The invisible root holds the permanent folders. BookmarkModel guards it with
  // DCHECKs only, so nothing a client names may resolve to it.
  if (!uuid.is_valid() || uuid.AsLowercaseString() == bookmarks::kRootNodeUuid) {
    return std::nullopt;
  }
  return BookmarkId{uuid, suffix == "account"};
}

ControlResult ListBookmarks(Profile* profile, const ControlParams& params) {
  ControlResult error;
  BookmarkModel* model = GetLoadedBookmarkModel(profile, &error);
  if (!model) {
    return error;
  }
  const BookmarkNode* parent = model->bookmark_bar_node();
  if (const std::string* parent_id = params.FindString("parentId")) {
    parent = LookupNode(model, *parent_id);
    if (!parent) {
      return LookupFailure(*parent_id, "parentId");
    }
    if (!parent->is_folder()) {
      return ControlResult::Error("invalid_params", "parentId is not a folder");
    }
  }
  if (!parent) {
    return ControlResult::Error("not_found", "bookmark bar is unavailable");
  }
  base::ListValue items;
  for (size_t index = 0; index < parent->children().size(); ++index) {
    const BookmarkNode* child = parent->children()[index].get();
    base::DictValue entry;
    entry.Set("id",
              FormatBookmarkId(
                  BookmarkId{child->uuid(), IsAccountNode(model, child)}));
    entry.Set("kind", child->is_folder() ? "folder" : "bookmark");
    entry.Set("title", base::UTF16ToUTF8(child->GetTitle()));
    if (child->is_url()) {
      entry.Set("url", child->url().spec());
    }
    entry.Set("parentId", ParentAddress(model, parent));
    entry.Set("index", static_cast<int>(index));
    items.Append(std::move(entry));
  }
  base::DictValue result;
  result.Set("bookmarks", std::move(items));
  return ControlResult::Success(std::move(result));
}

ControlResult CreateBookmark(Profile* profile, const ControlParams& params) {
  const std::string* title = params.FindString("title");
  if (!title || title->empty() || title->size() > kMaxBookmarkTitleBytes) {
    return ControlResult::Error(
        "invalid_params", "title is required and limited to 200 bytes");
  }
  std::string kind = "bookmark";
  if (const std::string* requested_kind = params.FindString("kind")) {
    kind = *requested_kind;
  }
  if (kind != "bookmark" && kind != "folder") {
    return ControlResult::Error("invalid_params",
                                "kind must be bookmark or folder");
  }
  const std::string* url_text = params.FindString("url");
  if (kind == "bookmark" && (!url_text || url_text->empty())) {
    return ControlResult::Error("invalid_params",
                                "url is required for a bookmark");
  }
  if (kind == "folder" && url_text) {
    return ControlResult::Error("invalid_params",
                                "url is not allowed for a folder");
  }
  GURL url;
  if (kind == "bookmark") {
    url = GURL(*url_text);
    // Only navigable web targets: script, file and blob URLs must not enter the
    // bookmark tree through a remote client (security review R-13).
    const bool allowed =
        url.is_valid() &&
        (url.SchemeIs("http") || url.SchemeIs("https") ||
         url.spec() == "about:blank");
    if (!allowed) {
      return ControlResult::Error(
          "invalid_params",
          "url must be http, https or about:blank");
    }
  }
  ControlResult error;
  BookmarkModel* model = GetLoadedBookmarkModel(profile, &error);
  if (!model) {
    return error;
  }
  const BookmarkNode* parent = model->bookmark_bar_node();
  if (const std::string* parent_id = params.FindString("parentId")) {
    parent = LookupNode(model, *parent_id);
    if (!parent) {
      return LookupFailure(*parent_id, "parentId");
    }
  }
  if (!parent || !parent->is_folder()) {
    return ControlResult::Error("invalid_params", "parentId is not a folder");
  }
  size_t index = parent->children().size();
  if (const std::optional<int> requested_index = params.FindInt("index")) {
    if (*requested_index < 0 ||
        static_cast<size_t>(*requested_index) > parent->children().size()) {
      return ControlResult::Error(
          "invalid_params",
          "index must not exceed the number of children of parentId");
    }
    index = static_cast<size_t>(*requested_index);
  }
  const BookmarkNode* added =
      kind == "folder"
          ? model->AddFolder(parent, index, base::UTF8ToUTF16(*title))
          : model->AddURL(parent, index, base::UTF8ToUTF16(*title), url);
  if (!added) {
    return ControlResult::Error("internal", "bookmark could not be created");
  }
  base::DictValue result;
  result.Set("ok", true);
  result.Set("bookmarkId",
             FormatBookmarkId(
                 BookmarkId{added->uuid(), IsAccountNode(model, added)}));
  return ControlResult::Success(std::move(result));
}

ControlResult MoveBookmark(Profile* profile, const ControlParams& params) {
  const std::string* bookmark_id = params.FindString("bookmarkId");
  if (!bookmark_id || bookmark_id->empty()) {
    return ControlResult::Error("invalid_params", "bookmarkId is required");
  }
  const std::optional<int> index = params.FindInt("index");
  if (!index || *index < 0) {
    return ControlResult::Error("invalid_params",
                                "index must be a non-negative integer");
  }
  ControlResult error;
  BookmarkModel* model = GetLoadedBookmarkModel(profile, &error);
  if (!model) {
    return error;
  }
  const BookmarkNode* node = LookupNode(model, *bookmark_id);
  if (!node) {
    return LookupFailure(*bookmark_id, "bookmarkId");
  }
  if (node->is_permanent_node()) {
    return ControlResult::Error("invalid_params",
                                "permanent folders cannot be moved");
  }
  const BookmarkNode* new_parent = node->parent();
  if (const std::string* parent_id = params.FindString("parentId")) {
    new_parent = LookupNode(model, *parent_id);
    if (!new_parent) {
      return LookupFailure(*parent_id, "parentId");
    }
  }
  if (!new_parent || !new_parent->is_folder()) {
    return ControlResult::Error("invalid_params", "parentId is not a folder");
  }
  // Moving a folder into itself would detach the subtree.
  if (IsAncestorOf(node, new_parent)) {
    return ControlResult::Error("invalid_params",
                                "a folder cannot be moved into itself");
  }
  if (static_cast<size_t>(*index) > new_parent->children().size()) {
    return ControlResult::Error(
        "invalid_params",
        "index must not exceed the number of children of parentId");
  }
  model->Move(node, new_parent, static_cast<size_t>(*index));
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

ControlResult DeleteBookmark(Profile* profile, const ControlParams& params) {
  // Destructive: the published contract requires confirm:true, and a bookmark
  // is user data that no undo path restores.
  const base::Value* confirm = params.Find("confirm");
  if (!confirm || !confirm->is_bool() || !confirm->GetBool()) {
    return ControlResult::Error(
        "invalid_params", "bookmark.delete requires confirm:true");
  }
  const std::string* bookmark_id = params.FindString("bookmarkId");
  if (!bookmark_id || bookmark_id->empty()) {
    return ControlResult::Error("invalid_params", "bookmarkId is required");
  }
  ControlResult error;
  BookmarkModel* model = GetLoadedBookmarkModel(profile, &error);
  if (!model) {
    return error;
  }
  const BookmarkNode* node = LookupNode(model, *bookmark_id);
  if (!node) {
    return LookupFailure(*bookmark_id, "bookmarkId");
  }
  if (node->is_permanent_node()) {
    return ControlResult::Error("invalid_params",
                                "permanent folders cannot be deleted");
  }
  model->Remove(node, bookmarks::metrics::BookmarkEditSource::kUser, FROM_HERE);
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

ControlResult ListDownloads(Profile* profile, const ControlParams& params) {
  ControlResult error;
  content::DownloadManager* manager = GetDownloadManager(profile, &error);
  if (!manager) {
    return error;
  }
  content::DownloadManager::DownloadVector downloads;
  manager->GetAllDownloads(&downloads);
  base::ListValue items;
  for (download::DownloadItem* item : downloads) {
    if (!item) {
      continue;
    }
    base::DictValue entry;
    entry.Set("id", base::NumberToString(item->GetId()));
    entry.Set("filename", item->GetFileNameToReportUser().LossyDisplayName());
    entry.Set("url", item->GetURL().spec());
    entry.Set("state", DownloadStateName(*item));
    entry.Set("bytesReceived", ClampToJsonInt(item->GetReceivedBytes()));
    entry.Set("totalBytes", ClampToJsonInt(item->GetTotalBytes()));
    const base::FilePath path = item->GetFullPath();
    if (path.empty()) {
      entry.Set("path", base::Value());
    } else {
      entry.Set("path", path.LossyDisplayName());
    }
    items.Append(std::move(entry));
  }
  base::DictValue result;
  result.Set("downloads", std::move(items));
  return ControlResult::Success(std::move(result));
}

ControlResult PauseDownload(Profile* profile, const ControlParams& params) {
  uint32_t id = 0;
  ControlResult error;
  if (!ParseDownloadId(params, &id, &error)) {
    return error;
  }
  content::DownloadManager* manager = GetDownloadManager(profile, &error);
  if (!manager) {
    return error;
  }
  download::DownloadItem* item = FindDownload(manager, id);
  if (!item) {
    return ControlResult::Error("not_found", "download does not exist");
  }
  if (item->GetState() != download::DownloadItem::IN_PROGRESS ||
      item->IsPaused()) {
    return ControlResult::Error("conflict", "download is not running");
  }
  item->Pause();
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

ControlResult ResumeDownload(Profile* profile, const ControlParams& params) {
  uint32_t id = 0;
  ControlResult error;
  if (!ParseDownloadId(params, &id, &error)) {
    return error;
  }
  content::DownloadManager* manager = GetDownloadManager(profile, &error);
  if (!manager) {
    return error;
  }
  download::DownloadItem* item = FindDownload(manager, id);
  if (!item) {
    return ControlResult::Error("not_found", "download does not exist");
  }
  if (!item->IsPaused() &&
      item->GetState() != download::DownloadItem::INTERRUPTED) {
    return ControlResult::Error("conflict",
                                "download is neither paused nor interrupted");
  }
  if (!item->CanResume()) {
    return ControlResult::Error("conflict", "download cannot be resumed");
  }
  item->Resume(/*user_resume=*/true);
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

ControlResult CancelDownload(Profile* profile, const ControlParams& params) {
  uint32_t id = 0;
  ControlResult error;
  if (!ParseDownloadId(params, &id, &error)) {
    return error;
  }
  content::DownloadManager* manager = GetDownloadManager(profile, &error);
  if (!manager) {
    return error;
  }
  download::DownloadItem* item = FindDownload(manager, id);
  if (!item) {
    return ControlResult::Error("not_found", "download does not exist");
  }
  if (item->GetState() == download::DownloadItem::COMPLETE ||
      item->GetState() == download::DownloadItem::CANCELLED) {
    return ControlResult::Error("conflict", "download has already finished");
  }
  item->Cancel(/*user_cancel=*/true);
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

ControlResult OpenDownload(Profile* profile, const ControlParams& params) {
  uint32_t id = 0;
  ControlResult error;
  if (!ParseDownloadId(params, &id, &error)) {
    return error;
  }
  // Opening runs the file with its default application.
  const base::Value* confirm = params.Find("confirm");
  if (!confirm || !confirm->is_bool() || !confirm->GetBool()) {
    return ControlResult::Error("invalid_params",
                                "download.open requires confirm:true");
  }
  content::DownloadManager* manager = GetDownloadManager(profile, &error);
  if (!manager) {
    return error;
  }
  download::DownloadItem* item = FindDownload(manager, id);
  if (!item) {
    return ControlResult::Error("not_found", "download does not exist");
  }
  // CanOpenDownload() also holds for a running download, where OpenDownload()
  // only toggles opening at completion, which nobody could confirm then.
  if (item->GetState() != download::DownloadItem::COMPLETE ||
      !item->CanOpenDownload()) {
    return ControlResult::Error("conflict", "download cannot be opened yet");
  }
  const base::FilePath path = item->GetFullPath();
  if (path.empty()) {
    return ControlResult::Error("conflict", "download has no local file");
  }
  item->OpenDownload();
  base::DictValue result;
  result.Set("ok", true);
  result.Set("path", path.LossyDisplayName());
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control::library_actions
