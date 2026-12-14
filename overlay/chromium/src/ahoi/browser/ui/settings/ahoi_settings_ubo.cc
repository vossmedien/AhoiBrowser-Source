// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/extensions/ubo_service.h"
#include "ahoi/browser/extensions/ubo_service_factory.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/profiles/profile.h"

// The bundled uBlock Origin of the Ahoi settings page (V2): whether this
// profile's built-in copy is active, why it is not (a rejected or missing
// app-bundle package shows here, AK6) and "uBlock Origin wiederherstellen"
// after the user removed it (AK4). The install itself stays in UboService.

namespace ahoi::settings {
namespace {

using ::ahoi::extensions::UboBundledState;
using ::ahoi::extensions::UboService;
using ::ahoi::extensions::UboServiceStatus;

std::string Text(const char* de, const char* en) {
  return std::string(base::i18n::GetConfiguredLocale().starts_with("de") ? de
                                                                         : en);
}

std::string StateKey(UboBundledState state) {
  switch (state) {
    case UboBundledState::kNotApplicable:
      return "notApplicable";
    case UboBundledState::kInstalling:
      return "installing";
    case UboBundledState::kInstalled:
      return "installed";
    case UboBundledState::kUserRemoved:
      return "userRemoved";
    case UboBundledState::kMissing:
      return "missing";
    case UboBundledState::kRejected:
      return "rejected";
    case UboBundledState::kFailed:
      return "failed";
    case UboBundledState::kConflict:
      return "conflict";
  }
  return "notApplicable";
}

std::string StateText(const UboServiceStatus& status) {
  switch (status.bundled) {
    case UboBundledState::kNotApplicable:
      return Text("Für dieses Profil nicht verfügbar.",
                  "Not available for this profile.");
    case UboBundledState::kInstalling:
      return Text("Wird aus Ahoi installiert …", "Installing from Ahoi …");
    case UboBundledState::kInstalled:
      return status.inventory.classic.enabled
                 ? Text("Aktiv, auch in privaten Fenstern.",
                        "Active, also in private windows.")
                 : Text("Installiert, aber ausgeschaltet.",
                        "Installed but turned off.");
    case UboBundledState::kUserRemoved:
      return Text("Von dir entfernt. Ahoi installiert es nicht von selbst "
                  "wieder.",
                  "Removed by you. Ahoi does not install it again by itself.");
    case UboBundledState::kMissing:
      return Text("Fehler: Das uBlock-Origin-Paket fehlt in dieser "
                  "Ahoi-Installation. Es wurde nichts installiert.",
                  "Error: the uBlock Origin package is missing from this Ahoi "
                  "installation. Nothing was installed.");
    case UboBundledState::kRejected:
      return Text("Fehler: Das uBlock-Origin-Paket in Ahoi hat die "
                  "Echtheitsprüfung nicht bestanden und wurde abgelehnt. Es "
                  "wurde nichts installiert.",
                  "Error: the uBlock Origin package in Ahoi failed its "
                  "authenticity check and was rejected. Nothing was "
                  "installed.");
    case UboBundledState::kFailed:
      return Text("Fehler: Die Installation von uBlock Origin ist "
                  "fehlgeschlagen.",
                  "Error: installing uBlock Origin failed.");
    case UboBundledState::kConflict:
      return Text("Eine andere Kopie von uBlock Origin ist installiert; Ahoi "
                  "installiert keine zweite.",
                  "Another copy of uBlock Origin is installed; Ahoi does not "
                  "install a second one.");
  }
  return std::string();
}

bool CanRestore(UboBundledState state) {
  return state == UboBundledState::kUserRemoved ||
         state == UboBundledState::kFailed ||
         state == UboBundledState::kMissing;
}

}  // namespace

UboService* AhoiSettingsHandler::BundledUboService() const {
  if (!profile_ || !profile_->IsRegularProfile() ||
      !::ahoi::extensions::IsUboClassicEnabled()) {
    return nullptr;
  }
  return ::ahoi::extensions::UboServiceFactory::GetForProfile(profile_);
}

base::DictValue AhoiSettingsHandler::BuildUboStatus() const {
  base::DictValue labels;
  labels.Set("title", Text("uBlock Origin", "uBlock Origin"));
  labels.Set("description",
             Text("Ahoi bringt uBlock Origin mit. Der Werbe- und "
                  "Trackerblocker ist in jedem Profil ab dem ersten Start "
                  "aktiv.",
                  "Ahoi ships uBlock Origin. The ad and tracker blocker is "
                  "active in every profile from the first start."));
  labels.Set("restore", Text("uBlock Origin wiederherstellen",
                             "Restore uBlock Origin"));
  labels.Set("lite", Text("uBlock Origin Lite bleibt zusätzlich installiert.",
                          "uBlock Origin Lite stays installed as well."));

  base::DictValue status;
  status.Set("labels", std::move(labels));
  UboService* service = BundledUboService();
  if (!service) {
    status.Set("available", false);
    status.Set("state", "notApplicable");
    status.Set("stateText", std::string());
    status.Set("isError", false);
    status.Set("canRestore", false);
    status.Set("liteInstalled", false);
    return status;
  }
  const UboServiceStatus& ubo = service->status();
  status.Set("available", true);
  status.Set("state", StateKey(ubo.bundled));
  status.Set("stateText", StateText(ubo));
  status.Set("isError", ubo.bundled == UboBundledState::kMissing ||
                            ubo.bundled == UboBundledState::kRejected ||
                            ubo.bundled == UboBundledState::kFailed);
  status.Set("canRestore",
             CanRestore(ubo.bundled) && !service->IsBundledInstallPending());
  status.Set("liteInstalled", ubo.inventory.lite.installed);
  status.Set("version", ubo.inventory.classic.version);
  return status;
}

void AhoiSettingsHandler::OnUboServiceStatusChanged(
    const UboServiceStatus& status) {
  if (!IsJavascriptAllowed() || !IsAuthorizedSettingsPage()) {
    return;
  }
  FireWebUIListener("ahoi-ubo-changed", base::Value(BuildUboStatus()));
}

void AhoiSettingsHandler::OnUboServiceShuttingDown(UboService* service) {
  ubo_observation_.Reset();
}

void AhoiSettingsHandler::HandleGetUboStatus(const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  UboService* service = BundledUboService();
  if (service && !ubo_observation_.IsObserving()) {
    ubo_observation_.Observe(service);
  }
  ResolveJavascriptCallback(args.front(), base::Value(BuildUboStatus()));
}

void AhoiSettingsHandler::HandleRestoreUbo(const base::ListValue& args) {
  if (args.size() != 1u || !args.front().is_string() ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  UboService* service = BundledUboService();
  if (service && CanRestore(service->status().bundled) &&
      !service->IsBundledInstallPending()) {
    service->RestoreBundledUbo();
  }
  // Answers with the state after the request; progress follows as
  // ahoi-ubo-changed.
  ResolveJavascriptCallback(args.front(), base::Value(BuildUboStatus()));
}

}  // namespace ahoi::settings
