// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

#ifndef AHOI_BROWSER_SYNC_SYNC_STORE_H_
#define AHOI_BROWSER_SYNC_SYNC_STORE_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/sync/sync_authorization.h"
#include "ahoi/browser/sync/sync_model.h"
#include "base/files/file_path.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "sql/database.h"

namespace sql {
class Statement;
}  // namespace sql

namespace ahoi::sync {

class BookmarkSyncJournal;
class NativeTreeSyncJournal;

class SyncStoreObserver : public base::CheckedObserver {
 public:
  ~SyncStoreObserver() override = default;
  virtual void OnSyncStoreChanged() = 0;
};

// Profile-scoped, local-first sync database. All methods are synchronous by
// design and must be called on the sequence that owns this object; a browser
// integration should construct/move it to a dedicated MayBlock sequence. Each
// mutation is one SQLite transaction that includes the record and outbox (or
// inbox/token) side effects.
class SyncStore {
 public:
  enum class Result {
    kOk = 0,
    kNotInitialized,
    kInvalidArgument,
    kNotFound,
    kAlreadyApplied,
    kStale,
    kConflict,
    kDatabaseError,
    kNotAuthorized,
  };

  static constexpr int kCurrentSchemaVersion =
      ::ahoi::sync::kCurrentSchemaVersion;
  static constexpr int kLowestSupportedSchemaVersion = kCurrentSchemaVersion;
  static constexpr size_t kDefaultRetainedNativeTreeReceipts = 5;
  static constexpr size_t kDefaultRetainedNativeTreeObservations = 5;
  static constexpr size_t kDefaultRetainedConsumedInboxRows = 100;

  SyncStore();
  SyncStore(const SyncStore&) = delete;
  SyncStore& operator=(const SyncStore&) = delete;
  ~SyncStore();

  [[nodiscard]] bool Initialize(const base::FilePath& path);
  [[nodiscard]] bool InitializeInMemory();
  // Checkpoints and truncates the WAL back into the main database file on disk.
  // No-op for in-memory stores.
  bool Checkpoint();
  // True after Initialize() refused existing bytes of another store schema or
  // an unrelated database. The file is left untouched in that case.
  bool incompatible_schema() const { return incompatible_schema_; }
  // Subset of the above: the bytes come from a newer build (downgrade).
  bool newer_schema() const { return newer_schema_; }
  // Explicit user recovery for an older incompatible store: moves the
  // database, its empty SQLite sidecars and `companion_paths` unchanged into
  // a new `Retained/<UTC time>` folder beside it. Nothing is deleted. Returns
  // the folder, or nullopt for a compatible, newer or pending-journal store or
  // a failed move.
  static std::optional<base::FilePath> RetainIncompatibleStore(
      const base::FilePath& path,
      const std::vector<base::FilePath>& companion_paths,
      base::Time now);

  void AddObserver(SyncStoreObserver* observer);
  void RemoveObserver(SyncStoreObserver* observer);

  // The caller supplies a fresh HLC version. If mutation_id is empty, a new
  // UUID is generated. Calling this again with the same mutation id is safe and
  // returns kAlreadyApplied rather than adding a second outbox entry.
  [[nodiscard]] Result PutLocalRecord(const SyncRecord& record,
                                      std::string mutation_id = {});

  // One complete local operation. Every row/clock/outbox change rolls back on
  // any invalid sibling, SQL failure or original-scope revocation. No observer
  // sees a partial capture, and only the caller's post-commit ACK may replace
  // its accepted in-memory snapshot.
  [[nodiscard]] Result PutLocalBatch(const std::vector<SyncRecord>& records,
                                     const SyncAuthorization& authorization);

  // Applies an entire provider page atomically. A repeated mutation is a
  // no-op, a stale version is retained in the inbox but cannot overwrite the
  // current row, and the change token/retry reset commit with the page.
  // Receive-only imports preserve outgoing retry and initial-full-fetch state.
  [[nodiscard]] Result ApplyRemoteBatch(
      const ProviderBatch& batch,
      const SyncAuthorization& authorization = {},
      bool receive_only = false);

  [[nodiscard]] Result GetRecord(EntityType type,
                                 const base::Uuid& id,
                                 SyncRecord* record) const;
  [[nodiscard]] Result GetRecords(EntityType type,
                                  std::vector<SyncRecord>* records) const;
  // Includes tombstones because merge/restart code needs them. Consumers that
  // render tabs should use DeviceTabsService, which filters them and all
  // incognito rows before publishing a snapshot.
  [[nodiscard]] Result GetRemoteTabs(
      std::vector<RemoteTabRecord>* records) const;

  // Category filtering happens before the limit and never changes queued rows.
  [[nodiscard]] Result ReadOutbox(
      size_t limit,
      std::vector<SyncChange>* changes,
      bool include_bookmarks = true,
      base::RepeatingCallback<bool(const SyncChange&)> allowed = {}) const;
  [[nodiscard]] Result AcknowledgeOutbox(
      const std::vector<std::string>& mutation_ids);
  // A cleared outbox is not proof of server acknowledgment. These receipts
  // are written only by actual acknowledged mutations and reset on recovery.
  [[nodiscard]] bool IsRecordAcknowledged(const SyncRecord& record) const;
  [[nodiscard]] bool HasCompletedInitialFetch() const;
  // Rebuilds transport work without changing the canonical records. Passing
  // false is the account-privacy choice; true republishes every retained
  // record after an explicitly confirmed account or custom-zone recovery.
  [[nodiscard]] Result PrepareOutboxForCloudRecovery(
      bool requeue_local_records);
  [[nodiscard]] int64_t PendingOutboxCount() const;
  [[nodiscard]] int64_t InboxCount() const;
  [[nodiscard]] int64_t QuarantineCount() const;

