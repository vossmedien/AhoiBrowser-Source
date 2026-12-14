// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_service_browsertest_support.h"

namespace ahoi::importer::arc {
namespace {

using test::ArcImportServiceBrowserTest;
using test::ConfirmedSelection;
using test::Store;

IN_PROC_BROWSER_TEST_F(
    ArcImportServiceBrowserTest,
    CommitsSlowNativeSplitThroughRealBackupAndSessionReceipt) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  const auto expected =
      MergeArcImportPlan(previous_tree_, plan_, ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, expected.status);
  ASSERT_TRUE(expected.merged_tree);
  ASSERT_TRUE(expected.applied_plan);
  auto append_order = previous_tree_;
  append_order.workspaces.insert(append_order.workspaces.end(),
                                 plan_.tree.workspaces.begin(),
                                 plan_.tree.workspaces.end());
  append_order.nodes.insert(append_order.nodes.end(), plan_.tree.nodes.begin(),
                            plan_.tree.nodes.end());
  ASSERT_NE(append_order, *expected.merged_tree)
      << "Fixture must exercise canonical ordering, not append-order equality";
  BrowserWindowInterface* const foreground =
      CreateBrowser(browser()->GetProfile());
  ui_test_utils::WaitUntilBrowserBecomeActive(foreground);
  ASSERT_TRUE(foreground->IsActive());
  ASSERT_FALSE(browser()->IsActive());

