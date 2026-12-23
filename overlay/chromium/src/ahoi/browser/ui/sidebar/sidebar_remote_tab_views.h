// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_REMOTE_TAB_VIEWS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_REMOTE_TAB_VIEWS_H_

#include <memory>
#include <optional>
#include <string>

#include "ahoi/browser/sync/sync_model.h"
#include "base/functional/callback.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"

namespace gfx {
class Point;
}

namespace ui {
class MouseEvent;
}

namespace views {
class View;
}

namespace ahoi::sidebar {

struct RemoteTabRowModel {
  sync::RemoteTabRecord tab;
  sync::DeviceType device_type = sync::DeviceType::kOther;
  std::u16string device_name;
  std::u16string workspace_name;
  std::u16string relative_activity;
  std::u16string remote_status;
  ui::ImageModel favicon;
  bool remote_actions_available = false;
  bool selected_elsewhere = false;
  // The tab shows a local file or an internal page. Its address stays on the
  // other device, so the row names the kind instead of a title.
  bool is_local_only_placeholder = false;
};

struct RemoteTabRowActions {
  RemoteTabRowActions();
  RemoteTabRowActions(const RemoteTabRowActions&);
  RemoteTabRowActions& operator=(const RemoteTabRowActions&);
  RemoteTabRowActions(RemoteTabRowActions&&) noexcept;
  RemoteTabRowActions& operator=(RemoteTabRowActions&&) noexcept;
  ~RemoteTabRowActions();

  base::RepeatingCallback<void(sync::RemoteTabRecord)> open_here;
  // Runs instead of `open_here` for a local-only placeholder: opens the same
  // settings page here, asks for a live preview or explains why neither works.
  base::RepeatingClosure activate_local_only;
  base::RepeatingCallback<void(sync::RemoteTabRecord)> take_over;
  // A remote focus callback is intentionally optional. Callers must supply it
  // only when the command has a provisioned signing identity and the target
  // device is current; the row never falls back to an unsigned request.
  base::RepeatingCallback<void(sync::RemoteTabRecord)> focus_remote;
  // Returns true when Cmd/Shift multi-selection handled the click so the row
  // stays unselected/unopened instead of materializing on a modifier click.
  base::RepeatingCallback<bool(const sync::RemoteTabRecord&,
                               const ui::MouseEvent&)>
      select;
  // Returns true when this row belongs to an active multi-selection and the
  // host presented the shared multi-selection context menu.
  base::RepeatingCallback<bool(const sync::RemoteTabRecord&,
                               const gfx::Point&,
                               ui::mojom::MenuSourceType)>
      show_multi_select_menu;
  base::RepeatingCallback<void(const sync::RemoteTabRecord&)> delete_tab;
  base::RepeatingClosure clear_multi_selection;
};

// Compact native row shown directly in the unified sidebar. It deliberately
// is not a link to a separate management page: one click adopts the URL into
// the current desktop browsing session.
std::unique_ptr<views::View> CreateRemoteTabRowView(
    RemoteTabRowModel model,
    RemoteTabRowActions actions);
std::optional<sync::RemoteTabRecord> GetRemoteTabForView(views::View* view);
// True for one remote row and for the shared row of a split of remote rows.
bool IsRemoteTemporaryRow(views::View* view);
void SetRemoteTabSearchSelected(views::View* view, bool selected);
void SetRemoteTabMultiSelected(views::View* view, bool active, bool selected);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_REMOTE_TAB_VIEWS_H_
