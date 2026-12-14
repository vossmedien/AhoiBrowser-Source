// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_CONTROLLER_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_CONTROLLER_H_

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "base/containers/lru_cache.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/search_engines/template_url_service_observer.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class TabStripModel;
class TemplateURLService;

namespace favicon {
class FaviconService;
}

namespace favicon_base {
struct FaviconImageResult;
}

namespace gfx {
class Image;
}

namespace history {
class HistoryService;
class QueryResults;
}  // namespace history

namespace ahoi::sidebar {
class CachedTabThumbnail;
class SiteFaviconFetcher;
}  // namespace ahoi::sidebar

namespace tabs {
class TabInterface;
}

namespace views {
class BubbleDialogDelegate;
class View;
class Widget;
}  // namespace views

namespace ahoi {

class CommandBarDomainGuesser;
class CommandBarLivePreview;
class CommandBarPreview;
class CommandBarView;
struct CommandBarPreviewData;
class CommandBarWebSuggestFetcher;
class CommandExecutionAdapter;
class CommandService;
class ModalOverlayController;

// Per-BrowserView native command-bar coordinator. Regular profiles use their
// keyed CommandService. OTR and guest windows get an empty, process-local
// CommandService so URL/default-search parsing remains available without
// exposing regular-profile tabs, history, workspaces or saved pages.
class CommandBarController : public TabStripModelObserver,
                             public CommandServiceObserver,
                             public TemplateURLServiceObserver {
 public:
  CommandBarController(BrowserWindowInterface* browser,
                       ModalOverlayController* modal_overlay_controller,
                       views::View* sidebar_host);
  CommandBarController(const CommandBarController&) = delete;
  CommandBarController& operator=(const CommandBarController&) = delete;
  ~CommandBarController() override;

  // Opens the bar, or closes an open one: the owning shortcut toggles. Returns
  // false when the host window/profile cannot safely support the command bar,
  // allowing Chromium's original accelerator behavior to run.
  bool Show(CommandBarDisposition disposition);
  // The bar is on screen while its bubble widget lives; the keyboard shortcut
  // toggles, so a second press closes instead of re-showing.

 private:
  std::vector<CommandBarSuggestion> GetSuggestions(std::u16string_view input);
  bool ExecuteSuggestion(const CommandBarSuggestion& suggestion,
                         std::u16string_view original_input);
  std::u16string GetInitialQuery(CommandBarDisposition disposition) const;
  std::u16string GetPlaceholder() const;
  // Defined in command_bar_controller_browser_commands.cc.
  void PublishBrowserCommands();
  // Defined in command_bar_controller_web.cc. Regular profiles only.
  void CreateWebSuggestFetchers();
  // Places the opt-in web group above `local_suggestions` and marks the
  // Enter default; returns `local_suggestions` unchanged without web rows.
  // Without `allow_requests` no suggest or DNS request starts for `input`.
  std::vector<CommandBarSuggestion> AddWebSuggestions(
      std::u16string_view input,
      std::vector<CommandBarSuggestion> local_suggestions,
      bool allow_requests);
  void ResetWebSuggestions();
  // Defined in command_bar_controller_rows.cc. The profile's Chromium
  // bookmarks matching `input` among the local rows (regular profiles only).
  std::vector<CommandBarSuggestion> AddBookmarkRows(
      std::u16string_view input,
      std::vector<CommandBarSuggestion> local_suggestions);
  // A `!bang` or direct answer, "Suche zuerst" and the opt-in web group on
  // top of the merged rows.
  std::vector<CommandBarSuggestion> FinishSuggestions(
      std::u16string_view input,
      std::vector<CommandBarSuggestion> suggestions);
  // Local favicon database first, then the site's own icon (memory only).
  ui::ImageModel GetWebNavigationIcon(const GURL& page_url);
  void OnSiteFaviconFetched(const GURL& page_url, const gfx::Image& image);
  // The default engine's icon for its query rows and the search for the
  // typed text; empty (the magnifier) until one is found.
  ui::ImageModel GetSearchEngineIcon();
  void RequestSearchEngineIcon();
  void OnSearchEngineIconAvailable(const GURL& page_url,
                                   const gfx::Image& image);
  // Defined in command_bar_controller_preview.cc.
  void CreatePreview();
  void ResetPreview();
  void OnLivePreviewReady();
  tabs::TabInterface* FindPreviewTab(
      const CommandBarSuggestion& suggestion) const;
  void PreparePreview(const CommandBarSuggestion& suggestion);
  void RefreshPreview();
  std::optional<CommandBarPreviewData> ResolvePreview(
      const CommandBarSuggestion& suggestion);
  void OnShortcutBindingsChanged();
  void RefreshHistoryItems();
  void OnHistoryQueryCompleted(history::QueryResults results);
  ui::ImageModel GetOrRequestFavicon(const GURL& page_url);
  void OnFaviconAvailable(const GURL& page_url,
                          const favicon_base::FaviconImageResult& result);
  void RequestClose();
  void CloseBubbleNow();
  void OnBubbleClosed();
  void OnViewDestroyed();

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabStripModelDestroyed(TabStripModel* tab_strip_model) override;

  // CommandServiceObserver:
  void OnCommandIndexChanged(CommandItemType type) override;
  // TemplateURLServiceObserver:
  void OnTemplateURLServiceChanged() override;
  void OnTemplateURLServiceShuttingDown() override;

  void ScheduleSuggestionRefresh();

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<TabStripModel> tab_strip_model_ = nullptr;
  raw_ptr<ModalOverlayController> modal_overlay_controller_ = nullptr;
  raw_ptr<CommandService> command_service_ = nullptr;
  std::unique_ptr<CommandService> ephemeral_command_service_;
  std::unique_ptr<CommandExecutionAdapter> execution_adapter_;
  raw_ptr<TemplateURLService> template_url_service_ = nullptr;
  raw_ptr<history::HistoryService> history_service_ = nullptr;
  raw_ptr<favicon::FaviconService> favicon_service_ = nullptr;
  // Command-bar controllers can live for the whole browser-window lifetime.
  // Keep favicon memory bounded even after searching a very large history.
  base::LRUCache<GURL, ui::ImageModel> favicon_cache_{128u};
  std::set<GURL> requested_favicon_urls_;
  bool history_query_in_flight_ = false;
  base::TimeTicks last_history_refresh_;
  base::CancelableTaskTracker history_task_tracker_;
  base::CancelableTaskTracker favicon_task_tracker_;
  // Opt-in web suggestions and the own-origin icons of their destinations.
  std::unique_ptr<CommandBarWebSuggestFetcher> web_suggest_fetcher_;
  std::unique_ptr<CommandBarDomainGuesser> domain_guesser_;
  std::unique_ptr<sidebar::SiteFaviconFetcher> site_favicon_fetcher_;
  struct SearchEngineIcon {
    GURL page_url;
    GURL icon_url;
    bool may_fetch_from_site = false;
    int step = 0;
    ui::ImageModel icon;
  };
  SearchEngineIcon engine_icon_;
  // The card next to the open bar and what it shows.
  std::unique_ptr<CommandBarPreview> preview_;
  // Loaded only while a preview card shows a page without a thumbnail.
  std::unique_ptr<CommandBarLivePreview> live_preview_;
  std::unique_ptr<sidebar::CachedTabThumbnail> preview_thumbnail_;
  int preview_thumbnail_tab_ = -1;
  // Last local visit per previewed address (nullopt: never visited).
  base::LRUCache<GURL, std::optional<base::Time>> preview_visits_{64u};
  base::CancelableTaskTracker preview_task_tracker_;
  // The client-owned Widget must be destroyed before its delegate. Declaration
  // order supplies that fallback, while the explicit close path does the same.
  std::unique_ptr<views::BubbleDialogDelegate> bubble_delegate_;
  std::unique_ptr<views::Widget> bubble_widget_;
  raw_ptr<CommandBarView> view_ = nullptr;
  bool active_tab_refresh_pending_ = false;
  // Regular profiles only: republishes the shortcut keys on a rebinding.
  PrefChangeRegistrar shortcut_pref_registrar_;
  base::WeakPtrFactory<CommandBarController> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_CONTROLLER_H_
