// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_controller.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

#include "ahoi/browser/command_bar/command_bar_decorations.h"
#include "ahoi/browser/command_bar/command_bar_domain_guess.h"
#include "ahoi/browser/command_bar/command_bar_live_preview.h"
#include "ahoi/browser/command_bar/command_bar_preview.h"
#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/command_bar/command_bar_web_suggest_fetcher.h"
#include "ahoi/browser/command_bar/command_execution_adapter.h"
#include "ahoi/browser/command_bar/command_execution_adapter_internal.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/session/command_service_factory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/site_favicon_fetcher.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/trace_event/trace_event.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url_service.h"
#include "components/strings/grit/components_strings.h"
#include "components/url_formatter/url_formatter.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/url_constants.h"

namespace ahoi {

namespace {

// Local rows; the opt-in web group adds up to kMaximumWebSuggestions above.
constexpr size_t kMaximumSuggestions = 5u;

bool IsPageItem(CommandItemType type) {
  return type == CommandItemType::kOpenTab ||
         type == CommandItemType::kSavedPage ||
         type == CommandItemType::kHistory;
}

// Only page rows use the trailing kind label. Commands keep their shortcuts.
void PresentPageItem(const CommandItem& item,
                     CommandBarSuggestion& suggestion) {
  if (!IsPageItem(item.type)) {
    return;
  }
  std::u16string domain;
  if (item.url.has_value() && item.url->SchemeIsHTTPOrHTTPS()) {
    std::string_view host = item.url->host();
    if (host.starts_with("www.")) {
      host.remove_prefix(4u);
    }
    domain = base::UTF8ToUTF16(host);
  }
  const base::TimeDelta age = base::Time::Now() - item.last_used;
  if (item.type == CommandItemType::kHistory && !item.last_used.is_null() &&
      age.is_positive()) {
    suggestion.subtitle = ui::TimeFormat::Simple(
        ui::TimeFormat::FORMAT_ELAPSED, ui::TimeFormat::LENGTH_LONG, age);
  } else if (!domain.empty()) {
    suggestion.subtitle = std::move(domain);
  } else {
    suggestion.subtitle = item.secondary_text;
  }
  suggestion.secondary_text = l10n_util::GetStringUTF16(
      item.type == CommandItemType::kOpenTab ? IDS_AHOI_COMMAND_BAR_KIND_OPEN_TAB
      : item.type == CommandItemType::kSavedPage
          ? IDS_AHOI_COMMAND_BAR_KIND_SAVED_PAGE
          : IDS_AHOI_COMMAND_BAR_KIND_HISTORY);
}
constexpr size_t kMaximumIndexedCandidates = 64u;
constexpr base::TimeDelta kHistoryRefreshInterval = base::Seconds(30);

const gfx::VectorIcon* GetCommandIcon(std::string_view stable_id) {
  if (stable_id == "page.copy-link")
    return &vector_icons::kLinkIcon;
  if (stable_id == "page.copy-markdown-link")
    return &vector_icons::kContentCopyIcon;
  if (stable_id == "page.reading-mode")
    return &vector_icons::kDescriptionIcon;
  if (stable_id == "page.open-in-browser")
    return &vector_icons::kOpenInNewFlippableIcon;
  if (stable_id == "browser.downloads")
    return &vector_icons::kDownloadIcon;
  if (stable_id == "browser.history")
    return &vector_icons::kHistoryIcon;
  if (stable_id == "browser.settings")
    return &vector_icons::kSettingsIcon;
  if (stable_id == "browser.reload" ||
      stable_id == "browser.reload-bypassing-cache" ||
      stable_id == "developer.clear-site-cache" ||
      stable_id == "developer.reset-page") {
    return &vector_icons::kRefreshIcon;
  }
  if (stable_id == "developer.reveal-passwords" ||
      stable_id.starts_with("http-auth.")) {
    return &vector_icons::kPasswordManagerIcon;
  }
  if (stable_id == "developer.toggle-images" ||
      stable_id == "developer.screenshot-visible" ||
      stable_id == "developer.screenshot-full-page") {
    return &vector_icons::kPhotoIcon;
  }
  if (stable_id.starts_with(internal::kMoveToWorkspaceCommandPrefix)) {
    return &vector_icons::kArrowRightAltIcon;
  }
  if (stable_id.starts_with(internal::kMergeWorkspaceCommandPrefix)) {
    return &vector_icons::kFolderOpenIcon;
  }
  if (stable_id.starts_with("developer.") || stable_id == "browser.devtools" ||
      stable_id == "browser.view-source") {
    return &vector_icons::kCodeIcon;
  }
  return nullptr;
}

}  // namespace

CommandBarController::CommandBarController(
    BrowserWindowInterface* browser,
    ModalOverlayController* modal_overlay_controller,
    views::View* sidebar_host)
    : browser_(browser), modal_overlay_controller_(modal_overlay_controller) {
  CHECK(browser_);
  tab_strip_model_ = browser_->GetTabStripModel();
  CHECK(tab_strip_model_);
  CHECK(modal_overlay_controller_);
  tab_strip_model_->AddObserver(this);

  Profile* profile = browser_->GetProfile();
  if (!profile) {
    return;
  }
  if (profile->IsOffTheRecord()) {
    // Strict OTR boundary: this parser/index exists only for this controller,
    // remains empty, and is destroyed with the private window.
    ephemeral_command_service_ = std::make_unique<CommandService>();
    command_service_ = ephemeral_command_service_.get();
  } else if (profile->IsRegularProfile()) {
    command_service_ = CommandServiceFactory::GetForProfile(profile);
    history_service_ = HistoryServiceFactory::GetForProfile(
        profile, ServiceAccessType::EXPLICIT_ACCESS);
    favicon_service_ = FaviconServiceFactory::GetForProfile(
        profile, ServiceAccessType::EXPLICIT_ACCESS);
    // A rebinding in Settings must reach the listed keys ("Tab speichern,
    // ⌥⌘S") without a restart. OTR windows keep their empty ephemeral
    // index, which lists no shortcut items to update.
    shortcut_pref_registrar_.Init(profile->GetPrefs());
    shortcut_pref_registrar_.Add(
        shortcuts::kShortcutBindingsPref,
        base::BindRepeating(&CommandBarController::OnShortcutBindingsChanged,
                            weak_ptr_factory_.GetWeakPtr()));
  }

  if (command_service_) {
    command_service_->AddObserver(this);
    PublishBrowserCommands();
    RefreshHistoryItems();
    execution_adapter_ = CommandExecutionAdapter::CreateForBrowser(
        browser_, command_service_, sidebar_host);
    template_url_service_ = TemplateURLServiceFactory::GetForProfile(profile);
    if (template_url_service_) {
      template_url_service_->AddObserver(this);
    }
    // Never for an off-the-record or guest window: the fetcher stays absent.
    if (profile->IsRegularProfile() && !profile->IsOffTheRecord()) {
      CreateWebSuggestFetchers();
    }
  }
}

CommandBarController::~CommandBarController() {
  ResetPreview();
  web_suggest_fetcher_.reset();
  domain_guesser_.reset();
  if (template_url_service_) {
    template_url_service_->RemoveObserver(this);
  }
  if (command_service_) {
    command_service_->RemoveObserver(this);
  }
  if (tab_strip_model_) {
    tab_strip_model_->RemoveObserver(this);
  }
  // Widget teardown destroys the content view. Keep the separate delegate
  // alive until that has completed, and prevent teardown callbacks from
  // re-entering this partially destroyed controller.
  weak_ptr_factory_.InvalidateWeakPtrs();
  view_ = nullptr;
  if (bubble_widget_) {
    modal_overlay_controller_->DismissPanelImmediately(bubble_widget_.get());
  }
  bubble_widget_.reset();
  bubble_delegate_.reset();
}

void CommandBarController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange&,
    const TabStripSelectionChange& selection) {
  if (tab_strip_model == tab_strip_model_ && view_ &&
      selection.active_tab_changed()) {
    // The active-tab marker is semantic state, not a snapshot of the moment
    // the command bar opened. Defer rebuilding rows because this notification
    // can arrive synchronously while an existing row is executing its button
    // callback; deleting that row on its own callback stack is unsafe.
    ScheduleSuggestionRefresh();
  }
}