  base::test::TestFuture<ArcImportCommitResult> committed;
  service_->Commit(token_, ArcConflictResolution::kRename, ConfirmedSelection(),
                   browser(), committed.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return committed.IsReady() || (first_response_->has_received_request() &&
                                   second_response_->has_received_request());
  }));
  ASSERT_FALSE(committed.IsReady()) << "Import ended before native navigation";
  first_response_->WaitForRequest();
  second_response_->WaitForRequest();
  // Drain ready journal/session I/O without letting either navigation commit.
  // A fixed sleep or preloaded/prebound tab would conceal a premature receipt.
  content::RunAllTasksUntilIdle();
  ASSERT_FALSE(committed.IsReady());
  EXPECT_TRUE(service_->operation_in_progress());
  const auto pending = ReadArcImportJournal(browser()->GetProfile()->GetPath());
  ASSERT_EQ(ArcImportStatus::kOk, pending.status);
  ASSERT_EQ(ArcImportJournalState::kPrepared, pending.state);
  ASSERT_TRUE(pending.prepared);
  EXPECT_EQ(ArcImportPreparedPhase::kRuntimeMayHaveStarted,
            pending.prepared->phase);
  EXPECT_TRUE(pending.prepared->native_receipt_sha256.empty());
  ASSERT_EQ(2u, pending.prepared->native_member_ids.size());

  // Commit real HTTP navigations, but keep both streams open. Native session
  // readiness must not require complete page loading or network quiescence.
  const std::string padding(2048, ' ');
  first_response_->Send(
      net::HTTP_OK, "text/html",
      "<!doctype html><title>Imported first</title><p>First</p>" + padding);
  second_response_->Send(
      net::HTTP_OK, "text/html",
      "<!doctype html><title>Imported second</title><p>Second</p>" + padding);
  ASSERT_TRUE(committed.Wait());
  ASSERT_EQ(ArcImportStatus::kOk, committed.Get().status);
  EXPECT_EQ(1u, committed.Get().reconstructed_split_count);
  first_response_->Done();
  second_response_->Done();
  EXPECT_FALSE(service_->operation_in_progress());
  EXPECT_TRUE(foreground->IsActive());
  EXPECT_FALSE(browser()->IsActive());
  ASSERT_EQ(initial_tab_count_ + 2, browser()->GetTabStripModel()->count());
  EXPECT_EQ(ArcSplitVerification::kExact,
            VerifyArcSplitRuntime(browser(), bridge_, *expected.applied_plan,
                                  /*require_focus=*/true));
  EXPECT_EQ(plan_.tree.workspaces.front().id,
            bridge_->GetActiveWorkspaceForWindow(browser()));
  std::vector<base::WeakPtr<tabs::TabInterface>> members;
  for (const auto& id : plan_.splits.front().member_node_ids) {
    auto* const tab = bridge_->FindTabByTreeNodeId(id);
    ASSERT_TRUE(tab);
    members.push_back(tab->GetWeakPtr());
  }

  tab_tree::TabTreeSnapshot live;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&live));
  EXPECT_EQ(*expected.merged_tree, live);
  EXPECT_EQ(previous_tree_.undo_operations, live.undo_operations);
  const auto journal = ReadArcImportJournal(browser()->GetProfile()->GetPath());
  ASSERT_EQ(ArcImportStatus::kOk, journal.status);
  ASSERT_EQ(ArcImportJournalState::kCommitted, journal.state);
  ASSERT_TRUE(journal.committed);
  EXPECT_EQ(token_, journal.committed->snapshot_hash);
  EXPECT_EQ(1, journal.committed->metrics.reconstructed_splits);
  const auto backups = BackupDirectories();
  ASSERT_EQ(1u, backups.size());
  std::string manifest;
  ASSERT_TRUE(base::ReadFileToString(
      backups.front().AppendASCII("manifest.json"), &manifest));
  const auto backup = VerifyAndLoadArcImportBackup(
      browser()->GetProfile()->GetPath(),
      backups.front().BaseName().MaybeAsASCII(),
      base::HexEncodeLower(crypto::hash::Sha256(manifest)), token_);
  ASSERT_EQ(ArcImportStatus::kOk, backup.status);
  ASSERT_TRUE(backup.previous_tree);
  EXPECT_EQ(previous_tree_, *backup.previous_tree);
  std::string unchanged_source;
  ASSERT_TRUE(base::ReadFileToString(SidebarPath(), &unchanged_source));
  EXPECT_EQ(sidebar_json_, unchanged_source);

  base::test::TestFuture<bool> flushed;
  bridge_->FlushPersistenceForBackup(flushed.GetCallback());
  ASSERT_TRUE(flushed.Get());
  const auto durable_copy =
      source_directory_.GetPath().AppendASCII("durable-copy");
  ASSERT_TRUE(base::CopyFile(
      browser()->GetProfile()->GetPath().AppendASCII(kTabTreeDatabaseFilename),
      durable_copy));
  Store durable_store;
  ASSERT_TRUE(durable_store.Initialize(durable_copy));
  tab_tree::TabTreeSnapshot durable;
  ASSERT_EQ(Store::Result::kOk, durable_store.ExportSnapshot(&durable));
  EXPECT_EQ(live, durable);

  // Independently read the real native current-session file again. Do not feed
  // hand-built SessionWindows to the verifier in this orchestration test.
  auto* const session_service =
      SessionServiceFactory::GetForProfileIfExisting(browser()->GetProfile());
  ASSERT_TRUE(session_service);
  base::test::TestFuture<std::vector<std::unique_ptr<sessions::SessionWindow>>,
                         SessionID, bool>
      native;
  session_service->ResetFlushAndReadCurrentSessionForVerification(
      native.GetCallback());
  ASSERT_TRUE(native.Wait());
  EXPECT_FALSE(native.Get<2>());
  EXPECT_EQ(foreground->GetSessionID(), native.Get<1>());
  const auto receipt = VerifyArcSplitSessionWindows(
      *expected.applied_plan, browser()->GetSessionID(), native.Get<0>(),
      native.Get<1>(), /*require_focus=*/true);
  EXPECT_EQ(ArcSplitVerification::kExact, receipt.verification);
  EXPECT_TRUE(receipt.focus_verified);
  EXPECT_EQ(pending.prepared->expected_native_structure_sha256,
            receipt.structure_sha256);
  EXPECT_EQ(64u, receipt.receipt_sha256.size());

  // A completed import becomes ordinary user-owned state. Later navigation
  // metadata must survive replaying its exact source/selection, even though
  // it no longer equals the original Arc plan for those stable node IDs.
  const auto changed_node_id = plan_.splits.front().member_node_ids.front();
  ASSERT_EQ(Store::Result::kOk,
            bridge_->tab_tree_store()->UpdateSavedPageMetadata(
                changed_node_id, u"Later local page",
                GURL("https://example.test/after-import"), base::Time::Now()));
  tab_tree::TabTreeSnapshot replay_expected;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&replay_expected));
  EXPECT_NE(durable, replay_expected);
  ArcImportPlan replay_plan;
  std::string replay_token;
  ASSERT_EQ(ArcImportStatus::kOk,
            ArcImportServiceTestPeer::SeedFromFiles(
                service_.get(), source_directory_.GetPath(), &replay_plan,
                &replay_token));
  EXPECT_EQ(token_, replay_token);
  EXPECT_EQ(plan_, replay_plan);
  base::test::TestFuture<ArcImportCommitResult> replay;
  service_->Commit(replay_token, ArcConflictResolution::kRename,
                   ConfirmedSelection(), browser(), replay.GetCallback());
  ASSERT_TRUE(replay.Wait());
  EXPECT_EQ(ArcImportStatus::kNoChanges, replay.Get().status);
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&live));
  EXPECT_EQ(replay_expected, live);
  EXPECT_EQ(backups, BackupDirectories());
  EXPECT_EQ(initial_tab_count_ + 2, browser()->GetTabStripModel()->count());
  for (size_t i = 0; i < members.size(); ++i) {
    ASSERT_TRUE(members[i]);
    EXPECT_EQ(members[i].get(), bridge_->FindTabByTreeNodeId(
                                    plan_.splits.front().member_node_ids[i]));
  }
  const auto replay_journal =
      ReadArcImportJournal(browser()->GetProfile()->GetPath());
  EXPECT_EQ(ArcImportJournalState::kCommitted, replay_journal.state);
  EXPECT_EQ(journal.committed, replay_journal.committed);
  EXPECT_TRUE(foreground->IsActive());

  // E6 (#132): another selection over the same source merges by default. It
  // keeps the locally edited row instead of failing or overwriting it, needs
  // no backup and leaves the reconstructed split alone.
  ArcImportSelection other_selection = ConfirmedSelection();
  other_selection.reconstruct_splits = false;
  base::test::TestFuture<ArcImportCommitResult> different_selection;
  service_->Commit(replay_token, ArcConflictResolution::kRename,
                   other_selection, browser(),
                   different_selection.GetCallback());
  ASSERT_TRUE(different_selection.Wait());
  EXPECT_EQ(ArcImportStatus::kNoChanges, different_selection.Get().status);
  EXPECT_LE(1u, different_selection.Get().stats.preserved_item_count);
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&live));
  EXPECT_EQ(replay_expected, live);
  EXPECT_EQ(backups, BackupDirectories());
  EXPECT_EQ(initial_tab_count_ + 2, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       DestroyedPendingMemberCannotPublishCommittedReceipt) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  const auto expected =
      MergeArcImportPlan(previous_tree_, plan_, ArcConflictResolution::kRename);
  ASSERT_EQ(ArcImportStatus::kOk, expected.status);
  ASSERT_TRUE(expected.merged_tree);
  base::test::TestFuture<ArcImportCommitResult> committed;
  service_->Commit(token_, ArcConflictResolution::kRename, ConfirmedSelection(),
                   browser(), committed.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return committed.IsReady() || (first_response_->has_received_request() &&
                                   second_response_->has_received_request());
  }));
  ASSERT_FALSE(committed.IsReady());
  auto* const member = bridge_->FindTabByTreeNodeId(
      plan_.splits.front().member_node_ids.front());
  ASSERT_TRUE(member);
  member->Close();
  ASSERT_TRUE(committed.Wait());
  EXPECT_EQ(ArcImportStatus::kRecoveryRequired, committed.Get().status);
  EXPECT_FALSE(service_->operation_in_progress());
  const auto journal = ReadArcImportJournal(browser()->GetProfile()->GetPath());
  ASSERT_EQ(ArcImportStatus::kOk, journal.status);
  ASSERT_EQ(ArcImportJournalState::kPrepared, journal.state);
  ASSERT_TRUE(journal.prepared);
  EXPECT_EQ(ArcImportPreparedPhase::kManualRecoveryRequired,
            journal.prepared->phase);
  EXPECT_TRUE(journal.prepared->native_receipt_sha256.empty());
  tab_tree::TabTreeSnapshot live;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&live));
  // Failure after native mutation must preserve both stores for recovery,
  // never compensate the imported tree while a surviving tab still exists.
  EXPECT_EQ(*expected.merged_tree, live);
  EXPECT_EQ(1u, BackupDirectories().size());
  EXPECT_EQ(initial_tab_count_ + 1, browser()->GetTabStripModel()->count());
  EXPECT_TRUE(bridge_->FindTabByTreeNodeId(
      plan_.splits.front().member_node_ids.back()));
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       UserEditDuringNavigationIsNeverSuppressedOrRolledBack) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::test::TestFuture<ArcImportCommitResult> committed;
  service_->Commit(token_, ArcConflictResolution::kRename, ConfirmedSelection(),
                   browser(), committed.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return committed.IsReady() || (first_response_->has_received_request() &&
                                   second_response_->has_received_request());
  }));
  ASSERT_FALSE(committed.IsReady());
  const auto id = plan_.splits.front().member_node_ids.front();
  ASSERT_EQ(Store::Result::kOk,
            bridge_->tab_tree_store()->RenameNode(id, u"Keep my new title",
                                                  base::Time::Now()));
  first_response_->WaitForRequest();
  second_response_->WaitForRequest();
  first_response_->Send(
      net::HTTP_OK, "text/html",
      "<title>Imported first</title>" + std::string(2048, ' '));
  second_response_->Send(
      net::HTTP_OK, "text/html",
      "<title>Imported second</title>" + std::string(2048, ' '));
  ASSERT_TRUE(committed.Wait());
  EXPECT_EQ(ArcImportStatus::kRecoveryRequired, committed.Get().status);
  first_response_->Done();
  second_response_->Done();
  content::RunAllTasksUntilIdle();
  tab_tree::TreeNode node;
  ASSERT_EQ(Store::Result::kOk, bridge_->tab_tree_store()->GetNode(id, &node));
  EXPECT_EQ(u"Keep my new title", node.title);
  EXPECT_TRUE(bridge_->FindTabByTreeNodeId(id));
  const auto journal = ReadArcImportJournal(browser()->GetProfile()->GetPath());
  ASSERT_TRUE(journal.prepared);
  EXPECT_EQ(ArcImportPreparedPhase::kManualRecoveryRequired,
            journal.prepared->phase);
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       ExplicitRecoveryRestoresVerifiedBackupWithoutRetry) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ASSERT_NO_FATAL_FAILURE(PrepareFailedTreeOnlyImport());
  const auto backups = BackupDirectories();
  ASSERT_EQ(1u, backups.size());
  base::test::TestFuture<ArcImportPreview> result;
  service_->RecoverFailedImport(result.GetCallback());
  ASSERT_TRUE(result.Wait());
  EXPECT_EQ(ArcImportStatus::kOk, result.Get().status);
  EXPECT_TRUE(result.Get().snapshot_token.empty());
  EXPECT_FALSE(service_->operation_in_progress());
  tab_tree::TabTreeSnapshot restored;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&restored));
  EXPECT_EQ(previous_tree_, restored);
  EXPECT_EQ(ArcImportJournalState::kEmpty,
            ReadArcImportJournal(browser()->GetProfile()->GetPath()).state);
  EXPECT_EQ(backups, BackupDirectories());
  EXPECT_EQ(initial_tab_count_, browser()->GetTabStripModel()->count());
  EXPECT_FALSE(first_response_->has_received_request());
  EXPECT_FALSE(second_response_->has_received_request());
  const auto copy = source_directory_.GetPath().AppendASCII("restored-copy");
  ASSERT_TRUE(base::CopyFile(
      browser()->GetProfile()->GetPath().AppendASCII(kTabTreeDatabaseFilename),
      copy));
  Store durable;
  ASSERT_TRUE(durable.Initialize(copy));
  ASSERT_EQ(Store::Result::kOk, durable.ExportSnapshot(&restored));
  EXPECT_EQ(previous_tree_, restored);
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       RecoveryPreservesNewerTreeEdits) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ASSERT_NO_FATAL_FAILURE(PrepareFailedTreeOnlyImport());
  ASSERT_EQ(Store::Result::kOk,
            bridge_->tab_tree_store()->RenameNode(
                plan_.splits.front().member_node_ids.front(), u"New user title",
                base::Time::Now()));
  ExpectRecoveryRejectedWithoutTreeOrJournalChange();

  tab_tree::TabTreeSnapshot edited;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&edited));
  const auto backups = BackupDirectories();
  ASSERT_EQ(1u, backups.size());
  const auto path = browser()->GetProfile()->GetPath();
  const auto failed = ReadArcImportJournal(path);
  ASSERT_TRUE(failed.prepared);

  base::test::TestFuture<ArcImportPreview> stale;
  service_->DismissFailedImportKeepingCurrentTree(
      base::Uuid::GenerateRandomV4().AsLowercaseString(), stale.GetCallback());
  EXPECT_EQ(ArcImportStatus::kRecoveryRequired, stale.Get().status);
  EXPECT_EQ(failed.prepared, ReadArcImportJournal(path).prepared);

  base::test::TestFuture<ArcImportPreview> confirmed;
  service_->DismissFailedImportKeepingCurrentTree(
      prepared_.transaction_id, confirmed.GetCallback());
  EXPECT_EQ(ArcImportStatus::kOk, confirmed.Get().status);
  EXPECT_EQ(ArcImportJournalState::kEmpty, ReadArcImportJournal(path).state);
  EXPECT_FALSE(service_->operation_in_progress());
  tab_tree::TabTreeSnapshot current;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&current));
  EXPECT_EQ(edited, current);
  EXPECT_EQ(backups, BackupDirectories());
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       RecoveryPreservesNewTemporaryTabWorkspace) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ASSERT_NO_FATAL_FAILURE(PrepareFailedTreeOnlyImport());
  const auto id = plan_.tree.workspaces.front().id;
  ASSERT_TRUE(bridge_->SetActiveWorkspaceForWindow(
      browser(), id, WorkspaceActivationSource::kKeyboard));
  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  auto* tab = browser()->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(tab);
  ASSERT_FALSE(bridge_->FindTreeNodeIdForTab(tab));
  ASSERT_EQ(id, bridge_->GetWorkspaceForTab(tab));
  tab_tree::TabTreeSnapshot unchanged;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&unchanged));
  ASSERT_EQ(prepared_.expected_tree_sha256,
            ComputeArcImportTreeFingerprint(unchanged));
  const auto tab_identity = tab->GetWeakPtr();
  ExpectRecoveryRejectedWithoutTreeOrJournalChange();
  ASSERT_TRUE(tab_identity);
  EXPECT_EQ(id, bridge_->GetWorkspaceForTab(tab_identity.get()));
  EXPECT_EQ(initial_tab_count_ + 1, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       RecoveryPreservesBoundNativeTab) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ASSERT_NO_FATAL_FAILURE(PrepareFailedTreeOnlyImport());
  const auto id = plan_.splits.front().member_node_ids.front();
  auto hold_metadata = bridge_->DeferSavedPageMetadataForNodes({id});
  auto* tab = browser()->GetTabStripModel()->GetActiveTab();
  ASSERT_TRUE(bridge_->RestoreTabSessionMetadata(
      tab,
      {.workspace_id = plan_.tree.workspaces.front().id, .tree_node_id = id}));
  ASSERT_EQ(tab, bridge_->FindTabByTreeNodeId(id));
  ExpectRecoveryRejectedWithoutTreeOrJournalChange();
  EXPECT_EQ(tab, bridge_->FindTabByTreeNodeId(id));
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       RecoveryRejectsChangedBackup) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ASSERT_NO_FATAL_FAILURE(PrepareFailedTreeOnlyImport());
  const auto backups = BackupDirectories();
  ASSERT_EQ(1u, backups.size());
  ASSERT_TRUE(
      base::AppendToFile(backups.front().AppendASCII("manifest.json"), "\n"));
  ExpectRecoveryRejectedWithoutTreeOrJournalChange();
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       RecoveryRejectsCompletedNativeReceipt) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ASSERT_NO_FATAL_FAILURE(PrepareFailedTreeOnlyImport());
  prepared_.native_receipt_sha256 = std::string(64, 'a');
  ASSERT_TRUE(WriteArcImportPreparedJournal(browser()->GetProfile()->GetPath(),
                                            prepared_));
  ExpectRecoveryRejectedWithoutTreeOrJournalChange();
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       ChangedSourceAndWrongTokenCannotMutateDestination) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::test::TestFuture<ArcImportCommitResult> wrong_token;
  service_->Commit(token_ + "0", ArcConflictResolution::kRename,
                   ConfirmedSelection(), browser(), wrong_token.GetCallback());
  ASSERT_TRUE(wrong_token.Wait());
  EXPECT_EQ(ArcImportStatus::kStalePreview, wrong_token.Get().status);
  ASSERT_TRUE(base::AppendToFile(SidebarPath(), "\n"));
  base::test::TestFuture<ArcImportCommitResult> changed_source;
  service_->Commit(token_, ArcConflictResolution::kRename, ConfirmedSelection(),
                   browser(), changed_source.GetCallback());
  ASSERT_TRUE(changed_source.Wait());
  EXPECT_EQ(ArcImportStatus::kSourceChanged, changed_source.Get().status);
  tab_tree::TabTreeSnapshot unchanged;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&unchanged));
  EXPECT_EQ(previous_tree_, unchanged);
  EXPECT_TRUE(BackupDirectories().empty());
  const auto journal = ReadArcImportJournal(browser()->GetProfile()->GetPath());
  EXPECT_EQ(ArcImportStatus::kOk, journal.status);
  EXPECT_EQ(ArcImportJournalState::kEmpty, journal.state);
  EXPECT_EQ(initial_tab_count_, browser()->GetTabStripModel()->count());
  EXPECT_FALSE(first_response_->has_received_request());
  EXPECT_FALSE(second_response_->has_received_request());
}

