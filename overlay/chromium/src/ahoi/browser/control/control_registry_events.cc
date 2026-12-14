// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_registry_events.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_registry_resolve.h"
#include "base/values.h"

namespace ahoi::control {
namespace {

// Returns nullopt when `events` is absent or carries a non-string entry, so the
// caller can answer `invalid_params` without guessing which entry failed.
std::optional<std::vector<std::string>> ReadEventNames(
    const ControlParams& params) {
  const base::ListValue* events = params.FindList("events");
  if (!events) {
    return std::nullopt;
  }
  std::vector<std::string> names;
  for (const base::Value& entry : *events) {
    const std::string* name = entry.GetIfString();
    if (!name) {
      return std::nullopt;
    }
    names.push_back(*name);
  }
  return names;
}

}  // namespace

ControlResult RunEventsSubscribeTool(Deps deps,
                                     const ClientContext& context,
                                     const ControlParams& params) {
  std::optional<std::vector<std::string>> names = ReadEventNames(params);
  if (!names) {
    return ControlResult::Error(
        "invalid_params", "events must be a list of event names");
  }
  const base::Value* full_urls = params.Find("fullUrls");
  if (full_urls && !full_urls->is_bool()) {
    return ControlResult::Error("invalid_params", "fullUrls must be a boolean");
  }
  // Z8: URLs in payloads lose query and fragment unless the client asks for
  // them; the audit line names `fullUrls` whenever it was sent.
  const EventSubscriptionOptions options =
      EventOptionsFor(context.scopes, full_urls && full_urls->GetBool());
  if (!deps.server) {
    return ControlResult::Error("internal", "the control server is unavailable");
  }
  // The table is built before any window exists, so its browser and bridge
  // hints are null in production. Resolve them per call, exactly as the other
  // adapters do; otherwise every real subscribe would answer `unsupported`.
  BrowserWindowInterface* window =
      ResolveWindow(deps.profile, deps.browser, params, context);
  SessionBridge* bridge = ResolveBridge(deps.profile, deps.session_bridge);
  return deps.server->SubscribeEvents(context.connection_id, window, bridge,
                                      std::move(*names), options);
}

EventSubscriptionOptions EventOptionsFor(const ScopeSet& scopes,
                                         bool full_urls) {
  EventSubscriptionOptions options;
  options.full_urls = full_urls;
  options.include_private = scopes.Has(Scope::kReadPrivate);
  return options;
}

ControlResult RunEventsUnsubscribeTool(Deps deps,
                                       const ClientContext& context,
                                       const ControlParams& params) {
  std::vector<std::string> names;
  if (params.Find("events")) {
    std::optional<std::vector<std::string>> parsed = ReadEventNames(params);
    if (!parsed) {
      return ControlResult::Error(
          "invalid_params", "events must be a list of event names");
    }
    names = std::move(*parsed);
  }
  if (!deps.server) {
    return ControlResult::Error("internal", "the control server is unavailable");
  }
  return deps.server->UnsubscribeEvents(context.connection_id,
                                        std::move(names));
}

}  // namespace ahoi::control
