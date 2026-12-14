// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_view.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_decorations.h"
#include "ahoi/browser/command_bar/command_bar_style.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/test/bind.h"
#include "chrome/grit/generated_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/test/test_event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi {

namespace {

class CommandBarViewTest : public views::ViewsTestBase {
 public:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    // The unit-test pak carries no Chrome strings; the view's own strings
    // are supplied here instead.
    auto& bundle = ui::ResourceBundle::GetSharedInstance();
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_HINT_SELECT,
                                        u"Auswählen");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_HINT_OPEN,
                                        u"Öffnen");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_HINT_CLOSE,
                                        u"Schließen");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_CURRENT_TAB,
                                        u"Aktueller Tab");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_WEB_SUGGESTION,
                                        u"Web-Vorschlag");
    bundle.OverrideLocaleStringResource(IDS_OMNIBOX_KEYWORD_TEXT,
                                        u"$1 durchsuchen:");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_HINT_SITE_SEARCH,
                                        u"Website-Suche");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_GROUP_WEB, u"Web");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_GROUP_WEB_SOURCE,
                                        u"Vorschläge von $1");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_GROUP_LOCAL,
                                        u"Tabs · Lesezeichen · Verlauf");
    CreateView(CommandBarDisposition::kCurrentTab);
  }

  void TearDown() override {
    view_.reset();
    views::ViewsTestBase::TearDown();
  }

 protected:
  void CreateView(CommandBarDisposition disposition) {
    view_ = std::make_unique<CommandBarView>(
        disposition, u"Search or type a URL",
        base::BindRepeating(&CommandBarViewTest::BuildSuggestions,
                            base::Unretained(this)),
        base::BindRepeating(&CommandBarViewTest::Execute,
                            base::Unretained(this)),
        base::BindRepeating(&CommandBarViewTest::RequestClose,
                            base::Unretained(this)),
        base::BindOnce(&CommandBarViewTest::OnDestroyed,
                       base::Unretained(this)));
    current_view_ = view_.get();
  }

  std::vector<CommandBarSuggestion> BuildSuggestions(
      std::u16string_view input) {
    last_query_ = std::u16string(input);
    std::vector<CommandBarSuggestion> suggestions;
    if (offer_site_search_ && current_view_->site_search_provider()) {
      if (!input.empty()) {
        suggestions.push_back({
            .kind = CommandBarSuggestionKind::kSiteSearch,
            .title = std::u16string(input),
            .secondary_text = u"YouTube",
            .site_search_provider = current_view_->site_search_provider(),
        });
      }
      return suggestions;
    }
    if (offer_site_search_ && input == u"yt") {
      suggestions.push_back({
          .kind = CommandBarSuggestionKind::kSiteSearchProvider,
          .title = u"YouTube durchsuchen:",
          .secondary_text = u"yt · Tab",
          .site_search_provider =
              CommandBarSiteSearchProvider{
                  .keyword = u"yt", .name = u"YouTube", .guid = "youtube"},
      });
      return suggestions;
    }
    if (!web_rows_.empty() && input == u"fuchs") {
      // The layout MergeWebAndLocalSuggestions() produces: website rows, the
      // search for the typed text, queries, then the local rows.
      suggestions = web_rows_;
      suggestions.push_back({.kind = CommandBarSuggestionKind::kInputFallback,
                             .title = u"fuchs",
                             .secondary_text = u"Mit Google suchen",
                             .is_default = !web_default_ && !local_default_,
                             .group = CommandBarSuggestionGroup::kWeb,
                             .engine_name = u"Google"});
      suggestions.insert(suggestions.end(), web_queries_.begin(),
                         web_queries_.end());
      suggestions.push_back({
          .kind = CommandBarSuggestionKind::kLocalItem,
          .title = u"Fuchs notes",
          .subtitle = u"notes.test",
          .secondary_text = u"Gespeichert",
          .item = CommandItem{.type = CommandItemType::kSavedPage,
                              .stable_id = "page-fuchs",
                              .title = u"Fuchs notes",
                              .url = GURL("https://notes.test/")},
          .destination_url = GURL("https://notes.test/"),
          .is_default = local_default_ && !web_default_,
          .group = CommandBarSuggestionGroup::kLocal,
      });
      for (auto& row : suggestions) {
        if (row.group == CommandBarSuggestionGroup::kNone) {
          row.group = CommandBarSuggestionGroup::kWeb;
          row.engine_name = u"Google";
        }
      }
      return suggestions;
    }
    if (return_many_suggestions_) {
      for (size_t index = 0; index < 14; ++index) {
        suggestions.push_back({
            .kind = CommandBarSuggestionKind::kLocalItem,
            .title = u"Suggestion",
            .item =
                CommandItem{
                    .type = CommandItemType::kSavedPage,
                    .stable_id = "page-" + std::to_string(index),
                    .title = u"Suggestion",
                    .url = GURL("https://example.test/"),
                },
        });
      }
      return suggestions;
    }
    if (input.empty() || input == u"project") {
      suggestions.push_back({
          .kind = CommandBarSuggestionKind::kLocalItem,
          .title = u"Project documentation",
          .secondary_text = u"docs.test",
          .item =
              CommandItem{
                  .type = CommandItemType::kSavedPage,
                  .stable_id = "page-1",
                  .title = u"Project documentation",
                  .url = GURL("https://docs.test/"),
              },
      });
    }
    if (!input.empty()) {
      suggestions.push_back({
          .kind = CommandBarSuggestionKind::kInputFallback,
          .title = std::u16string(input),
          .secondary_text = u"Local Search",
      });
    }
    return suggestions;
  }

  bool Execute(const CommandBarSuggestion& suggestion,
               std::u16string_view original_input) {
    executed_suggestion_ = suggestion;
    executed_input_ = std::u16string(original_input);
    if (destroy_view_on_execute_) {
      view_.reset();
    }
    return true;
  }

  void OnDestroyed() {
    current_view_ = nullptr;
    destroyed_ = true;
  }
  void RequestClose() { ++close_request_count_; }

  std::unique_ptr<CommandBarView> view_;
  // The widget may own the view while its suggestion callback still runs.
  raw_ptr<CommandBarView> current_view_ = nullptr;
  std::u16string last_query_;
  std::optional<CommandBarSuggestion> executed_suggestion_;
  std::u16string executed_input_;
  bool destroyed_ = false;
  bool destroy_view_on_execute_ = false;
  bool return_many_suggestions_ = false;
  bool offer_site_search_ = false;
  std::vector<CommandBarSuggestion> web_rows_;
  std::vector<CommandBarSuggestion> web_queries_;
  bool web_default_ = false;
  bool local_default_ = false;
  int close_request_count_ = 0;
};