IN_PROC_BROWSER_TEST_F(ArcImportServiceBrowserTest,
                       HistoryOnlyAndSidebarReplayKeepNativeTree) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  const auto history_path = source_directory_.GetPath().AppendASCII("Arc")
      .AppendASCII("User Data").AppendASCII("Default").AppendASCII("History");
  sql::Database history(sql::test::kTestTag);
  ASSERT_TRUE(history.Open(history_path));
  ASSERT_TRUE(test_support::WriteSyntheticHistory(
      history, {{.url = "https://history-only.example/", .title = "Synthetic",
                 .last_visit = base::Time::Now() - base::Days(1)}}));
  history.Close();
  ASSERT_TRUE(base::SetPosixFilePermissions(history_path, 0600));
  auto selection = ConfirmedSelection();
  selection.import_sidebar = false;
  selection.import_history = true;
  // A fresh history backup must serialize the authoritative native tree,
  // including a target whose initial durable snapshot is not present yet.
  const auto tree_path = browser()->GetProfile()->GetPath()
                             .AppendASCII(kTabTreeDatabaseFilename);
  ASSERT_TRUE(base::DeleteFile(tree_path));
  ASSERT_FALSE(base::PathExists(tree_path));
  base::test::TestFuture<ArcImportCommitResult> imported;
  service_->Commit(token_, ArcConflictResolution::kRename, selection, browser(),
                   imported.GetCallback());
  ASSERT_TRUE(imported.Wait());
  EXPECT_EQ(ArcImportStatus::kOk, imported.Get().status);
  EXPECT_EQ(1u, imported.Get().history.added_pages);
  tab_tree::TabTreeSnapshot unchanged;
  ASSERT_TRUE(bridge_->ExportTabTreeSnapshot(&unchanged));
  EXPECT_EQ(previous_tree_, unchanged);
  EXPECT_EQ(initial_tab_count_, browser()->GetTabStripModel()->count());
  // Combined import creates the sidebar, then identical history is a no-op.
  selection.import_sidebar = true;
  selection.reconstruct_splits = false;
  for (int attempt = 0; attempt < 2; ++attempt) {
    base::test::TestFuture<ArcImportCommitResult> combined;
    service_->Commit(token_, ArcConflictResolution::kRename, selection, browser(),
                     combined.GetCallback());
    ASSERT_TRUE(combined.Wait());
    EXPECT_EQ(ArcImportStatus::kNoChanges, combined.Get().history.status);
    EXPECT_TRUE(combined.Get().history.selected);
    EXPECT_FALSE(service_->operation_in_progress());
  }
}

}  // namespace
}  // namespace ahoi::importer::arc
