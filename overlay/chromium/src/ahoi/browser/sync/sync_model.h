// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

#ifndef AHOI_BROWSER_SYNC_SYNC_MODEL_H_
#define AHOI_BROWSER_SYNC_SYNC_MODEL_H_

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ahoi/browser/sync/shared_tab_sync_types.h"
#include "ahoi/browser/sync/shared_tab_target_types.h"
#include "ahoi/browser/sync/shared_workspace_structure_types.h"
#include "ahoi/browser/themes/space_theme.h"
#include "base/containers/flat_map.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace ahoi::sync {

// One authored/accepted wire format for every permitted entity. SQLite layout
// has its own version; obsolete development formats require a fresh isolated
// store rather than an implicit record upgrade.
inline constexpr int kCurrentModelVersion = 3;
inline constexpr int kCurrentSchemaVersion = 7;

enum class DeviceType {
  kMacDesktop = 0,
  kIPhone = 1,
  kIPad = 2,
  kOther = 3,
};

enum class EntityType {
  kDevice = 0,
  kWorkspace = 1,
  kTreeNode = 2,
  kHistoryEntry = 3,
  kRemoteTab = 4,
  kDeviceSession = 5,
  kRemoteCommand = 6,
  kAppearance = 7,
  kPermittedSetting = 8,
  kExtensionInventory = 9,
  kDeveloperAsset = 10,
  kBookmark = 11,
  kDeviceCapability = 12,
  kSplitGroup = 13,
  kTabArchiveEntry = 14,
};

enum class ChangeKind {
  kUpsert = 0,
  kDelete = 1,
};

// Hybrid Logical Clock values are ordered by physical time, then logical
// counter, then the stable device id. The final component makes concurrent
// writes deterministic without depending on arrival order or provider order.
struct HlcStamp {
  int64_t physical_time_us = 0;
  uint32_t logical = 0;
  std::string device_tiebreak;

  friend bool operator==(const HlcStamp&, const HlcStamp&) = default;
  friend bool operator<(const HlcStamp& left, const HlcStamp& right) {
    if (left.physical_time_us != right.physical_time_us) {
      return left.physical_time_us < right.physical_time_us;
    }
    if (left.logical != right.logical) {
      return left.logical < right.logical;
    }
    return left.device_tiebreak < right.device_tiebreak;
  }
  friend bool operator>(const HlcStamp& left, const HlcStamp& right) {
    return right < left;
  }
  friend bool operator<=(const HlcStamp& left, const HlcStamp& right) {
    return !(right < left);
  }
  friend bool operator>=(const HlcStamp& left, const HlcStamp& right) {
    return !(left < right);
  }
};

// Format 3 carries an exact, complete clock map for independently mergeable
// fields or atomic groups such as location. Incoming missing clocks are never
// synthesized from the enclosing record clock.
using FieldVersionMap = base::flat_map<std::string, HlcStamp>;

struct SyncVersion {
  int model_version = kCurrentModelVersion;
  HlcStamp stamp;

  friend bool operator==(const SyncVersion&, const SyncVersion&) = default;
  friend bool operator<(const SyncVersion& left, const SyncVersion& right) {
    return left.stamp < right.stamp;
  }
  friend bool operator>(const SyncVersion& left, const SyncVersion& right) {
    return right < left;
  }
  friend bool operator<=(const SyncVersion& left, const SyncVersion& right) {
    return !(right < left);
  }
  friend bool operator>=(const SyncVersion& left, const SyncVersion& right) {
    return !(left < right);
  }
};

struct DeviceRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  DeviceType type = DeviceType::kOther;
  std::string display_name;
  base::Time created_at;
  base::Time last_seen;
  bool retired = false;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const DeviceRecord&, const DeviceRecord&) = default;
};

