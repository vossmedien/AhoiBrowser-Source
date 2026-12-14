// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DECORATIONS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DECORATIONS_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "ui/views/view_observer.h"

namespace views {
class BubbleDialogDelegate;
class View;
}  // namespace views

namespace ahoi {

// The command bar footer (design 8 November 2026): a hairline, then the
// plain-text hints "↑ ↓ Auswählen  ↵ Öffnen  ⇥ Website-Suche  esc Schließen"
// in 12 pt secondary text. The keys repeat what the list already announces,
// so the row is hidden from accessibility.
std::unique_ptr<views::View> CreateCommandBarKeyHints();

// The command bar and its preview card draw their own soft shadow
// (BubbleBorder, panel elevation, no stroke) instead of the window server's.
// On macOS the window server outlines every shadowed borderless window with
// a dark one-pixel rim, which read as a black frame around the bar; with
// DIALOG_SHADOW (== NO_SHADOW on Mac) the bubble asked for exactly that
// shadow. Corners stay `corner_radius`; `shadow_elevation` is the Material
// elevation of the soft shadow.
void ConfigureCommandBarBubble(views::BubbleDialogDelegate& delegate,
                               int corner_radius,
                               int shadow_elevation);

// A group header above the web group ("WEB ... Vorschläge von Google") or the
// local results ("TABS · LESEZEICHEN · VERLAUF"): small capitals on the left,
// an optional quiet `detail` on the right, `top_inset` above. Hidden from
// accessibility.
std::unique_ptr<views::View> CreateCommandBarGroupHeader(std::u16string title,
                                                         std::u16string detail,
                                                         int top_inset);

// Draws the spec focus ring (2 pt accent, 2 pt gap) around `shell` only
// while `field`, a descendant of `shell`, holds focus that arrived by
// keyboard traversal. The pointer or programmatic focus the command bar
// opens with draws no ring, so the search field has no permanent outline.
class CommandBarInputFocusRing final : public views::ViewObserver {
 public:
  CommandBarInputFocusRing(views::View* shell, views::View* field);
  CommandBarInputFocusRing(const CommandBarInputFocusRing&) = delete;
  CommandBarInputFocusRing& operator=(const CommandBarInputFocusRing&) =
      delete;
  ~CommandBarInputFocusRing() override;

  // Whether the ring is currently shown.
  bool IsShowingForTesting() const;

  // views::ViewObserver:
  void OnViewFocused(views::View* observed_view) override;
  void OnViewBlurred(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

 private:
  void Refresh();

  raw_ptr<views::View> shell_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DECORATIONS_H_