  // Physically compacts only tombstones older than the policy window and only
  // after their outbox mutation has been acknowledged. A durable deletion
  // watermark remains, preventing a delayed provider page from resurrecting
  // the entity. Workspace merges also retain only their source/target IDs so
  // late nodes keep their destination. No CloudKit physical delete is issued.
  [[nodiscard]] Result CompactExpiredTombstones(base::Time now,
                                                base::TimeDelta retention);
  // Prunes historical native-tree receipts/observations and already-consumed
  // sync_inbox rows while preserving active sync_records, tombstones,
  // watermarks, sync_outbox, sync_quarantine, and any inbox row not yet
  // reflected in canonical state. Optionally reclaims freed pages on disk.
  [[nodiscard]] Result PruneMaintenanceData(
      size_t max_receipts = kDefaultRetainedNativeTreeReceipts,
      size_t max_observations = kDefaultRetainedNativeTreeObservations,
      size_t max_inbox_rows = kDefaultRetainedConsumedInboxRows,
      bool reclaim_disk_space = true);

  // Minimal routing metadata retained with deletion watermarks, not complete
  // tombstone payloads. Late Pages can still follow a compacted Workspace
  // merge without recreating its record or changing the Page's wire clock.
  [[nodiscard]] Result ReadCompactedWorkspaceMergeTargets(
      std::map<base::Uuid, base::Uuid>* targets) const;

  // Changes whenever a split group or archive entry row may have changed.
  [[nodiscard]] uint64_t structure_revision() const {
    DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
    return structure_revision_;
  }
  [[nodiscard]] std::string GetChangeToken() const;
  [[nodiscard]] RetryState GetRetryState() const;
  [[nodiscard]] Result MarkRetry(base::Time next_attempt, std::string error);
  [[nodiscard]] Result ClearRetry();

  // Atomically claims both the command identity and the source-scoped nonce.
  // Expired rows are pruned in the same transaction. A crash after a claim is
  // intentionally at-most-once: the command is not executed again after
  // restart, even if an acknowledgement was not yet uploaded.
  [[nodiscard]] Result ConsumeRemoteCommand(const base::Uuid& command_id,
                                            const base::Uuid& source_device_id,
                                            std::string nonce_base64,
                                            base::Time expires_at,
                                            base::Time now);

 private:
  friend class BookmarkSyncJournal;
  friend class NativeTreeSyncJournal;
  friend class NativeTreeSyncJournalThemeTest;
  friend class BookmarkSyncAuthorizationTest;
  friend class SyncStoreWalPruningTest;

  struct StoredRecord {
    SyncRecord record;
    std::string payload;
  };

  [[nodiscard]] bool InitializeSchema();
  [[nodiscard]] bool CreateSchema();
  [[nodiscard]] bool IsReady() const;

  [[nodiscard]] Result PutLocalRecordInTransaction(const SyncRecord& record,
                                                   std::string mutation_id)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool ValidateLocalRecordReferences(
      const SyncRecord& record) const VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool ValidateLocalBatchGraphs(
      const std::vector<SyncRecord>& records) const
      VALID_CONTEXT_REQUIRED(sequence_checker_);

  [[nodiscard]] Result ReadStoredRecord(EntityType type,
                                        const base::Uuid& id,
                                        StoredRecord* stored) const
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool ReadStoredRecords(EntityType type,
                                       std::vector<StoredRecord>* records) const
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool UpsertRecord(const SyncRecord& record,
                                  const std::string& payload)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool WriteTombstone(const SyncRecord& record)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool WriteOutbox(const SyncChange& change)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool OutboxMatches(const SyncChange& change, bool* present)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool WriteInbox(const SyncChange& change)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool InboxMatches(const SyncChange& change, bool* present)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool WriteQuarantine(const SyncChange& change,
                                     const std::string& reason)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] Result ReadDeletionWatermark(EntityType type,
                                             const base::Uuid& id,
                                             SyncVersion* version) const
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool SetMetadata(const std::string& key,
                                 const std::string& value)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool PruneNativeTreeJournalInTransaction(
      std::string_view protected_receipt_id,
      size_t max_receipts = kDefaultRetainedNativeTreeReceipts,
      size_t max_observations = kDefaultRetainedNativeTreeObservations)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  [[nodiscard]] bool IsRetryClear() const
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  // Must run before every write to `sync_records`, inside its transaction.
  void ForgetDecodedRecords(EntityType type)
      VALID_CONTEXT_REQUIRED(sequence_checker_);
  void ReclaimFreeSpaceIfNeeded() VALID_CONTEXT_REQUIRED(sequence_checker_);
  void NotifyChanged();

  mutable sql::Database db_ GUARDED_BY_CONTEXT(sequence_checker_);
  bool in_memory_ GUARDED_BY_CONTEXT(sequence_checker_) = false;
  // Decoded rows as committed, dropped by the first write to their type.
  mutable std::map<EntityType, std::vector<SyncRecord>> decoded_records_
      GUARDED_BY_CONTEXT(sequence_checker_);
  uint64_t structure_revision_ GUARDED_BY_CONTEXT(sequence_checker_) = 0;
  bool incompatible_schema_ = false;
  bool newer_schema_ = false;
  base::ObserverList<SyncStoreObserver> observers_;
  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_SYNC_STORE_H_
