// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tab_preview_controller.h"
#include "base/test/bind.h"
#include "base/time/time.h"
#include "chrome/browser/ui/thumbnails/thumbnail_capture_info.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/image/image_skia_source.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

gfx::ImageSkia MakeImage(int width, int height, SkColor color) {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(width, height);
  bitmap.eraseColor(color);
  return gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
}

class MissingThumbnailSource final : public gfx::ImageSkiaSource {
 public:
  gfx::ImageSkiaRep GetImageForScale(float) override { return {}; }
};

class SidebarDragImageTest : public views::ViewsTestBase {
 public:
  SidebarDragImageTest()
      : views::ViewsTestBase(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}
};

TEST_F(SidebarDragImageTest, BuildsCompactFallbackAndThumbnailCards) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  views::View* contents =
      widget->SetContentsView(std::make_unique<views::View>());
  widget->SetSize(gfx::Size(320, 240));
  widget->Show();
  ASSERT_TRUE(contents->GetColorProvider());

  const gfx::ImageSkia favicon = MakeImage(16, 16, SK_ColorBLUE);
  const gfx::ImageSkia fallback = CreateSidebarDragImage(
      widget.get(), contents->GetColorProvider(), favicon, u"Ahoi", {});
  ASSERT_FALSE(fallback.isNull());
  EXPECT_EQ(gfx::Size(224, 54), fallback.size());
  const gfx::Vector2d offset =
      GetSidebarDragImageCursorOffset(fallback, gfx::Point(20, 16));
  EXPECT_EQ(-12, offset.x());
  EXPECT_EQ(16, offset.y());

  std::vector<gfx::ImageSkia> thumbnails = {MakeImage(320, 180, SK_ColorRED),
                                            MakeImage(320, 180, SK_ColorGREEN),
                                            MakeImage(320, 180, SK_ColorBLUE)};
  const gfx::ImageSkia split =
      CreateSidebarDragImage(widget.get(), contents->GetColorProvider(),
                             favicon, u"Split", thumbnails);
  ASSERT_FALSE(split.isNull());
  EXPECT_EQ(gfx::Size(224, 168), split.size());

  thumbnails.push_back(MakeImage(320, 180, SK_ColorYELLOW));
  const gfx::ImageSkia four_pane =
      CreateSidebarDragImage(widget.get(), contents->GetColorProvider(),
                             favicon, u"Four pane", thumbnails);
  ASSERT_FALSE(four_pane.isNull());
  EXPECT_EQ(gfx::Size(224, 168), four_pane.size());
}

TEST_F(SidebarDragImageTest, HoverRequiresPixelsForEveryPane) {
  const gfx::ImageSkia real = MakeImage(320, 180, SK_ColorRED);
  const gfx::ImageSkia missing_rep(std::make_unique<MissingThumbnailSource>(),
                                  gfx::Size(320, 180));
  ASSERT_FALSE(missing_rep.isNull());
  ASSERT_FALSE(missing_rep.size().IsEmpty());
  const auto hover = [](const std::vector<gfx::ImageSkia>& thumbnails) {
    return CreateSidebarPreviewImage(nullptr, nullptr, gfx::ImageSkia(),
                                     u"Hover", thumbnails);
  };
  EXPECT_TRUE(hover({}).isNull());
  EXPECT_TRUE(hover({gfx::ImageSkia()}).isNull());
  EXPECT_TRUE(hover({missing_rep}).isNull());
  EXPECT_TRUE(hover({real, gfx::ImageSkia()}).isNull());
  EXPECT_TRUE(hover({real, missing_rep}).isNull());
  EXPECT_FALSE(CreateSidebarDragImage(nullptr, nullptr, gfx::ImageSkia(),
                                      u"Drag", {missing_rep})
                   .isNull());

  const gfx::ImageSkia split =
      hover({real, MakeImage(320, 180, SK_ColorGREEN)});
  ASSERT_FALSE(split.isNull());
  EXPECT_EQ(gfx::Size(224, 168), split.size());
  const SkBitmap& bitmap = split.GetRepresentation(1.0f).GetBitmap();
  EXPECT_EQ(SK_ColorRED, bitmap.getColor(20, 80));
  EXPECT_EQ(SK_ColorGREEN, bitmap.getColor(150, 80));
}

