// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_CONTROL_INDICATOR_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_CONTROL_INDICATOR_VIEW_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/timer/timer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/view.h"

namespace views {
class LabelButton;
class MenuRunner;
}  // namespace views

namespace ahoi::sidebar {

// One connected control client as the indicator shows it.
struct SidebarControlClient {
  int64_t connection_id = 0;
  // Already cleaned for display by the control server (DisplayClientName).
  std::string name;

  bool operator==(const SidebarControlClient&) const = default;
};

// AC-58, P12 and Z7: the calm "Control active · Claude Code, Codex" line
// above the sidebar footer. It is visible only while at least one ACP client
// is connected and names every client. A click opens a menu with one
// "Disconnect <name>" item per client and "Disconnect all clients".
//
// The control server has no observer interface, so this view polls its client
// list once a second while it is attached to a widget. That keeps the endpoint
// free of UI callbacks; the ceiling is a one-second latency for the indicator,
// and a push observer in ControlServer is the upgrade path if that ever
// matters.
class SidebarControlIndicatorView final : public views::View,
                                          public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(SidebarControlIndicatorView, views::View)

 public:
  // The connected clients in connection order; empty while the endpoint is
  // off.
  using ClientListProvider =
      base::RepeatingCallback<std::vector<SidebarControlClient>()>;
  using DisconnectClientCallback = base::RepeatingCallback<void(int64_t)>;
  using DisconnectAllCallback = base::RepeatingCallback<void()>;

  // Names shown in the line before the rest is summarized as "+N".
  static constexpr size_t kMaxNamedClients = 2;

  SidebarControlIndicatorView(ClientListProvider clients,
                              DisconnectClientCallback disconnect_client,
                              DisconnectAllCallback disconnect_all);
  SidebarControlIndicatorView(const SidebarControlIndicatorView&) = delete;
  SidebarControlIndicatorView& operator=(const SidebarControlIndicatorView&) =
      delete;
  ~SidebarControlIndicatorView() override;

  // views::View:
  void AddedToWidget() override;
  void RemovedFromWidget() override;

  // Applies the current client list: hides when it is empty, otherwise shows
  // the dot and the names.
  void Refresh();

  // The text after "Control active · ": up to kMaxNamedClients names joined
  // by ", ", then "+N" for the rest. Pure, for tests.
  static std::u16string ClientNamesText(
      const std::vector<SidebarControlClient>& clients);

  // Test seams.
  size_t client_count_for_testing() const { return clients_.size(); }
  bool IsVisibleForTesting() const { return GetVisible(); }
  std::u16string label_for_testing() const;
  // Runs the menu command that disconnects the client at `index`, or every
  // client for `index == client_count_for_testing()`.
  void ExecuteMenuItemForTesting(size_t index);

 private:
  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;

  void ShowMenu();

  const ClientListProvider client_list_provider_;
  const DisconnectClientCallback disconnect_client_;
  const DisconnectAllCallback disconnect_all_;
  raw_ptr<views::LabelButton> label_ = nullptr;
  // The list the label shows.
  std::vector<SidebarControlClient> clients_;
  // The list the open menu was built from; its commands index into this one.
  std::vector<SidebarControlClient> menu_clients_;
  std::unique_ptr<ui::SimpleMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::RepeatingTimer timer_;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_CONTROL_INDICATOR_VIEW_H_
