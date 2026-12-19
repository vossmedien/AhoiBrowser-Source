// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_EXTENSIONS_UBO_BUNDLED_STATE_H_
#define AHOI_BROWSER_EXTENSIONS_UBO_BUNDLED_STATE_H_

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace ahoi::extensions {

// uBlock Origin Classic ships inside the app bundle and is preinstalled in
// every regular profile (V2, ADR 0013). These prefs live outside the
// `ahoi.extensions.ubo.*` namespace on purpose: uninstalling Classic clears
// that namespace (authorization and Lite migration), while the user's choice
// to remove the preinstalled copy must survive the uninstall, restarts and
// later updates. All three are local-only and never synced.
inline constexpr char kUboBundledHandledVersionPref[] =
    "ahoi.ubo_bundled.handled_version";
inline constexpr char kUboBundledUserRemovedPref[] =
    "ahoi.ubo_bundled.user_removed";
inline constexpr char kUboBundledNoticePendingPref[] =
    "ahoi.ubo_bundled.notice_pending";

void RegisterUboBundledProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

struct UboBundledInputs {
  bool classic_enabled = false;
  bool bundle_provisioned = false;
  bool user_removed = false;
  bool classic_installed = false;
  bool classic_authorized = false;
  bool former_classic_installed = false;
  // A bundled version was already handled in this profile.
  bool handled_before = false;
  // The handled version matches the bundled version currently shipped.
  bool handled_version_matches_current = false;
  // Classic is currently disabled with DISABLE_UNSUPPORTED_MANIFEST_VERSION
  // (e.g. after running a build with enable_ahoi_ubo_classic = false).
  bool classic_disabled_for_mv2 = false;
  bool new_profile = false;
};

enum class UboBundledAction {
  kNone,
  // Classic is installed and authorized; record the version as handled.
  kRecordHandled,
  // Classic was previously handled at the current bundled version, then
  // revoked and disabled for MV2 by a disabled/OSS build; verify the bundle
  // and installed copy, re-commit authorization and clear the MV2 disable
  // reason without losing user settings or silently reinstalling over another
  // copy.
  kReauthorize,
  // Install silently; no notice (a profile created by this version).
  kInstall,
  // Install silently and show the one-time notice with "Entfernen" (an
  // existing profile meeting the preinstall for the first time).
  kInstallWithNotice,
  // Another uBO Classic copy is present; never install a second one.
  kConflict,
};

// Pure decision for one start of a regular profile. The user's removal mark
// always wins; an existing profile is never given uBO without the notice,
// because its earlier removal cannot be told apart from never having had it.
UboBundledAction DecideUboBundledAction(const UboBundledInputs& inputs);

bool ReadUboBundledUserRemoved(const PrefService& prefs);
bool ReadUboBundledHandled(const PrefService& prefs);
bool ReadUboBundledHandledMatchesCurrent(const PrefService& prefs);
bool ReadUboBundledNoticePending(const PrefService& prefs);
void WriteUboBundledUserRemoved(PrefService* prefs, bool removed);
void WriteUboBundledHandled(PrefService* prefs, bool notice_pending);
void ClearUboBundledNoticePending(PrefService* prefs);

}  // namespace ahoi::extensions

#endif  // AHOI_BROWSER_EXTENSIONS_UBO_BUNDLED_STATE_H_
