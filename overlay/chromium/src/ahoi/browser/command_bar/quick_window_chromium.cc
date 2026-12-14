// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <utility>

#include "ahoi/browser/command_bar/quick_window.h"
#include "ahoi/browser/navigation/link_routing_target_chooser.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/website_session_context.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace ahoi::quick_window {
namespace {

bool IsEligibleProfile(const Profile* profile) {
  return profile && profile->IsRegularProfile() && !profile->IsOffTheRecord();
}

// Handoff 146 #6: a Quick Window page reopened in a Workspace with its own
// website sessions is closed afterwards, which `beforeunload` can delay. A
// repeated adoption of that same page must not open it a second time.
const void* const kReopenedForAdoptionKey = &kReopenedForAdoptionKey;

class AdoptionState : public base::SupportsUserData::Data,
                      public content::WebContentsObserver {
 public:
  explicit AdoptionState(content::WebContents* source)
      : content::WebContentsObserver(source) {}

  base::WeakPtr<AdoptionState> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }
  bool pending = false;
  base::WeakPtr<content::WebContents> destination;
  // The URL the destination was reopened with; same-document changes in the
  // source (pushState, fragments) do not change which page was adopted.
  GURL reopened_url;

 private:
  void BeforeUnloadFired(bool proceed) override {
    if (!proceed) {
      pending = false;
    }
  }
  void BeforeUnloadDialogCancelled() override { pending = false; }
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (handle->IsInPrimaryMainFrame() && handle->HasCommitted() &&
        !handle->IsSameDocument()) {
      // An answer for an old document cannot adopt or close its replacement.
      weak_factory_.InvalidateWeakPtrs();
      pending = false;
      destination.reset();
      reopened_url = GURL();
    }
  }
  base::WeakPtrFactory<AdoptionState> weak_factory_{this};
};

AdoptionState* StateFor(content::WebContents* contents) {
  return static_cast<AdoptionState*>(
      contents->GetUserData(kReopenedForAdoptionKey));
}

// A normal window created only to receive this page is not shown yet. Every
// path that does not fill it must close it instead of leaving it hidden.
void CloseUnusedCreatedTarget(BrowserWindowInterface* target, bool created) {
  if (created && target && !target->IsDeleteScheduled() &&
      target->GetTabStripModel()->empty() && target->GetWindow()) {
    target->GetWindow()->Close();
  }
}

}  // namespace

BrowserWindowInterface* CreateAndShowQuickWindow(
    Profile* profile,
    const gfx::Rect& anchor_bounds) {
  if (!IsEligibleProfile(profile)) {
    return nullptr;
  }

  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP, profile,
                                   /*from_user_gesture=*/true);
  params.is_trusted_source = true;
  params.omit_from_session_restore = true;
  params.should_trigger_session_restore = false;
  params.initial_bounds = CalculateQuickWindowBounds(anchor_bounds);
  params.initial_origin_specified =
      BrowserWindowCreateParams::ValueSpecified::kSpecified;
  params.user_title = l10n_util::GetStringUTF8(IDS_AHOI_QUICK_WINDOW_TITLE);
  BrowserWindowInterface* const quick_browser =
      CreateBrowserWindow(std::move(params));
  if (!quick_browser) {
    return nullptr;
  }

  if (!chrome::AddAndReturnTabAt(quick_browser, GURL(url::kAboutBlankURL),
                                 /*index=*/-1, /*foreground=*/true)) {
    if (quick_browser->GetWindow()) {
      quick_browser->GetWindow()->Close();
    }
    return nullptr;
  }
  if (quick_browser->GetWindow()) {
    quick_browser->GetWindow()->Show();
  }
  BrowserView* const quick_view =
      BrowserView::GetBrowserViewForBrowser(quick_browser);
  if (!quick_view || !quick_view->ShowAhoiCommandBar(IDC_FOCUS_LOCATION)) {
    chrome::FocusLocationBar(quick_browser);
  }
  return quick_browser;
}

bool CanMoveActiveTabToNormalWindow(
    const BrowserWindowInterface* popup_browser) {
  if (!popup_browser ||
      popup_browser->IsDeleteScheduled() ||
      popup_browser->GetType() != BrowserWindowInterface::TYPE_POPUP ||
      !IsEligibleProfile(popup_browser->GetProfile()) ||
      !popup_browser->GetTabStripModel() ||
      popup_browser->GetTabStripModel()->active_index() < 0) {
    return false;
  }
  content::WebContents* const contents =
      popup_browser->GetTabStripModel()->GetActiveWebContents();
  return contents && (!StateFor(contents) || !StateFor(contents)->pending);
}

