// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_search_rows.h"

#include <optional>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

CommandBarSuggestion TypedAddress(const char* url) {
  return {.kind = CommandBarSuggestionKind::kInputFallback,
          .title = u"typed",
          .destination_url = GURL(url),
          .is_default = true};
}

CommandBarSuggestion History(const char16_t* title) {
  return {.kind = CommandBarSuggestionKind::kLocalItem, .title = title};
}

TEST(CommandBarSearchRowsTest, ForcedSearchRowSearchesTheTypedText) {
  const std::optional<CommandBarSuggestion> row =
      BuildForcedSearchRow(u"  example.com  ", u"Google", false);
  ASSERT_TRUE(row.has_value());
  EXPECT_EQ(row->kind, CommandBarSuggestionKind::kForcedSearch);
  EXPECT_EQ(row->title, u"example.com");
  EXPECT_EQ(row->secondary_text, u"Google");
  EXPECT_FALSE(row->destination_url.has_value());

  EXPECT_EQ(BuildForcedSearchRow(u"a.b", u"", true)->secondary_text,
            u"Suchen");
  EXPECT_EQ(BuildForcedSearchRow(u"a.b", u"", false)->secondary_text,
            u"Search");
  EXPECT_FALSE(BuildForcedSearchRow(u"   ", u"Google", false).has_value());
}

ui::KeyEvent Return(int flags) {
  return ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, flags);
}

TEST(CommandBarSearchRowsTest, PlatformReturnForcesTheSearch) {
#if BUILDFLAG(IS_MAC)
  constexpr int kPlatform = ui::EF_COMMAND_DOWN;
#else
  constexpr int kPlatform = ui::EF_CONTROL_DOWN;
#endif
  EXPECT_TRUE(IsForcedSearchKey(Return(kPlatform)));
  EXPECT_FALSE(IsForcedSearchKey(Return(ui::EF_NONE)));
  // Shift+Return keeps its preview, Option+Return its split.
  EXPECT_FALSE(IsForcedSearchKey(Return(kPlatform | ui::EF_SHIFT_DOWN)));
  EXPECT_FALSE(IsForcedSearchKey(Return(kPlatform | ui::EF_ALT_DOWN)));
  EXPECT_FALSE(IsForcedSearchKey(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_K, kPlatform)));
}

TEST(CommandBarSearchRowsTest, SchemesMarkATypedAddress) {
  EXPECT_TRUE(HasExplicitScheme(u"https://example.com"));
  EXPECT_TRUE(HasExplicitScheme(u" about:blank"));
  EXPECT_TRUE(HasExplicitScheme(u"File:///tmp"));
  EXPECT_FALSE(HasExplicitScheme(u"example.com"));
  EXPECT_FALSE(HasExplicitScheme(u"localhost:8080"));
  EXPECT_FALSE(HasExplicitScheme(u"node.js tutorial"));
}

TEST(CommandBarSearchRowsTest, SearchFirstPutsTheSearchBeforeTheAddress) {
  const std::vector<CommandBarSuggestion> rows = ApplySearchFirst(
      {TypedAddress("https://node.js/"), History(u"Node docs")},
      BuildForcedSearchRow(u"node.js", u"Google", false), u"node.js");
  ASSERT_EQ(rows.size(), 3u);
  EXPECT_EQ(rows[0].kind, CommandBarSuggestionKind::kForcedSearch);
  EXPECT_TRUE(rows[0].is_default);
  EXPECT_EQ(rows[1].kind, CommandBarSuggestionKind::kInputFallback);
  EXPECT_FALSE(rows[1].is_default);
  EXPECT_EQ(rows[2].title, u"Node docs");
}

TEST(CommandBarSearchRowsTest, SearchFirstKeepsSchemesAndPlainSearches) {
  const std::vector<CommandBarSuggestion> with_scheme = ApplySearchFirst(
      {TypedAddress("https://node.js/")},
      BuildForcedSearchRow(u"https://node.js", u"Google", false),
      u"https://node.js");
  ASSERT_EQ(with_scheme.size(), 1u);
  EXPECT_TRUE(with_scheme[0].is_default);

  // Words already end in the engine's search row: nothing to add.
  CommandBarSuggestion search = {
      .kind = CommandBarSuggestionKind::kInputFallback, .title = u"ostsee"};
  const std::vector<CommandBarSuggestion> words = ApplySearchFirst(
      {History(u"Ostsee"), search},
      BuildForcedSearchRow(u"ostsee", u"Google", false), u"ostsee");
  ASSERT_EQ(words.size(), 2u);
  EXPECT_EQ(words[1].kind, CommandBarSuggestionKind::kInputFallback);
}

}  // namespace
}  // namespace ahoi