TEST_F(CommandBarViewTest, TabEntersNamedSiteModeAndReturnAcceptsSearchTerms) {
  offer_site_search_ = true;
  view_->SetInitialQuery(u"yt", /*prefer_input_fallback=*/false);
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  ASSERT_TRUE(view_->site_search_provider());
  EXPECT_EQ(view_->site_search_provider()->keyword, u"yt");
  EXPECT_EQ(view_->textfield_for_testing()->GetPlaceholderText(),
            u"YouTube durchsuchen:");
  EXPECT_TRUE(view_->textfield_for_testing()->GetText().empty());
  EXPECT_FALSE(executed_suggestion_);
  EXPECT_EQ(close_request_count_, 0);
  view_->textfield_for_testing()->SetText(u"https://example.test/");
  view_->ContentsChanged(view_->textfield_for_testing(),
                         u"https://example.test/");
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_TRUE(executed_suggestion_);
  EXPECT_EQ(executed_suggestion_->kind, CommandBarSuggestionKind::kSiteSearch);
  EXPECT_EQ(executed_input_, u"https://example.test/");
  EXPECT_EQ(close_request_count_, 1);
}

TEST_F(CommandBarViewTest,
       NativeTabRoutingEntersSiteModeFromInputAndFocusedRow) {
  offer_site_search_ = true;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  CommandBarView* const command_bar = widget->SetContentsView(std::move(view_));
  widget->Show();
  widget->Activate();
  command_bar->SetInitialQuery(u"yt", /*prefer_input_fallback=*/false);
  command_bar->FocusInput();
  views::Textfield* const textfield = command_bar->textfield_for_testing();
  views::View* const input_view = textfield;
  views::FocusManager* const focus_manager = widget->GetFocusManager();
  ASSERT_TRUE(focus_manager);
  ASSERT_TRUE(textfield->HasFocus());

  const ui::KeyEvent tab(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE);
  EXPECT_TRUE(focus_manager->OnKeyEvent(tab));
  ASSERT_TRUE(textfield->HasFocus());
  EXPECT_TRUE(input_view->OnKeyPressed(tab));
  ASSERT_TRUE(command_bar->site_search_provider());
  EXPECT_EQ(command_bar->site_search_provider()->keyword, u"yt");
  EXPECT_TRUE(textfield->GetText().empty());
  EXPECT_TRUE(textfield->HasFocus());

  const ui::KeyEvent reverse(ui::EventType::kKeyPressed, ui::VKEY_TAB,
                             ui::EF_SHIFT_DOWN);
  EXPECT_TRUE(focus_manager->OnKeyEvent(reverse));
  EXPECT_TRUE(input_view->OnKeyPressed(reverse));
  EXPECT_FALSE(command_bar->site_search_provider());
  EXPECT_EQ(textfield->GetText(), u"yt");

  views::View* const provider_row = command_bar->row_for_testing(0);
  ASSERT_TRUE(provider_row);
  provider_row->RequestFocus();
  ASSERT_TRUE(provider_row->HasFocus());
  EXPECT_TRUE(focus_manager->OnKeyEvent(tab));
  ASSERT_TRUE(provider_row->HasFocus());
  EXPECT_TRUE(provider_row->OnKeyPressed(tab));
  EXPECT_FALSE(command_bar->site_search_provider());
  task_environment()->RunUntilIdle();
  ASSERT_TRUE(command_bar->site_search_provider());
  EXPECT_EQ(command_bar->site_search_provider()->keyword, u"yt");
  EXPECT_TRUE(textfield->HasFocus());
  EXPECT_FALSE(executed_suggestion_);
  EXPECT_EQ(close_request_count_, 0);
}

