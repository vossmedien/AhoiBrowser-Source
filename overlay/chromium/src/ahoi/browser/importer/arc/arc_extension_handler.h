// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_IMPORTER_ARC_ARC_EXTENSION_HANDLER_H_
#define AHOI_BROWSER_IMPORTER_ARC_ARC_EXTENSION_HANDLER_H_

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/importer/arc/arc_extension_inventory.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"
#include "base/values.h"
#include "content/public/browser/web_ui_message_handler.h"

class Profile;
class BrowserWindowInterface;
namespace ahoi::extensions {
class NativeExtensionSetupOperation;
}
namespace ahoi::sync {
struct ExtensionRestoreResult;
}

namespace ahoi::importer::arc {

// Owns only the page's explicit installation lease. Arc's ordinary sidebar /
// history transaction and both browsers' extension storage remain untouched.
class ArcExtensionHandler : public content::WebUIMessageHandler {
 public:
  ArcExtensionHandler(
      Profile* profile,
      base::RepeatingCallback<void(BrowserWindowInterface*)> show_classic_dialog);
  ~ArcExtensionHandler() override;
  void RegisterMessages() override;
  void OnJavascriptDisallowed() override;

 private:
  void HandleDiscover(const base::ListValue& args);
  void HandleInstall(const base::ListValue& args);
  void HandleCancel(const base::ListValue& args);
  void HandleClassic(const base::ListValue& args);
  void OnDiscovered(base::Uuid discovery_id,
                    base::Value callback,
                    std::vector<std::string> profiles,
                    ArcExtensionInventory inventory);
  void OnRevalidated(base::Uuid operation_id,
                     std::string id,
                     ArcExtensionInventory inventory);
  void OnInstalled(ahoi::sync::ExtensionRestoreResult result);
  void FinishInstall(const char* status);
  void RevokeInstall();
  const char* ShowClassicDialog();
  bool IsRegularPage();

  raw_ptr<Profile> profile_;
  const base::RepeatingCallback<void(BrowserWindowInterface*)> show_classic_dialog_;
  bool discovering_ = false;
  base::Uuid discovery_id_;
  std::optional<base::Value> discover_callback_;
  std::vector<std::string> profiles_;
  ArcExtensionInventory inventory_;
  std::string token_;
  std::optional<base::Value> install_callback_;
  base::Uuid operation_id_;
  std::shared_ptr<std::atomic<bool>> authorization_;
  std::unique_ptr<ahoi::extensions::NativeExtensionSetupOperation> operation_;
  base::WeakPtrFactory<ArcExtensionHandler> weak_factory_{this};
};

}  // namespace ahoi::importer::arc

#endif  // AHOI_BROWSER_IMPORTER_ARC_ARC_EXTENSION_HANDLER_H_
