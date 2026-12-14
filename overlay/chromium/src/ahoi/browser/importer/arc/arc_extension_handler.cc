// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_extension_handler.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/extensions/native_extension_setup_inventory.h"
#include "ahoi/browser/extensions/native_extension_setup_operation.h"
#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/extensions/ubo_service.h"
#include "ahoi/browser/extensions/ubo_service_factory.h"
#include "ahoi/browser/sync/extension_setup_types.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"

namespace ahoi::importer::arc {
namespace {

const char* StatusName(ArcExtensionInventoryStatus status) {
  switch (status) {
    case ArcExtensionInventoryStatus::kOk:
      return "ok";
    case ArcExtensionInventoryStatus::kSourceInUse:
      return "sourceInUse";
    case ArcExtensionInventoryStatus::kUnavailable:
      return "unavailable";
    case ArcExtensionInventoryStatus::kInvalidMetadata:
      return "invalidMetadata";
  }
  return "unavailable";
}

const char* RouteName(ArcExtensionRoute route) {
  switch (route) {
    case ArcExtensionRoute::kWebStore:
      return "webStore";
    case ArcExtensionRoute::kPinnedClassic:
      return "pinnedClassic";
    case ArcExtensionRoute::kUnsupported:
      return "unsupported";
  }
  return "unsupported";
}

base::DictValue Result(const char* status) {
  return base::DictValue().Set("status", status);
}

}  // namespace

ArcExtensionHandler::ArcExtensionHandler(
    Profile* profile,
    base::RepeatingCallback<void(BrowserWindowInterface*)> show_classic_dialog)
    : profile_(profile), show_classic_dialog_(std::move(show_classic_dialog)) {}
ArcExtensionHandler::~ArcExtensionHandler() {
  RevokeInstall();
}

void ArcExtensionHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "ahoiArcExtensionDiscover",
      base::BindRepeating(&ArcExtensionHandler::HandleDiscover,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiArcExtensionInstall",
      base::BindRepeating(&ArcExtensionHandler::HandleInstall,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiArcExtensionCancel",
      base::BindRepeating(&ArcExtensionHandler::HandleCancel,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "ahoiArcExtensionClassic",
      base::BindRepeating(&ArcExtensionHandler::HandleClassic,
                          base::Unretained(this)));
}

void ArcExtensionHandler::OnJavascriptDisallowed() {
  weak_factory_.InvalidateWeakPtrs();
  RevokeInstall();
  install_callback_.reset();
  discover_callback_.reset();
  discovery_id_ = {};
  discovering_ = false;
  token_.clear();
  inventory_ = {};
  profiles_.clear();
}

bool ArcExtensionHandler::IsRegularPage() {
  return profile_ && profile_->IsRegularProfile() &&
         (inventory_.source_root.empty() ||
          (inventory_.source_root != profile_->GetPath() &&
           !inventory_.source_root.IsParent(profile_->GetPath()))) &&
         !profile_->IsOffTheRecord() && web_ui() && web_ui()->GetWebContents() &&
         web_ui()->GetWebContents()->GetBrowserContext() == profile_;
}

void ArcExtensionHandler::HandleDiscover(const base::ListValue& args) {
  if (args.size() != 2 || !args[0].is_string() || !args[1].is_list()) {
    return;
  }
  AllowJavascript();
  if (!IsRegularPage() || discovering_ || install_callback_) {
    ResolveJavascriptCallback(args[0], Result("unavailable"));
    return;
  }
  std::vector<std::string> profiles;
  for (const auto& value : args[1].GetList()) {
    if (!value.is_string() || value.GetString().size() > 64 ||
        profiles.size() >= kMaxBrowserProfileCount ||
        std::ranges::contains(profiles, value.GetString())) {
      ResolveJavascriptCallback(args[0], Result("invalidMetadata"));
      return;
    }
    profiles.push_back(value.GetString());
  }
  if (profiles.empty()) {
    ResolveJavascriptCallback(args[0], Result("unavailable"));
    return;
  }
  discovering_ = true;
  discovery_id_ = base::Uuid::GenerateRandomV4();
  discover_callback_ = args[0].Clone();
  token_.clear();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&DiscoverArcExtensionInventory, profiles),
      base::BindOnce(&ArcExtensionHandler::OnDiscovered,
                     weak_factory_.GetWeakPtr(), discovery_id_, args[0].Clone(),
                     profiles));
}

