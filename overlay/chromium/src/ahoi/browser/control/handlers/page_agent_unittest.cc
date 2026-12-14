// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// P12 and Z7 page logic without a renderer: snapshot formatting, element
// references, the change diff, the console buffer and the frame origin rule.

#include <string>

#include "ahoi/browser/control/handlers/console_recorder.h"
#include "ahoi/browser/control/handlers/page_frames.h"
#include "ahoi/browser/control/handlers/page_snapshot.h"
#include "base/json/json_reader.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ahoi::control {
namespace {

// The shape CDP `Accessibility.getFullAXTree` answers with, reduced to the
// members the formatter reads. A login form inside a generic wrapper.
constexpr char kLoginTree[] = R"([
  {"nodeId": "1", "ignored": false, "role": {"value": "RootWebArea"},
   "name": {"value": "Login"}, "childIds": ["2"], "backendDOMNodeId": 1},
  {"nodeId": "2", "parentId": "1", "ignored": false,
   "role": {"value": "generic"}, "childIds": ["3", "4", "5", "6", "7"]},
  {"nodeId": "3", "parentId": "2", "ignored": false,
   "role": {"value": "heading"}, "name": {"value": "Sign in"},
   "properties": [{"name": "level", "value": {"value": 1}}],
   "childIds": ["8"], "backendDOMNodeId": 10},
  {"nodeId": "8", "parentId": "3", "ignored": false,
   "role": {"value": "StaticText"}, "name": {"value": "Sign in"}},
  {"nodeId": "4", "parentId": "2", "ignored": false,
   "role": {"value": "textbox"}, "name": {"value": "E-mail"},
   "value": {"value": "a@example.org"},
   "properties": [{"name": "focusable", "value": {"value": true}},
                  {"name": "required", "value": {"value": true}}],
   "backendDOMNodeId": 11},
  {"nodeId": "5", "parentId": "2", "ignored": false,
   "role": {"value": "checkbox"}, "name": {"value": "Remember me"},
   "properties": [{"name": "checked", "value": {"value": "false"}}],
   "backendDOMNodeId": 12},
  {"nodeId": "6", "parentId": "2", "ignored": true,
   "role": {"value": "button"}, "name": {"value": "Hidden"},
   "backendDOMNodeId": 13},
  {"nodeId": "7", "parentId": "2", "ignored": false,
   "role": {"value": "button"}, "name": {"value": "Continue\n‮now"},
   "backendDOMNodeId": 14}
])";

base::ListValue Parse(const char* json) {
  std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  EXPECT_TRUE(value && value->is_list());
  return value ? std::move(*value).TakeList() : base::ListValue();
}

TEST(PageSnapshotTest, ParseRefAcceptsOnlyPositiveBackendIds) {
  EXPECT_EQ(ParseRef("e1"), 1);
  EXPECT_EQ(ParseRef("e2147483647"), 2147483647);
  EXPECT_FALSE(ParseRef("e0"));
  EXPECT_FALSE(ParseRef("e01"));
  EXPECT_FALSE(ParseRef("e2147483648"));
  EXPECT_FALSE(ParseRef("e"));
  EXPECT_FALSE(ParseRef("12"));
  EXPECT_FALSE(ParseRef("e1a"));
  EXPECT_FALSE(ParseRef("#login"));
  EXPECT_EQ(RefForNode(42), "e42");
}

TEST(PageSnapshotTest, FormatsTheTreeWithRefsStatesAndCleanLabels) {
  const SnapshotText out = FormatAxTree(Parse(kLoginTree), SnapshotOptions());
  EXPECT_EQ(out.text,
            "- heading \"Sign in\" [level=1] [ref=e10]\n"
            "- textbox \"E-mail\" = \"a@example.org\" [required] [ref=e11]\n"
            "- checkbox \"Remember me\" [checked=false] [ref=e12]\n"
            "- button \"Continue now\" [ref=e14]\n");
  EXPECT_EQ(out.lines, 4);
  EXPECT_EQ(out.refs, 4);
  EXPECT_FALSE(out.truncated);
  // Only interactive elements enter the change-report map.
  EXPECT_EQ(out.elements.size(), 3u);
  EXPECT_TRUE(out.elements.contains("e11"));
  EXPECT_FALSE(out.elements.contains("e10"));
  EXPECT_FALSE(out.elements.contains("e13"));
}

