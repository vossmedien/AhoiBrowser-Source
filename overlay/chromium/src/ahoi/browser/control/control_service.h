// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_SERVICE_H_
#define AHOI_BROWSER_CONTROL_CONTROL_SERVICE_H_

#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"

class Profile;

namespace content {

class BrowserContext;

}  // namespace content

namespace ahoi::control {

class ControlServer;

// Owns the ACP/1 endpoint of one regular profile and nothing else: no UI, no
// views, no state of its own. It creates the ControlServer, installs the method
// table from control_registry, and keeps the socket in sync with
// `ahoi.control.enabled` — the pref is the only switch.
//
// The service never resolves SessionBridge or WorkspaceService while it is
// constructed, because it is normally created from inside
// SessionBridgeFactory's own build; the registry resolves those services per
// call instead. That also keeps the control surface free of a second copy of
// any browser state.
class ControlService : public KeyedService {
 public:
  ControlService();
  ~ControlService() override;

  ControlService(const ControlService&) = delete;
  ControlService& operator=(const ControlService&) = delete;

  // Binds the service to `profile` and, when the pref allows it, creates the
  // socket on a MayBlock sequence; the endpoint accepts clients once that
  // reports back. Never blocks the calling (UI) thread, because the service is
  // also built long after startup, e.g. by a window that tab restore creates
  // (#98). Idempotent: a running or starting endpoint is left alone, and a
  // second, different profile is refused because one profile has exactly one
  // endpoint.
  void StartInBackground(Profile* profile);

  // Closes every connection and removes the socket. Safe to call repeatedly.
  void Stop();

  // True while the socket exists.
  bool is_running() const;
  // `<profil>/control.sock`, also before the endpoint was started.
  base::FilePath socket_path() const;

  ControlServer* server() { return server_.get(); }

  // KeyedService: the event bridge observes other keyed services, and this
  // factory cannot depend on them (see ControlServiceFactory). Every service
  // still exists in this phase, so the bridge detaches here, not in the
  // destructor, where they may already be gone.
  void Shutdown() override;

 private:
  // Binds the profile and readies the server without touching the socket.
  bool PrepareEndpoint(Profile* profile);
  void OnControlEnabledChanged();
  void OnProvisionedTokenStored(const std::string& token_id, bool stored);

  raw_ptr<Profile> profile_ = nullptr;
  PrefChangeRegistrar pref_registrar_;
  std::unique_ptr<ControlServer> server_;
  base::WeakPtrFactory<ControlService> weak_factory_{this};
};

// One ControlService per regular profile. The factory exists so the endpoint
// has the profile's lifetime without any global owner: the browser-side wiring
// only has to ask for the service once.
class ControlServiceFactory : public ProfileKeyedServiceFactory {
 public:
  // Creates the service for `profile` when needed and starts it. Returns null
  // for a missing or off-the-record profile.
  static ControlService* GetForProfile(Profile* profile);
  static ControlServiceFactory* GetInstance();

  ControlServiceFactory(const ControlServiceFactory&) = delete;
  ControlServiceFactory& operator=(const ControlServiceFactory&) = delete;

 private:
  friend base::NoDestructor<ControlServiceFactory>;

  ControlServiceFactory();
  ~ControlServiceFactory() override;

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_SERVICE_H_
