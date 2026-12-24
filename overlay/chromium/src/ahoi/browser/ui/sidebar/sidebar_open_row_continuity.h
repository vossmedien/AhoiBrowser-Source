// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_CONTINUITY_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_CONTINUITY_H_

#include "base/memory/raw_ref.h"

namespace views {
class View;
}

namespace ahoi::sidebar {

// The host replaces every open row on each refresh, and a click on a tab is
// followed by one or more of them. Create this before the rows are removed and
// call Restore() once the new ones are in place: the selection keeps sliding
// and the row under the pointer keeps its hover look and close button.
class SidebarOpenRowContinuity {
 public:
  explicit SidebarOpenRowContinuity(views::View& rows);
  SidebarOpenRowContinuity(const SidebarOpenRowContinuity&) = delete;
  SidebarOpenRowContinuity& operator=(const SidebarOpenRowContinuity&) = delete;
  ~SidebarOpenRowContinuity();

  // `restoring_hover` is true while the new row is told about the pointer.
  void Restore(bool& restoring_hover);

 private:
  const raw_ref<views::View> rows_;
  const bool hovered_;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_CONTINUITY_H_