TEST_F(SidebarDragImageTest, HoverDelayAndLateImagesRespectHideAndRebinding) {
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  views::View* const anchor =
      widget->SetContentsView(std::make_unique<views::View>());
  widget->SetSize(gfx::Size(320, 240));
  widget->Show();
  const auto owned = [&] {
    return views::Widget::GetAllOwnedWidgets(widget->GetNativeView());
  };
  ASSERT_TRUE(owned().empty());
  int bound_handle = 17;
  size_t resolve_count = 0;
  std::optional<SidebarTabPreviewData> data(
      SidebarTabPreviewData{.title = u"Hover"});
  SidebarTabPreviewController controller(
      base::BindLambdaForTesting(
          [&](const SidebarTabPreviewTarget&) {
            ++resolve_count;
            return data;
          }),
      base::BindLambdaForTesting(
          [&](const SidebarTabPreviewTarget& target, const views::View* view) {
            return view == anchor &&
                   target.runtime_tab_handle == bound_handle;
          }));
  controller.OnRuntimeTabHover(bound_handle, anchor, true);
  data->thumbnails = {MakeImage(320, 180, SK_ColorRED)};
  task_environment()->FastForwardBy(base::Milliseconds(319));
  controller.Refresh();
  EXPECT_TRUE(owned().empty());
  task_environment()->FastForwardBy(base::Milliseconds(1));
  ASSERT_EQ(1u, owned().size());
  EXPECT_FALSE((*owned().begin())->IsActive());

  data->thumbnails = {gfx::ImageSkia()};
  controller.Refresh();
  EXPECT_TRUE(owned().empty());
  data->thumbnails = {MakeImage(320, 180, SK_ColorGREEN)};
  controller.Refresh();
  EXPECT_EQ(1u, owned().size());
  controller.Hide();
  EXPECT_TRUE(owned().empty());

  data->thumbnails.clear();
  controller.OnRuntimeTabHover(bound_handle, anchor, true);
  task_environment()->FastForwardBy(base::Milliseconds(320));
  EXPECT_TRUE(owned().empty());
  data->thumbnails = {MakeImage(320, 180, SK_ColorBLUE)};
  controller.Refresh();
  EXPECT_EQ(1u, owned().size());
  data.reset();
  controller.Refresh();
  EXPECT_TRUE(owned().empty());
  data = SidebarTabPreviewData{
      .title = u"Navigated", .thumbnails = {MakeImage(320, 180, SK_ColorRED)}};
  controller.Refresh();
  EXPECT_TRUE(owned().empty());

  controller.OnRuntimeTabHover(bound_handle, anchor, true);
  controller.Hide();
  task_environment()->FastForwardBy(base::Milliseconds(320));
  controller.Refresh();
  EXPECT_TRUE(owned().empty());

  controller.OnRuntimeTabHover(bound_handle, anchor, true);
  ++bound_handle;
  task_environment()->FastForwardBy(base::Milliseconds(320));
  controller.Refresh();
  EXPECT_TRUE(owned().empty());

  controller.OnRuntimeTabHover(bound_handle, anchor, true);
  const size_t resolves_before_close = resolve_count;
  widget.reset();
  task_environment()->FastForwardBy(base::Milliseconds(320));
  controller.Refresh();
  EXPECT_EQ(resolves_before_close, resolve_count);
}

// A white page with a thin rim per edge: red at the top, yellow at the
// bottom, blue on the left and green on the right. Each rim is 4% of its axis,
// a little over two preview pixels in the narrowest tile, so any crop beyond
// it removes that edge's colour from the tile's outermost pixels.
gfx::ImageSkia MakeEdgeMarkedPage(int width, int height) {
  const int rim_x = (width * 4 + 99) / 100;
  const int rim_y = (height * 4 + 99) / 100;
  SkBitmap bitmap;
  bitmap.allocN32Pixels(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      *bitmap.getAddr32(x, y) =
          y < rim_y ? SK_ColorRED
          : y >= height - rim_y ? SK_ColorYELLOW
          : x < rim_x ? SK_ColorBLUE
          : x >= width - rim_x ? SK_ColorGREEN
                               : SK_ColorWHITE;
    }
  }
  return gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
}

bool IsNear(SkColor actual, SkColor expected) {
  return std::abs(static_cast<int>(SkColorGetR(actual)) -
                  static_cast<int>(SkColorGetR(expected))) < 48 &&
         std::abs(static_cast<int>(SkColorGetG(actual)) -
                  static_cast<int>(SkColorGetG(expected))) < 48 &&
         std::abs(static_cast<int>(SkColorGetB(actual)) -
                  static_cast<int>(SkColorGetB(expected))) < 48;
}