void ArcExtensionHandler::OnDiscovered(base::Uuid discovery_id,
                                       base::Value callback,
                                       std::vector<std::string> profiles,
                                       ArcExtensionInventory inventory) {
  if (discovery_id != discovery_id_ || !discover_callback_) {
    return;
  }
  discover_callback_.reset();
  discovering_ = false;
  if (!IsJavascriptAllowed() || !IsRegularPage()) {
    return;
  }
  profiles_ = std::move(profiles);
  inventory_ = std::move(inventory);
  if (!IsRegularPage()) {
    inventory_.status = ArcExtensionInventoryStatus::kUnavailable;
    inventory_.entries.clear();
    inventory_.fingerprint.clear();
    ResolveJavascriptCallback(callback, Result("unavailable"));
    return;
  }
  const auto target = ahoi::extensions::ReadNativeExtensionSetupInventory(profile_);
  base::ListValue entries;
  if (inventory_.status == ArcExtensionInventoryStatus::kOk) {
    token_ = base::Uuid::GenerateRandomV4().AsLowercaseString();
    for (const auto& entry : inventory_.entries) {
      base::ListValue source_profiles;
      for (const auto& name : entry.profiles) {
        source_profiles.Append(name);
      }
      entries.Append(base::DictValue()
                         .Set("id", entry.id)
                         .Set("name", entry.name)
                         .Set("version", entry.version)
                         .Set("profiles", std::move(source_profiles))
                         .Set("route", RouteName(entry.route))
                         .Set("unavailableReason", entry.unavailable_reason)
                         .Set("alreadyInstalled",
                              ArcExtensionIsAlreadyInstalled(
                                  entry, target.installed_extension_ids)));
    }
  }
  ResolveJavascriptCallback(
      callback,
      Result(StatusName(inventory_.status))
          .Set("token", token_)
          .Set("entries", std::move(entries))
          .Set("targetReady", target.complete)
          .Set("classicAvailable", ahoi::extensions::IsUboClassicEnabled() &&
               ahoi::extensions::GetProductionUboProductConfig()
                   .IsPinnedBootstrapProvisioned()));
}

void ArcExtensionHandler::HandleInstall(const base::ListValue& args) {
  if (args.size() != 3 || !args[0].is_string() || !args[1].is_string() ||
      !args[2].is_string()) {
    return;
  }
  AllowJavascript();
  if (!IsRegularPage() || discovering_ || install_callback_) {
    ResolveJavascriptCallback(args[0], Result("unavailable"));
    return;
  }
  const auto entry = std::ranges::find(inventory_.entries, args[2].GetString(),
                                     &ArcExtensionEntry::id);
  if (token_.empty() || args[1].GetString() != token_ ||
      entry == inventory_.entries.end() ||
      entry->route == ArcExtensionRoute::kUnsupported) {
    ResolveJavascriptCallback(args[0], Result("staleSelection"));
    return;
  }
  RevokeInstall();
  install_callback_ = args[0].Clone();
  operation_id_ = base::Uuid::GenerateRandomV4();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&DiscoverArcExtensionInventory, profiles_),
      base::BindOnce(&ArcExtensionHandler::OnRevalidated,
                     weak_factory_.GetWeakPtr(), operation_id_, entry->id));
}

void ArcExtensionHandler::OnRevalidated(base::Uuid operation_id,
                                        std::string id,
                                        ArcExtensionInventory inventory) {
  if (!install_callback_ || operation_id != operation_id_ ||
      !IsJavascriptAllowed() || !IsRegularPage()) {
    return;
  }
  if (inventory.status != ArcExtensionInventoryStatus::kOk ||
      inventory.fingerprint != inventory_.fingerprint ||
      inventory.entries != inventory_.entries) {
    FinishInstall("staleSelection");
    return;
  }
  const auto target = ahoi::extensions::ReadNativeExtensionSetupInventory(profile_);
  if (!target.complete) {
    FinishInstall("unavailable");
    return;
  }
  const auto entry = std::ranges::find(inventory_.entries, id,
                                     &ArcExtensionEntry::id);
  if (entry == inventory_.entries.end()) {
    FinishInstall("staleSelection");
    return;
  }
  switch (DecideArcExtensionTargetAction(*entry,
                                         target.installed_extension_ids)) {
    case ArcExtensionTargetAction::kAlreadyInstalled:
      FinishInstall("alreadyInstalled");
      return;  // Never enable, replace or reconfigure an existing extension.
    case ArcExtensionTargetAction::kShowClassicDialog:
      // A Lite takeover is judged by the Classic installation, so a profile with
      // Lite but without Classic opens the verified Classic dialog instead of
      // reporting "already installed" for the Lite package.
      FinishInstall(ShowClassicDialog());
      return;
    case ArcExtensionTargetAction::kStoreInstall:
      break;
    case ArcExtensionTargetAction::kUnsupported:
      FinishInstall("failed");
      return;
  }
  auto* browser = GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
      web_ui()->GetWebContents());
  if (!browser || browser->GetProfile() != profile_ || !browser->GetWindow()) {
    FinishInstall("unavailable");
    return;
  }
  authorization_ = std::make_shared<std::atomic<bool>>(true);
  ahoi::sync::ExtensionRestoreRequest request{
      .desired = {.extension_id = id,
                  .source = ahoi::sync::ExtensionInstallSource::kChromeWebStore},
      .operation_id = operation_id_,
      .revision = token_,
      .user_initiated = true,
      .authorization = base::BindRepeating(
          [](std::shared_ptr<std::atomic<bool>> authorization) {
            return authorization->load(std::memory_order_acquire);
          }, authorization_),
  };
  operation_ = ahoi::extensions::CreateNativeExtensionSetupOperation(
      profile_, browser->GetWindow()->GetNativeWindow(), std::move(request),
      base::BindOnce(&ArcExtensionHandler::OnInstalled,
                     weak_factory_.GetWeakPtr()));
  operation_->Start();
}

