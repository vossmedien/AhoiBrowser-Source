// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/strings/string_number_conversions.h"
#include "cc/paint/paint_flags.h"
#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkPaint.h"
#include "third_party/skia/include/core/SkRect.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/canvas_painter.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/drag_utils.h"
#include "ui/views/paint_info.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

constexpr int kVisiblePreviewWidth = 224;
constexpr int kCursorCardGap = 12;
// All desktop drag clients honor OSExchangeData's cursor offset. Keep the
// image itself compact; transparent padding makes the native drag preview
// appear attached to the pointer and substantially enlarges its hit geometry.
constexpr int kNativeDragCanvasWidth = kVisiblePreviewWidth;
constexpr int kNativeDragVisiblePreviewX = 0;
constexpr int kFallbackHeight = 54;
constexpr int kThumbnailHeight = 168;
constexpr int kCardInset = 6;
constexpr int kHeaderHeight = 38;
constexpr int kFaviconSize = 16;
constexpr int kThumbnailGap = 3;

gfx::ImageSkia CreateNonEmptyFallbackPreviewImage(bool pad_for_native_drag) {
  const int canvas_width =
      pad_for_native_drag ? kNativeDragCanvasWidth : kVisiblePreviewWidth;
  const int preview_x = pad_for_native_drag ? kNativeDragVisiblePreviewX : 0;
  SkBitmap bitmap;
  bitmap.allocN32Pixels(canvas_width, kFallbackHeight);
  bitmap.eraseColor(SK_ColorTRANSPARENT);
  SkCanvas canvas(bitmap);
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(SkColorSetARGB(245, 248, 249, 250));
  canvas.drawRoundRect(SkRect::MakeXYWH(preview_x + kCardInset, kCardInset,
                                        kVisiblePreviewWidth - 2 * kCardInset,
                                        kFallbackHeight - 2 * kCardInset),
                       9.0f, 9.0f, paint);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(1.0f);
  paint.setColor(SkColorSetARGB(56, 60, 64, 67));
  canvas.drawRoundRect(
      SkRect::MakeXYWH(preview_x + kCardInset + 0.5f, kCardInset + 0.5f,
                       kVisiblePreviewWidth - 2 * kCardInset - 1.0f,
                       kFallbackHeight - 2 * kCardInset - 1.0f),
      8.5f, 8.5f, paint);
  return gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
}

gfx::ImageSkia PrepareThumbnail(const gfx::ImageSkia& source,
                                const gfx::Size& target_size,
                                float raster_scale,
                                bool fit) {
  if (source.isNull() || source.size().IsEmpty() || target_size.IsEmpty()) {
    return gfx::ImageSkia();
  }
  gfx::Rect crop(source.size());
  if (!fit && source.width() >= 224 && source.height() >= 126) {
    // Preserve ThumbnailImage's former 224x126 subscription crop for normal
    // hover and all drag cards. That private Chromium helper centers wide
    // captures and keeps the top of tall captures; split hover alone skips it.
    const float desired_aspect = 224.0f / 126.0f;
    const float source_aspect =
        static_cast<float>(source.width()) / source.height();
    if (source_aspect > desired_aspect) {
      const int width = source.height() * desired_aspect;
      crop.set_x((source.width() - width) / 2);
      crop.set_width(width);
    } else if (source_aspect < desired_aspect) {
      crop.set_height(source.width() / desired_aspect);
    }
  }
  const double source_ratio =
      static_cast<double>(crop.width()) / crop.height();
  const double target_ratio =
      static_cast<double>(target_size.width()) / target_size.height();
  gfx::Size resized_size = target_size;
  if (fit) {
    // Split hover tiles are narrow; cropping them to fill discards most of a
    // landscape page. Keep the complete capture and center it in the tile.
    const double scale = std::min(
        static_cast<double>(target_size.width()) / source.width(),
        static_cast<double>(target_size.height()) / source.height());
    // Round rather than truncate so a tile sized to the capture's aspect ratio
    // is filled exactly instead of losing an edge pixel.
    resized_size = gfx::Size(
        std::clamp(static_cast<int>(std::lround(source.width() * scale)), 1,
                   target_size.width()),
        std::clamp(static_cast<int>(std::lround(source.height() * scale)), 1,
                   target_size.height()));
  } else if (source_ratio > target_ratio) {
    const int width =
        std::max(1, static_cast<int>(crop.height() * target_ratio));
    crop.set_x(crop.x() + (crop.width() - width) / 2);
    crop.set_width(width);
  } else {
    const int height =
        std::max(1, static_cast<int>(crop.width() / target_ratio));
    crop.set_y(crop.y() + (crop.height() - height) / 2);
    crop.set_height(height);
  }
  gfx::ImageSkia cropped =
      gfx::ImageSkiaOperations::ExtractSubset(source, crop);
  gfx::ImageSkia resized = gfx::ImageSkiaOperations::CreateResizedImage(
      cropped, skia::ImageOperations::ResizeMethod::RESIZE_GOOD, resized_size);
  // A round-rect paint record can hide a failed lazy resize behind a valid
  // but blank representation. Resolve the pixels before creating that record.
  if (resized.GetRepresentation(raster_scale).is_null()) {
    return gfx::ImageSkia();
  }
  return gfx::ImageSkiaOperations::CreateImageWithRoundRectClip(5, resized);
}

