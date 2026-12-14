// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RECENT_LINKS_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RECENT_LINKS_VIEW_H_

#include <memory>
#include <vector>

#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace views {
class BubbleDialogDelegate;
class View;
}

namespace ahoi::sidebar {

struct RecentGroupLink {
  base::Uuid node_id;
  std::u16string title;
  GURL url;
  base::Time last_visit;
  ui::ImageModel favicon;
};

using ActivateRecentGroupLinkCallback =
    base::RepeatingCallback<void(const base::Uuid&)>;
using RecentGroupLinksHoverCallback = base::RepeatingCallback<void(bool)>;
using RecentGroupLinkIconCallback =
    base::RepeatingCallback<ui::ImageModel(const RecentGroupLink&)>;

std::unique_ptr<views::View> CreateGroupRecentLinksView(
    std::vector<RecentGroupLink> links,
    ActivateRecentGroupLinkCallback activate_callback,
    RecentGroupLinksHoverCallback hover_callback,
    RecentGroupLinkIconCallback icon_callback = {},
    gfx::Size maximum_size = gfx::Size(260, 280));

// #135: the folder history stays anchored to its row but is placed where the
// row was on screen when the bubble opened. Otherwise Views re-places it on
// every row bounds change while the sidebar folds rows open or shut.
std::unique_ptr<views::BubbleDialogDelegate> CreateGroupRecentBubbleDelegate(
    views::View& anchor,
    bool sidebar_on_trailing_edge);

void UpdateGroupRecentLinkFavicon(views::View* view,
                                  const GURL& url,
                                  ui::ImageModel favicon);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RECENT_LINKS_VIEW_H_