void ArcExtensionHandler::OnInstalled(ahoi::sync::ExtensionRestoreResult result) {
  if (!install_callback_ || result.operation_id != operation_id_ ||
      result.revision != token_) {
    return;
  }
  using Disposition = ahoi::sync::ExtensionRestoreDisposition;
  switch (result.disposition) {
    case Disposition::kApplied:
      FinishInstall("installed");
      return;
    case Disposition::kNeedsConfirmation:
    case Disposition::kCancelled:
      FinishInstall("cancelled");
      return;
    case Disposition::kBlockedByPolicy:
      FinishInstall("blockedByPolicy");
      return;
    case Disposition::kPending:
    case Disposition::kUnsupported:
    case Disposition::kFailed:
      FinishInstall("failed");
      return;
  }
}

void ArcExtensionHandler::FinishInstall(const char* status) {
  if (install_callback_) {
    auto callback = std::move(*install_callback_);
    install_callback_.reset();
    if (IsJavascriptAllowed()) {
      ResolveJavascriptCallback(callback, Result(status));
    }
  }
  // The native callback may still be on operation_'s stack; destroy that
  // completed object only on the next request/cancel/page teardown.
}

void ArcExtensionHandler::RevokeInstall() {
  if (authorization_) {
    authorization_->store(false, std::memory_order_release);
  }
  operation_id_ = {};
  operation_.reset();
  authorization_.reset();
}

void ArcExtensionHandler::HandleCancel(const base::ListValue& args) {
  if (!args.empty()) {
    return;
  }
  RevokeInstall();
  FinishInstall("cancelled");
  discovery_id_ = {};
  discovering_ = false;
  if (discover_callback_) {
    auto callback = std::move(*discover_callback_);
    discover_callback_.reset();
    if (IsJavascriptAllowed()) {
      ResolveJavascriptCallback(callback, Result("cancelled"));
    }
  }
}

const char* ArcExtensionHandler::ShowClassicDialog() {
  if (!IsRegularPage() || !show_classic_dialog_ ||
      !ahoi::extensions::IsUboClassicEnabled() ||
      !ahoi::extensions::GetProductionUboProductConfig()
           .IsPinnedBootstrapProvisioned()) {
    return "unavailable";
  }
  const auto target = ahoi::extensions::ReadNativeExtensionSetupInventory(profile_);
  if (!target.complete) {
    return "unavailable";
  }
  if (std::ranges::contains(target.installed_extension_ids,
                            ahoi::extensions::kUboClassicExtensionId)) {
    return "alreadyInstalled";
  }
  auto* browser = GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
      web_ui()->GetWebContents());
  auto* service = ahoi::extensions::UboServiceFactory::GetForProfile(profile_);
  if (!browser || browser->GetProfile() != profile_ || !browser->GetWindow() ||
      !service || service->status().one_click_install_in_progress) {
    return "unavailable";
  }
  show_classic_dialog_.Run(browser);
  return "confirmationRequired";
}

void ArcExtensionHandler::HandleClassic(const base::ListValue& args) {
  if (args.size() != 1 || !args[0].is_string()) {
    return;
  }
  AllowJavascript();
  ResolveJavascriptCallback(args[0], Result(
      discovering_ || install_callback_ ? "unavailable" : ShowClassicDialog()));
}

}  // namespace ahoi::importer::arc