// Opaque tile bounds, found along the preview's middle row and each tile's
// middle column.
std::vector<gfx::Rect> FindTiles(const SkBitmap& pixels, int row) {
  std::vector<gfx::Rect> tiles;
  for (int x = 0; x < pixels.width(); ++x) {
    if (SkColorGetA(pixels.getColor(x, row)) == 0u) {
      continue;
    }
    const int left = x;
    while (x < pixels.width() && SkColorGetA(pixels.getColor(x, row)) != 0u) {
      ++x;
    }
    const int column = (left + x) / 2;
    int top = row;
    while (top > 0 && SkColorGetA(pixels.getColor(column, top - 1)) != 0u) {
      --top;
    }
    int bottom = row + 1;
    while (bottom < pixels.height() &&
           SkColorGetA(pixels.getColor(column, bottom)) != 0u) {
      ++bottom;
    }
    tiles.emplace_back(left, top, x - left, bottom - top);
  }
  return tiles;
}

struct SplitGeometry {
  const char* name;
  gfx::Size first;
  gfx::Size second;
};

// Standard and resized split panes, plus a stale landscape capture of the
// pre-split page next to a fresh pane.
constexpr SplitGeometry kSplitGeometries[] = {
    {"equal portrait panes", {720, 900}, {720, 900}},
    {"resized narrow and wide", {420, 900}, {1020, 900}},
    {"landscape and portrait", {320, 180}, {180, 320}},
    {"stale landscape capture", {1600, 1000}, {640, 1000}},
    {"equal landscape panes", {1280, 800}, {1280, 800}},
};

TEST_F(SidebarDragImageTest, SplitHoverSpacesPanesEvenly) {
  for (const SplitGeometry& geometry : kSplitGeometries) {
    SCOPED_TRACE(geometry.name);
    const gfx::ImageSkia preview = CreateSidebarPreviewImage(
        nullptr, nullptr, gfx::ImageSkia(), u"Split",
        {MakeImage(geometry.first.width(), geometry.first.height(),
                   SK_ColorRED),
         MakeImage(geometry.second.width(), geometry.second.height(),
                   SK_ColorGREEN)});
    ASSERT_FALSE(preview.isNull());
    ASSERT_EQ(gfx::Size(224, 168), preview.size());
    const SkBitmap& pixels = preview.GetRepresentation(1.0f).GetBitmap();
    const std::vector<gfx::Rect> tiles = FindTiles(pixels, 99);
    ASSERT_EQ(2u, tiles.size());
    const int left = tiles[0].x();
    const int gap = tiles[1].x() - tiles[0].right();
    const int right = pixels.width() - tiles[1].right();
    EXPECT_GE(left, 7);
    EXPECT_LE(std::abs(left - gap), 2) << left << "/" << gap << "/" << right;
    EXPECT_LE(std::abs(gap - right), 2) << left << "/" << gap << "/" << right;
    EXPECT_LE(std::abs(left - right), 2) << left << "/" << gap << "/" << right;
    // Both panes share one row: equal top and bottom edges below the header.
    EXPECT_LE(std::abs(tiles[0].y() - tiles[1].y()), 1);
    EXPECT_LE(std::abs(tiles[0].bottom() - tiles[1].bottom()), 1);
    EXPECT_GE(tiles[0].y(), 38);
    EXPECT_LE(tiles[0].bottom(), 161);
    // Tiles keep their capture's aspect ratio.
    for (size_t i = 0; i < 2u; ++i) {
      const gfx::Size& source = i == 0 ? geometry.first : geometry.second;
      const double source_aspect =
          static_cast<double>(source.width()) / source.height();
      const double tile_aspect =
          static_cast<double>(tiles[i].width()) / tiles[i].height();
      EXPECT_NEAR(1.0, tile_aspect / source_aspect, 0.03);
    }
  }
}

