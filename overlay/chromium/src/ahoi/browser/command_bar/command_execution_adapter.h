// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_EXECUTION_ADAPTER_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_EXECUTION_ADAPTER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "ahoi/browser/developer_toolkit/developer_toolkit_types.h"
#include "base/memory/raw_ptr.h"
#include "url/gurl.h"

class AutocompleteSchemeClassifier;
class BrowserWindowInterface;

namespace views {
class View;
}

namespace ahoi {

struct ResolvedCommandBarSearch {
  GURL url;
  std::u16string engine_name;
  std::string content_type;
  std::string post_data;

  bool operator==(const ResolvedCommandBarSearch&) const = default;
};

// Navigation metadata that the regular omnibox normally derives from the
// user's raw input. The command bar parses synchronously, so it has to carry
// these two bits across the execution boundary as well. In particular,
// explicit `http://` input must opt out of Chromium's HTTPS-first upgrade;
// otherwise a local/plain HTTP target can be shown as pending forever while
// the browser is actually trying TLS.
struct CommandBarNavigationHints {
  bool is_using_https_as_default_scheme = false;
  bool url_typed_with_http_scheme = false;

  bool operator==(const CommandBarNavigationHints&) const = default;
};

// Injectable boundary around TemplateURLService. The production implementation
// reads only the profile's local default/keyword search configuration and
// performs no suggestion request.
class CommandBarSearchResolver {
 public:
  virtual ~CommandBarSearchResolver() = default;

  virtual std::u16string GetEngineName() const = 0;
  virtual std::optional<ResolvedCommandBarSearch> Resolve(
      std::u16string_view terms) const = 0;
  virtual std::vector<CommandBarSiteSearchProvider> GetSiteSearchProviders()
      const;
  virtual std::optional<ResolvedCommandBarSearch> ResolveSiteSearch(
      const CommandBarSiteSearchProvider& provider,
      std::u16string_view terms) const;
};

// Browser mutation boundary. The production implementation uses Browser,
// TabStripModel, SessionBridge and Navigate(); tests inject a deterministic
// delegate without constructing a native browser window.
class CommandExecutionDelegate {
 public:
  virtual ~CommandExecutionDelegate() = default;

  virtual bool ActivateOpenTab(const CommandItem& item) = 0;
  virtual bool Navigate(const GURL& url,
                        std::string_view content_type,
                        std::string_view post_data,
                        CommandBarDisposition disposition,
                        bool is_search,
                        CommandBarNavigationHints navigation_hints = {}) = 0;
  virtual bool SwitchWorkspace(std::string_view stable_id) = 0;
  virtual bool CanRevealFolder(std::string_view stable_id) const = 0;
  virtual bool RevealFolder(std::string_view stable_id) = 0;
  virtual bool CanExecuteBrowserCommand(std::string_view stable_id) const = 0;
  virtual bool ExecuteBrowserCommand(std::string_view stable_id) = 0;
  virtual bool CanExecuteDeveloperAction(DeveloperAction action) const = 0;
  virtual bool ExecuteDeveloperAction(DeveloperAction action) = 0;
  // Commands of the shared shortcut catalog ("shortcut.<catalog id>"), run
  // exactly as their key would run them.
  virtual bool CanExecuteShortcutCommand(std::string_view catalog_id) const;
  virtual bool ExecuteShortcutCommand(std::string_view catalog_id);
  // "In Workspace verschieben" (ADR 0012 section 2): moves the sidebar's
  // selected folder or the active page into the Workspace.
  virtual bool CanMoveToWorkspace(std::string_view workspace_id) const;
  virtual bool MoveToWorkspace(std::string_view workspace_id);
  // "Zusammenführen mit …" (ADR 0012 section 1): opens the Workspace menu's
  // merge confirmation for the window's shown Workspace into `workspace_id`.
  // The merge itself runs only when the user confirms that dialog.
  virtual bool CanMergeWorkspaceInto(std::string_view workspace_id) const;
  virtual bool MergeWorkspaceInto(std::string_view workspace_id);
};

class CommandExecutionAdapter {
 public:
  static std::unique_ptr<CommandExecutionAdapter> CreateForBrowser(
      BrowserWindowInterface* browser,
      CommandService* command_service,
      views::View* sidebar_host);

  CommandExecutionAdapter(
      CommandService* command_service,
      std::unique_ptr<AutocompleteSchemeClassifier> scheme_classifier,
      std::unique_ptr<CommandBarSearchResolver> search_resolver,
      std::unique_ptr<CommandExecutionDelegate> execution_delegate);
  CommandExecutionAdapter(const CommandExecutionAdapter&) = delete;
  CommandExecutionAdapter& operator=(const CommandExecutionAdapter&) = delete;
  ~CommandExecutionAdapter();

  std::u16string GetDefaultSearchEngineName() const;
  std::optional<CommandBarSuggestion> PreviewInput(
      std::u16string_view input) const;
  std::vector<CommandBarSiteSearchProvider> GetSiteSearchProviders() const;
  std::optional<CommandBarSuggestion> PreviewSiteSearch(
      std::u16string_view input,
      const CommandBarSiteSearchProvider& provider) const;
  bool ExecuteSiteSearch(std::u16string_view input,
                         const CommandBarSiteSearchProvider& provider,
                         CommandBarDisposition disposition);
  bool CanExecuteItem(const CommandItem& item) const;
  bool ExecuteInput(std::u16string_view input,
                    CommandBarDisposition disposition);
  bool ExecuteItem(const CommandItem& item, CommandBarDisposition disposition);
  // How the input would run; the command bar asks the web only for
  // kLocalOrSearch input.
  CommandInputKind GetInputKind(std::u16string_view input) const;
  // A web navigation, guessed website, `*.new` shortcut, bookmark or `!bang`
  // opens its http(s) destination; a web query or forced search searches the
  // default engine for exactly the suggested text.
  bool ExecuteWebSuggestion(const CommandBarSuggestion& suggestion,
                            CommandBarDisposition disposition);

 private:
  raw_ptr<CommandService> command_service_ = nullptr;
  std::unique_ptr<AutocompleteSchemeClassifier> scheme_classifier_;
  std::unique_ptr<CommandBarSearchResolver> search_resolver_;
  std::unique_ptr<CommandExecutionDelegate> execution_delegate_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_EXECUTION_ADAPTER_H_
