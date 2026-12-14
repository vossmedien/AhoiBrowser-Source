// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_EXTENSION_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_EXTENSION_ACTIONS_H_

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

class Profile;

namespace ahoi::control {

// WP-09 of docs/design/2026-10-29-mcp-control-surface.md: the `extension.*`
// tools of the ACP/1 control surface (AC-38 … AC-42) as UI-free free
// functions.
//
// These handlers are not a second extension truth. They call the same product
// code as the settings UI: `ExtensionRegistry`/`ExtensionRegistrar` for state,
// Chromium's management policy for permissions, and — for the only verified
// package — the shipped uBlock Origin Classic path in
// ahoi/browser/extensions (ubo_product_config, ubo_service/ubo_service_factory,
// ubo_install_coordinator with its CRX verification). No handler downloads,
// verifies or unpacks a package, and none of them can bypass the MV2 exception
// that ubo_authorization.h owns.
//
// Every function runs on the UI thread, never throws, and leaves the browser
// unchanged when it fails. Error codes come from schemas/control-tools.json:
// `invalid_params`, `not_found`, `unsupported`, `package_rejected` and
// `job_failed`. `scope_denied` is decided by the server from the token's scopes
// and is never produced here.
//
// Private profiles are refused with `unsupported`: an off-the-record extension
// registry is redirected to its original profile, so reading or mutating it
// here would cross the profile boundary the control surface must respect.

// `extension.list` (read scope). Returns
// `{"extensions":[{"id","name","version","enabled","source","location"}]}`
// in stable ID order.
//
// `source` is the product provenance: `verified_ubo_classic` for the pinned,
// locally authorized uBlock Origin Classic build, `store` for a Web Store
// install, otherwise `internal`, `external`, `policy`, `unpacked`, `component`,
// `command_line` or `unknown`. `location` is Chromium's `ManifestLocation`
// name.
// No file path, package byte or key ever leaves the process.
ControlResult List(Profile* profile);

// `extension.enable` / `extension.disable` (admin scope). Parameters:
// `extensionId` (string) and `enabled` (boolean). Unknown IDs are `not_found`;
// policy-managed, component and blocklisted extensions are `unsupported`.
//
// Enabling is limited to an ordinary user disable, exactly like Chromium's own
// enable flow: anything that needs a permission prompt stays in the UI. The
// request is announced through
// `ExtensionRegistrar::NotifyUserSettingsRequested` before the mutation, so
// Ahoi's native extension setup keeps seeing the user's intent instead of a
// silent second writer.
ControlResult SetEnabled(Profile* profile, const ControlParams& params);

// `extension.install` (admin scope). Parameters: `source`
// (`verified_ubo_classic` | `store`) and `extensionId` (required for `store`).
//
// `verified_ubo_classic` starts the shipped product path
// (`UboService::BeginPinnedBootstrapInstall`) and returns
// `{"extensionId","source","installed","requiresRestart","state"}`. The product
// path is asynchronous — download, complete-CRX SHA-256, CRX3 proof, fixed
// ID, manifest version, Chromium's own permission prompt and the atomic
// authorization commit all run inside it — so a successful call normally
// reports `installed:false` with a `state` such as `downloading_package`, and a
// later `extension.list` reports the extension as enabled. A rejected package
// is reported as `package_rejected`; that verdict is produced by the product
// verifier, never by this handler.
//
// `store` installs stay in Chromium's interactive Web Store flow
// (`WebstoreInstallWithPrompt` with a user gesture and a native window) and are
// therefore `unsupported` here.
ControlResult Install(Profile* profile, const ControlParams& params);

// The registered `extension.install` entry. With `confirm:true` and the user's
// settings opt-in (`IsSilentExtensionInstallAllowed`) it installs without
// Chromium's permission prompt: `verified_ubo_classic` through the unchanged
// verified product path, `store` through Chromium's Web Store update endpoint
// with mandatory Web Store publisher proof (`InstallWebstoreExtensionSilently`),
// answering once the extension is installed. Every other call answers exactly
// like Install(). Results carry `silent`.
void InstallDeferred(Profile* profile,
                     const ControlParams& params,
                     DeferredCompletion done);

// `extension.uninstall` (admin scope). Parameters: `extensionId` and
// `confirm: true`; without a confirmed request the state stays unchanged
// (`invalid_params`). Unknown IDs are `not_found`, policy-managed and component
// extensions are `unsupported`. Chromium reports the removal through its normal
// user-initiated uninstall path, which also clears Ahoi's uBO authorization.
ControlResult Uninstall(Profile* profile, const ControlParams& params);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_EXTENSION_ACTIONS_H_
