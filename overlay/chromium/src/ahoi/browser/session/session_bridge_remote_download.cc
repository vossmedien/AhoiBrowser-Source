// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/session_bridge.h"

#include <utility>

#include "ahoi/browser/session/remote_download_confirmation.h"
#include "ahoi/browser/sync/profile_sync_ui_bridge.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/download/public/common/download_interrupt_reasons.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/download_request_utils.h"
#include "content/public/browser/web_contents.h"
#include "net/traffic_annotation/network_traffic_annotation.h"

namespace ahoi {
namespace {

const net::NetworkTrafficAnnotationTag kRemoteDownloadTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation(
        "ahoi_remote_download",
        R"(
          semantics {
            sender: "AhoiBrowser remote download"
            description:
              "Downloads a web URL only after a locally confirmed, signed "
              "remote request from another approved AhoiBrowser device."
            trigger:
              "The user selects Download in the window-modal request dialog."
            data: "The requested HTTP or HTTPS URL and ordinary profile cookies."
            destination: OTHER
          }
          policy {
            cookies_allowed: YES
            setting:
              "This feature is enabled only for an approved remote-control "
              "device and every download requires local confirmation."
            policy_exception_justification: "Not implemented."
          })");

void CompleteRemoteDownloadStart(base::OnceCallback<void(bool)> completion,
                                 download::DownloadItem* item,
                                 download::DownloadInterruptReason reason) {
  std::move(completion).Run(
      item && reason == download::DOWNLOAD_INTERRUPT_REASON_NONE);
}

}  // namespace

void SessionBridge::ConfirmRemoteDownloadFromCommand(
    const GURL& url,
    base::RepeatingCallback<bool()> authorization,
    base::OnceCallback<void(bool)> completion) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!tab_tree_ready_ || shutting_down_ || !profile_ ||
      profile_->IsOffTheRecord() || !profile_->IsRegularProfile() ||
      windows_.empty() || !sync::IsRemoteDownloadDestinationAllowed(url)) {
    std::move(completion).Run(false);
    return;
  }
  BrowserWindowInterface* browser = windows_.begin()->first;
  const auto browser_weak = browser->GetWeakPtr();
  const auto bridge_weak = weak_ptr_factory_.GetWeakPtr();
  // The callback is invoked only after the user chooses Download. Policy,
  // signature and expiry are deliberately rechecked at that instant.
  session::ShowRemoteDownloadConfirmation(
      browser, url,
      base::BindOnce(
          [](base::WeakPtr<SessionBridge> bridge,
             base::WeakPtr<BrowserWindowInterface> browser, GURL url,
             base::RepeatingCallback<bool()> authorization,
             base::OnceCallback<void(bool)> completion, bool accepted) {
            if (!accepted || !bridge || !browser) {
              std::move(completion).Run(false);
              return;
            }
            DCHECK_CALLED_ON_VALID_SEQUENCE(bridge->sequence_checker_);
            if (bridge->shutting_down_ || browser->IsDeleteScheduled() ||
                !authorization.Run()) {
              std::move(completion).Run(false);
              return;
            }
            TabStripModel* tab_strip = browser->GetTabStripModel();
            content::WebContents* contents =
                tab_strip ? tab_strip->GetActiveWebContents() : nullptr;
            content::DownloadManager* download_manager =
                bridge->profile_->GetDownloadManager();
            if (!contents ||
                contents->GetBrowserContext() != bridge->profile_ ||
                !download_manager) {
              std::move(completion).Run(false);
              return;
            }
            // This is a real profile download tied to the active regular
            // frame; it never becomes a navigation or a newly opened tab.
            auto params =
                content::DownloadRequestUtils::CreateDownloadForWebContentsMainFrame(
                    contents, url, kRemoteDownloadTrafficAnnotation);
            params->set_content_initiated(false);
            params->set_callback(base::BindOnce(
                &CompleteRemoteDownloadStart, std::move(completion)));
            download_manager->DownloadUrl(std::move(params));
          },
          bridge_weak, browser_weak, url, std::move(authorization),
          std::move(completion)));
}

}  // namespace ahoi
