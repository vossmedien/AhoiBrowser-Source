// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_download_ring.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "cc/paint/paint_flags.h"
#include "components/download/content/public/all_download_item_notifier.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

constexpr float kDiameter = 26;
constexpr float kStroke = 2;
constexpr float kUnknownArc = 0.25f;
// Received bytes for one turn while the size is unknown.
constexpr int64_t kBytesPerTurn = 8 * 1024 * 1024;
constexpr double kPulseGrowth = 3;

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

class DownloadRingView final
    : public views::View,
      public views::AnimationDelegateViews,
      public download::AllDownloadItemNotifier::Observer {
  METADATA_HEADER(DownloadRingView, views::View)

 public:
  DownloadRingView(views::Button* button, content::DownloadManager* manager)
      : views::AnimationDelegateViews(this),
        button_(button),
        name_(button->GetViewAccessibility().GetCachedName()),
        pulse_(motion::kEmphasized,
               gfx::LinearAnimation::kDefaultFrameRate,
               this) {
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsIgnored(true);
    notifier_ =
        std::make_unique<download::AllDownloadItemNotifier>(manager, this);
    Refresh();
  }
  DownloadRingView(const DownloadRingView&) = delete;
  DownloadRingView& operator=(const DownloadRingView&) = delete;
  ~DownloadRingView() override = default;

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    if (state_.count == 0 && !pulse_.is_animating()) {
      return;
    }
    const SkColor accent = GetColorProvider()->GetColor(visual_style::kAccent);
    gfx::RectF circle(GetLocalBounds());
    circle.ClampToCenteredSize(
        gfx::SizeF(kDiameter - kStroke, kDiameter - kStroke));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(kStroke);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    if (state_.count == 0) {
      const double progress = motion::SpringValue(pulse_.GetCurrentValue());
      circle.Outset(static_cast<float>(kPulseGrowth * progress));
      flags.setColor(SkColorSetA(
          accent, static_cast<U8CPU>(255 * (1 - std::min(1.0, progress)))));
      canvas->DrawCircle(circle.CenterPoint(), circle.width() / 2, flags);
      return;
    }
    flags.setColor(SkColorSetA(accent, 0x33));
    canvas->DrawCircle(circle.CenterPoint(), circle.width() / 2, flags);
    flags.setColor(accent);
    const float start = -90 + (state_.fraction ? 0 : 360 * state_.turn);
    const float sweep =
        360 * (state_.fraction ? *state_.fraction : kUnknownArc);
    SkPathBuilder arc;
    arc.addArc(gfx::RectFToSkRect(circle), start, std::max(sweep, 1.f));
    canvas->DrawPath(arc.detach(), flags);
  }

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override {
    SchedulePaint();
  }
  void AnimationEnded(const gfx::Animation* animation) override {
    SchedulePaint();
  }

  // download::AllDownloadItemNotifier::Observer:
  void OnManagerInitialized(content::DownloadManager* manager) override {
    Refresh();
  }
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    Refresh();
  }
  void OnDownloadUpdated(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    completed_ |= item->GetState() == download::DownloadItem::COMPLETE;
    Refresh();
    completed_ = false;
  }
  void OnDownloadRemoved(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    Refresh();
  }

 private:
  void Refresh() {
    std::vector<DownloadProgress> running;
    // A manager that is ready calls back while the notifier is constructed.
    if (content::DownloadManager* const manager =
            notifier_ ? notifier_->GetManager() : nullptr) {
      content::DownloadManager::DownloadVector items;
      manager->GetAllDownloads(&items);
      for (download::DownloadItem* item : items) {
        if (item->GetState() == download::DownloadItem::IN_PROGRESS &&
            !item->IsTransient()) {
          running.push_back({.received = item->GetReceivedBytes(),
                             .total = item->GetTotalBytes()});
        }
      }
    }
    const DownloadRingState next = DownloadRingStateFor(running);
    if (next == state_) {
      return;
    }
    const bool finished = state_.count > 0 && next.count == 0 && completed_;
    state_ = next;
    if (finished && !gfx::Animation::PrefersReducedMotion()) {
      pulse_.Start();
    } else {
      pulse_.Stop();
    }
    std::u16string name = name_;
    if (state_.count > 0) {
      name = base::StrCat(
          {name_, u" · ",
           state_.fraction
               ? base::StrCat({base::NumberToString16(static_cast<int>(
                                   std::floor(*state_.fraction * 100))),
                               Text(u" %", u"%")})
               : Text(u"läuft", u"running")});
    }
    button_->GetViewAccessibility().SetName(name);
    button_->SetTooltipText(name);
    SchedulePaint();
  }

  const raw_ptr<views::Button> button_;
  const std::u16string name_;
  DownloadRingState state_;
  bool completed_ = false;
  gfx::LinearAnimation pulse_;
  std::unique_ptr<download::AllDownloadItemNotifier> notifier_;
};

BEGIN_METADATA(DownloadRingView)
END_METADATA

}  // namespace

DownloadRingState DownloadRingStateFor(
    base::span<const DownloadProgress> running) {
  DownloadRingState state{.count = static_cast<int>(running.size())};
  double received = 0;
  double total = 0;
  bool known = !running.empty();
  for (const DownloadProgress& download : running) {
    known &= download.total > 0;
    received += std::max<int64_t>(0, download.received);
    total += std::max(download.total, download.received);
  }
  if (known) {
    // Whole percent: a repaint for every received block would be wasted.
    state.fraction = std::floor(received / total * 100) / 100;
  } else if (state.count > 0) {
    const double turns = received / kBytesPerTurn;
    state.turn = std::floor((turns - std::floor(turns)) * 100) / 100;
  }
  return state;
}

void AddDownloadRing(views::Button* button, content::DownloadManager* manager) {
  button->AddChildView(std::make_unique<DownloadRingView>(button, manager));
}

}  // namespace ahoi::sidebar
