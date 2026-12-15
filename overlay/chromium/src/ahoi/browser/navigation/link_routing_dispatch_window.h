// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_LINK_ROUTING_DISPATCH_WINDOW_H_
#define AHOI_BROWSER_NAVIGATION_LINK_ROUTING_DISPATCH_WINDOW_H_

#include <optional>
#include <memory>
#include <set>
#include <string>

#include "ahoi/browser/navigation/link_routing_dispatch.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "base/files/file_path.h"
#include "base/memory/weak_ptr.h"
#include "ui/gfx/geometry/rect.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi::navigation::routing_dispatch {

struct PendingRoute;

std::shared_ptr<PendingRoute> AcquirePendingRoute(base::FilePath profile_path,
                                                  GURL url);
BrowserWindowInterface* FindLastActiveWindow(Profile* main_profile);
std::set<base::Uuid> MainWorkspaceIds(Profile* main_profile);
void OpenInWindow(base::WeakPtr<Profile> main_profile,
                  GURL url,
                  std::optional<base::Uuid> workspace_id,
                  ExternalUrlFallback fallback,
                  BrowserWindowInterface* window);
void ShowTargetChooser(base::WeakPtr<Profile> main_profile,
                       GURL url,
                       LinkOpenMode mode,
                       ExternalUrlFallback fallback,
                       BrowserWindowInterface* window);
gfx::Rect AnchorBounds(BrowserWindowInterface* source);
void OpenQuickWindow(GURL url,
                     gfx::Rect anchor_bounds,
                     ExternalUrlFallback fallback,
                     Profile* profile,
                     std::u16string workspace_name,
                     std::u16string profile_name);

void OpenInMainWorkspace(const GURL& url,
                         const base::Uuid& workspace_id,
                         LinkOpenMode mode,
                         Profile* main_profile,
                         const ExternalUrlFallback& fallback);
void OpenInIsolatedWorkspace(const GURL& url,
                             const session::IsolatedProfileEntry& entry,
                             const base::Uuid& workspace_id,
                             LinkOpenMode mode,
                             Profile* main_profile,
                             const ExternalUrlFallback& fallback);
void OpenRouted(const GURL& url,
                const std::optional<base::Uuid>& target,
                LinkOpenMode mode,
                Profile* main_profile,
                const ExternalUrlFallback& fallback);
void OpenInMainProfile(const GURL& url,
                       const std::optional<base::Uuid>& workspace_hint,
                       Profile* main_profile,
                       const ExternalUrlFallback& fallback);
void Dispatch(Profile* main_profile,
              const RoutingSettings& settings,
              const std::vector<GURL>& urls,
              const ExternalUrlFallback& fallback);

}  // namespace ahoi::navigation::routing_dispatch

#endif  // AHOI_BROWSER_NAVIGATION_LINK_ROUTING_DISPATCH_WINDOW_H_
