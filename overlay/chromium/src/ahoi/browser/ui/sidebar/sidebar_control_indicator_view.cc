// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_control_indicator_view.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/menus/menu_icons.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom-shared.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

// Calm 8 px dot in the same accent the settings page uses for the same state.
constexpr int kDotSize = 8;
constexpr base::TimeDelta kPollInterval = base::Seconds(1);

// Menu command ids: one per client from kFirstClientCommand on, in list order.
constexpr int kDisconnectAllCommand = 1;
constexpr int kFirstClientCommand = 100;

}  // namespace

SidebarControlIndicatorView::SidebarControlIndicatorView(
    ClientListProvider clients,
    DisconnectClientCallback disconnect_client,
    DisconnectAllCallback disconnect_all)
    : client_list_provider_(std::move(clients)),
      disconnect_client_(std::move(disconnect_client)),
      disconnect_all_(std::move(disconnect_all)) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::VH(4, 8), 6));
  layout->set_main_axis_alignment(
      views::BoxLayout::MainAxisAlignment::kCenter);
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto* dot = AddChildView(std::make_unique<views::View>());
  dot->SetPreferredSize(gfx::Size(kDotSize, kDotSize));
  dot->SetBackground(views::CreateSolidBackground(
      ui::kColorSysPrimary));

  auto button = std::make_unique<views::LabelButton>(
      base::BindRepeating(&SidebarControlIndicatorView::ShowMenu,
                          base::Unretained(this)),
      std::u16string());
  button->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_AHOI_CONTROL_SIDEBAR_DISCONNECT));
  button->SetBorder(nullptr);
  label_ = AddChildView(std::move(button));

  SetVisible(false);
  Refresh();
}

SidebarControlIndicatorView::~SidebarControlIndicatorView() = default;

void SidebarControlIndicatorView::AddedToWidget() {
  timer_.Start(FROM_HERE, kPollInterval,
               base::BindRepeating(&SidebarControlIndicatorView::Refresh,
                                   base::Unretained(this)));
}

void SidebarControlIndicatorView::RemovedFromWidget() {
  timer_.Stop();
  menu_runner_.reset();
}

// static
std::u16string SidebarControlIndicatorView::ClientNamesText(
    const std::vector<SidebarControlClient>& clients) {
  std::u16string text;
  const size_t named = std::min(clients.size(), kMaxNamedClients);
  for (size_t i = 0; i < named; ++i) {
    if (i > 0) {
      text += u", ";
    }
    text += base::UTF8ToUTF16(clients[i].name);
  }
  if (clients.size() > named) {
    text += u" +" + base::NumberToString16(clients.size() - named);
  }
  return text;
}

void SidebarControlIndicatorView::Refresh() {
  std::vector<SidebarControlClient> clients =
      client_list_provider_ ? client_list_provider_.Run()
                            : std::vector<SidebarControlClient>();
  if (clients == clients_ && !clients.empty() == GetVisible()) {
    return;
  }
  clients_ = std::move(clients);
  if (clients_.empty()) {
    SetVisible(false);
    return;
  }
  label_->SetText(l10n_util::GetStringFUTF16(
      IDS_AHOI_CONTROL_SIDEBAR_CLIENT_NAMES, ClientNamesText(clients_)));
  SetVisible(true);
}

void SidebarControlIndicatorView::ShowMenu() {
  Refresh();
  if (clients_.empty() || !GetWidget()) {
    return;
  }
  // The menu keeps the list it shows: the poll may replace `clients_` while
  // it is open, and an item must still name the client the person clicked.
  menu_clients_ = clients_;
  menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  // #110: one icon on every row, from the menus' one pipeline.
  const SkColor icon_color = GetColorProvider()->GetColor(ui::kColorMenuIcon);
  for (size_t i = 0; i < menu_clients_.size(); ++i) {
    menu_model_->AddItemWithIcon(
        kFirstClientCommand + static_cast<int>(i),
        l10n_util::GetStringFUTF16(IDS_AHOI_CONTROL_SIDEBAR_DISCONNECT_CLIENT,
                                   base::UTF8ToUTF16(menu_clients_[i].name)),
        menus::MenuIcon(vector_icons::kLinkIcon, icon_color));
  }
  menu_model_->AddSeparator(ui::NORMAL_SEPARATOR);
  menu_model_->AddItemWithIcon(
      kDisconnectAllCommand,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTROL_SIDEBAR_DISCONNECT_ALL),
      menus::MenuIcon(kCloseIcon, icon_color));
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_model_.get(), views::MenuRunner::HAS_MNEMONICS);
  menu_runner_->RunMenuAt(GetWidget(), nullptr, label_->GetBoundsInScreen(),
                          views::MenuAnchorPosition::kTopLeft,
                          ui::mojom::MenuSourceType::kNone);
}

void SidebarControlIndicatorView::ExecuteCommand(int command_id,
                                                 int /*event_flags*/) {
  if (command_id == kDisconnectAllCommand) {
    if (disconnect_all_) {
      disconnect_all_.Run();
    }
  } else if (command_id >= kFirstClientCommand) {
    const size_t index = static_cast<size_t>(command_id - kFirstClientCommand);
    // The id names the client the person saw in the menu; a client that left
    // in the meantime is simply gone, and the server ignores an unknown id.
    if (index < menu_clients_.size() && disconnect_client_) {
      disconnect_client_.Run(menu_clients_[index].connection_id);
    }
  }
  Refresh();
}

void SidebarControlIndicatorView::ExecuteMenuItemForTesting(size_t index) {
  menu_clients_ = clients_;
  ExecuteCommand(index >= clients_.size()
                     ? kDisconnectAllCommand
                     : kFirstClientCommand + static_cast<int>(index),
                 0);
}

std::u16string SidebarControlIndicatorView::label_for_testing() const {
  return label_ ? std::u16string(label_->GetText()) : std::u16string();
}

BEGIN_METADATA(SidebarControlIndicatorView)
END_METADATA

}  // namespace ahoi::sidebar
