// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

#ifndef AHOI_BROWSER_TAB_TREE_TAB_TREE_STORE_H_
#define AHOI_BROWSER_TAB_TREE_TAB_TREE_STORE_H_

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_observer.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/observer_list.h"
#include "base/sequence_checker.h"
#include "sql/database.h"

namespace sql {
class MetaTable;
}

namespace ahoi::tab_tree {

class TabTreeStore {
 public:
  static constexpr int kCurrentSchemaVersion = 7;
  static constexpr int kLowestSupportedSchemaVersion = 1;

  enum class Result {
    kOk = 0,
    kNotInitialized,
    kInvalidArgument,
    kNotFound,
    kAlreadyExists,
    kCycle,
    kNothingToUndo,
    kDatabaseError,
    kCancelled,
  };

  // One "Zusammenführen mit …" (ADR 0012); see MergeWorkspace().
  struct WorkspaceMerge {
    base::Uuid source_workspace_id;
    base::Uuid target_workspace_id;
    bool into_folder = true;
    // Position of the new folder, or prefix of the flat keys, among the
    // target's roots; must sort after the target's last root.
    std::string sort_key;
    // Temporary pages whose tabs the caller closes with the source.
    std::set<base::Uuid> closing_temporary_ids;
    // False when the caller retires state that undo could not bring back,
    // such as the source's own website sessions.
    bool record_undo = true;
    base::Time modified_at;
  };

  struct SavedPageMove {
    base::Uuid node_id;
    base::Uuid workspace_id;
    std::optional<base::Uuid> parent_id;
    std::string sort_key;
    // Optional saved/temporary change in the same move transaction and undo.
    // Omitted preserves the page's current presentation state.
    std::optional<bool> is_temporary = std::nullopt;
  };

  // A preview-bound folder batch. Sources are the complete original rows;
  // the anchor names the first selected tree position, which can differ from
  // the first pane in native split order. Caller validates complete splits.
  struct FolderGroup {
    base::Uuid anchor_id;
    std::vector<TreeNode> sources;
    std::u16string title;
    std::u16string icon;
    std::optional<uint32_t> accent_argb;
  };

  // Local persistence envelope, not part of the logical/sync/Arc snapshot.
  // The receipt identifies the last applied Sync baseline, not the current
  // local contents: ordinary edits must preserve it.
  struct PersistenceSnapshot {
    TabTreeSnapshot tree;
    std::string sync_baseline_receipt;
    // Local split/archive domain state, bindings and durable original intents.
    // Kept in this same SQLite database; never exposed by the tree wire codec.
    std::string workspace_structure_state;

    bool operator==(const PersistenceSnapshot&) const = default;
  };

  std::optional<std::string> ReadWorkspaceStructureState();
  [[nodiscard]] Result SetWorkspaceStructureState(std::string state);
  bool IsNodeArchived(const base::Uuid& id) const;
  [[nodiscard]] Result SetSavedPageHome(const base::Uuid& node_id,
                                        const GURL& url,
                                        base::Time modified_at);
  [[nodiscard]] Result SetWorkspaceArchivePolicy(
      const base::Uuid& workspace_id,
      sync::SharedArchivePolicy policy,
      base::Time modified_at);

  TabTreeStore();
  TabTreeStore(const TabTreeStore&) = delete;
  TabTreeStore& operator=(const TabTreeStore&) = delete;
  ~TabTreeStore();

  // Opens (or creates) a profile-local database and atomically initializes its
  // versioned schema. All later calls must run on this same sequence.
  [[nodiscard]] bool Initialize(const base::FilePath& path);
  // Opens an in-memory database, including the UI store whose complete state
  // is mirrored by the profile bridge on its dedicated persistence sequence.
  [[nodiscard]] bool InitializeInMemory();
  // Checkpoints and truncates the WAL back into the main database file on disk.
  // No-op for in-memory stores.
  bool Checkpoint();

  void AddObserver(TabTreeObserver* observer);
  void RemoveObserver(TabTreeObserver* observer);

