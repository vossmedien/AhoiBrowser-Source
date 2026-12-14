// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Inline completion and Cmd+Return in the command bar view (issue #80).

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/navigation/command_service.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "chrome/grit/generated_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/range/range.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/test/views_test_base.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

struct Executed {
  CommandBarSuggestionKind kind;
  std::u16string title;
  std::u16string input;
};

class CommandBarViewCompletionTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    auto& bundle = ui::ResourceBundle::GetSharedInstance();
    for (int id : {IDS_AHOI_COMMAND_BAR_HINT_SELECT,
                   IDS_AHOI_COMMAND_BAR_HINT_OPEN,
                   IDS_AHOI_COMMAND_BAR_HINT_CLOSE,
                   IDS_AHOI_COMMAND_BAR_HINT_SITE_SEARCH}) {
      bundle.OverrideLocaleStringResource(id, u"hint");
    }
    view_ = std::make_unique<CommandBarView>(
        CommandBarDisposition::kCurrentTab, u"Search",
        base::BindRepeating(&CommandBarViewCompletionTest::Rows,
                            base::Unretained(this)),
        base::BindRepeating(&CommandBarViewCompletionTest::Execute,
                            base::Unretained(this)),
        base::DoNothing(), base::DoNothing());
    view_->SetInitialQuery(u"", /*prefer_input_fallback=*/false);
  }

  void TearDown() override {
    view_.reset();
    views::ViewsTestBase::TearDown();
  }

  // The typed address first, then a visited page.
  std::vector<CommandBarSuggestion> Rows(std::u16string_view input) {
    queries_.emplace_back(input);
    if (input.empty()) {
      return {};
    }
    CommandItem item{.type = CommandItemType::kHistory,
                     .stable_id = "history-1",
                     .url = GURL("https://github.com/anthropics")};
    return {{.kind = CommandBarSuggestionKind::kInputFallback,
             .title = std::u16string(input),
             .is_default = true},
            {.kind = CommandBarSuggestionKind::kLocalItem,
             .title = u"Anthropic",
             .item = item,
             .destination_url = item.url}};
  }

  bool Execute(const CommandBarSuggestion& row, std::u16string_view input) {
    executed_.push_back({row.kind, row.title, std::u16string(input)});
    return true;
  }

  // What a keystroke does: the field edits its text, then notifies.
  void Type(std::u16string_view text) {
    views::Textfield* const field = view_->textfield_for_testing();
    field->SetText(std::u16string(text));
    view_->ContentsChanged(field, std::u16string(text));
  }

  // Typing one character at a time; only that completes (pasting does not).
  void TypeEachCharacter(std::u16string_view text) {
    for (size_t length = 1; length <= text.size(); ++length) {
      Type(text.substr(0u, length));
    }
  }

  std::u16string FieldText() {
    return std::u16string(view_->textfield_for_testing()->GetText());
  }

  std::unique_ptr<CommandBarView> view_;
  std::vector<std::u16string> queries_;
  std::vector<Executed> executed_;
};

}  // namespace

TEST_F(CommandBarViewCompletionTest, TypingCompletesAndDeletingTakesItBack) {
  Type(u"g");
  EXPECT_EQ(FieldText(), u"github.com");
  EXPECT_EQ(view_->inline_completion_for_testing(), u"ithub.com");
  EXPECT_EQ(view_->textfield_for_testing()->GetSelectedRange(),
            gfx::Range(1u, 10u));
  // The rows and any suggest request stay those of the typed text.
  EXPECT_EQ(queries_.back(), u"g");

  // Backspace removes the selected completion and offers none again.
  Type(u"g");
  EXPECT_EQ(FieldText(), u"g");
  EXPECT_TRUE(view_->inline_completion_for_testing().empty());

  Type(u"gi");
  EXPECT_EQ(FieldText(), u"github.com");
  EXPECT_EQ(view_->inline_completion_for_testing(), u"thub.com");
}

TEST_F(CommandBarViewCompletionTest, ReturnOpensTheCompletedAddress) {
  TypeEachCharacter(u"git");
  ASSERT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_EQ(executed_.size(), 1u);
  EXPECT_EQ(executed_[0].kind, CommandBarSuggestionKind::kInputFallback);
  EXPECT_EQ(executed_[0].input, u"github.com");
}

TEST_F(CommandBarViewCompletionTest, PlatformReturnSearchesWhatWasTyped) {
  TypeEachCharacter(u"git");
  ASSERT_EQ(FieldText(), u"github.com");
  ASSERT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                   ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_EQ(executed_.size(), 1u);
  EXPECT_EQ(executed_[0].kind, CommandBarSuggestionKind::kForcedSearch);
  EXPECT_EQ(executed_[0].title, u"git");
  EXPECT_EQ(executed_[0].input, u"git");
}

TEST_F(CommandBarViewCompletionTest, AddressLikeTextIsSearchedToo) {
  Type(u"example.com");
  ASSERT_TRUE(view_->HandleKeyEventForTesting(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                   ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_EQ(executed_.size(), 1u);
  EXPECT_EQ(executed_[0].kind, CommandBarSuggestionKind::kForcedSearch);
  EXPECT_EQ(executed_[0].title, u"example.com");
}

}  // namespace ahoi