void CommandBarController::OnTabStripModelDestroyed(
    TabStripModel* tab_strip_model) {
  if (tab_strip_model_ == tab_strip_model) {
    tab_strip_model_ = nullptr;
  }
}

void CommandBarController::OnCommandIndexChanged(CommandItemType type) {
  if (type == CommandItemType::kWorkspace) {
    // The Workspace list changed (SessionBridge): the move targets follow.
    // Never republish from inside CommandService's observer iteration: its
    // ObserverList forbids reentrant ReplaceItems and CHECK-crashes, e.g.
    // when command-bar tab activation switches the Workspace first.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&CommandBarController::PublishBrowserCommands,
                       weak_ptr_factory_.GetWeakPtr()));
  }
  if (type == CommandItemType::kOpenTab ||
      type == CommandItemType::kBrowserCommand) {
    // SessionBridge owns the open-tab index. Refreshing from its notification
    // guarantees insertion/removal/replacement results are current regardless
    // of TabStripModel observer ordering. A republished command index (new
    // keys or Workspaces) updates the rows of an open bar the same way.
    ScheduleSuggestionRefresh();
  }
}

void CommandBarController::ScheduleSuggestionRefresh() {
  if (!view_ || active_tab_refresh_pending_) {
    return;
  }
  active_tab_refresh_pending_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<CommandBarController> controller) {
                       if (!controller) {
                         return;
                       }
                       controller->active_tab_refresh_pending_ = false;
                       if (controller->view_) {
                         controller->view_->RefreshSuggestions();
                       }
                     },
                     weak_ptr_factory_.GetWeakPtr()));
}

