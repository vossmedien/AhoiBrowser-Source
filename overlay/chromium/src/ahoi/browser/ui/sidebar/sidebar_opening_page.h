// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPENING_PAGE_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPENING_PAGE_H_

#include <map>
#include <optional>
#include <string>

#include "base/uuid.h"
#include "ui/base/models/image_model.h"
#include "url/gurl.h"

namespace tabs {
class TabInterface;
}

namespace ahoi::tab_tree {
class TabTreeStore;
}

namespace ahoi::sidebar {

// What the row of an open tab shows as its page.
struct OpenTabLook {
  ui::ImageModel favicon;
  // Empty: the row uses the tab's own title.
  std::u16string title;
};

// A page the list already shows, for example one of another device, has no
// title and icon in its new tab until it has loaded. Until then the row keeps
// the known ones instead of turning into "New Tab" and back.
OpenTabLook GetOpenTabLook(tabs::TabInterface* tab,
                           tab_tree::TabTreeStore* store,
                           const std::optional<base::Uuid>& page_id,
                           const std::map<GURL, ui::ImageModel>& favicons);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPENING_PAGE_H_
