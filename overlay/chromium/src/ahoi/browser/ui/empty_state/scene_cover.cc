// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/empty_state/scene_cover.h"

#include <map>
#include <memory>
#include <set>
#include <utility>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace ahoi::empty_state {
namespace {

class Registry;

std::map<const views::Widget*, std::unique_ptr<Registry>>& Registries() {
  static base::NoDestructor<
      std::map<const views::Widget*, std::unique_ptr<Registry>>>
      registries;
  return *registries;
}

// The covers of one widget. It lives until the widget is destroyed.
class Registry final : public views::ViewObserver,
                       public views::WidgetObserver {
 public:
  explicit Registry(views::Widget* widget) {
    widget_observation_.Observe(widget);
  }
  Registry(const Registry&) = delete;
  Registry& operator=(const Registry&) = delete;
  ~Registry() override = default;

  void Add(views::View* view) {
    if (covers_.insert(view).second) {
      view_observations_.AddObservation(view);
      changed_.Notify();
    }
  }

  const std::set<raw_ptr<views::View>>& covers() const { return covers_; }

  base::CallbackListSubscription Subscribe(base::RepeatingClosure changed) {
    return changed_.Add(std::move(changed));
  }

  // views::ViewObserver:
  void OnViewVisibilityChanged(views::View* observed_view,
                               views::View* starting_view,
                               bool visible) override {
    changed_.Notify();
  }
  void OnViewBoundsChanged(views::View* observed_view) override {
    changed_.Notify();
  }
  // A view that moves to another widget (the top container in immersive
  // fullscreen) stays registered and counts again once it is back.
  void OnViewAddedToWidget(views::View* observed_view) override {
    changed_.Notify();
  }
  void OnViewRemovedFromWidget(views::View* observed_view) override {
    changed_.Notify();
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    view_observations_.RemoveObservation(observed_view);
    covers_.erase(observed_view);
    changed_.Notify();
  }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override {
    // Deletes `this`.
    Registries().erase(widget);
  }

 private:
  std::set<raw_ptr<views::View>> covers_;
  base::RepeatingClosureList changed_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      view_observations_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
};

Registry* Find(const views::Widget* widget) {
  auto it = Registries().find(widget);
  return it == Registries().end() ? nullptr : it->second.get();
}

// None for a widget that is already closing: it would outlive the widget.
Registry* FindOrCreate(views::Widget* widget) {
  if (!widget || widget->IsClosed()) {
    return nullptr;
  }
  std::unique_ptr<Registry>& registry = Registries()[widget];
  if (!registry) {
    registry = std::make_unique<Registry>(widget);
  }
  return registry.get();
}

}  // namespace

void AddSceneCover(views::View* view) {
  if (Registry* registry = FindOrCreate(view ? view->GetWidget() : nullptr)) {
    registry->Add(view);
  }
}

std::vector<gfx::Rect> GetSceneCutouts(const views::Widget* widget,
                                       const gfx::Rect& bounds) {
  std::vector<gfx::Rect> cutouts;
  const Registry* registry = widget ? Find(widget) : nullptr;
  if (!registry) {
    return cutouts;
  }
  for (const views::View* view : registry->covers()) {
    if (view->GetWidget() != widget || !view->IsDrawn()) {
      continue;
    }
    const gfx::Rect overlap =
        gfx::IntersectRects(GetLayoutBoundsInRoot(view), bounds);
    if (!overlap.IsEmpty()) {
      cutouts.push_back(overlap);
    }
  }
  return cutouts;
}

base::CallbackListSubscription SubscribeToSceneCovers(
    views::Widget* widget,
    base::RepeatingClosure changed) {
  Registry* registry = FindOrCreate(widget);
  return registry ? registry->Subscribe(std::move(changed))
                  : base::CallbackListSubscription();
}

gfx::Rect GetLayoutBoundsInRoot(const views::View* view) {
  gfx::Rect bounds(view->size());
  for (const views::View* v = view; v->parent(); v = v->parent()) {
    bounds.Offset(v->GetMirroredPosition().OffsetFromOrigin());
  }
  return bounds;
}

}  // namespace ahoi::empty_state
