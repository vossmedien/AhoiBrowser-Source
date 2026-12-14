// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/menus/menu_icons.h"

#include "components/vector_icons/vector_icons.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/menus/simple_menu_model.h"

namespace ahoi::menus {
namespace {

// #110: a menu group is uniform, every row with an icon or none.
TEST(SidebarMenuIconsTest, GroupsBetweenSeparatorsAreUniform) {
  ui::SimpleMenuModel model(nullptr);
  model.AddTitle(u"Workspaces");
  model.AddItem(1, u"Inbox");
  model.AddItem(2, u"Projekte");
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  model.AddItem(3, u"Bearbeiten");
  model.AddItem(4, u"Duplizieren");
  EXPECT_TRUE(HasUniformIconGroups(model));

  const MenuIconSpec first_group[] = {{1, &vector_icons::kEditIcon}};
  SetMenuIcons(model, SK_ColorBLACK, first_group);
  EXPECT_FALSE(HasUniformIconGroups(model));
  model.SetIcon(*model.GetIndexOfCommandId(2),
                WorkspaceMenuIcon(0xff2f6feb, u"", u"projekte", SK_ColorGRAY));
  EXPECT_TRUE(HasUniformIconGroups(model));

  // A submenu with a mixed group fails its parent.
  ui::SimpleMenuModel submenu(nullptr);
  submenu.AddItem(10, u"Schwebend");
  submenu.AddItemWithIcon(11, u"Rechts",
                          MenuIcon(vector_icons::kEditIcon, SK_ColorBLACK));
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  model.AddSubMenuWithIcon(5, u"Ansicht", &submenu,
                           MenuIcon(vector_icons::kEditIcon, SK_ColorBLACK));
  EXPECT_FALSE(HasUniformIconGroups(model));
}

TEST(SidebarMenuIconsTest, WorkspaceMarkHasTheMenuIconSize) {
  const ui::ImageModel mark =
      WorkspaceMenuIcon(std::nullopt, u"🚀", u"Inbox", SK_ColorGRAY);
  ASSERT_TRUE(mark.IsImage());
  EXPECT_EQ(gfx::Size(ui::SimpleMenuModel::kDefaultIconSize,
                      ui::SimpleMenuModel::kDefaultIconSize),
            mark.GetImage().AsImageSkia().size());
}

}  // namespace
}  // namespace ahoi::menus