TEST_F(CommandBarViewTest, EmptyBackspaceLeavesSiteModeAndEscapeOnlyCloses) {
  offer_site_search_ = true;
  view_->SetInitialQuery(u"yt", /*prefer_input_fallback=*/false);
  ASSERT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_BACK, ui::EF_NONE)));
  EXPECT_FALSE(view_->site_search_provider());
  EXPECT_EQ(view_->textfield_for_testing()->GetText(), u"yt");
  EXPECT_EQ(view_->textfield_for_testing()->GetPlaceholderText(),
            u"Search or type a URL");
  ASSERT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  EXPECT_TRUE(view_->HandleKeyEventForTesting(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_SHIFT_DOWN)));
  EXPECT_FALSE(view_->site_search_provider());
  EXPECT_EQ(view_->textfield_for_testing()->GetText(), u"yt");
  ASSERT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE, ui::EF_NONE)));
  EXPECT_FALSE(executed_suggestion_);
  EXPECT_EQ(close_request_count_, 1);
}

TEST_F(CommandBarViewTest, ExposesListboxAndOptionSemantics) {
  view_->SetInitialQuery(u"", /*prefer_input_fallback=*/false);

  EXPECT_EQ(view_->GetViewAccessibility().GetCachedRole(),
            ax::mojom::Role::kGroup);
  EXPECT_EQ(
      view_->results_view_for_testing()->GetViewAccessibility().GetCachedRole(),
      ax::mojom::Role::kListBox);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 1u);
  ASSERT_TRUE(view_->row_for_testing(0));
  EXPECT_EQ(view_->row_for_testing(0)->GetViewAccessibility().GetCachedRole(),
            ax::mojom::Role::kListBoxOption);
  EXPECT_EQ(view_->row_for_testing(0)->GetViewAccessibility().GetCachedName(),
            u"Project documentation, docs.test");
  EXPECT_EQ(view_->row_for_testing(0)->GetFocusBehavior(),
            views::View::FocusBehavior::ALWAYS);
  EXPECT_EQ(view_->textfield_for_testing()->GetAccessibleName(),
            u"Search or type a URL");
  EXPECT_EQ(view_->textfield_for_testing()
                ->GetViewAccessibility()
                .GetActiveDescendantView(),
            &view_->row_for_testing(0)->GetViewAccessibility());
}