  [[nodiscard]] Result CreateWorkspace(const Workspace& workspace);
  // Creates a new workspace with a deep copy of every active node in the
  // source workspace. Node identities are regenerated and parent links are
  // remapped within one SQLite transaction; the source is left untouched.
  [[nodiscard]] Result DuplicateWorkspace(const base::Uuid& source_workspace_id,
                                          const Workspace& duplicate_workspace);
  // Updates the user-facing workspace metadata without changing its stable
  // identity or manual order. Workspace rows are profile-local and are never
  // Chromium Profiles themselves.
  [[nodiscard]] Result UpdateWorkspacePresentation(
      const base::Uuid& workspace_id,
      std::u16string name,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      base::Time modified_at);
  // As above, and sets the V8 Space theme in the same write. The stored theme
  // is reconciled with `accent_argb` (themes::StoredSpaceTheme). The overload
  // above keeps the current theme, reconciled with the new accent, so callers
  // that do not know themes never lose a gradient on a rename.
  [[nodiscard]] Result UpdateWorkspacePresentation(
      const base::Uuid& workspace_id,
      std::u16string name,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      std::optional<themes::SpaceTheme> theme,
      base::Time modified_at);
  // Tombstones one workspace and all of its persistent tree rows in a single
  // transaction. Callers must keep at least one visible workspace and move
  // any live Chromium tabs to that fallback before presenting the result.
  [[nodiscard]] Result DeleteWorkspace(const base::Uuid& workspace_id,
                                       base::Time modified_at);
  // Merges one Workspace into another (ADR 0012) in one transaction and, with
  // `record_undo`, one undo operation: every active saved root of the source
  // moves with its subtree, in order, into a new folder at `sort_key` among
  // the target's roots that carries the source's name, icon and accent
  // (`into_folder`), or flat to `sort_key` + its own key, which keeps the
  // source order after the target's last root. Temporary roots (open tabs)
  // always move flat. Those in `closing_temporary_ids` are tombstoned instead,
  // without undo, like an explicit tab close. The source is tombstoned. Undo
  // moves everything back, removes the folder and revives the source. An
  // empty source records a node-less kWorkspaceMerge entry whose undo only
  // revives the source with its identity and settings.
  // Live Chromium tabs, bindings and the structure state stay the caller's
  // job. `folder_id` receives the new folder, if any.
  [[nodiscard]] Result MergeWorkspace(const WorkspaceMerge& merge,
                                      std::optional<base::Uuid>* folder_id);
  [[nodiscard]] Result CreateNode(const TreeNode& node);
  // Persists a normal temporary page without a tree undo entry. Chromium's
  // native tab/session restore remains authoritative for opening/closing it.
  [[nodiscard]] Result CreateTemporaryPage(const TreeNode& node);
  // Explicit native tab close only: tombstones an active temporary page
  // without a tree undo entry. Window detach or shutdown must not call this.
  [[nodiscard]] Result DeleteTemporaryPage(const base::Uuid& node_id,
                                           base::Time modified_at);
  // Changes saved/temporary presentation as one reversible tree mutation,
  // retaining the page's identity, native URL, parent and manual order.
  [[nodiscard]] Result SetPageTemporary(const base::Uuid& node_id,
                                        bool is_temporary,
                                        base::Time modified_at);
  // Atomically creates one connected tree in one durable undo operation.
  // Parents may be part of the same batch and input order is irrelevant. This
  // is the storage primitive used when the native sidebar copies a subtree.
  [[nodiscard]] Result CreateNodesAtomically(
      const std::vector<TreeNode>& nodes);
  // Atomically inserts a folder at the source node's current position and
  // reparents the source node into it. Both changes form one durable undo
  // operation so a cancelled/failed partial group can never be persisted.
  [[nodiscard]] Result CreateFolderAroundNode(const base::Uuid& source_node_id,
                                              std::u16string title,
                                              base::Time modified_at,
                                              base::Uuid* folder_id);
  // The ordered pages are wrapped in one new folder and persisted as one undo
  // operation. This is used for a Chromium split collection so no pane can be
  // left behind in the source group.
  [[nodiscard]] Result CreateFolderAroundNodes(
      const std::vector<base::Uuid>& source_node_ids,
      std::u16string title,
      base::Time modified_at,
      base::Uuid* folder_id);
  [[nodiscard]] Result CreateStyledFolderAroundNodes(
      const std::vector<base::Uuid>& source_node_ids,
      std::u16string title,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      base::Time modified_at,
      base::Uuid* folder_id);
  // Creates all folders and moves all source pages in one SQLite transaction
  // and one durable undo operation. kCancelled means an expected source row
  // changed after preview; no mutation/output/undo entry is then published.
  [[nodiscard]] Result CreateFoldersAroundNodesAtomically(
      const std::vector<FolderGroup>& groups,
      base::Time modified_at,
      std::vector<base::Uuid>* folder_ids);
  [[nodiscard]] Result RenameNode(const base::Uuid& node_id,
                                  std::u16string title,
                                  base::Time modified_at);
  [[nodiscard]] Result UpdateFolderPresentation(
      const base::Uuid& node_id,
      std::u16string title,
      std::u16string icon,
      std::optional<uint32_t> accent_argb,
      base::Time modified_at);
  // Updates the live destination represented by a saved page without adding a
  // user-facing undo entry. Manual titles can be preserved by passing the
  // existing title while the URL changes.
  [[nodiscard]] Result UpdateSavedPageMetadata(const base::Uuid& node_id,
                                               std::u16string title,
                                               const GURL& url,
                                               base::Time modified_at);
  [[nodiscard]] Result MoveNode(const base::Uuid& node_id,
                                const base::Uuid& workspace_id,
                                std::optional<base::Uuid> parent_id,
                                std::string sort_key,
                                base::Time modified_at);
  // Applies every page destination and optional saved/temporary change in one
  // SQLite transaction and one durable undo entry. Validation completes before
  // any row is changed.
  [[nodiscard]] Result MoveSavedPagesAtomically(
      const std::vector<SavedPageMove>& moves,
      base::Time modified_at);
  [[nodiscard]] Result DeleteNode(const base::Uuid& node_id,
                                  base::Time modified_at);
  // Tombstones multiple disjoint roots (and their descendants) in one SQLite
  // transaction and one durable undo operation. This keeps every pane of a
  // split collection together when saved tabs are moved back to the temporary
  // open-tab section. Without `record_undo` nothing enters the undo history:
  // undoing a cross-Profile move removes the target's copy this way, which a
  // later Cmd+Z there must not bring back (ADR 0011 WS-ISO-05).
  [[nodiscard]] Result DeleteNodesAtomically(
      const std::vector<base::Uuid>& node_ids,
      base::Time modified_at,
      bool record_undo = true);
  [[nodiscard]] Result UndoLastMutation();

