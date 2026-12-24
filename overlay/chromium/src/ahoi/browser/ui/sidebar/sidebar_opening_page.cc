// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_opening_page.h"

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "base/strings/utf_string_conversions.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::sidebar {
namespace {

// WebContents::GetTitle() falls back to the address, so ask the entry.
bool IsWaitingForTitle(content::WebContents& contents) {
  content::NavigationEntry* const entry =
      contents.GetController().GetVisibleEntry();
  return contents.IsLoading() && entry && entry->GetTitle().empty();
}

}  // namespace

OpenTabLook GetOpenTabLook(tabs::TabInterface* tab,
                           tab_tree::TabTreeStore* store,
                           const std::optional<base::Uuid>& page_id,
                           const std::map<GURL, ui::ImageModel>& favicons) {
  OpenTabLook look{.favicon = GetLoadedTabFavicon(tab)};
  content::WebContents* const contents = tab ? tab->GetContents() : nullptr;
  if (contents && store && page_id) {
    const bool waiting_for_title = IsWaitingForTitle(*contents);
    tab_tree::TreeNode page;
    // The known look belongs to one address, not to wherever the tab goes.
    if ((waiting_for_title || look.favicon.IsEmpty()) &&
        store->GetNode(*page_id, &page) ==
            tab_tree::TabTreeStore::Result::kOk &&
        page.url == contents->GetVisibleURL()) {
      // A page stored before it had a title carries its host instead.
      if (waiting_for_title &&
          page.title != base::UTF8ToUTF16(page.url.host())) {
        look.title = page.title;
      }
      if (const auto known = favicons.find(page.url);
          look.favicon.IsEmpty() && known != favicons.end()) {
        look.favicon = known->second;
      }
    }
  }
  if (look.favicon.IsEmpty()) {
    look.favicon = GetLiveTabFavicon(tab);
  }
  return look;
}

}  // namespace ahoi::sidebar