// Two split panes share one row height, so each tile's width follows its own
// capture's aspect ratio. Fitting each capture into an equal half instead
// letterboxed it and doubled the centre gap against the outer margins.
std::pair<gfx::Rect, gfx::Rect> GetSplitHoverRowTiles(const gfx::Rect& row,
                                                      const gfx::Size& first,
                                                      const gfx::Size& second,
                                                      int min_spacing) {
  // Hover rejects empty captures before painting.
  DCHECK(!first.IsEmpty() && !second.IsEmpty());
  const double first_aspect = static_cast<double>(first.width()) /
                              first.height();
  const double second_aspect = static_cast<double>(second.width()) /
                               second.height();
  const int tiles_width = std::max(2, row.width() - 3 * min_spacing);
  const double height = std::min<double>(
      row.height(), tiles_width / (first_aspect + second_aspect));
  const int tile_height = std::max(1, static_cast<int>(std::lround(height)));
  int first_width =
      std::max(1, static_cast<int>(std::lround(height * first_aspect)));
  int second_width =
      std::max(1, static_cast<int>(std::lround(height * second_aspect)));
  // Rounding both widths up must not eat into the minimum spacing.
  if (first_width + second_width > tiles_width) {
    (first_width >= second_width ? first_width : second_width) -=
        first_width + second_width - tiles_width;
  }
  const int spacing = row.width() - first_width - second_width;
  const int left = spacing / 3;
  const int gap = (spacing - left) / 2;
  const int y = row.y() + (row.height() - tile_height) / 2;
  const gfx::Rect first_tile(row.x() + left, y, first_width, tile_height);
  return {first_tile, gfx::Rect(first_tile.right() + gap, y, second_width,
                                tile_height)};
}

class SidebarDragPreviewView final : public views::View {
 public:
  SidebarDragPreviewView(const ui::ColorProvider* colors,
                         gfx::ImageSkia favicon,
                         std::u16string title,
                         std::vector<gfx::ImageSkia> thumbnails,
                         bool pad_for_native_drag,
                         bool force_thumbnail_area,
                         bool split_hover)
      : card_color_(colors ? colors->GetColor(visual_style::kRaisedSurface)
                           : SkColorSetRGB(248, 248, 248)),
        text_color_(colors ? colors->GetColor(visual_style::kText)
                           : SkColorSetRGB(32, 33, 36)),
        muted_color_(colors ? colors->GetColor(visual_style::kMutedText)
                            : SkColorSetRGB(95, 99, 104)),
        divider_color_(colors ? colors->GetColor(visual_style::kDivider)
                              : SkColorSetARGB(48, 60, 64, 67)),
        favicon_(std::move(favicon)),
        title_(std::move(title)),
        thumbnails_(std::move(thumbnails)),
        represented_tab_count_(std::max<size_t>(1u, thumbnails_.size())),
        split_hover_(split_hover),
        show_thumbnail_area_(
            force_thumbnail_area || thumbnails_.size() > 1u ||
            std::ranges::any_of(thumbnails_,
                                [](const gfx::ImageSkia& image) {
                                  return !image.isNull() &&
                                         !image.size().IsEmpty();
                                })),
        canvas_width_(pad_for_native_drag ? kNativeDragCanvasWidth
                                          : kVisiblePreviewWidth),
        visible_preview_x_(pad_for_native_drag ? kNativeDragVisiblePreviewX
                                               : 0) {
    SetBounds(0, 0, canvas_width_,
              show_thumbnail_area_ ? kThumbnailHeight : kFallbackHeight);
  }

