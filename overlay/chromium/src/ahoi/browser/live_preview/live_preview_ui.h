// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_UI_H_
#define AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace ahoi::live_preview {

// chrome://ahoi-live-preview: the pictures of one tab of another Mac.
class LivePreviewUI final : public content::WebUIController {
 public:
  LivePreviewUI(content::WebUI* web_ui, const GURL& url);
  LivePreviewUI(const LivePreviewUI&) = delete;
  LivePreviewUI& operator=(const LivePreviewUI&) = delete;
  ~LivePreviewUI() override;

 private:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class LivePreviewUIConfig final
    : public content::DefaultWebUIConfig<LivePreviewUI> {
 public:
  LivePreviewUIConfig();

  // Not in private windows, where there is no Ahoi Sync.
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_UI_H_
