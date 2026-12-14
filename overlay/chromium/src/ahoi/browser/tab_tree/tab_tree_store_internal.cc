// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

#include "ahoi/browser/tab_tree/tab_tree_store_internal.h"

#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/themes/space_theme_codec.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "sql/statement.h"

namespace ahoi::tab_tree::internal {

namespace {

// The `theme` column is decorative and additive: an unreadable value means
// the Workspace shows its accent, never that the tree cannot load. A schema-6
// build may have changed only `accent_argb`; its accent wins the first stop.
std::optional<themes::SpaceTheme> DecodeWorkspaceTheme(
    sql::Statement& statement,
    int column,
    std::optional<uint32_t> accent_argb) {
  if (statement.GetColumnType(column) != sql::ColumnType::kText) {
    return std::nullopt;
  }
  const std::optional<base::DictValue> value =
      base::JSONReader::ReadDict(statement.ColumnString(column),
                                 base::JSON_PARSE_RFC);
  if (!value.has_value()) {
    return std::nullopt;
  }
  return themes::StoredSpaceTheme(themes::SpaceThemeFromValue(*value),
                                  accent_argb);
}

}  // namespace

bool DecodeWorkspace(sql::Statement& statement, Workspace* workspace) {
  Workspace decoded;
  decoded.model_version = statement.ColumnInt(0);
  decoded.id = base::Uuid::ParseLowercase(statement.ColumnString(1));
  decoded.name = statement.ColumnString16(2);
  decoded.icon = statement.ColumnString16(3);
  decoded.sort_key = statement.ColumnString(4);
  if (statement.GetColumnType(5) != sql::ColumnType::kNull) {
    const int64_t accent = statement.ColumnInt64(5);
    if (accent < 0 ||
        accent > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
      return false;
    }
    decoded.accent_argb = static_cast<uint32_t>(accent);
  }
  decoded.created_at = statement.ColumnTime(6);
  decoded.modified_at = statement.ColumnTime(7);
  decoded.tombstone = statement.ColumnBool(8);
  const int archive_policy = statement.ColumnInt(9);
  if (statement.GetColumnType(9) != sql::ColumnType::kInteger ||
      archive_policy < 0 || archive_policy > 4) {
    return false;
  }
  decoded.archive_policy =
      static_cast<sync::SharedArchivePolicy>(archive_policy);
  if (statement.GetColumnType(10) != sql::ColumnType::kNull) {
    const base::Uuid merged_into =
        base::Uuid::ParseLowercase(statement.ColumnString(10));
    if (!merged_into.is_valid() || !decoded.tombstone) {
      return false;
    }
    decoded.merged_into = merged_into;
  }
  decoded.theme = DecodeWorkspaceTheme(statement, 11, decoded.accent_argb);

  if (decoded.model_version != kCurrentModelVersion || !decoded.id.is_valid()) {
    return false;
  }
  *workspace = std::move(decoded);
  return true;
}

bool DecodeNode(sql::Statement& statement, TreeNode* node) {
  TreeNode decoded;
  decoded.model_version = statement.ColumnInt(0);
  decoded.id = base::Uuid::ParseLowercase(statement.ColumnString(1));
  decoded.workspace_id = base::Uuid::ParseLowercase(statement.ColumnString(2));
  if (statement.GetColumnType(3) != sql::ColumnType::kNull) {
    base::Uuid parent = base::Uuid::ParseLowercase(statement.ColumnString(3));
    if (!parent.is_valid()) {
      return false;
    }
    decoded.parent_id = std::move(parent);
  }

  switch (statement.ColumnInt(4)) {
    case static_cast<int>(TreeNodeType::kFolder):
      decoded.type = TreeNodeType::kFolder;
      break;
    case static_cast<int>(TreeNodeType::kSavedPage):
      decoded.type = TreeNodeType::kSavedPage;
      break;
    default:
      return false;
  }

  decoded.title = statement.ColumnString16(5);
  decoded.icon = statement.ColumnString16(6);
  if (statement.GetColumnType(7) != sql::ColumnType::kNull) {
    const int64_t accent = statement.ColumnInt64(7);
    if (accent < 0 ||
        accent > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
      return false;
    }
    decoded.accent_argb = static_cast<uint32_t>(accent);
  }
  decoded.url = GURL(statement.ColumnString(8));
  decoded.sort_key = statement.ColumnString(9);
  decoded.created_at = statement.ColumnTime(10);
  decoded.modified_at = statement.ColumnTime(11);
  decoded.tombstone = statement.ColumnBool(12);
  const int is_temporary = statement.ColumnInt(13);
  if (is_temporary != 0 && is_temporary != 1) {
    return false;
  }
  decoded.is_temporary = is_temporary == 1;
  if (statement.GetColumnType(14) != sql::ColumnType::kNull) {
    const int target_kind = statement.ColumnInt(14);
    if (target_kind < static_cast<int>(sync::SharedTabTargetKind::kWeb) ||
        target_kind > static_cast<int>(sync::SharedTabTargetKind::kLocalOnly)) {
      return false;
    }
    decoded.target_kind = static_cast<sync::SharedTabTargetKind>(target_kind);
  }
  if (statement.GetColumnType(15) != sql::ColumnType::kNull) {
    decoded.local_scheme = statement.ColumnString(15);
  }
  if (!DecodeHome(statement, 16, &decoded)) {
    return false;
  }

  if (decoded.model_version != kCurrentModelVersion || !decoded.id.is_valid() ||
      !decoded.workspace_id.is_valid()) {
    return false;
  }
  *node = std::move(decoded);
  return true;
}

bool DecodeHome(sql::Statement& statement, int first_column, TreeNode* node) {
  const auto url_type = statement.GetColumnType(first_column);
  if (url_type != sql::ColumnType::kNull &&
      url_type != sql::ColumnType::kText) {
    return false;
  }
  node->home_url = GURL(statement.ColumnString(first_column));
  if (statement.GetColumnType(first_column + 1) != sql::ColumnType::kNull) {
    const int kind = statement.ColumnInt(first_column + 1);
    if (statement.GetColumnType(first_column + 1) !=
            sql::ColumnType::kInteger ||
        (kind != static_cast<int>(sync::SharedTabTargetKind::kWeb) &&
         kind != static_cast<int>(sync::SharedTabTargetKind::kLocalOnly))) {
      return false;
    }
    node->home_target_kind = static_cast<sync::SharedTabTargetKind>(kind);
  }
  if (statement.GetColumnType(first_column + 2) != sql::ColumnType::kNull) {
    if (statement.GetColumnType(first_column + 2) != sql::ColumnType::kText) {
      return false;
    }
    node->home_local_scheme = statement.ColumnString(first_column + 2);
  }
  return true;
}

void BindHome(sql::Statement& statement,
              int first_column,
              const TreeNode& node) {
  statement.BindString(first_column, node.home_url.spec());
  if (node.home_target_kind) {
    statement.BindInt(first_column + 1,
                      static_cast<int>(*node.home_target_kind));
  } else {
    statement.BindNull(first_column + 1);
  }
  if (node.home_local_scheme) {
    statement.BindString(first_column + 2, *node.home_local_scheme);
  } else {
    statement.BindNull(first_column + 2);
  }
}

void BindNodeForInsert(sql::Statement& statement, const TreeNode& node) {
  statement.BindInt(0, node.model_version);
  statement.BindString(1, node.id.AsLowercaseString());
  statement.BindString(2, node.workspace_id.AsLowercaseString());
  if (node.parent_id.has_value()) {
    statement.BindString(3, node.parent_id->AsLowercaseString());
  } else {
    statement.BindNull(3);
  }
  statement.BindInt(4, static_cast<int>(node.type));
  statement.BindString16(5, node.title);
  statement.BindString16(6, node.icon);
  if (node.accent_argb.has_value()) {
    statement.BindInt64(7, *node.accent_argb);
  } else {
    statement.BindNull(7);
  }
  statement.BindString(8, node.url.spec());
  statement.BindString(9, node.sort_key);
  statement.BindTime(10, node.created_at);
  statement.BindTime(11, node.modified_at);
  statement.BindBool(12, node.tombstone);
  statement.BindBool(13, node.is_temporary);
  if (node.target_kind) {
    statement.BindInt(14, static_cast<int>(*node.target_kind));
  } else {
    statement.BindNull(14);
  }
  if (node.local_scheme) {
    statement.BindString(15, *node.local_scheme);
  } else {
    statement.BindNull(15);
  }
  BindHome(statement, 16, node);
}

void BindWorkspaceForInsert(sql::Statement& statement,
                            const Workspace& workspace) {
  statement.BindInt(0, workspace.model_version);
  statement.BindString(1, workspace.id.AsLowercaseString());
  statement.BindString16(2, workspace.name);
  statement.BindString16(3, workspace.icon);
  statement.BindString(4, workspace.sort_key);
  if (workspace.accent_argb.has_value()) {
    statement.BindInt64(5, *workspace.accent_argb);
  } else {
    statement.BindNull(5);
  }
  statement.BindTime(6, workspace.created_at);
  statement.BindTime(7, workspace.modified_at);
  statement.BindBool(8, workspace.tombstone);
  statement.BindInt(9, static_cast<int>(workspace.archive_policy));
  if (workspace.merged_into) {
    statement.BindString(10, workspace.merged_into->AsLowercaseString());
  } else {
    statement.BindNull(10);
  }
  BindWorkspaceThemeColumn(statement, 11, workspace.theme);
}

void BindWorkspaceThemeColumn(sql::Statement& statement,
                              int column,
                              const std::optional<themes::SpaceTheme>& theme) {
  std::optional<base::DictValue> value =
      theme.has_value() ? themes::SpaceThemeToValue(*theme) : std::nullopt;
  std::optional<std::string> json =
      value.has_value() ? base::WriteJson(*value) : std::nullopt;
  if (json.has_value()) {
    statement.BindString(column, *json);
  } else {
    statement.BindNull(column);
  }
}

}  // namespace ahoi::tab_tree::internal
