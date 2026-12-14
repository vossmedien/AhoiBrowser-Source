// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <string>
#include <utility>

#include "ahoi/browser/control/handlers/tab_actions.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"

namespace ahoi::control::tab_actions {
namespace {

// One-shot observer for `tab.navigate`: it reports the committed URL once the
// requested wait condition is met and then removes itself. Conditions of the
// page being replaced do not count, so everything waits for the commit of this
// navigation first.
class NavigationWaiter : public content::WebContentsObserver {
 public:
  NavigationWaiter(content::WebContents* contents,
                   NavigationWait wait,
                   int64_t navigation_id,
                   base::TimeDelta budget,
                   Completion completion)
      : content::WebContentsObserver(contents),
        wait_(wait),
        navigation_id_(navigation_id),
        completion_(std::move(completion)) {
    timeout_.Start(FROM_HERE, budget,
                   base::BindOnce(&NavigationWaiter::OnTimeout,
                                  base::Unretained(this)));
  }
  ~NavigationWaiter() override = default;

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (handle->GetNavigationId() != navigation_id_) return;
    if (!handle->HasCommitted()) {
      // A closing tab drops its pending navigation before it reports that it
      // is destroyed.
      Conclude(web_contents()->IsBeingDestroyed()
                   ? Fail(ErrorCode::kConflict, "the tab was closed")
                   : Fail(ErrorCode::kJobFailed,
                          "the navigation did not commit"));
      return;
    }
    if (handle->IsErrorPage()) {
      Conclude(Fail(ErrorCode::kJobFailed, "the page failed to load"));
      return;
    }
    committed_ = true;
    // A same-document navigation loads nothing, so no later condition comes.
    if (wait_ == NavigationWait::kCommit || handle->IsSameDocument()) Finish();
  }
  void DOMContentLoaded(content::RenderFrameHost* frame) override {
    if (committed_ && wait_ == NavigationWait::kDomContentLoaded &&
        frame->IsInPrimaryMainFrame())
      Finish();
  }
  void DidStopLoading() override {
    if (committed_ && wait_ == NavigationWait::kLoad) Finish();
  }
  void WebContentsDestroyed() override {
    timeout_.Stop();
    ReportCompletion(std::move(completion_),
                     Fail(ErrorCode::kConflict, "the tab was closed"));
    // The observed WebContents is still inside its own destruction; delete on
    // the next task so the observer list finishes first.
    base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                                 this);
  }

 private:
  void OnTimeout() {
    Conclude(Fail(ErrorCode::kJobFailed,
                  "the navigation did not reach the wait condition in time"));
  }

  void Finish() {
    Conclude(OkWith("committedUrl",
                    web_contents()->GetLastCommittedURL().spec()));
  }

  void Conclude(ControlResult result) {
    Observe(nullptr);
    ReportCompletion(std::move(completion_), std::move(result));
    delete this;
  }

  const NavigationWait wait_;
  const int64_t navigation_id_;
  bool committed_ = false;
  base::OneShotTimer timeout_;
  Completion completion_;
};

}  // namespace

void WaitForNavigation(content::WebContents* contents,
                       NavigationWait wait,
                       int64_t navigation_id,
                       base::TimeDelta budget,
                       Completion completion) {
  // Self-owned: deletes itself once it has reported.
  new NavigationWaiter(contents, wait, navigation_id, budget,
                       std::move(completion));
}

}  // namespace ahoi::control::tab_actions
