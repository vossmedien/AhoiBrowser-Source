// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_TAB_ORGANIZATION_TAB_ORGANIZATION_DIALOG_H_
#define AHOI_BROWSER_UI_TAB_ORGANIZATION_TAB_ORGANIZATION_DIALOG_H_

#include <memory>
#include <optional>

#include "ahoi/browser/ui/tab_organization/tab_organization_proposal.h"
#include "base/functional/callback.h"

namespace views {
class BubbleDialogDelegate;
class View;
}  // namespace views

namespace ahoi::tab_organization {

enum class CommitOutcome { kApplied, kStale, kFailed, kOwnerUnavailable };

// Owner-bound, read-only capture of the same window/workspace/profile and
// complete native split snapshot. No capture side effects or fallback context.
using CaptureCallback = base::RepeatingCallback<std::optional<Snapshot>()>;

// Exactly one synchronous callback per explicit confirmation. The owner must
// revalidate again on the store sequence, then perform ONE atomic operation;
// callbacks/observers can invalidate ownership during dialog notification.
// Capture failure/expired ownership returns kOwnerUnavailable, never a retry
// into another context. kApplied means the accepted mutation was committed.
using CommitCallback =
    base::RepeatingCallback<CommitOutcome(const Proposal&)>;

// Creates content only. The caller keeps the delegate/widget in its existing
// native modal owner, applies dialog_style::ApplyDialogChrome after
// CreateBubble, and uses ModalOverlayController for show/close/focus/Reduced
// Motion. The
// request_close callback must request that controlled close. No standalone
// launch, widget, store write, page navigation or new modal coordinator here.
[[nodiscard]] std::unique_ptr<views::BubbleDialogDelegate>
CreateTabOrganizationDialog(views::View* anchor,
                            Snapshot initial_snapshot,
                            Request request,
                            CaptureCallback capture,
                            CommitCallback commit,
                            base::RepeatingClosure request_close);

}  // namespace ahoi::tab_organization

#endif  // AHOI_BROWSER_UI_TAB_ORGANIZATION_TAB_ORGANIZATION_DIALOG_H_