  bool thumbnails_painted() const { return thumbnails_painted_; }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    gfx::RectF card(visible_preview_x_, 0, kVisiblePreviewWidth, height());
    if (split_hover_) {
      // The native hover bubble already owns the surface, border and shadow.
      // Drag cards still need their own chrome; ordinary previews stay intact.
      PaintHeader(canvas, card);
      PaintThumbnails(canvas, card);
      return;
    }
    card.Inset(gfx::InsetsF(kCardInset));

    // A small layered shadow remains visible in the bitmap itself. Native drag
    // windows do not include View layers when snapshotting their contents.
    cc::PaintFlags shadow;
    shadow.setAntiAlias(true);
    shadow.setStyle(cc::PaintFlags::kFill_Style);
    shadow.setColor(SkColorSetARGB(30, 0, 0, 0));
    gfx::RectF shadow_bounds = card;
    shadow_bounds.Offset(0.0f, 2.0f);
    shadow_bounds.Inset(-2.0f);
    canvas->DrawRoundRect(shadow_bounds, 11.0f, shadow);

    cc::PaintFlags fill = shadow;
    fill.setColor(card_color_);
    canvas->DrawRoundRect(card, 9.0f, fill);
    cc::PaintFlags border;
    border.setAntiAlias(true);
    border.setStyle(cc::PaintFlags::kStroke_Style);
    border.setStrokeWidth(1.0f);
    border.setColor(divider_color_);
    gfx::RectF border_bounds = card;
    border_bounds.Inset(0.5f);
    canvas->DrawRoundRect(border_bounds, 8.5f, border);

