// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_EVENTS_H_
#define AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_EVENTS_H_

#include "ahoi/browser/control/control_registry_deps.h"
#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

namespace ahoi::control {

// `events.subscribe` / `events.unsubscribe` bind the caller's connection to one
// event subscription. The server drops it with the connection (AC-30), so a
// dropped client cannot keep a subscription alive.
ControlResult RunEventsSubscribeTool(Deps deps,
                                     const ClientContext& context,
                                     const ControlParams& params);

ControlResult RunEventsUnsubscribeTool(Deps deps,
                                       const ClientContext& context,
                                       const ControlParams& params);

// The delivery rules a subscription gets (Z8): events of private windows only
// for a token with `read_private`, as in `window.list`; full URLs only when
// the client asks for them.
EventSubscriptionOptions EventOptionsFor(const ScopeSet& scopes,
                                         bool full_urls);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_EVENTS_H_
