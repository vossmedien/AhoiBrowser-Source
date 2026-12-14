// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_HOST_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_HOST_H_

#include <memory>
#include <vector>

#include "base/functional/callback.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/native_ui_types.h"

class SkBitmap;

namespace ahoi::empty_state {

// macOS only. Hosts the moving sail scene (sail_scene_layers_mac.h) above
// the Views still image of the empty state. The scene is a native Core
// Animation layer tree in the browser window's content view, so its motion
// runs in the render server without a Chromium compositor frame per display
// frame. While stopped it is hidden and Views shows the identical still
// image, which also keeps in-window overlays such as the modal scrim correct.
class SailSceneHost final {
 public:
  // `occlusion_changed` runs whenever the window becomes covered or visible
  // again (another window in front, another Space, the screen asleep).
  SailSceneHost(gfx::NativeWindow window,
                base::RepeatingClosure occlusion_changed);
  SailSceneHost(const SailSceneHost&) = delete;
  SailSceneHost& operator=(const SailSceneHost&) = delete;
  ~SailSceneHost();

  // `drawing` is the 1x asset; only its alpha is used. `dark` selects the
  // light of the moon (sail_scene_geometry.h, PaletteFor).
  void SetDrawing(const SkBitmap& drawing,
                  SkColor surface,
                  SkColor ink,
                  bool dark);

  // `bounds` is the empty state in the window's root view (top-left DIP);
  // `drawing_bounds` places the drawing inside `bounds`, in local DIP.
  void SetBounds(const gfx::Rect& bounds,
                 const gfx::Rect& drawing_bounds,
                 float top_corner_radius,
                 float bottom_corner_radius);

  // Leaves `rects` (in the window's root view, top-left DIP) out of the
  // scene, so Views shows what it draws there (scene_cover.h). Call after
  // SetBounds().
  void SetCutouts(const std::vector<gfx::Rect>& rects);

  // The display rate of every animation and whether the camera drifts
  // (appearance::MotionStyle); a change rebuilds the scene at its time.
  void SetMotionStyle(float frame_rate, bool camera_drift);

  // Shows the scene and runs it on from where a pause held it (from rest the
  // first time and after Stop()).
  void Start();
  // Holds the scene where it is, so it continues there; `hide` takes it off
  // screen. `fade_back`: the still image stays on screen meanwhile, so the
  // next Start() fades the held scene in rather than jumping to it.
  void Pause(bool hide, bool fade_back);
  // Ends the motion at rest: `glide` eases back to rest before hiding;
  // otherwise hides at once.
  void Stop(bool glide);
  bool IsRunning() const;
  // True while no part of the window is visible on screen.
  bool IsWindowOccluded() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace ahoi::empty_state

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_SCENE_HOST_H_
