// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_SERVICE_BROWSERTEST_SUPPORT_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_SERVICE_BROWSERTEST_SUPPORT_H_

#include "ahoi/browser/importer/arc/arc_import_service.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_history_unittest_support.h"
#include "ahoi/browser/importer/arc/arc_import_backup.h"
#include "ahoi/browser/importer/arc/arc_import_commit_support.h"
#include "ahoi/browser/importer/arc/arc_import_discovery.h"
#include "ahoi/browser/importer/arc/arc_import_parser.h"
#include "ahoi/browser/importer/arc/arc_import_recovery.h"
#include "ahoi/browser/importer/arc/arc_import_snapshot.h"
#include "ahoi/browser/importer/arc/arc_import_transaction_key.h"
#include "ahoi/browser/importer/arc/arc_import_tree_fingerprint.h"
#include "ahoi/browser/importer/arc/arc_split_receipt.h"
#include "ahoi/browser/importer/arc/arc_split_runtime.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/test_utils.h"
#include "crypto/hash.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "sql/database.h"
#include "sql/test/test_helpers.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::importer::arc {

// The only substituted boundary is locating an installed Arc application and
// the user's Application Support directory. The pending plan and token come
// from genuine bounded discovery/capture/parsing of closed fixture files.
// Public Commit still executes the production source-use, generation, backup,
// journal, tree persistence and native-session verification workers.
class ArcImportServiceTestPeer {
 public:
  static ArcImportStatus SeedFromFiles(ArcImportService* service,
                                       const base::FilePath& source_root,
                                       ArcImportPlan* plan,
                                       std::string* token) {
    if (!service || service->operation_in_progress_ || !service->profile_ ||
        !plan || !token) {
      return ArcImportStatus::kTransactionFailed;
    }
    const auto journal = ReadArcImportJournal(service->profile_->GetPath());
    if (journal.status != ArcImportStatus::kOk) {
      return journal.status;
    }
    if (journal.state == ArcImportJournalState::kPrepared) {
      return ArcImportStatus::kRecoveryRequired;
    }
    const auto discovery = DiscoverArcSourceAt(source_root);
    if (discovery.status != ArcImportStatus::kOk || !discovery.source) {
      return discovery.status;
    }
    const auto snapshot = CaptureArcSnapshot(*discovery.source);
    if (snapshot.status != ArcImportStatus::kOk || !snapshot.snapshot) {
      return snapshot.status;
    }
    const auto parsed = ParseArcSnapshot(*snapshot.snapshot);
    if (parsed.status != ArcImportStatus::kOk || !parsed.plan) {
      return parsed.status;
    }
    *plan = *parsed.plan;
    *token = ArcImportSnapshotToken(*snapshot.snapshot);
    service->pending_source_ = *discovery.source;
    service->pending_plan_ = *parsed.plan;
    service->pending_snapshot_token_ = *token;
    service->committed_journal_state_ = journal.committed;
    return ArcImportStatus::kOk;
  }
};

namespace test {

using Store = tab_tree::TabTreeStore;

std::string SidebarFixture(const GURL& first, const GURL& second);

ArcImportSelection ConfirmedSelection();

class ArcImportServiceBrowserTest : public InProcessBrowserTest {
 protected:
  ArcImportServiceBrowserTest();
  ~ArcImportServiceBrowserTest() override;

  void SetUpOnMainThread() override;
  void TearDownOnMainThread() override;

  base::FilePath SidebarPath() const {
    return source_directory_.GetPath().AppendASCII("Arc").AppendASCII(
        "StorableSidebar.json");
  }

