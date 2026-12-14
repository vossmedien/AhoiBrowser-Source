// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_DRAG_EXTERNAL_TAB_DROP_DATA_H_
#define AHOI_BROWSER_UI_DRAG_EXTERNAL_TAB_DROP_DATA_H_

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "components/bookmarks/browser/bookmark_node_data.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/clipboard/clipboard_url_info.h"
#include "url/gurl.h"

namespace ui {
class OSExchangeData;
}

namespace ahoi::drag {

// #79 Z3: links, files and bookmark folders dragged onto the sidebar's tab
// lists from a page, another app, the Finder or the bookmark manager. Ahoi's
// own tab drags keep their private payload (sidebar_tab_drag_payload.h) and
// are never read as foreign data, so a sidebar drag can never turn into an
// "open this URL" drop.

struct ExternalDropPage {
  GURL url;
  std::u16string title;

  bool operator==(const ExternalDropPage&) const = default;
};

struct ExternalDropFolder {
  std::u16string title;
  // Pages and subfolders in their original order.
  struct Entry;
  std::vector<Entry> entries;

  ExternalDropFolder();
  ExternalDropFolder(const ExternalDropFolder&);
  ExternalDropFolder& operator=(const ExternalDropFolder&);
  ExternalDropFolder(ExternalDropFolder&&);
  ExternalDropFolder& operator=(ExternalDropFolder&&);
  ~ExternalDropFolder();

  // Every page below this folder, at any depth.
  size_t CountPages() const;
};

struct ExternalDropFolder::Entry {
  std::optional<ExternalDropPage> page;
  std::optional<ExternalDropFolder> folder;
};

struct ExternalTabDrop {
  // Links and files that open as tabs (or saved pages, on a folder).
  std::vector<ExternalDropPage> pages;
  // Bookmark folders that become saved folders with saved pages.
  std::vector<ExternalDropFolder> folders;

  ExternalTabDrop();
  ExternalTabDrop(const ExternalTabDrop&);
  ExternalTabDrop& operator=(const ExternalTabDrop&);
  ExternalTabDrop(ExternalTabDrop&&);
  ExternalTabDrop& operator=(ExternalTabDrop&&);
  ~ExternalTabDrop();

  bool empty() const { return pages.empty() && folders.empty(); }
};

// One drop opens at most this many tabs; more links are ignored rather than
// flooding the window. A bookmark folder keeps at most kMaxImportedPages pages
// and kMaxImportedFolderDepth levels.
inline constexpr size_t kMaxExternalDropTabs = 30;
inline constexpr size_t kMaxImportedPages = 500;
inline constexpr size_t kMaxImportedFolderDepth = 8;

// The formats a tab-list drop target registers for foreign data, in addition
// to the private sidebar tab formats.
void AddExternalTabDropFormats(int* formats,
                               std::set<ui::ClipboardFormatType>* types);

// A cheap presence check for CanDrop(): foreign data that may hold a link, a
// file or bookmarks, and no private sidebar tab payload.
bool HasExternalTabDropData(const ui::OSExchangeData& data);

// Reads the drop. Returns std::nullopt when nothing openable remains after
// filtering; see IsOpenableExternalDropUrl().
std::optional<ExternalTabDrop> ReadExternalTabDrop(
    const ui::OSExchangeData& data);

// Only http(s) links open from a page (renderer-tainted data), so a page can
// never open a local file or a privileged URL by drag. Data from another app,
// the Finder or the bookmark manager may also carry file URLs. javascript:,
// data: and every other scheme are refused everywhere.
bool IsOpenableExternalDropUrl(const GURL& url, bool from_renderer);

// Pure parts of ReadExternalTabDrop(), exposed for tests.
std::optional<ExternalTabDrop> BuildExternalTabDrop(
    const std::vector<ui::ClipboardUrlInfo>& urls,
    bool from_renderer);
std::optional<ExternalTabDrop> BuildExternalTabDropFromBookmarks(
    const std::vector<bookmarks::BookmarkNodeData::Element>& elements);

}  // namespace ahoi::drag

#endif  // AHOI_BROWSER_UI_DRAG_EXTERNAL_TAB_DROP_DATA_H_