namespace {

// ADR 0011 step 2 (handoff 050): the adopting window can be hidden behind a
// window of another Profile that a hand-over presented in its frame (for
// example a fully separated Workspace), or be newly created. Showing it
// directly would put two windows over one frame; the regular hand-over
// presents it in the presented window's frame and hides that one instead.
void ShowAdoptingWindow(BrowserWindowInterface* target) {
  ui::BaseWindow* const window = target->GetWindow();
  if (!window) {
    return;
  }
  if (!window->IsVisible() && !window->IsMinimized()) {
    BrowserWindowInterface* presented = nullptr;
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [target, &presented](BrowserWindowInterface* candidate) {
          ui::BaseWindow* const candidate_window = candidate->GetWindow();
          if (candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              candidate->GetProfile() != target->GetProfile() &&
              candidate_window && candidate_window->IsVisible() &&
              !candidate_window->IsMinimized()) {
            presented = candidate;
            return false;
          }
          return true;
        });
    if (presented) {
      session::PresentProfileWindow(target->GetProfile(), presented,
                                    base::DoNothing());
      return;
    }
  }
  window->Show();
  window->Activate();
}

}  // namespace

bool MoveActiveTabToNormalWindow(BrowserWindowInterface* popup_browser) {
  if (!CanMoveActiveTabToNormalWindow(popup_browser)) {
    return false;
  }

  TabStripModel* const source_model = popup_browser->GetTabStripModel();
  content::WebContents* const contents = source_model->GetActiveWebContents();
  if (AdoptionState* state = StateFor(contents); state && state->destination) {
    // The destination must still be the page reopened from this source: one
    // entry requested for its URL. Server redirects keep that entry; any
    // later navigation in the destination stops the retry.
    content::NavigationController& destination =
        state->destination->GetController();
    content::NavigationEntry* const reopened =
        destination.GetEntryCount() == 1 ? destination.GetEntryAtIndex(0)
                                         : nullptr;
    if (!reopened ||
        reopened->GetOriginalRequestURL() != state->reopened_url) {
      return false;
    }
    BrowserWindowInterface* destination_window = nullptr;
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [&destination_window, state,
         popup_browser](BrowserWindowInterface* candidate) {
          if (!candidate->IsDeleteScheduled() &&
              candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              candidate->GetProfile() == popup_browser->GetProfile() &&
              candidate->GetTabStripModel()->GetIndexOfWebContents(
                  state->destination.get()) != TabStripModel::kNoTab) {
            destination_window = candidate;
            return false;
          }
          return true;
        });
    if (!destination_window) {
      return false;
    }
    // A veto leaves an existing destination. Retry closes this exact source;
    // it never reopens the URL or transfers state to a different MRU window.
    state->pending = true;
    const auto state_weak = state->GetWeakPtr();
    const auto source_weak = popup_browser->GetWeakPtr();
    const auto contents_weak = contents->GetWeakPtr();
    ShowAdoptingWindow(destination_window);
    if (source_weak && contents_weak && !source_weak->IsDeleteScheduled() &&
        source_weak->GetTabStripModel()->GetIndexOfWebContents(
            contents_weak.get()) != TabStripModel::kNoTab) {
      source_weak->GetTabStripModel()->CloseWebContents(
          contents_weak.get(), TabCloseTypes::CLOSE_USER_GESTURE);
    } else if (state_weak) {
      state_weak->pending = false;
    }
    return true;
  }

  BrowserWindowInterface* target = nullptr;
  ForEachCurrentAndNewBrowserWindowInterfaceOrderedByActivation(
      [popup_browser, &target](BrowserWindowInterface* candidate) {
        if (candidate != popup_browser &&
            !candidate->IsDeleteScheduled() &&
            candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            candidate->GetProfile() == popup_browser->GetProfile()) {
          target = candidate;
          return false;
        }
        return true;
      });
  const bool created_target = !target;
  if (!target) {
    target = CreateBrowserWindow(BrowserWindowCreateParams(
        popup_browser->GetProfile(), /*from_user_gesture=*/true));
  }
  if (!target) {
    return false;
  }

  // Handoff 011 S7 and ADR 0011: a Quick Window page runs in the Profile's
  // shared website session. Moving that WebContents into a Workspace with its
  // own website sessions would mix two accounts, so the page is reopened
  // there instead and loads in that Workspace's own session.
  SessionBridge* const bridge =
      SessionBridgeFactory::GetForProfile(target->GetProfile());
  const std::optional<base::Uuid> target_workspace =
      bridge ? bridge->GetActiveWorkspaceForWindow(target) : std::nullopt;
  const auto target_binding =
      bridge && bridge->is_ready()
          ? bridge->GetWebsiteSessionBindingForWindow(target)
          : std::nullopt;
  const auto source_binding = session::WebsiteSessionBindingForWebContents(
      popup_browser->GetProfile(), contents);
  if (!target_workspace || !target_binding || !source_binding) {
    if (created_target && target->GetTabStripModel()->empty() &&
        target->GetWindow()) {
      target->GetWindow()->Close();
    }
    return false;
  }
  if (*target_binding != *source_binding) {
    const GURL url = contents ? contents->GetLastCommittedURL() : GURL();
    if (!url.is_valid() || url.IsAboutBlank()) {
      if (created_target && target->GetWindow()) {
        target->GetWindow()->Close();
      }
      return false;
    }
    if (!popup_browser->GetWindow() || !bridge->is_ready()) {
      CloseUnusedCreatedTarget(target, created_target);
      return false;
    }
    std::u16string workspace_name;
    if (WorkspaceService* service =
            WorkspaceServiceFactory::GetForProfile(target->GetProfile())) {
      for (const auto& workspace : service->ordered_workspaces()) {
        if (workspace.id == *target_workspace) {
          workspace_name = workspace.name;
          break;
        }
      }
    }
    if (workspace_name.empty()) {
      CloseUnusedCreatedTarget(target, created_target);
      return false;
    }
    auto state = std::make_unique<AdoptionState>(contents);
    const auto state_weak = state->GetWeakPtr();
    state->pending = true;
    contents->SetUserData(kReopenedForAdoptionKey, std::move(state));
    const bool shown = navigation::ShowWebsiteSessionChangeConfirmation(
        popup_browser->GetWindow()->GetNativeWindow(), workspace_name,
        /*adopting_quick_window=*/true,
        base::BindOnce(
            [](base::WeakPtr<AdoptionState> state,
               base::WeakPtr<BrowserWindowInterface> source,
               base::WeakPtr<BrowserWindowInterface> target,
               base::Uuid workspace_id,
               session::WebsiteSessionBinding expected_binding,
               GURL url, bool created_target, bool accepted) {
              const auto give_up = [&] {
                if (state) {
                  state->pending = false;
                }
                CloseUnusedCreatedTarget(target.get(), created_target);
              };
              if (!state) {
                CloseUnusedCreatedTarget(target.get(), created_target);
                return;
              }
              if (!accepted || !source || !target ||
                  source->IsDeleteScheduled() || target->IsDeleteScheduled() ||
                  source->GetTabStripModel()->GetActiveWebContents() !=
                      state->web_contents() ||
                  state->web_contents()->GetLastCommittedURL() != url) {
                give_up();
                return;
              }
              SessionBridge* bridge =
                  SessionBridgeFactory::GetForProfile(target->GetProfile());
              if (!bridge || !bridge->is_ready() ||
                  !bridge->SetActiveWorkspaceForWindow(
                      target.get(), workspace_id,
                      WorkspaceActivationSource::kRouting)) {
                give_up();
                return;
              }
              if (!state || !source || !target ||
                  target->IsDeleteScheduled()) {
                give_up();
                return;
              }
              const auto binding =
                  bridge->GetWebsiteSessionBindingForWindow(target.get());
              if (!binding || *binding != expected_binding) {
                give_up();
                return;
              }
              // OpenGURL uses PAGE_TRANSITION_LINK, which inherits the native
              // active tab's partition even when that tab is in another
              // Workspace. This is an explicit browser UI context change.
              NavigateParams params(target.get(), url,
                                    ui::PAGE_TRANSITION_AUTO_BOOKMARK);
              params.disposition = WindowOpenDisposition::kNewForegroundTab;
              params.url_typed_with_http_scheme = url.SchemeIs(url::kHttpScheme);
              ::Navigate(&params);
              if (!state || !source || !target ||
                  target->IsDeleteScheduled() ||
                  !params.navigated_or_inserted_contents) {
                give_up();
                return;
              }
              state->reopened_url = url;
              state->destination =
                  params.navigated_or_inserted_contents->GetWeakPtr();
              state->pending = true;
              // Presentation and native close may synchronously destroy the
              // source; retain only weak handles across either call.
              const auto source_contents = state->web_contents()->GetWeakPtr();
              ShowAdoptingWindow(target.get());
              if (source && source_contents &&
                  !source->IsDeleteScheduled() &&
                  source->GetTabStripModel()->GetIndexOfWebContents(
                      source_contents.get()) != TabStripModel::kNoTab) {
                source->GetTabStripModel()->CloseWebContents(
                    source_contents.get(), TabCloseTypes::CLOSE_USER_GESTURE);
              } else if (state) {
                state->pending = false;
              }
            },
            state_weak, popup_browser->GetWeakPtr(), target->GetWeakPtr(),
            *target_workspace, *target_binding, url, created_target));
    if (!shown) {
      if (state_weak) {
        state_weak->pending = false;
      }
      CloseUnusedCreatedTarget(target, created_target);
    }
    return shown;
  }

  std::unique_ptr<tabs::TabModel> tab =
      source_model->DetachTabAtForInsertion(source_model->active_index());
  if (!tab) {
    if (created_target && target->GetWindow()) {
      target->GetWindow()->Close();
    }
    return false;
  }

  target->GetTabStripModel()->InsertDetachedTabAt(
      target->GetTabStripModel()->count(), std::move(tab),
      AddTabTypes::ADD_ACTIVE);
  ShowAdoptingWindow(target);
  // Detaching the final popup tab follows Chromium's normal empty-window
  // lifecycle. The WebContents and its renderer/navigation state stay intact.
  return true;
}

}  // namespace ahoi::quick_window