  void PrepareFailedTreeOnlyImport() {
    // Reproduce the on-disk state left by the old canonical-order bug, using
    // real backups, tree persistence and journal I/O, not recovery callbacks.
    const auto discovery = DiscoverArcSourceAt(source_directory_.GetPath());
    ASSERT_TRUE(discovery.source);
    const auto backup = CreateArcImportBackup(
        browser()->GetProfile()->GetPath(), *discovery.source, token_);
    ASSERT_EQ(ArcImportStatus::kOk, backup.status);
    const auto merged = MergeArcImportPlan(previous_tree_, plan_,
                                           ArcConflictResolution::kRename);
    ASSERT_EQ(ArcImportStatus::kOk, merged.status);
    ASSERT_TRUE(merged.merged_tree);
    ASSERT_TRUE(merged.applied_plan);
    prepared_.transaction_id =
        base::Uuid::GenerateRandomV4().AsLowercaseString();
    prepared_.snapshot_hash = token_;
    prepared_.selection_fingerprint = ComputeArcImportSelectionFingerprint(
        {.selected_browser_profiles = {"Default"}});
    prepared_.idempotency_key =
        ComputeArcImportIdempotencyKey(token_, prepared_.selection_fingerprint);
    prepared_.backup_identifier = backup.backup_identifier;
    prepared_.manifest_sha256 = backup.manifest_sha256;
    prepared_.previous_tree_sha256 =
        ComputeArcImportTreeFingerprint(previous_tree_);
    prepared_.expected_tree_sha256 =
        ComputeArcImportTreeFingerprint(*merged.merged_tree);
    prepared_.affected_ids = ArcImportAffectedIds(*merged.applied_plan);
    prepared_.runtime_mutation_planned = true;
    prepared_.expected_native_structure_sha256 =
        ComputeArcSplitStructureFingerprint(*merged.applied_plan);
    for (const auto& id : plan_.splits.front().member_node_ids) {
      prepared_.native_member_ids.push_back(id.AsLowercaseString());
    }
    std::ranges::sort(prepared_.native_member_ids);
    prepared_.phase = ArcImportPreparedPhase::kManualRecoveryRequired;
    ASSERT_TRUE(WriteArcImportPreparedJournal(
        browser()->GetProfile()->GetPath(), prepared_));
    ASSERT_EQ(Store::Result::kOk,
              bridge_->ApplySyncedTabTreeSnapshot(*merged.merged_tree));
    base::test::TestFuture<bool> flushed;
    bridge_->FlushPersistenceForBackup(flushed.GetCallback());
    ASSERT_TRUE(flushed.Get());
  }

  void ExpectRecoveryRejectedWithoutTreeOrJournalChange() {
    tab_tree::TabTreeSnapshot before;
    ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&before));
    const auto journal =
        ReadArcImportJournal(browser()->GetProfile()->GetPath());
    base::test::TestFuture<ArcImportPreview> result;
    service_->RecoverFailedImport(result.GetCallback());
    ASSERT_TRUE(result.Wait());
    EXPECT_EQ(ArcImportStatus::kRecoveryRequired, result.Get().status);
    EXPECT_FALSE(service_->operation_in_progress());
    tab_tree::TabTreeSnapshot after;
    ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&after));
    EXPECT_EQ(before, after);
    EXPECT_EQ(
        journal.prepared,
        ReadArcImportJournal(browser()->GetProfile()->GetPath()).prepared);
  }

  std::vector<base::FilePath> BackupDirectories() const {
    std::vector<base::FilePath> backups;
    base::FileEnumerator directories(
        browser()->GetProfile()->GetPath().AppendASCII("Ahoi").AppendASCII(
            "Arc Import Backups"),
        false, base::FileEnumerator::DIRECTORIES);
    for (auto path = directories.Next(); !path.empty();
         path = directories.Next()) {
      backups.push_back(std::move(path));
    }
    std::ranges::sort(backups);
    return backups;
  }

  base::ScopedTempDir source_directory_;
  std::unique_ptr<net::test_server::ControllableHttpResponse> first_response_;
  std::unique_ptr<net::test_server::ControllableHttpResponse> second_response_;
  raw_ptr<SessionBridge> bridge_ = nullptr;
  std::unique_ptr<ArcImportService> service_;
  tab_tree::TabTreeSnapshot previous_tree_;
  ArcImportPlan plan_;
  ArcImportPreparedState prepared_;
  std::string token_;
  std::string sidebar_json_;
  int initial_tab_count_ = 0;
};


}  // namespace test
}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_IMPORT_SERVICE_BROWSERTEST_SUPPORT_H_