TEST_F(CommandBarViewTest, InitialCurrentQueryPrefersInputFallback) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/true);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 2u);
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_EQ(last_query_, u"project");
}

TEST_F(CommandBarViewTest, ArrowKeysWrapAndEnterExecutesSelection) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 2u);
  EXPECT_EQ(view_->selected_index_for_testing(), 0u);

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DOWN, ui::EF_NONE)));
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DOWN, ui::EF_NONE)));
  EXPECT_EQ(view_->selected_index_for_testing(), 0u);
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_UP, ui::EF_NONE)));
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_TRUE(executed_suggestion_.has_value());
  EXPECT_EQ(executed_suggestion_->kind,
            CommandBarSuggestionKind::kInputFallback);
  EXPECT_EQ(executed_input_, u"project");
}

// Design spec 2026-09-29: only the selected row shows the ↵ keycap.
TEST_F(CommandBarViewTest, OnlySelectedRowShowsReturnKeycap) {
  const auto keycap_text = [](views::View* row) -> std::u16string {
    // The keycap is the row's last child; hidden, it takes no space.
    const views::Label* keycap =
        views::AsViewClass<views::Label>(row->children().back());
    return keycap ? std::u16string(keycap->GetText()) : u"<no keycap>";
  };
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 2u);
  EXPECT_EQ(u"↵", keycap_text(view_->row_for_testing(0)));
  EXPECT_EQ(u"", keycap_text(view_->row_for_testing(1)));

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DOWN, ui::EF_NONE)));
  EXPECT_EQ(u"", keycap_text(view_->row_for_testing(0)));
  EXPECT_EQ(u"↵", keycap_text(view_->row_for_testing(1)));
}

TEST_F(CommandBarViewTest, UserEditsRebuildAndSelectFirstResult) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/true);
  ASSERT_EQ(view_->selected_index_for_testing(), 1u);

  view_->textfield_for_testing()->SetText(u"another query");
  view_->ContentsChanged(view_->textfield_for_testing(), u"another query");
  EXPECT_EQ(last_query_, u"another query");
  ASSERT_EQ(view_->suggestion_count_for_testing(), 1u);
  EXPECT_EQ(view_->selected_index_for_testing(), 0u);
  EXPECT_EQ(view_->textfield_for_testing()
                ->GetViewAccessibility()
                .GetActiveDescendantView(),
            &view_->row_for_testing(0)->GetViewAccessibility());
}

TEST_F(CommandBarViewTest, EscapeIsHandled) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE, ui::EF_NONE)));
  EXPECT_EQ(close_request_count_, 1);
}