TEST_F(SidebarDragImageTest, SplitHoverShowsAllViewportEdgesWithoutNestedCard) {
  for (const SplitGeometry& geometry : kSplitGeometries) {
    SCOPED_TRACE(geometry.name);
    const gfx::ImageSkia preview = CreateSidebarPreviewImage(
        nullptr, nullptr, gfx::ImageSkia(), u"Split",
        {MakeEdgeMarkedPage(geometry.first.width(), geometry.first.height()),
         MakeEdgeMarkedPage(geometry.second.width(),
                            geometry.second.height())});
    ASSERT_FALSE(preview.isNull());
    const SkBitmap& pixels = preview.GetRepresentation(1.0f).GetBitmap();
    const std::vector<gfx::Rect> tiles = FindTiles(pixels, 99);
    ASSERT_EQ(2u, tiles.size());
    for (const gfx::Rect& tile : tiles) {
      SCOPED_TRACE(tile.ToString());
      // The outermost pixel row and column of every edge still show that
      // edge's marker: nothing of the viewport is cropped or letterboxed.
      const int mid_x = tile.CenterPoint().x();
      const int mid_y = tile.CenterPoint().y();
      EXPECT_TRUE(IsNear(pixels.getColor(tile.x(), mid_y), SK_ColorBLUE));
      EXPECT_TRUE(IsNear(pixels.getColor(tile.right() - 1, mid_y),
                         SK_ColorGREEN));
      EXPECT_TRUE(IsNear(pixels.getColor(mid_x, tile.y()), SK_ColorRED));
      EXPECT_TRUE(IsNear(pixels.getColor(mid_x, tile.bottom() - 1),
                         SK_ColorYELLOW));
      // An eighth further in, the rims are gone: the edges are not stretched.
      const int depth_x = std::max(6, tile.width() / 8);
      const int depth_y = std::max(6, tile.height() / 8);
      EXPECT_TRUE(IsNear(pixels.getColor(tile.x() + depth_x, mid_y),
                         SK_ColorWHITE));
      EXPECT_TRUE(IsNear(pixels.getColor(tile.right() - 1 - depth_x, mid_y),
                         SK_ColorWHITE));
      EXPECT_TRUE(IsNear(pixels.getColor(mid_x, tile.y() + depth_y),
                         SK_ColorWHITE));
      EXPECT_TRUE(IsNear(pixels.getColor(mid_x, tile.bottom() - 1 - depth_y),
                         SK_ColorWHITE));
    }
    // The native bubble is the only card; the bitmap contributes no frame
    // around or between the panes.
    EXPECT_EQ(0u, SkColorGetA(pixels.getColor(3, 99)));
    EXPECT_EQ(0u, SkColorGetA(pixels.getColor(
                      (tiles[0].right() + tiles[1].x()) / 2, 99)));
    EXPECT_EQ(0u, SkColorGetA(pixels.getColor(pixels.width() - 3, 99)));
  }
}

TEST_F(SidebarDragImageTest, CaptureKeepsOverlayScrollbarEdges) {
  ui::NativeTheme* const theme = ui::NativeTheme::GetInstanceForWeb();
  const bool original = theme->use_overlay_scrollbar();
  const gfx::Size source(1600, 1000);
  theme->set_use_overlay_scrollbar(false);
  const ThumbnailCaptureInfo classic =
      ThumbnailTabHelper::GetInitialCaptureInfoForTesting(source, 2.0f, false);
  theme->set_use_overlay_scrollbar(true);
  const ThumbnailCaptureInfo overlay =
      ThumbnailTabHelper::GetInitialCaptureInfoForTesting(source, 2.0f, false);
  const ThumbnailCaptureInfo overlay_video =
      ThumbnailTabHelper::GetInitialCaptureInfoForTesting(source, 2.0f, true);
  theme->set_use_overlay_scrollbar(original);

  // Classic scrollbars occupy their own track; Chromium's clipping stays.
  EXPECT_GT(classic.scrollbar_insets.right(), 0);
  EXPECT_GT(classic.scrollbar_insets.bottom(), 0);
  EXPECT_LT(classic.copy_rect.width(), source.width());
  // Overlay scrollbars float over content: both capture paths keep the full
  // viewport, including its right and bottom edge.
  EXPECT_TRUE(overlay.scrollbar_insets.IsEmpty());
  EXPECT_EQ(gfx::Rect(source), overlay.copy_rect);
  EXPECT_TRUE(overlay_video.scrollbar_insets.IsEmpty());
  EXPECT_EQ(gfx::Rect(source), overlay_video.copy_rect);
}