TEST(PageSnapshotTest, APageNameCannotFakeAReference) {
  const SnapshotText out = FormatAxTree(Parse(R"([
    {"nodeId": "1", "role": {"value": "button"},
     "name": {"value": "OK\" [ref=e99] \\"}, "backendDOMNodeId": 12}
  ])"), SnapshotOptions());
  EXPECT_EQ(out.text, "- button \"OK\\\" \\[ref=e99\\] \\\\\" [ref=e12]\n");
  EXPECT_EQ(out.refs, 1);
}

TEST(PageSnapshotTest, InteractiveRoleAndTextFiltersAreFlat) {
  SnapshotOptions interactive;
  interactive.interactive_only = true;
  EXPECT_EQ(FormatAxTree(Parse(kLoginTree), interactive).lines, 3);

  // Flat: no indent, no dash; a role filter leaves the role word out.
  SnapshotOptions by_role;
  by_role.role = "CHECKBOX";
  EXPECT_EQ(FormatAxTree(Parse(kLoginTree), by_role).text,
            "\"Remember me\" [checked=false] [ref=e12]\n");

  SnapshotOptions by_text;
  by_text.text = "mail";
  EXPECT_EQ(FormatAxTree(Parse(kLoginTree), by_text).lines, 1);
}

TEST(PageSnapshotTest, StopsAtTheCharacterBudget) {
  SnapshotOptions small;
  small.max_chars = 60;
  const SnapshotText out = FormatAxTree(Parse(kLoginTree), small);
  EXPECT_TRUE(out.truncated);
  EXPECT_LE(out.text.size(), 60u);
  EXPECT_EQ(out.lines, 1);
}

TEST(PageSnapshotTest, AMalformedTreeCannotLoop) {
  const SnapshotText out = FormatAxTree(Parse(R"([
    {"nodeId": "1", "role": {"value": "RootWebArea"}, "childIds": ["2"]},
    {"nodeId": "2", "parentId": "1", "role": {"value": "button"},
     "name": {"value": "Loop"}, "childIds": ["1", "2"],
     "backendDOMNodeId": 5}
  ])"), SnapshotOptions());
  EXPECT_EQ(out.lines, 1);
  EXPECT_TRUE(FormatAxTree(base::ListValue(), SnapshotOptions()).text.empty());
}

TEST(PageSnapshotTest, DiffReportsAddedRemovedAndChangedElements) {
  base::DictValue before;
  before.Set("e1", "button \"Save\"");
  before.Set("e2", "checkbox \"Agree\" [checked=false]");
  before.Set("e3", "link \"Help\"");
  base::DictValue after;
  after.Set("e1", "button \"Save\"");
  after.Set("e2", "checkbox \"Agree\" [checked]");
  after.Set("e4", "textbox \"Code\"");
  const base::DictValue diff = DiffElements(before, after, 25);
  ASSERT_TRUE(diff.FindList("added"));
  ASSERT_TRUE(diff.FindList("removed"));
  ASSERT_TRUE(diff.FindList("changed"));
  EXPECT_EQ(diff.FindList("added")->size(), 1u);
  EXPECT_EQ(diff.FindList("removed")->size(), 1u);
  ASSERT_EQ(diff.FindList("changed")->size(), 1u);
  // The state after the action, ending in its reference.
  EXPECT_EQ((*diff.FindList("changed"))[0].GetString(),
            "checkbox \"Agree\" [checked] [ref=e2]");
  EXPECT_EQ((*diff.FindList("added"))[0].GetString(),
            "textbox \"Code\" [ref=e4]");
}

TEST(PageSnapshotTest, DiffWithoutAnEffectIsEmpty) {
  base::DictValue elements;
  elements.Set("e1", "button \"Save\"");
  EXPECT_TRUE(DiffElements(elements, elements, 25).empty());
}