struct WorkspaceRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  std::string name;
  std::string icon;
  std::string sort_key;
  std::optional<uint32_t> accent_argb;
  // V8 Space theme (optional payload field `theme`). It belongs to the
  // `accent_argb` field group, so accent and theme merge as one
  // last-writer-wins unit; stops[0] always equals `accent_argb`.
  std::optional<themes::SpaceTheme> theme;
  base::Time created_at;
  base::Time modified_at;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;
  SharedArchivePolicy archive_policy = SharedArchivePolicy::kNever;
  // Set only together with `tombstone` by a merge (ADR 0012, crest 084): the
  // Workspace that absorbed this one. It belongs to the `tombstone` field
  // group, so both merge as one unit; an undo that revives the Workspace
  // clears it in the same write.
  std::optional<base::Uuid> merged_into;

  friend bool operator==(const WorkspaceRecord&,
                         const WorkspaceRecord&) = default;
};

enum class TreeNodeKind {
  kFolder = 0,
  kPage = 1,
};

struct TreeNodeRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid workspace_id;
  std::optional<base::Uuid> parent_id;
  TreeNodeKind kind = TreeNodeKind::kFolder;
  std::string title;
  std::string icon;
  std::optional<uint32_t> accent_argb;
  std::string url;
  std::string sort_key;
  base::Time created_at;
  base::Time modified_at;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;
  bool is_temporary = false;
  // Required for pages, absent for folders; together with url these form one
  // atomic field group. Missing target metadata never implies a web target.
  std::optional<SharedTabTargetKind> target_kind;
  std::optional<std::string> local_scheme;
  std::optional<SharedTabTarget> home_target;

  friend bool operator==(const TreeNodeRecord&,
                         const TreeNodeRecord&) = default;
};

struct HistoryRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid device_id;
  std::string url;
  std::string title;
  base::Time last_visit;
  int64_t visit_count = 0;
  std::string transition;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const HistoryRecord&, const HistoryRecord&) = default;
};

enum class RemoteCommandKind {
  kOpen = 0,
  kFocus = 1,
  kClose = 2,
  // A URL-only request. The Mac must present its own confirmation before it
  // starts a download; it is never an unattended file transfer.
  kDownload = 3,
};

enum class RemoteCommandStatus {
  kQueued = 0,
  kDelivered = 1,
  kExecuted = 2,
  kFailed = 3,
};

// A target-bound, single-action control request. `signature_base64` signs only
// the immutable command payload (identity, devices, nonce, issue time and
// action); delivery status and the deliberately coarse result code are updated
// by the target. Private fields are carried only inside the encrypted provider
// value. Public keys and private signing keys are never sync records.
struct RemoteCommandRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid source_device_id;
  base::Uuid target_device_id;
  std::string nonce_base64;
  base::Time issued_at;
  base::Time expires_at;
  RemoteCommandKind kind = RemoteCommandKind::kOpen;
  std::optional<base::Uuid> workspace_id;
  std::optional<base::Uuid> tab_id;
  std::string url;
  std::string signature_base64;
  RemoteCommandStatus status = RemoteCommandStatus::kQueued;
  std::string result_code;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const RemoteCommandRecord&,
                         const RemoteCommandRecord&) = default;
};

// Remote tabs intentionally contain only normal browsing-session metadata.
// Cookies, credentials, web storage, cache and incognito state are never sync
// records. `is_incognito` is retained as a defensive wire-level field so a
// malformed provider payload can be rejected rather than accidentally shown.
struct RemoteTabRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid device_id;
  base::Uuid session_id;
  std::optional<base::Uuid> workspace_id;
  std::string url;
  std::string title;
  base::Time opened_at;
  base::Time last_active;
  // Optional presence hint, versioned atomically with last_active. Never a
  // command to activate or navigate a tab on a receiving device.
  bool selected_in_window = false;
  bool pinned = false;
  bool is_incognito = false;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;
  // A published Presence links its page and retains a distinct own id.
  std::optional<base::Uuid> tree_node_id;
  std::optional<SharedTabTargetKind> target_kind;
  std::optional<std::string> local_scheme;

  friend bool operator==(const RemoteTabRecord&,
                         const RemoteTabRecord&) = default;
};

struct DeviceSessionRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid device_id;
  base::Time started_at;
  base::Time last_seen;
  bool active = true;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const DeviceSessionRecord&,
                         const DeviceSessionRecord&) = default;
};

// Product appearance is a small, profile-wide register. Workspace-specific
// accents remain on WorkspaceRecord; this record carries only the global mode
// and accent preference that is safe to apply on another Ahoi device.
struct AppearanceRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  std::string color_mode;
  std::optional<uint32_t> accent_argb;
  bool use_system_accent = true;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const AppearanceRecord&,
                         const AppearanceRecord&) = default;
};

