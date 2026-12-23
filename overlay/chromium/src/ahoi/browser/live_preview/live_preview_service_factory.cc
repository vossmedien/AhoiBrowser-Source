// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_service_factory.h"

#include "ahoi/browser/live_preview/live_preview_service.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "chrome/browser/profiles/profile.h"

namespace ahoi::live_preview {

// static
LivePreviewService* LivePreviewServiceFactory::GetForProfile(Profile* profile) {
  return static_cast<LivePreviewService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// static
LivePreviewServiceFactory* LivePreviewServiceFactory::GetInstance() {
  static base::NoDestructor<LivePreviewServiceFactory> instance;
  return instance.get();
}

LivePreviewServiceFactory::LivePreviewServiceFactory()
    : ProfileKeyedServiceFactory("AhoiLivePreviewService",
                                 ProfileSelections::BuildForRegularProfile()) {
  DependsOn(SessionBridgeFactory::GetInstance());
  DependsOn(sync::ProfileSyncServiceFactory::GetInstance());
}

LivePreviewServiceFactory::~LivePreviewServiceFactory() = default;

std::unique_ptr<KeyedService>
LivePreviewServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* const profile = Profile::FromBrowserContext(context);
  sync::ProfileSyncService* const sync =
      sync::ProfileSyncServiceFactory::GetForProfile(profile);
  SessionBridge* const session = SessionBridgeFactory::GetForProfile(profile);
  return sync && session
             ? std::make_unique<LivePreviewService>(profile, sync, session)
             : nullptr;
}

bool LivePreviewServiceFactory::ServiceIsCreatedWithBrowserContext() const {
  return true;
}

}  // namespace ahoi::live_preview
