// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_FAVORITES_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_FAVORITES_VIEW_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_model.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/models/image_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/layout/delegating_layout_manager.h"
#include "ui/views/view.h"

namespace views {
class Button;
class ImageButton;
class ScrollView;
}  // namespace views

namespace ahoi::sidebar {

// Only a projection of existing Saved IDs. Profile, target validation and
// native activation remain in BrowserSidebarHostView/SessionBridge.
class SidebarFavoritesView final : public views::View,
                                   public SidebarTreeViewModelObserver,
                                   public tab_tree::TabTreeObserver,
                                   public views::ContextMenuController,
                                   public views::LayoutDelegate {
  METADATA_HEADER(SidebarFavoritesView, views::View)

 public:
  struct Item {
    base::Uuid workspace_id;
    base::Uuid node_id;
    std::u16string title;
    ui::ImageModel icon;
    bool active = false;

    friend bool operator==(const Item&, const Item&) = default;
  };
  using ItemsCallback = base::RepeatingCallback<std::vector<Item>()>;
  using ActivateCallback =
      base::RepeatingCallback<void(base::Uuid, base::Uuid)>;
  using MenuCallback = base::RepeatingCallback<void(base::Uuid,
                                                    base::Uuid,
                                                    const gfx::Point&,
                                                    ui::mojom::MenuSourceType)>;

  SidebarFavoritesView(SidebarTreeViewModel* model,
                       tab_tree::TabTreeStore* store,
                       ItemsCallback items,
                       ActivateCallback activate,
                       ActivateCallback close,
                       MenuCallback menu,
                       base::RepeatingClosure add_current,
                       base::RepeatingCallback<bool()> can_add_current);
  ~SidebarFavoritesView() override;
  void Refresh();
  void ScheduleRefresh();
  void DisarmCloseAffordances();
  bool FocusItem(const base::Uuid& workspace_id, const base::Uuid& node_id);
  views::View* item_at_for_testing(size_t index) const;
  views::Button* add_button_for_testing() const;
  size_t refresh_apply_count_for_testing() const {
    return refresh_apply_count_;
  }
  size_t layout_invalidation_count_for_testing() const {
    return layout_invalidation_count_;
  }

  void OnTreeReset() override;
  void OnTabTreeChanged(const tab_tree::TabTreeChange&) override;
  void OnRowsInserted(size_t, size_t) override;
  void OnRowsRemoved(size_t, size_t) override;
  void OnRowsChanged(size_t, size_t) override;
  void OnSelectionChanged(const std::optional<base::Uuid>&,
                          const std::optional<base::Uuid>&) override {}

 private:
  struct ThemeSignature {
    std::optional<SkColor> workspace_accent;
    bool high_contrast = false;
    bool german = false;
    uintptr_t color_provider_key = 0;

    bool operator==(const ThemeSignature&) const = default;
  };

  void OnThemeChanged() override;
  void OnScrollViewLayout(views::ScrollView* scroll);
  void RevealFocusedItem();
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& size_bounds) const override;
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  const raw_ptr<SidebarTreeViewModel> model_;
  const raw_ptr<tab_tree::TabTreeStore> store_;
  const ItemsCallback items_callback_;
  const ActivateCallback activate_callback_;
  const ActivateCallback close_callback_;
  const MenuCallback menu_callback_;
  const base::RepeatingCallback<bool()> can_add_current_;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> items_ = nullptr;
  raw_ptr<views::ImageButton> add_button_ = nullptr;
  using Key = std::pair<base::Uuid, base::Uuid>;
  std::map<Key, raw_ptr<views::ImageButton>> buttons_;
  std::vector<Item> rendered_items_;
  ThemeSignature rendered_theme_;
  bool rendered_can_add_ = false;
  bool has_rendered_state_ = false;
  size_t refresh_apply_count_ = 0;
  size_t layout_invalidation_count_ = 0;
  bool refresh_scheduled_ = false;
  base::WeakPtrFactory<SidebarFavoritesView> weak_ptr_factory_{this};
};

bool IsSidebarFavoriteTarget(const tab_tree::TreeNode& node,
                             const base::Uuid& workspace_id);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_FAVORITES_VIEW_H_