TEST_F(CommandBarViewTest,
       TabAndShiftTabCycleOnlyVisibleSuggestionsAndSyncAccessibility) {
  return_many_suggestions_ = true;
  view_->SetInitialQuery(u"many", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 11u);
  ASSERT_EQ(view_->selected_index_for_testing(), 0u);

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_FALSE(view_->row_selected_for_testing(0));
  EXPECT_TRUE(view_->row_selected_for_testing(1));
  EXPECT_EQ(view_->textfield_for_testing()
                ->GetViewAccessibility()
                .GetActiveDescendantView(),
            &view_->row_for_testing(1)->GetViewAccessibility());

  EXPECT_TRUE(view_->HandleKeyEventForTesting(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(view_->selected_index_for_testing(), 0u);
  EXPECT_TRUE(view_->row_selected_for_testing(0));

  EXPECT_TRUE(view_->HandleKeyEventForTesting(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(view_->selected_index_for_testing(), 10u);
  EXPECT_TRUE(view_->row_selected_for_testing(10));
}

TEST_F(CommandBarViewTest, EnterExecutesSuggestionSelectedByTab) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 2u);

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  ASSERT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));

  ASSERT_TRUE(executed_suggestion_.has_value());
  EXPECT_EQ(executed_suggestion_->kind,
            CommandBarSuggestionKind::kInputFallback);
  EXPECT_EQ(executed_input_, u"project");
}

TEST_F(CommandBarViewTest, TabTraversalKeepsInputFocusedForContinuedTyping) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->Show();
  auto* command_bar =
      static_cast<CommandBarView*>(widget->SetContentsView(std::move(view_)));
  command_bar->FocusInput();
  ASSERT_TRUE(command_bar->textfield_for_testing()->HasFocus());

  const ui::KeyEvent tab(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE);
  EXPECT_TRUE(widget->GetFocusManager()->OnKeyEvent(tab));
  views::View* const input_view = command_bar->textfield_for_testing();
  EXPECT_TRUE(input_view->OnKeyPressed(tab));
  EXPECT_TRUE(command_bar->textfield_for_testing()->HasFocus());
  EXPECT_FALSE(command_bar->row_for_testing(1)->HasFocus());

  command_bar->textfield_for_testing()->SetText(u"continued typing");
  command_bar->ContentsChanged(command_bar->textfield_for_testing(),
                               u"continued typing");
  EXPECT_EQ(last_query_, u"continued typing");
  EXPECT_EQ(command_bar->selected_index_for_testing(), 0u);
}

TEST_F(CommandBarViewTest, FocusedRowTabAndEnterUseSynchronizedSelection) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->suggestion_count_for_testing(), 2u);

  EXPECT_TRUE(view_->HandleResultKeyEventForTesting(
      0u, ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_NONE)));
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_TRUE(view_->row_selected_for_testing(1));

  EXPECT_TRUE(view_->HandleResultKeyEventForTesting(
      1u,
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  EXPECT_FALSE(executed_suggestion_.has_value());
  task_environment()->RunUntilIdle();
  ASSERT_TRUE(executed_suggestion_.has_value());
  EXPECT_EQ(executed_suggestion_->kind,
            CommandBarSuggestionKind::kInputFallback);
}

TEST_F(CommandBarViewTest, ModifiedTabTraversalRemainsUnhandled) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);

  EXPECT_FALSE(view_->HandleKeyEventForTesting(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_CONTROL_DOWN)));
  EXPECT_FALSE(view_->HandleKeyEventForTesting(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_TAB, ui::EF_COMMAND_DOWN)));
}

TEST_F(CommandBarViewTest, DestroyedCallbackRunsExactlyWithViewLifetime) {
  EXPECT_FALSE(destroyed_);
  view_.reset();
  EXPECT_TRUE(destroyed_);
}

TEST_F(CommandBarViewTest, ExecutionMaySynchronouslyDestroyBubble) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  destroy_view_on_execute_ = true;

  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  EXPECT_FALSE(view_);
  EXPECT_TRUE(destroyed_);
  ASSERT_TRUE(executed_suggestion_.has_value());
  EXPECT_EQ(executed_suggestion_->kind, CommandBarSuggestionKind::kLocalItem);
}

TEST_F(CommandBarViewTest, CapsResultsWithoutScrollableContainer) {
  return_many_suggestions_ = true;
  view_->SetInitialQuery(u"many", /*prefer_input_fallback=*/false);

  // Five local rows plus the six of the opt-in web group.
  EXPECT_EQ(11u, view_->suggestion_count_for_testing());
  EXPECT_EQ(11u, view_->results_view_for_testing()->children().size());
  EXPECT_EQ(view_.get(), view_->results_view_for_testing()->parent());
}