// A market stall: list items without a name, their text in StaticText
// children, a list marker, an ignored price span, page text that tries to
// pose as a reference, and an item that holds a link.
constexpr char kListTree[] = R"([
  {"nodeId": "1", "role": {"value": "RootWebArea"}, "name": {"value": "Stall"},
   "childIds": ["2", "13"], "backendDOMNodeId": 1},
  {"nodeId": "2", "parentId": "1", "role": {"value": "list"},
   "childIds": ["3", "7", "10"], "backendDOMNodeId": 20},
  {"nodeId": "3", "parentId": "2", "role": {"value": "listitem"},
   "properties": [{"name": "level", "value": {"value": 1}}],
   "childIds": ["4", "5", "6"], "backendDOMNodeId": 21},
  {"nodeId": "4", "parentId": "3", "role": {"value": "ListMarker"},
   "name": {"value": "\u2022 "}, "childIds": ["40"]},
  {"nodeId": "40", "parentId": "4", "role": {"value": "StaticText"},
   "name": {"value": "\u2022 "}},
  {"nodeId": "5", "parentId": "3", "role": {"value": "StaticText"},
   "name": {"value": "Apple "}, "backendDOMNodeId": 31},
  {"nodeId": "6", "parentId": "3", "ignored": true,
   "role": {"value": "generic"}, "childIds": ["60"]},
  {"nodeId": "60", "parentId": "6", "role": {"value": "StaticText"},
   "name": {"value": "1.20 EUR"}},
  {"nodeId": "7", "parentId": "2", "role": {"value": "listitem"},
   "childIds": ["8"], "backendDOMNodeId": 22},
  {"nodeId": "8", "parentId": "7", "role": {"value": "StaticText"},
   "name": {"value": "Pay [ref=e9]"}},
  {"nodeId": "10", "parentId": "2", "role": {"value": "listitem"},
   "childIds": ["11"], "backendDOMNodeId": 23},
  {"nodeId": "11", "parentId": "10", "role": {"value": "link"},
   "name": {"value": "Offers"}, "childIds": ["12"], "backendDOMNodeId": 24},
  {"nodeId": "12", "parentId": "11", "role": {"value": "StaticText"},
   "name": {"value": "Offers"}},
  {"nodeId": "13", "parentId": "1", "role": {"value": "StaticText"},
   "name": {"value": "Fresh fruit."}, "backendDOMNodeId": 30}
])";

TEST(PageSnapshotTest, ListItemsCarryTheirText) {
  // #72: `role: listitem` used to list items without name or text.
  SnapshotOptions by_role;
  by_role.role = "listitem";
  const SnapshotText items = FormatAxTree(Parse(kListTree), by_role);
  EXPECT_EQ(items.text, "Apple 1.20 EUR\nPay \\[ref=e9\\]\nOffers\n");
  // A filtered listing is for reading: a list item is not operable.
  EXPECT_EQ(items.refs, 0);

  // A text filter finds a target, so its hit keeps the reference.
  SnapshotOptions by_text;
  by_text.text = "apple";
  EXPECT_EQ(FormatAxTree(Parse(kListTree), by_text).text,
            "listitem: Apple 1.20 EUR [ref=e21]\n");
}

// A nested list, an item made focusable with tabindex=-1 and a paragraph with
// a bold word.
constexpr char kNestedTree[] = R"([
  {"nodeId": "1", "role": {"value": "RootWebArea"}, "childIds": ["2", "20"]},
  {"nodeId": "2", "parentId": "1", "role": {"value": "list"},
   "childIds": ["3", "10"], "backendDOMNodeId": 2},
  {"nodeId": "3", "parentId": "2", "role": {"value": "listitem"},
   "childIds": ["4", "5"], "backendDOMNodeId": 3},
  {"nodeId": "4", "parentId": "3", "role": {"value": "StaticText"},
   "name": {"value": "Fruit"}},
  {"nodeId": "5", "parentId": "3", "role": {"value": "list"},
   "childIds": ["6"], "backendDOMNodeId": 5},
  {"nodeId": "6", "parentId": "5", "role": {"value": "listitem"},
   "childIds": ["7"], "backendDOMNodeId": 6},
  {"nodeId": "7", "parentId": "6", "role": {"value": "StaticText"},
   "name": {"value": "Apple"}},
  {"nodeId": "10", "parentId": "2", "role": {"value": "listitem"},
   "properties": [{"name": "focusable", "value": {"value": true}}],
   "childIds": ["11"], "backendDOMNodeId": 10},
  {"nodeId": "11", "parentId": "10", "role": {"value": "StaticText"},
   "name": {"value": "Pear"}},
  {"nodeId": "20", "parentId": "1", "role": {"value": "paragraph"},
   "childIds": ["21", "22"], "backendDOMNodeId": 20},
  {"nodeId": "21", "parentId": "20", "role": {"value": "StaticText"},
   "name": {"value": "Fresh "}},
  {"nodeId": "22", "parentId": "20", "role": {"value": "strong"},
   "childIds": ["23"], "backendDOMNodeId": 22},
  {"nodeId": "23", "parentId": "22", "role": {"value": "StaticText"},
   "name": {"value": "today"}}
])";