  [[nodiscard]] Result GetWorkspaces(std::vector<Workspace>* workspaces);
  [[nodiscard]] Result GetWorkspace(const base::Uuid& workspace_id,
                                    Workspace* workspace);
  [[nodiscard]] Result GetNode(const base::Uuid& node_id, TreeNode* node);
  [[nodiscard]] Result GetSubtree(const base::Uuid& node_id,
                                  std::vector<TreeNode>* nodes);
  [[nodiscard]] Result GetChildren(const base::Uuid& workspace_id,
                                   std::optional<base::Uuid> parent_id,
                                   std::vector<TreeNode>* children);
  // Finds active saved pages at any nesting depth. The stable order lets a
  // restored tab strip rebind duplicate URLs one-by-one without flattening the
  // persistent tree.
  [[nodiscard]] Result FindSavedPagesByUrl(const base::Uuid& workspace_id,
                                           const GURL& url,
                                           std::vector<TreeNode>* saved_pages);

  // Copies/restores the complete database, including tombstones and durable
  // undo history. A profile bridge uses these methods on an in-memory store;
  // a dedicated MayBlock sequence owns the on-disk mirror.
  [[nodiscard]] Result ExportSnapshot(TabTreeSnapshot* snapshot);
  // Logical replacements (including local import/undo recovery) retain the
  // current receipt. Only an explicit full-state replacement changes it.
  [[nodiscard]] Result ReplaceWithSnapshot(const TabTreeSnapshot& snapshot);
  [[nodiscard]] Result ExportPersistenceSnapshot(PersistenceSnapshot* snapshot);
  // Remote callers pass their original thread-safe scope, checked before
  // replacement and immediately before commit. Empty is for ordinary local
  // persistence only; it does not authorize a remote projection.
  [[nodiscard]] Result ReplacePersistenceSnapshot(
      const PersistenceSnapshot& snapshot,
      base::RepeatingCallback<bool()> authorization = {});