TEST_F(CommandBarViewTest,
       MouseClickDefersDestructiveExecutionUntilDispatchEnds) {
  view_->SetInitialQuery(u"project", /*prefer_input_fallback=*/false);
  destroy_view_on_execute_ = true;
  views::test::ButtonTestApi(
      static_cast<views::Button*>(view_->row_for_testing(0)))
      .NotifyClick(ui::test::TestEvent());

  EXPECT_TRUE(view_);
  EXPECT_FALSE(executed_suggestion_.has_value());
  task_environment()->RunUntilIdle();
  EXPECT_FALSE(view_);
  EXPECT_TRUE(destroyed_);
  ASSERT_TRUE(executed_suggestion_.has_value());
  EXPECT_EQ(executed_suggestion_->kind, CommandBarSuggestionKind::kLocalItem);
}

TEST_F(CommandBarViewTest, SizesToContentAndKeyboardOnlyInputRing) {
  // No minimum height: an empty list leaves the input and the footer.
  EXPECT_EQ(view_->GetPreferredSize().width(),
            visual_style::kCommandBarContentWidth);
  EXPECT_LT(view_->GetPreferredSize().height(), 200);

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  CommandBarView* const view = widget->SetContentsView(std::move(view_));
  widget->Show();
  widget->Activate();
  views::Textfield* const textfield = view->textfield_for_testing();
  views::FocusManager* const focus_manager = textfield->GetFocusManager();
  ASSERT_TRUE(focus_manager);

  // Opening the bar focuses the input directly: no outline.
  focus_manager->SetFocusedView(textfield);
  ASSERT_TRUE(textfield->HasFocus());
  EXPECT_FALSE(view->input_focus_ring_showing_for_testing());

  // Keyboard traversal into the input shows the spec ring.
  focus_manager->ClearFocus();
  focus_manager->SetFocusedViewWithReason(
      textfield, views::FocusManager::FocusChangeReason::kFocusTraversal);
  EXPECT_TRUE(view->input_focus_ring_showing_for_testing());

  focus_manager->ClearFocus();
  EXPECT_FALSE(view->input_focus_ring_showing_for_testing());
  widget.reset();
  EXPECT_TRUE(destroyed_);
}

TEST_F(CommandBarViewTest, SeparateDelegateOutlivesClientOwnedWidget) {
  auto anchor_widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  views::View* const anchor =
      anchor_widget->SetContentsView(std::make_unique<views::View>());
  bool extra_view_destroyed = false;
  auto content = std::make_unique<CommandBarView>(
      CommandBarDisposition::kCurrentTab, u"Search or type a URL",
      base::BindRepeating([](std::u16string_view) {
        return std::vector<CommandBarSuggestion>();
      }),
      base::BindRepeating([](const CommandBarSuggestion&, std::u16string_view) {
        return true;
      }),
      base::BindRepeating([] {}),
      base::BindOnce([](bool* destroyed) { *destroyed = true; },
                     &extra_view_destroyed));
  views::Textfield* const textfield = content->textfield_for_testing();

  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_CENTER,
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  delegate->SetInitiallyFocusedView(textfield);
  delegate->SetContentsView(std::move(content));

  bool closed = false;
  std::unique_ptr<views::Widget> widget;
  widget = views::BubbleDialogDelegate::CreateBubble(
      delegate.get(), base::BindOnce(
                          [](std::unique_ptr<views::Widget>* owner,
                             bool* closed, views::Widget::ClosedReason) {
                            *closed = true;
                            owner->reset();
                          },
                          &widget, &closed));
  ASSERT_TRUE(widget);
  EXPECT_EQ(widget->widget_delegate(), delegate.get());

  widget->Show();
  widget->Close();
  EXPECT_FALSE(widget);
  EXPECT_TRUE(closed);
  EXPECT_TRUE(extra_view_destroyed);
}