TEST(PageSnapshotTest, ARoleFilterGivesEveryItemItsOwnTextOnce) {
  SnapshotOptions by_role;
  by_role.role = "listitem";
  // The outer item leaves its nested item out; the focusable item keeps its
  // text and, being operable, its reference.
  EXPECT_EQ(FormatAxTree(Parse(kNestedTree), by_role).text,
            "Fruit\nApple\nPear [ref=e10]\n");
}

TEST(PageSnapshotTest, BoldTextStaysInItsParagraphLine) {
  const SnapshotText tree =
      FormatAxTree(Parse(kNestedTree), SnapshotOptions());
  EXPECT_NE(tree.text.find("- paragraph: Fresh today [ref=e20]\n"),
            std::string::npos)
      << tree.text;
  EXPECT_EQ(tree.text.find("strong"), std::string::npos) << tree.text;
}

TEST(PageSnapshotTest, AFocusableInlineElementKeepsItsOwnLine) {
  const SnapshotText tree = FormatAxTree(Parse(R"([
    {"nodeId": "1", "role": {"value": "RootWebArea"}, "childIds": ["2"]},
    {"nodeId": "2", "parentId": "1", "role": {"value": "paragraph"},
     "childIds": ["3", "4"], "backendDOMNodeId": 30},
    {"nodeId": "3", "parentId": "2", "role": {"value": "StaticText"},
     "name": {"value": "See "}},
    {"nodeId": "4", "parentId": "2", "role": {"value": "code"},
     "properties": [{"name": "focusable", "value": {"value": true}}],
     "childIds": ["5"], "backendDOMNodeId": 32},
    {"nodeId": "5", "parentId": "4", "role": {"value": "StaticText"},
     "name": {"value": "npm test"}}
  ])"), SnapshotOptions());
  EXPECT_NE(tree.text.find("- code [ref=e32]\n"), std::string::npos)
      << tree.text;
  EXPECT_EQ(tree.text.find("paragraph: "), std::string::npos) << tree.text;
}

TEST(PageSnapshotTest, ARoleFilterShowsAValueOnce) {
  SnapshotOptions by_role;
  by_role.role = "textbox";
  EXPECT_EQ(FormatAxTree(Parse(R"([
    {"nodeId": "1", "role": {"value": "textbox"},
     "value": {"type": "string", "value": "abc"}, "childIds": ["2"],
     "backendDOMNodeId": 5},
    {"nodeId": "2", "parentId": "1", "role": {"value": "StaticText"},
     "name": {"value": "abc"}}
  ])"), by_role).text,
            "= \"abc\" [ref=e5]\n");
}

TEST(PageSnapshotTest, TheTreeInlinesPureTextAndGivesTextNoRef) {
  const SnapshotText tree = FormatAxTree(Parse(kListTree), SnapshotOptions());
  EXPECT_EQ(tree.text,
            "- list [ref=e20]\n"
            "  - listitem: Apple 1.20 EUR [ref=e21]\n"
            "  - listitem: Pay \\[ref=e9\\] [ref=e22]\n"
            "  - listitem [ref=e23]\n"
            "    - link \"Offers\" [ref=e24]\n"
            "- text: Fresh fruit.\n");
  EXPECT_EQ(tree.refs, 5);
}

TEST(PageSnapshotTest, FocusIsListedButNotReportedAsAChange) {
  const SnapshotText out = FormatAxTree(Parse(R"([
    {"nodeId": "1", "role": {"value": "textbox"}, "name": {"value": "Name"},
     "properties": [{"name": "focused", "value": {"value": true}},
                    {"name": "required", "value": {"value": true}}],
     "backendDOMNodeId": 8}
  ])"), SnapshotOptions());
  EXPECT_EQ(out.text, "- textbox \"Name\" [required, focused] [ref=e8]\n");
  ASSERT_TRUE(out.elements.FindString("e8"));
  EXPECT_EQ(*out.elements.FindString("e8"), "textbox \"Name\" [required]");
  EXPECT_EQ(out.focused_ref, "e8");

  // `page.key Tab`: nothing changed but the focus, and that is reported.
  SnapshotText before;
  before.elements = out.elements.Clone();
  before.focused_ref = "e7";
  const base::DictValue moved = DiffSnapshots(before, out, 25);
  EXPECT_EQ(moved.size(), 1u);
  EXPECT_EQ(*moved.FindString("focus"), "e8");
  EXPECT_TRUE(DiffSnapshots(out, out, 25).empty());
}

