// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_service.h"

#include <memory>
#include <string>
#include <utility>

#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/control/control_registry.h"
#include "ahoi/browser/control/control_server.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_selections.h"
#include "components/prefs/pref_service.h"
#include "components/version_info/version_info.h"

namespace ahoi::control {
namespace {

// The product identity `session.hello` and `app.info` report. It mirrors the
// helper in read_actions.cc so both surfaces cannot drift apart.
std::string ProductVersion() {
  std::string product(version_info::GetProductName());
#if defined(AHOI_DISPLAY_VERSION)
  product.append(" ");
  product.append(AHOI_DISPLAY_VERSION);
#endif
  return product;
}

}  // namespace

ControlService::ControlService() = default;

ControlService::~ControlService() {
  Stop();
}

void ControlService::StartInBackground(Profile* profile) {
  if (PrepareEndpoint(profile)) {
    server_->StartInBackground();
  }
}

bool ControlService::PrepareEndpoint(Profile* profile) {
  if (profile && profile_ != profile) {
    if (profile_) {
      // One endpoint per profile; never rebind a bound service.
      return false;
    }
    if (profile->IsOffTheRecord() || !profile->IsRegularProfile()) {
      return false;
    }
    profile_ = profile;
    // The pref is the only switch: turning it off removes the socket, turning
    // it on creates it without a restart (AC-05).
    pref_registrar_.Init(profile_->GetPrefs());
    pref_registrar_.Add(
        kControlEnabledPref,
        base::BindRepeating(&ControlService::OnControlEnabledChanged,
                            base::Unretained(this)));
  }
  if (!profile_) {
    return false;
  }
  // Enabling the surface without the settings UI (policy, scripted profile) must
  // still yield a usable token: provision exactly one read_structure token the
  // first time the endpoint starts. The plaintext goes to the keychain and is
  // never written to a pref; without a keychain copy no token stays behind.
  if (IsControlEnabled(*profile_->GetPrefs()) &&
      GetControlTokens(*profile_->GetPrefs()).empty()) {
    CreateControlToken(
        *profile_->GetPrefs(), "AhoiBrowser control",
        ScopeSet{Scope::kReadStructure},
        base::BindOnce(&ControlService::OnProvisionedTokenStored,
                       weak_factory_.GetWeakPtr()));
  }
  if (!server_) {
    server_ = std::make_unique<ControlServer>(
        profile_->GetPrefs(), profile_->GetPath(), ProductVersion(),
        std::string(version_info::GetVersionNumber()));
    // The table is built once; the server keeps it across Start()/Stop(). All
    // optional hints stay null so the registry resolves windows and profile
    // services per call instead of holding a pointer that can go away.
    server_->SetMethods(BuildMethodTable(profile_, /*browser=*/nullptr,
                                         /*session_bridge=*/nullptr,
                                         /*workspace_service=*/nullptr,
                                         server_.get()));
  }
  return true;
}

void ControlService::Stop() {
  if (server_) {
    server_->Stop();
  }
}

void ControlService::Shutdown() {
  pref_registrar_.RemoveAll();
  Stop();
}

bool ControlService::is_running() const {
  return server_ && server_->running();
}

base::FilePath ControlService::socket_path() const {
  if (server_) {
    return server_->socket_path();
  }
  return profile_ ? ControlSocketPath(profile_->GetPath()) : base::FilePath();
}

void ControlService::OnProvisionedTokenStored(const std::string& token_id,
                                              bool stored) {
  // Nobody saw this token, so the keychain holds its only plaintext. A hash
  // without it could never be presented, and because a token then exists no
  // later start would provision a usable one.
  if (!stored && profile_) {
    RevokeControlToken(*profile_->GetPrefs(), token_id);
  }
}

void ControlService::OnControlEnabledChanged() {
  if (!profile_) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  if (prefs && IsControlEnabled(*prefs)) {
    // A pref change arrives in a UI task, where blocking is forbidden.
    StartInBackground(profile_);
  } else {
    Stop();
  }
}

// static
ControlService* ControlServiceFactory::GetForProfile(Profile* profile) {
  if (!profile) {
    return nullptr;
  }
  return static_cast<ControlService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// static
ControlServiceFactory* ControlServiceFactory::GetInstance() {
  static base::NoDestructor<ControlServiceFactory> instance;
  return instance.get();
}

// No DependsOn(): the service resolves SessionBridge and WorkspaceService per
// call, so it can be created from inside SessionBridgeFactory's build without
// forming a dependency cycle. Without an ordering the destruction phase may run
// after theirs, which is why Shutdown() lets go of them.
ControlServiceFactory::ControlServiceFactory()
    : ProfileKeyedServiceFactory("AhoiControlService",
                                 ProfileSelections::BuildForRegularProfile()) {}

ControlServiceFactory::~ControlServiceFactory() = default;

std::unique_ptr<KeyedService>
ControlServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* profile = Profile::FromBrowserContext(context);
  if (!profile || profile->IsOffTheRecord() || !profile->IsRegularProfile()) {
    return nullptr;
  }
  auto service = std::make_unique<ControlService>();
  // The pref decides, so an installation with control turned off gets an idle
  // service and no socket at all. The socket is created off the UI thread:
  // this factory also runs after startup, from a window's sidebar (#98).
  service->StartInBackground(profile);
  return service;
}

}  // namespace ahoi::control