TEST_F(CommandBarViewTest, WebGroupHasHeadersAndASeparator) {
  web_rows_ = {{.kind = CommandBarSuggestionKind::kWebGuessedSite,
                .title = u"fuchs.de",
                .subtitle = u"Website",
                .secondary_text = u"Vorschau",
                .destination_url = GURL("https://fuchs.de/")}};
  web_queries_ = {{.kind = CommandBarSuggestionKind::kWebQuery,
                   .title = u"fuchs bau"}};
  view_->SetInitialQuery(u"fuchs", /*prefer_input_fallback=*/false);
  // Guessed site, search for the typed text, one query, one local row.
  ASSERT_EQ(view_->suggestion_count_for_testing(), 4u);
  // WEB header, three rows, hairline, local header, one row.
  const auto& children = view_->results_view_for_testing()->children();
  ASSERT_EQ(children.size(), 7u);
  for (size_t index : {0u, 4u, 5u}) {
    EXPECT_FALSE(views::IsViewClass<views::Button>(children[index])) << index;
    EXPECT_TRUE(children[index]->GetViewAccessibility().GetIsIgnored());
  }
  EXPECT_TRUE(views::IsViewClass<CommandBarDivider>(children[4]));
  // The search for the typed text is the default, not the guessed site above.
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_FALSE(view_->row_selected_for_testing(0));

  // Positions and keyboard movement run on across both groups.
  auto& web_row = view_->row_for_testing(0)->GetViewAccessibility();
  ui::AXNodeData data;
  web_row.GetAccessibleNodeData(&data);
  EXPECT_EQ(data.GetIntAttribute(ax::mojom::IntAttribute::kPosInSet), 1);
  EXPECT_EQ(data.GetIntAttribute(ax::mojom::IntAttribute::kSetSize), 4);
  EXPECT_EQ(data.GetString16Attribute(ax::mojom::StringAttribute::kDescription),
            u"Web-Vorschlag");
  EXPECT_EQ(data.GetString16Attribute(ax::mojom::StringAttribute::kName),
            u"fuchs.de, Website, Vorschau");
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_UP, ui::EF_NONE)));
  EXPECT_EQ(view_->selected_index_for_testing(), 0u);
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_TRUE(executed_suggestion_);
  EXPECT_EQ(executed_suggestion_->kind,
            CommandBarSuggestionKind::kWebGuessedSite);
}

// The installed build of 7 November 2026 selected the first web query: the
// rows were rebuilt under a resting pointer, whose next enter event selected
// the row that appeared beneath it.
TEST_F(CommandBarViewTest, RestingPointerNeverMovesTheDefault) {
  web_queries_ = {
      {.kind = CommandBarSuggestionKind::kWebQuery, .title = u"fuchs de"},
      {.kind = CommandBarSuggestionKind::kWebQuery, .title = u"fuchs bau"}};
  web_rows_ = {};
  // Only queries: give the fake a non-empty marker list so it takes the web
  // branch.
  web_rows_.push_back({.kind = CommandBarSuggestionKind::kWebNavigation,
                       .title = u"Fuchs Shop",
                       .subtitle = u"fuchs.example",
                       .destination_url = GURL("https://fuchs.example/")});
  // Rows appear under the resting pointer: enter and move events at the
  // spot where it rested when the list was built.
  const gfx::Point resting(200, 120);
  view_->SetCursorPointProviderForTesting(
      base::BindLambdaForTesting([resting] { return resting; }));
  view_->SetInitialQuery(u"fuchs", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->selected_index_for_testing(), 1u);  // the search

  view_->HoverResultForTesting(2u, resting);
  view_->HoverResultForTesting(2u, resting + gfx::Vector2d(1, 1));
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_TRUE(executed_suggestion_);
  EXPECT_EQ(executed_suggestion_->kind,
            CommandBarSuggestionKind::kInputFallback);

  // A pointer that really moves selects what it hovers.
  view_->HoverResultForTesting(
      2u, resting + gfx::Vector2d(0, CommandBarView::kHoverSlop + 2));
  EXPECT_EQ(view_->selected_index_for_testing(), 2u);

  // A rebuild disarms hover again.
  view_->SetInitialQuery(u"fuchs", /*prefer_input_fallback=*/false);
  view_->HoverResultForTesting(3u, resting);
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);

  // A pointer that comes from elsewhere selects with its first event.
  view_->HoverResultForTesting(3u, gfx::Point(200, 300));
  EXPECT_EQ(view_->selected_index_for_testing(), 3u);
}

