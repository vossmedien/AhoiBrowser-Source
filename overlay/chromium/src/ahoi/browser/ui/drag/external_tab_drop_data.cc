// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/drag/external_tab_drop_data.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "base/strings/utf_string_conversions.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "url/url_constants.h"

namespace ahoi::drag {

namespace {

bool HasSidebarTabPayload(const ui::OSExchangeData& data) {
  return data.HasCustomFormat(SavedSidebarTabDragFormat()) ||
         data.HasCustomFormat(RuntimeSidebarTabDragFormat());
}

std::u16string PageTitle(const GURL& url, const std::u16string& title) {
  return title.empty() ? base::UTF8ToUTF16(url.spec()) : title;
}

// Converts one bookmark folder. `budget` counts the pages still allowed for
// the whole drop; folders without any openable page are dropped.
std::optional<ExternalDropFolder> ConvertFolder(
    const bookmarks::BookmarkNodeData::Element& element,
    size_t depth,
    size_t* budget) {
  ExternalDropFolder folder;
  folder.title = element.title;
  if (depth < kMaxImportedFolderDepth) {
    for (const auto& child : element.children) {
      if (*budget == 0) {
        break;
      }
      ExternalDropFolder::Entry entry;
      if (child.is_url) {
        if (!IsOpenableExternalDropUrl(child.url, /*from_renderer=*/false)) {
          continue;
        }
        entry.page = ExternalDropPage{.url = child.url,
                                      .title = PageTitle(child.url, child.title)};
        --*budget;
      } else {
        entry.folder = ConvertFolder(child, depth + 1, budget);
        if (!entry.folder.has_value()) {
          continue;
        }
      }
      folder.entries.push_back(std::move(entry));
    }
  }
  if (folder.CountPages() == 0) {
    return std::nullopt;
  }
  return folder;
}

}  // namespace

ExternalDropFolder::ExternalDropFolder() = default;
ExternalDropFolder::ExternalDropFolder(const ExternalDropFolder&) = default;
ExternalDropFolder& ExternalDropFolder::operator=(const ExternalDropFolder&) =
    default;
ExternalDropFolder::ExternalDropFolder(ExternalDropFolder&&) = default;
ExternalDropFolder& ExternalDropFolder::operator=(ExternalDropFolder&&) =
    default;
ExternalDropFolder::~ExternalDropFolder() = default;

size_t ExternalDropFolder::CountPages() const {
  size_t count = 0;
  for (const Entry& entry : entries) {
    if (entry.page.has_value()) {
      ++count;
    } else if (entry.folder.has_value()) {
      count += entry.folder->CountPages();
    }
  }
  return count;
}

ExternalTabDrop::ExternalTabDrop() = default;
ExternalTabDrop::ExternalTabDrop(const ExternalTabDrop&) = default;
ExternalTabDrop& ExternalTabDrop::operator=(const ExternalTabDrop&) = default;
ExternalTabDrop::ExternalTabDrop(ExternalTabDrop&&) = default;
ExternalTabDrop& ExternalTabDrop::operator=(ExternalTabDrop&&) = default;
ExternalTabDrop::~ExternalTabDrop() = default;

void AddExternalTabDropFormats(int* formats,
                               std::set<ui::ClipboardFormatType>* types) {
  *formats |= ui::OSExchangeData::URL | ui::OSExchangeData::FILE_NAME;
  types->insert(ui::ClipboardFormatType::BookmarkEntriesType());
}

bool HasExternalTabDropData(const ui::OSExchangeData& data) {
  if (HasSidebarTabPayload(data)) {
    return false;
  }
  return data.HasCustomFormat(ui::ClipboardFormatType::BookmarkEntriesType()) ||
         data.HasURL(ui::FilenameToURLPolicy::CONVERT_FILENAMES) ||
         data.HasFile();
}

bool IsOpenableExternalDropUrl(const GURL& url, bool from_renderer) {
  if (!url.is_valid()) {
    return false;
  }
  if (url.SchemeIsHTTPOrHTTPS()) {
    return true;
  }
  return !from_renderer && url.SchemeIsFile();
}

std::optional<ExternalTabDrop> BuildExternalTabDrop(
    const std::vector<ui::ClipboardUrlInfo>& urls,
    bool from_renderer) {
  ExternalTabDrop drop;
  for (const ui::ClipboardUrlInfo& info : urls) {
    if (drop.pages.size() >= kMaxExternalDropTabs) {
      break;
    }
    if (!IsOpenableExternalDropUrl(info.url, from_renderer)) {
      continue;
    }
    ExternalDropPage page{.url = info.url,
                          .title = PageTitle(info.url, info.title)};
    // Some sources list the same link twice (URL and URL-with-title flavors).
    if (std::ranges::contains(drop.pages, page.url, &ExternalDropPage::url)) {
      continue;
    }
    drop.pages.push_back(std::move(page));
  }
  if (drop.empty()) {
    return std::nullopt;
  }
  return drop;
}

std::optional<ExternalTabDrop> BuildExternalTabDropFromBookmarks(
    const std::vector<bookmarks::BookmarkNodeData::Element>& elements) {
  ExternalTabDrop drop;
  size_t budget = kMaxImportedPages;
  for (const auto& element : elements) {
    if (element.is_url) {
      if (drop.pages.size() < kMaxExternalDropTabs &&
          IsOpenableExternalDropUrl(element.url, /*from_renderer=*/false) &&
          !std::ranges::contains(drop.pages, element.url,
                                 &ExternalDropPage::url)) {
        drop.pages.push_back(ExternalDropPage{
            .url = element.url,
            .title = PageTitle(element.url, element.title)});
      }
      continue;
    }
    if (budget == 0) {
      continue;
    }
    std::optional<ExternalDropFolder> folder =
        ConvertFolder(element, /*depth=*/1, &budget);
    if (folder.has_value()) {
      drop.folders.push_back(std::move(*folder));
    }
  }
  if (drop.empty()) {
    return std::nullopt;
  }
  return drop;
}

std::optional<ExternalTabDrop> ReadExternalTabDrop(
    const ui::OSExchangeData& data) {
  if (HasSidebarTabPayload(data)) {
    return std::nullopt;
  }
  if (data.HasCustomFormat(ui::ClipboardFormatType::BookmarkEntriesType())) {
    bookmarks::BookmarkNodeData bookmarks;
    if (bookmarks.Read(data)) {
      if (std::optional<ExternalTabDrop> drop =
              BuildExternalTabDropFromBookmarks(bookmarks.elements)) {
        return drop;
      }
    }
  }
  return BuildExternalTabDrop(
      data.GetURLs(ui::FilenameToURLPolicy::CONVERT_FILENAMES),
      data.IsRendererTainted());
}

}  // namespace ahoi::drag
