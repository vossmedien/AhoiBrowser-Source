// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The preview card next to the command bar: data only from what the browser
// already has (a live tab's thumbnail through the sidebar's thumbnail cache,
// the row's icon, the local history's last visit). Nothing is loaded for it.

#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_controller.h"
#include "ahoi/browser/command_bar/command_bar_live_preview.h"
#include "ahoi/browser/command_bar/command_bar_preview.h"
#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "base/functional/bind.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/grit/generated_resources.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/tabs/public/tab_interface.h"
#include "components/url_formatter/url_formatter.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"

namespace ahoi {

namespace {

std::u16string FormatLastVisit(base::Time visit) {
  const base::TimeDelta age = base::Time::Now() - visit;
  return l10n_util::GetStringFUTF16(
      IDS_AHOI_COMMAND_BAR_PREVIEW_LAST_VISIT,
      ui::TimeFormat::Simple(ui::TimeFormat::FORMAT_ELAPSED,
                             ui::TimeFormat::LENGTH_LONG,
                             age.is_positive() ? age : base::TimeDelta()));
}

}  // namespace

void CommandBarController::CreatePreview() {
  preview_ = std::make_unique<CommandBarPreview>(base::BindRepeating(
      &CommandBarController::ResolvePreview, base::Unretained(this)));
  view_->SetPreviewCallback(base::BindRepeating(
      [](base::WeakPtr<CommandBarController> controller,
         const CommandBarSuggestion* suggestion, views::View* row) {
        if (!controller || !controller->preview_) {
          return;
        }
        if (suggestion) {
          controller->PreparePreview(*suggestion);
        }
        controller->preview_->OnSelectionChanged(suggestion, row);
      },
      weak_ptr_factory_.GetWeakPtr()));
}

void CommandBarController::ResetPreview() {
  preview_.reset();
  live_preview_.reset();
  preview_thumbnail_.reset();
  preview_thumbnail_tab_ = -1;
}

tabs::TabInterface* CommandBarController::FindPreviewTab(
    const CommandBarSuggestion& suggestion) const {
  if (!suggestion.item.has_value() ||
      (suggestion.item->type != CommandItemType::kOpenTab &&
       suggestion.item->type != CommandItemType::kSavedPage) ||
      browser_->GetProfile()->IsOffTheRecord()) {
    return nullptr;
  }
  SessionBridge* const bridge =
      SessionBridgeFactory::GetForProfile(browser_->GetProfile());
  tabs::TabInterface* const tab =
      bridge ? bridge->FindTabForOpenTabStableId(suggestion.item->stable_id)
             : nullptr;
  return tab && tab->GetContents() ? tab : nullptr;
}

void CommandBarController::PreparePreview(
    const CommandBarSuggestion& suggestion) {
  if (tabs::TabInterface* const tab = FindPreviewTab(suggestion)) {
    const int handle = tab->GetHandle().raw_value();
    if (!preview_thumbnail_ || preview_thumbnail_tab_ != handle) {
      preview_thumbnail_ = std::make_unique<sidebar::CachedTabThumbnail>(
          base::BindRepeating(&CommandBarController::RefreshPreview,
                              weak_ptr_factory_.GetWeakPtr()));
      preview_thumbnail_tab_ = handle;
      preview_thumbnail_->Observe(tab);
    }
    if (preview_thumbnail_->NeedsFreshCapture(tab)) {
      if (ThumbnailTabHelper* const helper = ThumbnailTabHelper::From(tab)) {
        // The sidebar's path: copy the already-rendered surface. This never
        // activates, navigates or loads a tab.
        helper->CaptureThumbnailOnTabBackgrounded();
      }
    }
    return;
  }
  // The last visit of a website row comes from the local history only.
  const std::optional<GURL>& url = suggestion.destination_url;
  if (!history_service_ || !url || !url->SchemeIsHTTPOrHTTPS() ||
      preview_visits_.Peek(*url) != preview_visits_.end()) {
    return;
  }
  history_service_->QueryURL(
      *url,
      base::BindOnce(
          [](base::WeakPtr<CommandBarController> controller, GURL page_url,
             history::QueryURLResult result) {
            if (!controller) {
              return;
            }
            controller->preview_visits_.Put(
                page_url, result.success && !result.row.last_visit().is_null()
                              ? std::make_optional(result.row.last_visit())
                              : std::nullopt);
            controller->RefreshPreview();
          },
          weak_ptr_factory_.GetWeakPtr(), *url),
      &preview_task_tracker_);
}

void CommandBarController::RefreshPreview() {
  if (preview_) {
    preview_->Refresh();
  }
}

std::optional<CommandBarPreviewData> CommandBarController::ResolvePreview(
    const CommandBarSuggestion& suggestion) {
  tabs::TabInterface* const tab = FindPreviewTab(suggestion);
  const CommandBarPreviewKind kind =
      GetCommandBarPreviewKind(suggestion, tab != nullptr);
  if (kind == CommandBarPreviewKind::kNone ||
      !suggestion.destination_url.has_value()) {
    return std::nullopt;
  }
  const GURL& url = *suggestion.destination_url;
  CommandBarPreviewData data{
      .title = suggestion.title,
      .address = url_formatter::FormatUrl(
          url,
          url_formatter::kFormatUrlOmitDefaults |
              url_formatter::kFormatUrlOmitHTTPS |
              url_formatter::kFormatUrlOmitTrivialSubdomains,
          base::UnescapeRule::SPACES, nullptr, nullptr, nullptr),
      .icon = suggestion.icon,
  };
  if (kind == CommandBarPreviewKind::kThumbnail) {
    if (preview_thumbnail_ &&
        preview_thumbnail_tab_ == tab->GetHandle().raw_value()) {
      data.thumbnail = preview_thumbnail_->image();
    }
    data.awaiting_thumbnail = data.thumbnail.isNull();
    return data;
  }

  std::optional<base::Time> visit;
  bool visit_known = false;
  if (suggestion.item.has_value() &&
      suggestion.item->type == CommandItemType::kHistory &&
      !suggestion.item->last_used.is_null()) {
    visit = suggestion.item->last_used;
    visit_known = true;
  } else if (const auto cached = preview_visits_.Peek(url);
             cached != preview_visits_.end()) {
    visit = cached->second;
    visit_known = true;
  }
  const bool website_suggestion =
      suggestion.kind == CommandBarSuggestionKind::kWebNavigation ||
      suggestion.kind == CommandBarSuggestionKind::kWebGuessedSite;
  std::u16string detail;
  if (visit_known) {
    detail = visit.has_value()
                 ? FormatLastVisit(*visit)
                 : l10n_util::GetStringUTF16(
                       IDS_AHOI_COMMAND_BAR_PREVIEW_NEVER_VISITED);
  }
  if (website_suggestion) {
    const std::u16string source = l10n_util::GetStringUTF16(
        IDS_AHOI_COMMAND_BAR_PREVIEW_WEBSITE_SUGGESTION);
    detail = detail.empty() ? source : base::StrCat({detail, u" · ", source});
  }
  data.detail = std::move(detail);
  // No thumbnail for an info card: render the page live, cookie-free, once
  // the card is actually shown (the card's own delay already passed).
  if (CommandBarLivePreview::CanPreview(url)) {
    if (!live_preview_) {
      live_preview_ = std::make_unique<CommandBarLivePreview>(
          browser_->GetProfile(),
          base::BindRepeating(&CommandBarController::OnLivePreviewReady,
                              base::Unretained(this)));
    }
    live_preview_->Load(url);
    if (live_preview_->IsReadyFor(url)) {
      data.live_view =
          base::BindRepeating(&CommandBarLivePreview::CreateView,
                              base::Unretained(live_preview_.get()));
    } else {
      // The large icon stays while the page loads; no "not opened" caption.
      data.awaiting_thumbnail = true;
    }
  }
  return data;
}

void CommandBarController::OnLivePreviewReady() {
  if (preview_) {
    preview_->Refresh();
  }
}

}  // namespace ahoi