TEST_F(CommandBarViewTest, LocalDefaultStaysBelowTheWebGroup) {
  web_rows_ = {{.kind = CommandBarSuggestionKind::kWebNavigation,
                .title = u"Fuchs Shop",
                .destination_url = GURL("https://fuchs.example/")}};
  local_default_ = true;
  view_->SetInitialQuery(u"fuchs", /*prefer_input_fallback=*/false);
  EXPECT_EQ(view_->selected_index_for_testing(), 2u);
}

TEST_F(CommandBarViewTest, LateConfidentWebResultBecomesTheUntouchedDefault) {
  web_rows_ = {{.kind = CommandBarSuggestionKind::kWebNavigation,
                .title = u"Fuchs Shop",
                .destination_url = GURL("https://fuchs.example/")}};
  view_->SetInitialQuery(u"fuchs", /*prefer_input_fallback=*/false);
  ASSERT_EQ(view_->selected_index_for_testing(), 1u);

  web_rows_[0].is_default = true;
  web_default_ = true;
  view_->RefreshSuggestions();
  EXPECT_EQ(view_->selected_index_for_testing(), 0u);

  // A selection the user made survives the next refresh.
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DOWN, ui::EF_NONE)));
  web_rows_[0].is_default = false;
  web_default_ = false;
  view_->RefreshSuggestions();
  EXPECT_EQ(view_->selected_index_for_testing(), 1u);
}

TEST_F(CommandBarViewTest, OnlyUserSelectionsReachThePreview) {
  std::vector<std::u16string> previews;
  view_->SetPreviewCallback(base::BindLambdaForTesting(
      [&previews](const CommandBarSuggestion* suggestion, views::View* row) {
        previews.push_back(suggestion ? suggestion->title : u"<none>");
        if (suggestion) {
          EXPECT_TRUE(row);
        }
      }));
  web_rows_ = {{.kind = CommandBarSuggestionKind::kWebGuessedSite,
                .title = u"fuchs.de",
                .destination_url = GURL("https://fuchs.de/")}};
  view_->SetCursorPointProviderForTesting(
      base::BindLambdaForTesting([] { return gfx::Point(500, 500); }));
  view_->SetInitialQuery(u"fuchs", /*prefer_input_fallback=*/false);
  // The default selection the bar opens with shows no preview.
  ASSERT_FALSE(previews.empty());
  EXPECT_EQ(previews.back(), u"<none>");

  // Keyboard selection.
  EXPECT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_UP, ui::EF_NONE)));
  EXPECT_EQ(previews.back(), u"fuchs.de");
  // An asynchronous refresh keeps the user's selection and its preview.
  previews.clear();
  view_->RefreshSuggestions();
  EXPECT_EQ(previews, (std::vector<std::u16string>{u"fuchs.de"}));
  // Typing rebuilds the list and hides the preview.
  view_->textfield_for_testing()->SetText(u"fuchs");
  view_->ContentsChanged(view_->textfield_for_testing(), u"fuchs");
  EXPECT_EQ(previews.back(), u"<none>");
  // Hover by a moving pointer selects and previews at once.
  view_->HoverResultForTesting(0u, gfx::Point(10, 10));
  EXPECT_EQ(previews.back(), u"fuchs.de");
}

}  // namespace
}  // namespace ahoi