// Only IDs explicitly permitted by product/profile policy may be authored.
// The canonical JSON value remains encrypted by the provider and is never a
// generic Chromium PrefService replication channel.
struct PermittedSettingRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  std::string setting_id;
  std::string value_json;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const PermittedSettingRecord&,
                         const PermittedSettingRecord&) = default;
};

// Inventory is advisory metadata only. Receiving this record never installs
// or enables an extension and never transports extension storage.
struct ExtensionInventoryRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid device_id;
  std::string extension_id;
  std::string name;
  std::string extension_version;
  bool enabled = false;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const ExtensionInventoryRecord&,
                         const ExtensionInventoryRecord&) = default;
};

enum class DeveloperAssetKind {
  kCss = 0,
  kLess = 1,
  kSass = 2,
  kJavaScript = 3,
  kHeaderProfile = 4,
};

// Developer assets are present in the store/outbox only after per-asset
// opt-in. `source` is the shareable public body; Keychain values and secret
// header material have no field in this model and stay local.
struct DeveloperAssetRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  DeveloperAssetKind kind = DeveloperAssetKind::kCss;
  std::string name;
  std::string scope;
  std::string source;
  bool enabled = false;
  bool opted_in = false;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const DeveloperAssetRecord&,
                         const DeveloperAssetRecord&) = default;
};

enum class BookmarkKind {
  kFolder = 0,
  kUrl = 1,
};

enum class BookmarkRoot {
  kBookmarkBar = 0,
  kOther = 1,
  kMobile = 2,
};

// One logical bookmark identity, independent from a workspace, native numeric
// Node ID or Local/Account storage. The native adapter owns that local mapping.
// Exactly one of root_kind/parent_id is set: root_kind attaches a top-level
// entry to a permanent native root; descendants inherit their root through
// their parent. A folder move therefore never rewrites its whole subtree.
// Location (root_kind, parent_id, sort_key) is one atomic merge field.
struct BookmarkRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  BookmarkKind kind = BookmarkKind::kFolder;
  std::optional<BookmarkRoot> root_kind;
  std::optional<base::Uuid> parent_id;
  std::string sort_key;
  std::string title;
  std::string url;
  base::Time created_at;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const BookmarkRecord&,
                         const BookmarkRecord&) = default;
};

// Functional control metadata for an independently known DeviceRecord. The
// UUIDv5 identity and device-owned clocks are validated at the domain boundary.
// Model support alone does not advertise implemented shared-tab behavior.
struct DeviceCapabilityRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid device_id;
  std::vector<int> readable_models{kCurrentModelVersion};
  std::vector<int> writable_models{kCurrentModelVersion};
  std::vector<std::string> features;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;

  friend bool operator==(const DeviceCapabilityRecord&,
                         const DeviceCapabilityRecord&) = default;
};

struct SplitGroupRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  base::Uuid workspace_id;
  SharedSplitTopology topology;
  SharedSplitRatios ratios;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;
  friend bool operator==(const SplitGroupRecord&,
                         const SplitGroupRecord&) = default;
};

struct TabArchiveEntryRecord {
  int model_version = kCurrentModelVersion;
  base::Uuid id;
  SharedArchiveSnapshot snapshot;
  SharedArchiveReason reason = SharedArchiveReason::kManual;
  base::Time archived_at;
  bool restored = false;
  bool tombstone = false;
  SyncVersion version;
  FieldVersionMap field_versions;
  friend bool operator==(const TabArchiveEntryRecord&,
                         const TabArchiveEntryRecord&) = default;
};

// Deletions are retained separately from the materialized record payload so a
// provider can carry a delete after the last visible copy has been compacted.
// The SQLite store mirrors this value in `sync_tombstones` and keeps the full
// tombstoned record until the retention window and outbox acknowledgement
// permit compaction; a durable deletion watermark then rejects resurrection.
struct Tombstone {
  int model_version = kCurrentModelVersion;
  EntityType entity_type = EntityType::kDevice;
  base::Uuid entity_id;
  SyncVersion version;
  base::Time deleted_at;

