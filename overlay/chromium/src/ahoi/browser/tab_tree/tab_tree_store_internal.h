// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

#ifndef AHOI_BROWSER_TAB_TREE_TAB_TREE_STORE_INTERNAL_H_
#define AHOI_BROWSER_TAB_TREE_TAB_TREE_STORE_INTERNAL_H_

#include <optional>
#include <set>
#include <string_view>
#include "ahoi/browser/tab_tree/tab_tree_model.h"

namespace sql {
class Statement;
}  // namespace sql

namespace ahoi::tab_tree::internal {

bool DecodeWorkspace(sql::Statement& statement, Workspace* workspace);
bool DecodeNode(sql::Statement& statement, TreeNode* node);
bool DecodeWorkspaceStructureState(std::string_view state,
                                   std::set<base::Uuid>* hidden_nodes);
bool DecodeHome(sql::Statement& statement, int first_column, TreeNode* node);
void BindHome(sql::Statement& statement,
              int first_column,
              const TreeNode& node);
void BindNodeForInsert(sql::Statement& statement, const TreeNode& node);
void BindWorkspaceForInsert(sql::Statement& statement,
                            const Workspace& workspace);
// Binds the V8 `theme` column: its JSON form, or NULL without a theme.
void BindWorkspaceThemeColumn(sql::Statement& statement,
                              int column,
                              const std::optional<themes::SpaceTheme>& theme);

}  // namespace ahoi::tab_tree::internal

#endif  // AHOI_BROWSER_TAB_TREE_TAB_TREE_STORE_INTERNAL_H_