    PaintHeader(canvas, card);
    if (show_thumbnail_area_) {
      PaintThumbnails(canvas, card);
    }
  }

 private:
  void PaintHeader(gfx::Canvas* canvas, const gfx::RectF& card) {
    const gfx::Rect icon_bounds(static_cast<int>(card.x()) + 10,
                                static_cast<int>(card.y()) + 11, kFaviconSize,
                                kFaviconSize);
    if (!favicon_.isNull()) {
      canvas->DrawImageInt(favicon_, 0, 0, favicon_.width(), favicon_.height(),
                           icon_bounds.x(), icon_bounds.y(),
                           icon_bounds.width(), icon_bounds.height(), true);
    } else {
      cc::PaintFlags fallback;
      fallback.setAntiAlias(true);
      fallback.setStyle(cc::PaintFlags::kStroke_Style);
      fallback.setStrokeWidth(1.25f);
      fallback.setColor(muted_color_);
      gfx::RectF page(icon_bounds);
      page.Inset(gfx::InsetsF(1.5f));
      canvas->DrawRoundRect(page, 2.0f, fallback);
    }

    std::u16string display_title = title_;
    if (represented_tab_count_ > 1u && !split_hover_) {
      display_title.append(u"  +");
      display_title.append(base::NumberToString16(represented_tab_count_ - 1u));
    }
    const gfx::FontList font;
    gfx::Rect title_bounds(
        icon_bounds.right() + 8, static_cast<int>(card.y()),
        static_cast<int>(card.width()) - 10 - kFaviconSize - 8 - 10,
        kHeaderHeight);
    // Keep a physical pixel of clearance from the drag card's trailing edge.
    // The preview can float directly above a split divider and text glyphs may
    // otherwise anti-alias outside their nominal advance width.
    title_bounds.Inset(gfx::Insets::TLBR(0, 0, 0, 1));
    const int available_width = std::max(0, title_bounds.width());
    display_title =
        gfx::ElideText(display_title, font, available_width, gfx::ELIDE_TAIL);
    gfx::ScopedCanvas scoped_canvas(canvas);
    canvas->ClipRect(title_bounds);
    canvas->DrawStringRectWithFlags(
        display_title, font, text_color_, title_bounds,
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_ELLIPSIS);
  }

  void PaintThumbnails(gfx::Canvas* canvas, const gfx::RectF& card) {
    const int gap = split_hover_ ? 7 : kThumbnailGap;
    const gfx::Rect content(
        static_cast<int>(card.x()) + 7,
        static_cast<int>(card.y()) + kHeaderHeight,
        static_cast<int>(card.width()) - 14,
        static_cast<int>(card.height()) - kHeaderHeight - 7);
    if (thumbnails_.size() == 1u) {
      const gfx::ImageSkia thumbnail =
          PrepareThumbnail(thumbnails_.front(), content.size(),
                            canvas->image_scale(), split_hover_);
      PaintThumbnailTile(canvas, thumbnail, content);
      return;
    }

    if (split_hover_ && thumbnails_.size() == 2u) {
      // The row spans the full bubble width: left margin, gap and right margin
      // share the leftover width evenly.
      const gfx::Rect row(static_cast<int>(card.x()), content.y(),
                          static_cast<int>(card.width()), content.height());
      const auto [first, second] = GetSplitHoverRowTiles(
          row, thumbnails_[0].size(), thumbnails_[1].size(), gap);
      PaintThumbnailTile(canvas,
                         PrepareThumbnail(thumbnails_[0], first.size(),
                                          canvas->image_scale(), true),
                         first);
      PaintThumbnailTile(canvas,
                         PrepareThumbnail(thumbnails_[1], second.size(),
                                          canvas->image_scale(), true),
                         second);
      return;
    }

    if (thumbnails_.size() > 3u) {
      const size_t columns = 2;
      const size_t rows = (thumbnails_.size() + columns - 1) / columns;
      const int content_height = std::max(
          0, content.height() - static_cast<int>(rows - 1) * gap);
      for (size_t index = 0; index < thumbnails_.size(); ++index) {
        const size_t row = index / columns;
        const size_t column = index % columns;
        const int x = content.x() + static_cast<int>(column) *
                                        ((content.width() - gap) / 2 + gap);
        const int y =
            content.y() +
            static_cast<int>(row) *
                (content_height / static_cast<int>(rows) + gap);
        const int right = content.x() +
                          static_cast<int>(column + 1) *
                              (content.width() - gap) / 2 +
                          static_cast<int>(column) * gap;
        const int bottom = content.y() +
                           static_cast<int>(row + 1) * content_height /
                               static_cast<int>(rows) +
                           static_cast<int>(row) * gap;
        const gfx::Rect tile(x, y, std::max(0, right - x),
                             std::max(0, bottom - y));
        PaintThumbnailTile(
            canvas,
            PrepareThumbnail(thumbnails_[index], tile.size(),
                              canvas->image_scale(), split_hover_),
            tile);
      }
      return;
    }

    const int first_width = (content.width() - gap) / 2;
    const gfx::Rect first(content.x(), content.y(), first_width,
                          content.height());
    const gfx::ImageSkia first_image =
        PrepareThumbnail(thumbnails_[0], first.size(), canvas->image_scale(),
                         split_hover_);
    PaintThumbnailTile(canvas, first_image, first);

    const gfx::Rect remainder(first.right() + gap, content.y(),
                              content.right() - first.right() - gap,
                              content.height());
    if (thumbnails_.size() == 2u) {
      const gfx::ImageSkia second =
          PrepareThumbnail(thumbnails_[1], remainder.size(),
                            canvas->image_scale(), split_hover_);
      PaintThumbnailTile(canvas, second, remainder);
      return;
    }

    const int top_height = (remainder.height() - gap) / 2;
    const gfx::Rect top(remainder.x(), remainder.y(), remainder.width(),
                        top_height);
    const gfx::Rect bottom(remainder.x(), top.bottom() + gap,
                           remainder.width(),
                           remainder.bottom() - top.bottom() - gap);
    const gfx::ImageSkia second =
        PrepareThumbnail(thumbnails_[1], top.size(), canvas->image_scale(),
                         split_hover_);
    const gfx::ImageSkia third =
        PrepareThumbnail(thumbnails_[2], bottom.size(), canvas->image_scale(),
                         split_hover_);
    PaintThumbnailTile(canvas, second, top);
    PaintThumbnailTile(canvas, third, bottom);
  }

  void PaintThumbnailTile(gfx::Canvas* canvas,
                          const gfx::ImageSkia& image,
                          const gfx::Rect& bounds) {
    if (!image.isNull() && !image.size().IsEmpty() &&
        !image.GetRepresentation(canvas->image_scale()).is_null()) {
      canvas->DrawImageInt(image, bounds.x() + (bounds.width() - image.width()) / 2,
                          bounds.y() + (bounds.height() - image.height()) / 2);
      return;
    }
    thumbnails_painted_ = false;
    cc::PaintFlags placeholder;
    placeholder.setAntiAlias(true);
    placeholder.setStyle(cc::PaintFlags::kFill_Style);
    placeholder.setColor(SkColorSetA(muted_color_, 20));
    canvas->DrawRoundRect(gfx::RectF(bounds), 5.0f, placeholder);
    placeholder.setStyle(cc::PaintFlags::kStroke_Style);
    placeholder.setStrokeWidth(1.0f);
    placeholder.setColor(SkColorSetA(muted_color_, 72));
    gfx::RectF border(bounds);
    border.Inset(0.5f);
    canvas->DrawRoundRect(border, 4.5f, placeholder);
  }

  const SkColor card_color_;
  const SkColor text_color_;
  const SkColor muted_color_;
  const SkColor divider_color_;
  const gfx::ImageSkia favicon_;
  const std::u16string title_;
  std::vector<gfx::ImageSkia> thumbnails_;
  const size_t represented_tab_count_;
  const bool split_hover_;
  const bool show_thumbnail_area_;
  const int canvas_width_;
  const int visible_preview_x_;
  bool thumbnails_painted_ = true;
};

