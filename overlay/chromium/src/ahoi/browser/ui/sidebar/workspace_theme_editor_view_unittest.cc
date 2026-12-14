// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/workspace_theme_editor_view.h"

#include <memory>
#include <optional>
#include <vector>

#include "ahoi/browser/themes/space_theme.h"
#include "ahoi/browser/ui/visual_style.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/slider.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_base.h"

namespace ahoi::sidebar {
namespace {

constexpr SkColor kCoral = SkColorSetRGB(0xE8, 0x73, 0x5A);
constexpr SkColor kViolet = SkColorSetRGB(0x7A, 0x6A, 0xE6);

// Palette order: "no colour", then red, orange, yellow, green, blue, violet.
constexpr size_t kNoColour = 0;
constexpr size_t kBlue = 5;

void Press(views::Button* button) {
  ASSERT_TRUE(button);
  views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
}

class WorkspaceThemeEditorViewTest : public views::ViewsTestBase {};

TEST_F(WorkspaceThemeEditorViewTest, ShowsTheStoredSlotsAndAddsAGradient) {
  WorkspaceThemeEditorView editor(std::nullopt, kCoral);
  EXPECT_TRUE(editor.slot_button_for_testing(0)->GetVisible());
  EXPECT_FALSE(editor.slot_button_for_testing(1)->GetVisible());
  EXPECT_TRUE(editor.add_button_for_testing()->GetVisible());
  // One colour carries no grain.
  EXPECT_FALSE(editor.grain_slider_for_testing()->GetEnabled());

  Press(editor.add_button_for_testing());
  EXPECT_TRUE(editor.slot_button_for_testing(1)->GetVisible());
  EXPECT_EQ(1u, editor.draft().active_slot());
  EXPECT_TRUE(editor.grain_slider_for_testing()->GetEnabled());

  // The palette edits the active slot; colour 1 stays the accent.
  Press(editor.palette_button_for_testing(kBlue));
  const std::optional<themes::SpaceTheme> theme = editor.draft().ToTheme();
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ((std::vector<SkColor>{kCoral, visual_style::kUserAccentBlue}),
            theme->stops);
  EXPECT_EQ(static_cast<uint32_t>(kCoral), editor.draft().AccentArgb());

  Press(editor.add_button_for_testing());
  EXPECT_EQ(3u, editor.draft().colors().size());
  EXPECT_FALSE(editor.add_button_for_testing()->GetVisible());
}

TEST_F(WorkspaceThemeEditorViewTest, NoColourRemovesTheActiveSlot) {
  WorkspaceThemeEditorView editor(themes::SpaceTheme({kCoral, kViolet}, 0),
                                  kCoral);
  ASSERT_TRUE(editor.slot_button_for_testing(1)->GetVisible());

  Press(editor.slot_button_for_testing(1));
  Press(editor.palette_button_for_testing(kNoColour));
  EXPECT_EQ(std::vector<SkColor>{kCoral}, editor.draft().colors());
  EXPECT_FALSE(editor.slot_button_for_testing(1)->GetVisible());

  // On colour 1 it clears the Space's colour altogether.
  Press(editor.palette_button_for_testing(kNoColour));
  EXPECT_TRUE(editor.draft().colors().empty());
  EXPECT_FALSE(editor.draft().AccentArgb().has_value());
  EXPECT_FALSE(editor.slot_button_for_testing(0)->GetVisible());
  EXPECT_FALSE(editor.add_button_for_testing()->GetVisible());
}

TEST_F(WorkspaceThemeEditorViewTest, SliderSetsTheGrainOfAGradient) {
  WorkspaceThemeEditorView editor(themes::SpaceTheme({kCoral, kViolet}, 0),
                                  kCoral);
  views::View* const slider = editor.grain_slider_for_testing();
  ASSERT_TRUE(slider->GetEnabled());

  slider->OnKeyPressed(ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_UP,
                                    ui::EF_NONE));
  EXPECT_EQ(10, editor.draft().grain_percent());
  ASSERT_TRUE(editor.draft().ToTheme().has_value());
  EXPECT_EQ(10, editor.draft().ToTheme()->grain_percent);

  // A stored grain shows on the slider when the dialog opens.
  WorkspaceThemeEditorView reopened(editor.draft().ToTheme(), kCoral);
  EXPECT_FLOAT_EQ(0.1f, reopened.grain_slider_for_testing()->GetValue());
}

}  // namespace
}  // namespace ahoi::sidebar
