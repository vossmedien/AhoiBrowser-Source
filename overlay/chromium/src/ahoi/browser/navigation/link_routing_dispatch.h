// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_LINK_ROUTING_DISPATCH_H_
#define AHOI_BROWSER_NAVIGATION_LINK_ROUTING_DISPATCH_H_

#include <optional>
#include <vector>

#include "ahoi/browser/navigation/link_routing.h"
#include "ahoi/browser/navigation/open_link_in_workspace.h"
#include "base/functional/callback.h"
#include "base/uuid.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi::navigation {

// Receives URLs that routing accepted but could not open (main Profile not
// loadable, routing found disabled after the Profile loaded, no default target
// window could be obtained). Explicit unavailable targets require a new choice;
// cancelling or losing that choice never calls the default opener.
using ExternalUrlFallback =
    base::RepeatingCallback<void(std::vector<GURL> urls)>;

// Routes external links (Launch Services / startup URLs) before their first
// navigation, using the main Profile's `ahoi.navigation.link_routing`
// settings. Only IsRoutableUrl() URLs are accepted; they are deduplicated in
// order. A target Workspace of the main Profile is activated in a main window
// before a new foreground tab opens there, so the tab's website session is
// fixed by the Workspace; a fully separated Workspace's Profile window is
// presented first. Quick Window mode opens an ephemeral popup of the target
// Profile's shared session. Own-website-session targets explicitly offer a
// normal-tab fallback before navigation. Never opens incognito. When the
// winning explicit target no longer
// exists, a window-modal chooser (link_routing_target_chooser.h) asks for a
// Workspace; only its checked "Für diese Website merken" writes an exact-host
// rule (RememberSiteChoice), and cancelling does not open the link.
// Overlapping requests for the same URL/profile are coalesced only while a
// profile load, window opening or choice is pending; later deliberate opens
// remain independent. This state is process-local and never writes a rule.
//
// Returns false, without calling `fallback`, when nothing was taken over:
// no routable URL, no Profile manager, or routing is disabled in the already
// loaded main Profile. Returns true when the URLs are now owned by routing.
bool RouteExternalUrls(const std::vector<GURL>& urls,
                       ExternalUrlFallback fallback);

// ADR 0015 F2 (#67), "Link in anderem Workspace öffnen": the main Profile's
// Workspaces and every openable linked Workspace of a separated Profile, in
// the process-wide order, each with the Profile it shares logins with.
std::vector<LinkWorkspaceCandidate> CollectLinkWorkspaceCandidates(
    Profile* main_profile);
// Opens `url` in a Quick Window of `workspace_id`'s Profile (loading it if
// needed), titled with the Workspace and, for a separated one, its Profile.
// When no Quick Window can open, the link opens in `source` instead.
void OpenLinkInWorkspaceQuickWindow(const GURL& url,
                                    const base::Uuid& workspace_id,
                                    BrowserWindowInterface* source);

// #69 K5, Handoff from Ahoi Mobile: opens `url` as a new normal foreground
// tab of the main Profile (loading it if needed), in `workspace_hint` when
// that is one of its Workspaces sharing the Profile's website session,
// otherwise in its last active Workspace. Routing rules, Quick Windows,
// separated Profiles and incognito never apply; any other hint is ignored.
// Returns false, without calling `fallback`, when `url` is not routable or no
// Profile manager exists.
bool OpenHandoffUrl(const GURL& url,
                    const std::optional<base::Uuid>& workspace_hint,
                    ExternalUrlFallback fallback);

}  // namespace ahoi::navigation

#endif  // AHOI_BROWSER_NAVIGATION_LINK_ROUTING_DISPATCH_H_
