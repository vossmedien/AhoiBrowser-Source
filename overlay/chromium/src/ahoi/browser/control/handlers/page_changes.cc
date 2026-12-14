// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_changes.h"

#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/control/handlers/page_snapshot.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

struct ChangeState {
  base::WeakPtr<content::WebContents> contents;
  DeferredCompletion done;
  GURL url_before;
  std::optional<SnapshotText> before;
  ControlResult result;
};

void Answer(std::shared_ptr<ChangeState> state, base::DictValue changes) {
  if (!state->done) {
    return;
  }
  state->result.value.Set("changes", std::move(changes));
  std::move(state->done).Run(std::move(state->result));
}

base::DictValue Unavailable() {
  base::DictValue changes;
  changes.Set("available", false);
  return changes;
}

void CaptureAfter(std::shared_ptr<ChangeState> state) {
  content::WebContents* contents = state->contents.get();
  if (!contents) {
    base::DictValue changes;
    changes.Set("tabClosed", true);
    return Answer(std::move(state), std::move(changes));
  }
  const GURL url_after = contents->GetLastCommittedURL();
  // Compared without the fragment: an anchor jump keeps the document, and the
  // element references stay valid.
  GURL::Replacements no_ref;
  no_ref.ClearRef();
  if (url_after.ReplaceComponents(no_ref) !=
      state->url_before.ReplaceComponents(no_ref)) {
    base::DictValue changes;
    changes.Set("navigated", true);
    changes.Set("url", url_after.spec());
    return Answer(std::move(state), std::move(changes));
  }
  if (!state->before) {
    return Answer(std::move(state), Unavailable());
  }
  CaptureElements(
      contents,
      base::BindOnce(
          [](std::shared_ptr<ChangeState> state,
             std::optional<SnapshotText> after) {
            if (!after) {
              return Answer(std::move(state), Unavailable());
            }
            Answer(state, DiffSnapshots(*state->before, *after,
                                        kMaxChangeEntries));
          },
          state));
}

}  // namespace

void RunWithChangeReport(PageInputTool tool,
                         content::WebContents* contents,
                         const ControlParams& params,
                         DeferredCompletion done) {
  const base::Value* wanted = params.Find("changes");
  if (wanted && !wanted->is_bool()) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "changes must be a boolean"));
    return;
  }
  if (!contents || (wanted && !wanted->GetBool())) {
    tool(contents, params, std::move(done));
    return;
  }
  auto state = std::make_shared<ChangeState>();
  state->contents = contents->GetWeakPtr();
  state->done = std::move(done);
  state->url_before = contents->GetLastCommittedURL();
  ControlParams action = params.Clone();
  CaptureElements(
      contents,
      base::BindOnce(
          [](PageInputTool tool, std::shared_ptr<ChangeState> state,
             ControlParams action, std::optional<SnapshotText> before) {
            content::WebContents* contents = state->contents.get();
            if (!contents) {
              std::move(state->done).Run(ControlResult::Error(
                  "not_found", "the tab closed before the action"));
              return;
            }
            state->before = std::move(before);
            tool(contents, action,
                 base::BindOnce(
                     [](std::shared_ptr<ChangeState> state,
                        ControlResult result) {
                       if (!result.ok) {
                         // A failed action changed nothing worth reporting.
                         std::move(state->done).Run(std::move(result));
                         return;
                       }
                       state->result = std::move(result);
                       base::SequencedTaskRunner::GetCurrentDefault()
                           ->PostDelayedTask(
                               FROM_HERE,
                               base::BindOnce(&CaptureAfter, state),
                               kChangeSettleDelay);
                     },
                     state));
          },
          tool, state, std::move(action)));
}

}  // namespace ahoi::control