gfx::ImageSkia BuildSidebarPreviewImage(
    views::Widget* source_widget,
    const ui::ColorProvider* color_provider,
    const gfx::ImageSkia& favicon,
    const std::u16string& title,
    const std::vector<gfx::ImageSkia>& cached_thumbnails,
    bool pad_for_native_drag,
    bool force_thumbnail_area,
    bool allow_fallback) {
  float raster_scale =
      source_widget ? views::ScaleFactorForDragFromWidget(source_widget) : 1.0f;
  if (!std::isfinite(raster_scale) || raster_scale <= 0.0f) {
    raster_scale = 1.0f;
  }
  // ImageSkia can have a size even when its lazy source cannot supply pixels.
  // Hover requires every pane; native drag retains its placeholder contract.
  if (!allow_fallback &&
      (cached_thumbnails.empty() ||
       std::ranges::any_of(cached_thumbnails,
                           [raster_scale](const gfx::ImageSkia& image) {
                             return image.isNull() || image.size().IsEmpty() ||
                                    image.GetRepresentation(raster_scale)
                                        .is_null();
                           }))) {
    return gfx::ImageSkia();
  }
  SidebarDragPreviewView preview(color_provider, favicon, title,
                                 cached_thumbnails, pad_for_native_drag,
                                 force_thumbnail_area,
                                 !allow_fallback && cached_thumbnails.size() > 1u);
  SkBitmap bitmap;
  preview.Paint(views::PaintInfo::CreateRootPaintInfo(
      ui::CanvasPainter(&bitmap, preview.size(), raster_scale,
                        SK_ColorTRANSPARENT, /*is_pixel_canvas=*/true)
          .context(),
      preview.size()));
  if (bitmap.empty() || (!allow_fallback && !preview.thumbnails_painted())) {
    return allow_fallback
               ? CreateNonEmptyFallbackPreviewImage(pad_for_native_drag)
               : gfx::ImageSkia();
  }
  gfx::ImageSkia image = gfx::ImageSkia::CreateFromBitmap(bitmap, raster_scale);
  if (image.isNull() || image.size().IsEmpty()) {
    return allow_fallback
               ? CreateNonEmptyFallbackPreviewImage(pad_for_native_drag)
               : gfx::ImageSkia();
  }
  return image;
}

}  // namespace

gfx::ImageSkia CreateSidebarPreviewImage(
    views::Widget* source_widget,
    const ui::ColorProvider* color_provider,
    const gfx::ImageSkia& favicon,
    const std::u16string& title,
    const std::vector<gfx::ImageSkia>& cached_thumbnails) {
  return BuildSidebarPreviewImage(source_widget, color_provider, favicon, title,
                                  cached_thumbnails,
                                  /*pad_for_native_drag=*/false,
                                  /*force_thumbnail_area=*/false,
                                  /*allow_fallback=*/false);
}

gfx::ImageSkia CreateSidebarDragImage(
    views::Widget* source_widget,
    const ui::ColorProvider* color_provider,
    const gfx::ImageSkia& favicon,
    const std::u16string& title,
    const std::vector<gfx::ImageSkia>& cached_thumbnails) {
  return BuildSidebarPreviewImage(source_widget, color_provider, favicon, title,
                                  cached_thumbnails,
                                  /*pad_for_native_drag=*/false,
                                  /*force_thumbnail_area=*/false,
                                  /*allow_fallback=*/true);
}

gfx::Vector2d GetSidebarDragImageCursorOffset(const gfx::ImageSkia& image,
                                              const gfx::Point& press_point) {
  if (image.isNull() || image.size().IsEmpty()) {
    return gfx::Vector2d();
  }
  return gfx::Vector2d(
      -kCursorCardGap,
      std::clamp(press_point.y(), 0, std::max(image.height() - 1, 0)));
}

}  // namespace ahoi::sidebar
