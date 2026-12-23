// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_SERVICE_FACTORY_H_
#define AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_SERVICE_FACTORY_H_

#include <memory>

#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"

class Profile;

namespace ahoi::live_preview {

class LivePreviewService;

// Regular profiles only. Null in private windows and without Ahoi Sync.
class LivePreviewServiceFactory final : public ProfileKeyedServiceFactory {
 public:
  static LivePreviewService* GetForProfile(Profile* profile);
  // Also registers the preview page.
  static LivePreviewServiceFactory* GetInstance();

  LivePreviewServiceFactory(const LivePreviewServiceFactory&) = delete;
  LivePreviewServiceFactory& operator=(const LivePreviewServiceFactory&) =
      delete;

 private:
  friend base::NoDestructor<LivePreviewServiceFactory>;

  LivePreviewServiceFactory();
  ~LivePreviewServiceFactory() override;

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
  bool ServiceIsCreatedWithBrowserContext() const override;
};

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_SERVICE_FACTORY_H_