 private:
  friend class AhoiTabTreePersistenceTest;
  static constexpr char kSyncBaselineReceiptKey[] = "sync_baseline_receipt";

  struct NodeSnapshot {
    base::Uuid node_id;
    std::optional<TreeNode> previous;
  };

  [[nodiscard]] bool CreateSchema();
  [[nodiscard]] bool MigrateNodesToSchema3();
  [[nodiscard]] bool MigrateUndoToSchema6();
  [[nodiscard]] bool MigrateSchema(sql::MetaTable* meta_table);
  bool LoadWorkspaceStructureState();
  [[nodiscard]] bool InitializeSchema();
  [[nodiscard]] bool IsReady() const;
  [[nodiscard]] bool ValidateWorkspace(const Workspace& workspace) const;
  [[nodiscard]] bool ValidateNode(const TreeNode& node) const;
  [[nodiscard]] Result CreateNodeInternal(const TreeNode& node,
                                          bool record_undo)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] Result ReplaceSnapshot(
      const TabTreeSnapshot& snapshot,
      const std::string* sync_baseline_receipt,
      const std::string* workspace_structure_state,
      const base::RepeatingCallback<bool()>& authorization)
      VALID_CONTEXT_REQUIRED(sequence_checker_);

  [[nodiscard]] Result ReadWorkspace(const base::Uuid& workspace_id,
                                     Workspace* workspace)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] Result ReadNode(const base::Uuid& node_id, TreeNode* node)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] Result ReadSubtree(const base::Uuid& node_id,
                                   std::vector<TreeNode>* nodes)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] Result ValidateDestination(
      const base::Uuid& moving_node_id,
      const base::Uuid& workspace_id,
      const std::optional<base::Uuid>& parent_id)
      VALID_CONTEXT_REQUIRED(sequence_checker_);

  [[nodiscard]] bool InsertUndoOperation(
      UndoMutationKind kind,
      const base::Uuid& subject_node_id,
      base::Time created_at,
      const std::vector<NodeSnapshot>& snapshots)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool RestoreSnapshot(const NodeSnapshot& snapshot)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool ReadUndoSnapshots(int64_t operation_id,
                                       std::vector<NodeSnapshot>* snapshots)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool RemoveUndoOperation(int64_t operation_id)
      VALID_CONTEXT_REQUIRED(sequence_checker_);

  void Notify(MutationKind kind,
              const base::Uuid& subject_node_id,
              std::vector<base::Uuid> node_ids)
      VALID_CONTEXT_REQUIRED(sequence_checker_);

  sql::Database db_ GUARDED_BY_CONTEXT(sequence_checker_);
  bool in_memory_ GUARDED_BY_CONTEXT(sequence_checker_) = false;
  std::set<base::Uuid> archived_node_ids_ GUARDED_BY_CONTEXT(sequence_checker_);
  base::ObserverList<TabTreeObserver> observers_;
  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace ahoi::tab_tree

#endif  // AHOI_BROWSER_TAB_TREE_TAB_TREE_STORE_H_