TEST_F(SidebarDragImageTest, OrdinaryHoverKeepsTheExistingCardPixels) {
  // A capture matching the tile's aspect ratio keeps all card pixels.
  const std::vector<gfx::ImageSkia> pages = {MakeImage(396, 222, SK_ColorRED)};
  const gfx::ImageSkia hover = CreateSidebarPreviewImage(
      nullptr, nullptr, gfx::ImageSkia(), u"Page", pages);
  const gfx::ImageSkia drag = CreateSidebarDragImage(
      nullptr, nullptr, gfx::ImageSkia(), u"Page", pages);
  ASSERT_EQ(drag.size(), hover.size());
  const SkBitmap& actual = hover.GetRepresentation(1.0f).GetBitmap();
  const SkBitmap& expected = drag.GetRepresentation(1.0f).GetBitmap();
  for (int y = 0; y < actual.height(); ++y) {
    for (int x = 0; x < actual.width(); ++x) {
      ASSERT_EQ(expected.getColor(x, y), actual.getColor(x, y));
    }
  }
}

TEST_F(SidebarDragImageTest, OrdinaryHoverFitsTheEntireViewport) {
  // Single-card content is 198x111 at (13, 44). Check the four distinct
  // rims at the centered, aspect-preserving bounds, including odd rounding.
  constexpr struct {
    gfx::Size viewport;
    gfx::Rect tile;
  } cases[] = {
      {{1920, 1080}, {13, 44, 197, 111}},
      {{1600, 1000}, {23, 44, 178, 111}},
      {{3440, 1440}, {13, 58, 198, 83}},
      {{640, 1280}, {84, 44, 56, 111}},
  };
  for (const auto& [viewport, tile] : cases) {
    SCOPED_TRACE(viewport.ToString());
    const auto hover = CreateSidebarPreviewImage(
        nullptr, nullptr, gfx::ImageSkia(), u"Page",
        {MakeEdgeMarkedPage(viewport.width(), viewport.height())});
    ASSERT_FALSE(hover.isNull());
    ASSERT_EQ(gfx::Size(224, 168), hover.size());
    const auto& pixels = hover.GetRepresentation(1.0f).GetBitmap();
    const int x = tile.CenterPoint().x();
    const int y = tile.CenterPoint().y();
    EXPECT_TRUE(IsNear(pixels.getColor(tile.x(), y), SK_ColorBLUE));
    EXPECT_TRUE(IsNear(pixels.getColor(tile.right() - 1, y), SK_ColorGREEN));
    EXPECT_TRUE(IsNear(pixels.getColor(x, tile.y()), SK_ColorRED));
    EXPECT_TRUE(IsNear(pixels.getColor(x, tile.bottom() - 1), SK_ColorYELLOW));
    EXPECT_TRUE(IsNear(pixels.getColor(x, y), SK_ColorWHITE));
  }
}

TEST_F(SidebarDragImageTest, FullViewportKeepsDragCropPixels) {
  for (bool portrait : {false, true}) {
    SCOPED_TRACE(portrait);
    SkBitmap bitmap;
    bitmap.allocN32Pixels(portrait ? 320 : 640, portrait ? 640 : 180);
    for (int y = 0; y < bitmap.height(); ++y) {
      for (int x = 0; x < bitmap.width(); ++x) {
        *bitmap.getAddr32(x, y) =
            SkColorSetRGB(x % 256, y % 256, (x + y) % 256);
      }
    }
    SkBitmap old_crop;
    ASSERT_TRUE(bitmap.extractSubset(
        &old_crop, SkIRect::MakeXYWH(portrait ? 0 : 160, 0, 320, 180)));
    const auto full = gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
    const auto previous = gfx::ImageSkia::CreateFrom1xBitmap(old_crop);
    for (int panes : {1, 2}) {
      const auto actual = CreateSidebarDragImage(
          nullptr, nullptr, gfx::ImageSkia(), u"Page",
          std::vector<gfx::ImageSkia>(panes, full));
      const auto expected = CreateSidebarDragImage(
          nullptr, nullptr, gfx::ImageSkia(), u"Page",
          std::vector<gfx::ImageSkia>(panes, previous));
      ASSERT_EQ(actual.size(), expected.size());
      const auto& a = actual.GetRepresentation(1.0f).GetBitmap();
      const auto& e = expected.GetRepresentation(1.0f).GetBitmap();
      for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
          ASSERT_EQ(e.getColor(x, y), a.getColor(x, y));
        }
      }
    }
  }
}

}  // namespace

}  // namespace ahoi::sidebar
