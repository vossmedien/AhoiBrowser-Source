// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Issue #91: ⌃⌘P (IDC_CREATE_NEW_TAB_GROUP) creates a native tab group, which
// the sidebar shows as a folder (extensions::CreateTabGroupSidebarFolder). Its
// labels paint on the sidebar's transparent layer without an opaque
// background, so subpixel text there tripped the DCHECK in
// views::Label::PaintText and ended the browser process.

#include <memory>
#include <vector>

#include "ahoi/browser/extensions/tab_group_sidebar_adapter.h"
#include "ahoi/browser/extensions/tab_group_sidebar_adapter_views.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"
#include "chrome/test/views/chrome_views_test_base.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/compositor/canvas_painter.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/paint_info.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

void CollectLabels(views::View* view, std::vector<views::Label*>* labels) {
  if (auto* label = views::AsViewClass<views::Label>(view)) {
    labels->push_back(label);
  }
  for (views::View* child : view->children()) {
    CollectLabels(child, labels);
  }
}

class SidebarTabGroupFolderTest : public ChromeViewsTestBase {
 protected:
  void SetUp() override {
    ChromeViewsTestBase::SetUp();
    widget_ = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    // Like the sidebar: a transparent layer and no opaque background.
    host_ = widget_->SetContentsView(std::make_unique<views::View>());
    host_->SetLayoutManager(std::make_unique<views::FillLayout>());
    host_->SetPaintToLayer();
    host_->layer()->SetFillsBoundsOpaquely(false);
  }

  void TearDown() override {
    host_ = nullptr;
    widget_.reset();
    ChromeViewsTestBase::TearDown();
  }

  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> host_ = nullptr;
};

TEST_F(SidebarTabGroupFolderTest, PaintsWithoutSubpixelTextOnTransparentLayer) {
  extensions::SidebarTabGroup group{
      .id = tab_groups::TabGroupId::GenerateNew(),
      .workspace_id = base::Uuid::GenerateRandomV4(),
      .visuals = tab_groups::TabGroupVisualData(
          u"Hafen", tab_groups::TabGroupColorId::kBlue),
  };

  views::View* contents = nullptr;
  views::View* const folder =
      host_->AddChildView(extensions::CreateTabGroupSidebarFolder(
          base::WeakPtr<extensions::TabGroupSidebarAdapter>(), group,
          /*reveal_for_search=*/false, extensions::ResolveGroupDropTab(),
          base::DoNothing(), base::DoNothing(), &contents));
  ASSERT_TRUE(contents);
  widget_->SetBounds(gfx::Rect(0, 0, 280, 120));
  widget_->Show();
  views::test::RunScheduledLayout(widget_.get());

  std::vector<views::Label*> labels;
  CollectLabels(folder, &labels);
  // The group title and the "more options" button.
  ASSERT_GE(labels.size(), 2u);
  for (views::Label* label : labels) {
    SCOPED_TRACE(label->GetText());
    EXPECT_FALSE(label->GetSubpixelRenderingEnabled());
  }
  // The paint that ended the browser process in a DCHECK build. A paint walk
  // starts at the view that owns the layer, so the transparent host is the
  // root and every label below it paints through Label::PaintText.
  SkBitmap bitmap;
  host_->Paint(views::PaintInfo::CreateRootPaintInfo(
      ui::CanvasPainter(&bitmap, host_->size(), 1.f, SK_ColorTRANSPARENT,
                        /*is_pixel_canvas=*/false)
          .context(),
      host_->size()));
}

}  // namespace
}  // namespace ahoi::sidebar
