// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TREE_IMPORT_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TREE_IMPORT_H_

#include <string>
#include <vector>

#include "url/gurl.h"

namespace ahoi::sidebar {

// #79 Z3: a page or folder dropped onto the saved tree from outside the
// sidebar (a link, a file or a bookmark folder). A node with a URL is a saved
// page; a node without one is a folder holding `children` in order.
struct SidebarImportedNode {
  SidebarImportedNode();
  SidebarImportedNode(std::u16string title, GURL url);
  SidebarImportedNode(const SidebarImportedNode&);
  SidebarImportedNode& operator=(const SidebarImportedNode&);
  SidebarImportedNode(SidebarImportedNode&&);
  SidebarImportedNode& operator=(SidebarImportedNode&&);
  ~SidebarImportedNode();

  bool is_folder() const { return url.is_empty(); }

  std::u16string title;
  GURL url;
  std::vector<SidebarImportedNode> children;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TREE_IMPORT_H_