  friend bool operator==(const Tombstone&, const Tombstone&) = default;
};

using SyncRecord = std::variant<DeviceRecord,
                                WorkspaceRecord,
                                TreeNodeRecord,
                                HistoryRecord,
                                RemoteTabRecord,
                                DeviceSessionRecord,
                                RemoteCommandRecord,
                                AppearanceRecord,
                                PermittedSettingRecord,
                                ExtensionInventoryRecord,
                                DeveloperAssetRecord,
                                BookmarkRecord,
                                DeviceCapabilityRecord,
                                SplitGroupRecord,
                                TabArchiveEntryRecord>;

struct SyncChange {
  std::string mutation_id;
  EntityType entity_type = EntityType::kDevice;
  base::Uuid entity_id;
  ChangeKind kind = ChangeKind::kUpsert;
  SyncVersion version;
  // Canonical JSON for the record. Keeping the provider envelope opaque makes
  // CloudKit, a future relay, and an iOS client interchangeable at this seam.
  std::string payload;
};

struct ProviderBatch {
  std::vector<SyncChange> changes;
  std::string next_change_token;
  bool has_more = false;
};

struct RetryState {
  int attempt = 0;
  base::Time last_attempt;
  base::Time next_attempt;
  std::string last_error;

  friend bool operator==(const RetryState&, const RetryState&) = default;
};

struct SyncTransportStatus {
  bool enabled = false;
  bool provider_available = false;
  bool account_transition_pending = false;
  bool zone_recovery_pending = false;
  bool bookmark_consent_revoked = false;
  int pending_outbox = 0;
  RetryState retry;
  // Local key lifecycle status; never a domain record or peer-provided text.
  std::string key_setup_issue;
  // Local database lifecycle while the user's opt-in is on:
  // "store_opening", "store_incompatible" (older), "store_newer" or
  // "store_unavailable".
  std::string local_store_issue;

  friend bool operator==(const SyncTransportStatus&,
                         const SyncTransportStatus&) = default;
};

struct DeviceTabsSnapshot {
  // Metadata is published in the same immutable snapshot as the tabs. UI
  // consumers therefore never have to issue a second, racy database lookup
  // to turn a device/workspace id into the label and icon shown beside a tab.
  std::vector<DeviceRecord> devices;
  std::vector<DeviceSessionRecord> sessions;
  std::vector<WorkspaceRecord> workspaces;
  std::vector<RemoteTabRecord> local_tabs;
  std::vector<RemoteTabRecord> remote_tabs;
  // Sorted, unique pages another device still lists as open. This includes
  // devices that are offline or quit with the tab open, whose rows are not in
  // `remote_tabs`. A temporary page missing here was closed over there.
  std::vector<base::Uuid> remote_open_page_ids;

  friend bool operator==(const DeviceTabsSnapshot&,
                         const DeviceTabsSnapshot&) = default;
};

// Immutable cross-sequence materialized state. UI consumers apply tree and
// history rows through their existing authorities; this is not a second
// mutable domain store.
struct SyncStateSnapshot {
  SyncTransportStatus transport;
  DeviceTabsSnapshot device_tabs;
  std::vector<WorkspaceRecord> workspaces;
  std::vector<TreeNodeRecord> tree_nodes;
  std::vector<HistoryRecord> history;
  std::vector<AppearanceRecord> appearance;
  std::vector<PermittedSettingRecord> permitted_settings;
  std::vector<ExtensionInventoryRecord> extension_inventory;
  std::vector<DeveloperAssetRecord> developer_assets;
  std::vector<BookmarkRecord> bookmarks;
  std::vector<DeviceCapabilityRecord> device_capabilities;
  SharedTabSyncState shared_tabs;
  // Changes with every split group or archive entry row of the local store.
  uint64_t structure_revision = 0;

  friend bool operator==(const SyncStateSnapshot&,
                         const SyncStateSnapshot&) = default;
};

EntityType GetEntityType(const SyncRecord& record);
const base::Uuid& GetEntityId(const SyncRecord& record);
const SyncVersion& GetVersion(const SyncRecord& record);
bool IsTombstone(const SyncRecord& record);

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_SYNC_MODEL_H_