void CommandBarController::OnTemplateURLServiceChanged() {
  // Cold-load and provider edits update an open palette on a fresh task, never
  // deleting a result row inside its own input/activation dispatch.
  ScheduleSuggestionRefresh();
}

void CommandBarController::OnTemplateURLServiceShuttingDown() {
  template_url_service_->RemoveObserver(this);
  template_url_service_ = nullptr;
  web_suggest_fetcher_.reset();
  domain_guesser_.reset();
  execution_adapter_.reset();
  RequestClose();
}

bool CommandBarController::Show(CommandBarDisposition disposition) {
  // Quick Window uses a real Chromium popup with the normal profile. It shares
  // this native command surface while every other special browser type keeps
  // Chromium's own UI and lifecycle.
  views::View* const anchor_view = modal_overlay_controller_->center_anchor();
  if ((browser_->GetType() != BrowserWindowInterface::TYPE_NORMAL &&
       browser_->GetType() != BrowserWindowInterface::TYPE_POPUP) ||
      !command_service_ || !execution_adapter_ || !anchor_view ||
      !anchor_view->GetWidget()) {
    return false;
  }

  if (bubble_widget_) {
    const bool closes_only =
        ClosesOpenCommandBar(view_->disposition(), disposition);
    // CreateBubble() installs a synchronous close callback, so this clears all
    // three bubble pointers before a replacement is constructed.
    bubble_widget_->Close();
    if (closes_only) {
      return true;
    }
  }
  RefreshHistoryItems();
  CHECK(!view_);
  CHECK(!bubble_widget_);
  CHECK(!bubble_delegate_);

  auto view = std::make_unique<CommandBarView>(
      disposition, GetPlaceholder(),
      base::BindRepeating(
          [](base::WeakPtr<CommandBarController> controller,
             std::u16string_view input) {
            return controller ? controller->GetSuggestions(input)
                              : std::vector<CommandBarSuggestion>();
          },
          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(
          [](base::WeakPtr<CommandBarController> controller,
             const CommandBarSuggestion& suggestion,
             std::u16string_view original_input) {
            return controller &&
                   controller->ExecuteSuggestion(suggestion, original_input);
          },
          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(&CommandBarController::RequestClose,
                          weak_ptr_factory_.GetWeakPtr()),
      base::BindOnce(&CommandBarController::OnViewDestroyed,
                     weak_ptr_factory_.GetWeakPtr()),
      browser_->GetProfile()->GetPrefs());

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor_view, views::BubbleBorder::FLOAT,
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(
      l10n_util::GetStringUTF16(IDS_TOUCH_BAR_GOOGLE_SEARCH));
  delegate->set_fixed_width(visual_style::kCommandBarWidth);
  delegate->set_margins(gfx::Insets::VH(visual_style::kCommandBarPanelInset,
                                        visual_style::kCommandBarPanelInset));
  // No window server shadow: its rim was the black outline around the bar.
  ConfigureCommandBarBubble(*delegate, visual_style::kCommandBarCornerRadius,
                            visual_style::kCommandBarShadowElevation);
  // The content view paints the semantic material across the dialog client.
  // Keep BubbleBorder itself transparent so it cannot flatten glass into an
  // opaque second background.
  delegate->SetBackgroundColor(SK_ColorTRANSPARENT);
  delegate->set_close_on_deactivate(false);
  delegate->SetCancelCallbackWithClose(base::BindRepeating(
      [](base::WeakPtr<CommandBarController> controller) {
        if (controller) {
          controller->RequestClose();
        }
        // The modal overlay closes the Widget after its fade-out.
        return false;
      },
      weak_ptr_factory_.GetWeakPtr()));
  delegate->SetInitiallyFocusedView(view->textfield_for_testing());

  CommandBarView* const view_ptr = delegate->SetContentsView(std::move(view));
  std::unique_ptr<views::Widget> widget =
      views::BubbleDialogDelegate::CreateBubble(
          delegate.get(),
          base::IgnoreArgs<views::Widget::ClosedReason>(
              base::BindOnce(&CommandBarController::OnBubbleClosed,
                             weak_ptr_factory_.GetWeakPtr())));
  if (!widget) {
    return false;
  }

  view_ = view_ptr;
  bubble_delegate_ = std::move(delegate);
  bubble_widget_ = std::move(widget);
  view_->ReapplyAppearance();
  CreatePreview();

  const std::u16string initial_query = GetInitialQuery(disposition);
  const bool prefer_input_fallback =
      disposition == CommandBarDisposition::kCurrentTab && !initial_query.empty();
  view_->SetInitialQuery(initial_query, prefer_input_fallback);
  if (!modal_overlay_controller_->ShowPanel(
          bubble_widget_.get(),
          base::BindRepeating(&CommandBarController::CloseBubbleNow,
                              weak_ptr_factory_.GetWeakPtr()),
          ModalOverlayController::MotionSurface::kCommandBar)) {
    view_ = nullptr;
    bubble_widget_.reset();
    bubble_delegate_.reset();
    return false;
  }
  if (!view_) {
    return false;
  }
  view_->FocusInput();
  return true;
}

std::vector<CommandBarSuggestion> CommandBarController::GetSuggestions(
    std::u16string_view input) {
  if (!execution_adapter_) {
    return {};
  }
  if (view_ && view_->site_search_provider()) {
    const auto search = execution_adapter_->PreviewSiteSearch(
        input, *view_->site_search_provider());
    // Website mode treats all input as search terms, including URL-shaped
    // text and local-scope prefixes. It never queries a local index.
    return search ? std::vector<CommandBarSuggestion>{*search}
                  : std::vector<CommandBarSuggestion>();
  }
  std::vector<CommandBarSuggestion> suggestions;
  const std::optional<CommandBarSuggestion> fallback =
      execution_adapter_->PreviewInput(input);
  suggestions.reserve(kMaximumSuggestions);

  SessionBridge* session_bridge =
      browser_->GetProfile()->IsOffTheRecord()
          ? nullptr
          : SessionBridgeFactory::GetForProfile(browser_->GetProfile());

  for (const RankedCommand& ranked :
       command_service_->Query(input, kMaximumIndexedCandidates)) {
    if (!execution_adapter_->CanExecuteItem(ranked.item)) {
      continue;
    }
    CommandBarSuggestion suggestion{
        .kind = CommandBarSuggestionKind::kLocalItem,
        .title = ranked.item.title,
        .secondary_text = ranked.item.secondary_text,
        .item = ranked.item,
        .destination_url = ranked.item.url,
    };
    if (ranked.item.type == CommandItemType::kBrowserCommand) {
      if (const gfx::VectorIcon* const icon =
              GetCommandIcon(ranked.item.stable_id)) {
        suggestion.icon = ui::ImageModel::FromVectorIcon(
            *icon, visual_style::kMutedText,
            visual_style::kCommandBarResultIconSize);
      }
    }
    if ((ranked.item.type == CommandItemType::kOpenTab ||
         ranked.item.type == CommandItemType::kSavedPage) &&
        session_bridge) {
      tabs::TabInterface* tab =
          session_bridge->FindTabForOpenTabStableId(ranked.item.stable_id);
      suggestion.is_active_tab =
          ranked.item.type == CommandItemType::kOpenTab && tab &&
          tab_strip_model_ && tab == tab_strip_model_->GetActiveTab();
      content::WebContents* contents = tab ? tab->GetContents() : nullptr;
      favicon::ContentFaviconDriver* favicon_driver =
          contents ? favicon::ContentFaviconDriver::FromWebContents(contents)
                   : nullptr;
      if (favicon_driver) {
        suggestion.icon =
            ui::ImageModel::FromImage(favicon_driver->GetFavicon());
      }
    }
    if (suggestion.icon.IsEmpty() && ranked.item.url.has_value() &&
        IsPageItem(ranked.item.type)) {
      // The favicon database, then (regular profiles) the site's own icon.
      suggestion.icon = GetWebNavigationIcon(*ranked.item.url);
    }
    PresentPageItem(ranked.item, suggestion);
    suggestions.push_back(std::move(suggestion));
    if (suggestions.size() == kMaximumSuggestions) {
      break;
    }
  }

  suggestions = MergeCommandBarSuggestions(
      AddBookmarkRows(input, std::move(suggestions)), fallback,
      kMaximumSuggestions);
  if (const auto provider = MatchSiteSearchProvider(
          input, execution_adapter_->GetSiteSearchProviders())) {
    suggestions.insert(
        suggestions.begin(),
        CommandBarSuggestion{
            .kind = CommandBarSuggestionKind::kSiteSearchProvider,
            .title = l10n_util::GetStringFUTF16(IDS_OMNIBOX_KEYWORD_TEXT_MD,
                                                provider->name),
            .secondary_text = base::StrCat({provider->keyword, u" · Tab"}),
            .site_search_provider = provider,
        });
    if (suggestions.size() > kMaximumSuggestions) {
      suggestions.resize(kMaximumSuggestions);
    }
  }
  return FinishSuggestions(input, std::move(suggestions));
}

bool CommandBarController::ExecuteSuggestion(
    const CommandBarSuggestion& suggestion,
    std::u16string_view original_input) {
  if (!execution_adapter_) {
    return false;
  }
  const CommandBarDisposition disposition =
      !view_ ? CommandBarDisposition::kCurrentTab
             : view_->accept_override().value_or(view_->disposition());
  if (suggestion.kind == CommandBarSuggestionKind::kInputFallback) {
    return execution_adapter_->ExecuteInput(original_input, disposition);
  }
  if (suggestion.kind == CommandBarSuggestionKind::kCalculatorResult) {
    if (suggestion.title.empty()) {
      return false;
    }
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteText(suggestion.title);
    // Like a copied link: nothing typed in an off-the-record window enters
    // clipboard history or cloud clipboard sync.
    if (browser_->GetProfile()->IsOffTheRecord()) {
      writer.MarkAsOffTheRecord();
    }
    return true;
  }
  if (IsWebSuggestion(suggestion) ||
      suggestion.kind == CommandBarSuggestionKind::kNewDocument ||
      suggestion.kind == CommandBarSuggestionKind::kBookmark ||
      suggestion.kind == CommandBarSuggestionKind::kBang ||
      suggestion.kind == CommandBarSuggestionKind::kForcedSearch) {
    return execution_adapter_->ExecuteWebSuggestion(suggestion, disposition);
  }
  if (suggestion.kind == CommandBarSuggestionKind::kSiteSearch) {
    return view_ && suggestion.site_search_provider &&
           view_->site_search_provider() == suggestion.site_search_provider &&
           execution_adapter_->ExecuteSiteSearch(
               original_input, *suggestion.site_search_provider, disposition);
  }
  return suggestion.item.has_value() && view_ &&
         execution_adapter_->ExecuteItem(*suggestion.item, disposition);
}

std::u16string CommandBarController::GetInitialQuery(
    CommandBarDisposition disposition) const {
  if (disposition != CommandBarDisposition::kCurrentTab) {
    return std::u16string();
  }
  content::WebContents* contents =
      browser_->GetTabStripModel()->GetActiveWebContents();
  if (!contents) {
    return std::u16string();
  }
  const GURL& url = contents->GetVisibleURL();
  if (!url.is_valid() || url.is_empty() || url == GURL(url::kAboutBlankURL) ||
      (url.SchemeIs("chrome") && url.host() == "newtab")) {
    return std::u16string();
  }
  // Never surface URL-embedded credentials in the command bar. Keep the
  // scheme (unlike kFormatUrlOmitDefaults) so accepting an unchanged HTTP URL
  // cannot silently reinterpret it through the HTTPS-default input parser.
  return url_formatter::FormatUrl(
      url, url_formatter::kFormatUrlOmitUsernamePassword,
      base::UnescapeRule::NORMAL, nullptr, nullptr, nullptr);
}

std::u16string CommandBarController::GetPlaceholder() const {
  const std::u16string engine_name =
      execution_adapter_->GetDefaultSearchEngineName();
  return engine_name.empty()
             ? l10n_util::GetStringUTF16(IDS_TOUCH_BAR_GOOGLE_SEARCH)
             : l10n_util::GetStringFUTF16(IDS_OMNIBOX_PLACEHOLDER_TEXT,
                                          engine_name);
}

void CommandBarController::RefreshHistoryItems() {
  if (!history_service_ || !command_service_) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (history_query_in_flight_ ||
      (!last_history_refresh_.is_null() &&
       now - last_history_refresh_ < kHistoryRefreshInterval)) {
    return;
  }
  history_query_in_flight_ = true;
  history::QueryOptions options;
  options.SetRecentDayRange(180);
  options.max_count = 256;
  options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
  options.visit_order = history::QueryOptions::RECENT_FIRST;
  history_service_->QueryHistory(
      std::u16string(), options,
      base::BindOnce(&CommandBarController::OnHistoryQueryCompleted,
                     weak_ptr_factory_.GetWeakPtr()),
      &history_task_tracker_);
}

void CommandBarController::OnHistoryQueryCompleted(
    history::QueryResults results) {
  TRACE_EVENT("browser", "Ahoi.CommandBar.HistoryItems");
  history_query_in_flight_ = false;
  last_history_refresh_ = base::TimeTicks::Now();
  if (!command_service_) {
    return;
  }
  std::set<GURL> seen_urls;
  std::vector<CommandItem> items;
  items.reserve(results.size());
  for (const history::URLResult& result : results) {
    const GURL& original_url = result.url();
    GURL::Replacements replacements;
    replacements.ClearUsername();
    replacements.ClearPassword();
    const GURL url = original_url.ReplaceComponents(replacements);
    if (!url.is_valid() || url.is_empty() || result.hidden() ||
        result.blocked_visit() || !seen_urls.insert(url).second) {
      continue;
    }
    const std::u16string display_url = base::UTF8ToUTF16(url.spec());
    std::u16string title = result.title();
    if ((original_url.has_username() || original_url.has_password()) &&
        title == base::UTF8ToUTF16(original_url.spec())) {
      title = display_url;
    }
    if (title.empty()) {
      title = base::UTF8ToUTF16(url.host());
    }
    if (title.empty()) {
      title = display_url;
    }
    items.push_back({
        .type = CommandItemType::kHistory,
        .stable_id = base::StrCat({"history:", url.spec()}),
        .title = std::move(title),
        .secondary_text = display_url,
        .keywords = {display_url, base::UTF8ToUTF16(url.host())},
        .url = url,
        .priority = 40 + std::min(result.visit_count(), 20) +
                    std::min(result.typed_count() * 2, 30),
        .last_used = result.visit_time(),
    });
  }
  CHECK(command_service_->ReplaceItems(CommandItemType::kHistory,
                                       std::move(items)));
  if (view_) {
    view_->RefreshSuggestions();
  }
}

ui::ImageModel CommandBarController::GetOrRequestFavicon(const GURL& page_url) {
  const auto cached = favicon_cache_.Get(page_url);
  if (cached != favicon_cache_.end()) {
    return cached->second;
  }
  if (favicon_service_ && page_url.is_valid() && !page_url.is_empty() &&
      requested_favicon_urls_.insert(page_url).second) {
    favicon_service_->GetFaviconImageForPageURL(
        page_url,
        base::BindOnce(&CommandBarController::OnFaviconAvailable,
                       weak_ptr_factory_.GetWeakPtr(), page_url),
        &favicon_task_tracker_);
  }
  return ui::ImageModel();
}

void CommandBarController::OnFaviconAvailable(
    const GURL& page_url,
    const favicon_base::FaviconImageResult& result) {
  requested_favicon_urls_.erase(page_url);
  if (result.image.IsEmpty()) {
    // Negative results are cached too, so reopening Cmd+T cannot repeatedly
    // hit the favicon service for the same missing icon.
    favicon_cache_.Put(page_url, ui::ImageModel());
    if (web_suggest_fetcher_) {
      // A web destination without a local icon asks its own site next.
      ScheduleSuggestionRefresh();
    }
    return;
  }
  favicon_cache_.Put(page_url, ui::ImageModel::FromImage(result.image));
  if (view_) {
    view_->RefreshSuggestions();
  }
}

void CommandBarController::RequestClose() {
  if (bubble_widget_ &&
      !modal_overlay_controller_->RequestClose(bubble_widget_.get())) {
    CloseBubbleNow();
  }
}

void CommandBarController::CloseBubbleNow() {
  if (bubble_widget_) {
    bubble_widget_->Close();
  }
}

void CommandBarController::OnViewDestroyed() {
  view_ = nullptr;
  ResetPreview();
  ResetWebSuggestions();
}

void CommandBarController::OnBubbleClosed() {
  // On macOS this callback can run from inside
  // BubbleWidgetObserver::OnWidgetActivationChanged. Destroying the Widget
  // there invalidates the observer currently being dispatched. Relinquish the
  // controller-visible state synchronously, then destroy the Widget and its
  // longer-lived delegate after the activation stack has unwound.
  view_ = nullptr;
  ResetPreview();
  ResetWebSuggestions();
  if (bubble_widget_) {
    modal_overlay_controller_->NotifyPanelClosed(bubble_widget_.get());
  }
  std::unique_ptr<views::Widget> closed_widget = std::move(bubble_widget_);
  std::unique_ptr<views::BubbleDialogDelegate> closed_delegate =
      std::move(bubble_delegate_);
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](std::unique_ptr<views::Widget> widget,
                        std::unique_ptr<views::BubbleDialogDelegate> delegate) {
                       widget.reset();
                       delegate.reset();
                     },
                     std::move(closed_widget), std::move(closed_delegate)));
}

}  // namespace ahoi