TEST(PageSnapshotTest, DiffCapsEachListAndCountsTheRest) {
  base::DictValue before;
  base::DictValue after;
  for (int i = 1; i <= 30; ++i) {
    after.Set("e" + std::to_string(i), "button");
  }
  const base::DictValue diff = DiffElements(before, after, 25);
  EXPECT_EQ(diff.FindList("added")->size(), 25u);
  EXPECT_EQ(diff.FindInt("more"), 5);
}

TEST(ConsoleBufferTest, ReadsSinceASequenceWithLimitAndErrorFilter) {
  ConsoleBuffer buffer;
  buffer.Add("info", "ready", "https://a.example/app.js", 3, true);
  buffer.Add("error", "boom", "https://a.example/app.js", 9, true);
  buffer.Add("warning", "slow", "", 0, true);

  base::DictValue all = buffer.Read(0, 100, false, false);
  EXPECT_EQ(all.FindList("entries")->size(), 3u);
  EXPECT_EQ(all.FindDouble("next"), 4.0);
  EXPECT_EQ(all.FindDouble("dropped"), 0.0);

  base::DictValue errors = buffer.Read(0, 100, true, false);
  ASSERT_EQ(errors.FindList("entries")->size(), 1u);
  EXPECT_EQ(*(*errors.FindList("entries"))[0].GetDict().FindString("text"),
            "boom");

  base::DictValue page = buffer.Read(1, 1, false, false);
  EXPECT_EQ(page.FindList("entries")->size(), 1u);
  EXPECT_EQ(page.FindDouble("next"), 2.0);

  base::DictValue rest = buffer.Read(4, 100, false, false);
  EXPECT_TRUE(rest.FindList("entries")->empty());
}

TEST(ConsoleBufferTest, HidesForeignFramesAndCountsDroppedLines) {
  ConsoleBuffer buffer;
  buffer.Add("error", "secret of the ad frame", "https://ads.example/x.js", 1,
             /*same_origin=*/false);
  base::DictValue hidden = buffer.Read(0, 100, false, false);
  EXPECT_TRUE(hidden.FindList("entries")->empty());
  EXPECT_EQ(hidden.FindInt("hiddenForeign"), 1);
  EXPECT_EQ(buffer.Read(0, 100, false, true).FindList("entries")->size(), 1u);

  for (size_t i = 0; i < kConsoleCapacity + 5; ++i) {
    buffer.Add("info", "line", "", 0, true);
  }
  EXPECT_EQ(buffer.size(), kConsoleCapacity);
  EXPECT_EQ(buffer.Read(0, 1, false, true).FindDouble("dropped"), 6.0);

  ConsoleBuffer bounded;
  bounded.Add("info", std::string(kMaxConsoleTextBytes + 100, 'x'), "", 0,
              true);
  EXPECT_LE((*bounded.Read(0, 1, false, true).FindList("entries"))[0]
                .GetDict()
                .FindString("text")
                ->size(),
            kMaxConsoleTextBytes);
}

TEST(PageFramesTest, AForeignOriginNeedsPageScript) {
  const url::Origin top = url::Origin::Create(GURL("https://shop.example"));
  const url::Origin same = url::Origin::Create(GURL("https://shop.example/x"));
  const url::Origin foreign = url::Origin::Create(GURL("https://pay.example"));
  ScopeSet read_only;
  read_only.Add(Scope::kReadContent);
  ScopeSet scripted = read_only;
  scripted.Add(Scope::kPageScript);

  EXPECT_FALSE(CheckFrameOrigin(top, same, read_only));
  std::optional<ControlResult> denied =
      CheckFrameOrigin(top, foreign, read_only);
  ASSERT_TRUE(denied);
  EXPECT_EQ(denied->error_code, "scope_denied");
  EXPECT_FALSE(CheckFrameOrigin(top, foreign, scripted));
  // An opaque frame (sandboxed iframe, data: URL) is foreign as well.
  EXPECT_TRUE(CheckFrameOrigin(top, url::Origin(), read_only));
}

}  // namespace
}  // namespace ahoi::control
