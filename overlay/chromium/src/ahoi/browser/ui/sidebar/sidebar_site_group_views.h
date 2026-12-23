// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SITE_GROUP_VIEWS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SITE_GROUP_VIEWS_H_

#include <cstddef>
#include <string>
#include <string_view>

#include "components/tab_groups/tab_group_color.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"

namespace ui {
class ColorProvider;
}

namespace ahoi::sidebar {

// The palette names of schemas/site-groups.schema.json are Chromium's.
tab_groups::TabGroupColorId SiteGroupColorId(std::string_view name);
std::string_view SiteGroupColorName(tab_groups::TabGroupColorId color);
// The group's color, readable as text on the sidebar. `neutral` stands in for
// "grey", which means no color.
SkColor SiteGroupColor(const ui::ColorProvider& colors,
                       std::string_view name,
                       SkColor neutral);

// The line of text above one group: name, number of tabs, an arrow that opens
// and closes the group, and a hairline in the group's color.
class SidebarSiteGroupHeader final : public views::Button {
  METADATA_HEADER(SidebarSiteGroupHeader, views::Button)

 public:
  SidebarSiteGroupHeader(PressedCallback toggle,
                         std::string key,
                         std::u16string name,
                         std::string color,
                         size_t tab_count,
                         bool collapsed);
  SidebarSiteGroupHeader(const SidebarSiteGroupHeader&) = delete;
  SidebarSiteGroupHeader& operator=(const SidebarSiteGroupHeader&) = delete;
  ~SidebarSiteGroupHeader() override;

  const std::string& key() const { return key_; }
  bool collapsed() const { return collapsed_; }
  void SetCollapsed(bool collapsed);

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  bool OnKeyPressed(const ui::KeyEvent& event) override;
  void StateChanged(ButtonState old_state) override;
  void OnThemeChanged() override;
  void PaintButtonContents(gfx::Canvas* canvas) override;

 private:
  void UpdateAccessibleState();

  const std::string key_;
  const std::u16string name_;
  const std::string color_;
  const size_t tab_count_;
  bool collapsed_;
};

// The hairline between the groups and the tabs outside every group.
class SidebarSiteGroupEnd final : public views::View {
  METADATA_HEADER(SidebarSiteGroupEnd, views::View)

 public:
  SidebarSiteGroupEnd();
  ~SidebarSiteGroupEnd() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaint(gfx::Canvas* canvas) override;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SITE_GROUP_VIEWS_H_
