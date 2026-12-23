// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SETTINGS_AHOI_SETTINGS_HANDLER_H_
#define AHOI_BROWSER_UI_SETTINGS_AHOI_SETTINGS_HANDLER_H_

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/extensions/ubo_service.h"
#include "ahoi/browser/session/portable_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/ui/settings/link_routing_settings_model.h"
#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "ui/shell_dialogs/select_file_dialog.h"

class Profile;

namespace ahoi::control {
class ControlService;
}  // namespace ahoi::control

namespace ahoi::settings {

// Owns explicit Sync category consent, the security-sensitive remote-control
// bridge and a separately selected local workspace export. The WebUI never
// receives approved public-key material or raw file bytes.
class AhoiSettingsHandler final : public content::WebUIMessageHandler,
                                  public sync::ProfileSyncService::Observer,
                                  public ui::SelectFileDialog::Listener,
                                  public extensions::UboService::Observer {
 public:
  explicit AhoiSettingsHandler(Profile* profile);
  AhoiSettingsHandler(const AhoiSettingsHandler&) = delete;
  AhoiSettingsHandler& operator=(const AhoiSettingsHandler&) = delete;
  ~AhoiSettingsHandler() override;

  // content::WebUIMessageHandler:
  void RegisterMessages() override;

  // sync::ProfileSyncService::Observer:
  void OnAhoiDeviceTabsChanged(
      const sync::DeviceTabsSnapshot& snapshot) override;
  void OnAhoiSyncStatusChanged(
      const sync::SyncTransportStatus& status) override;
  void OnAhoiSharedTabSyncStateChanged(
      const sync::SharedTabSyncState& state) override;

  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;

  // extensions::UboService::Observer:
  void OnUboServiceStatusChanged(
      const extensions::UboServiceStatus& status) override;
  void OnUboServiceShuttingDown(extensions::UboService* service) override;

 private:
  bool IsAuthorizedSettingsPage();
  void HandleResetSidebarDensity(const base::ListValue& args);
  base::DictValue BuildBrowserSettingsSyncStatus(std::string_view action) const;
  void ResolveBrowserSettingsSyncStatus(base::Value callback_id,
                                        std::string_view action);
  void PushBrowserSettingsSyncStatus();
  void HandleGetBrowserSettingsSyncStatus(const base::ListValue& args);
  void HandleSetBrowserSettingsSyncEnabled(const base::ListValue& args);
  base::DictValue BuildSyncControlsStatus(std::string_view action) const;
  void ResolveSyncControlsStatus(base::Value callback_id,
                                 std::string_view action);
  void PushSyncControlsStatus();
  void HandleGetSyncControlsStatus(const base::ListValue& args);
  void HandleSyncControlAction(const base::ListValue& args);
  base::DictValue BuildRemoteControlStatus(std::string_view action) const;
  void ResolveStatus(base::Value callback_id, std::string_view action);
  void PushStatus(std::string_view action);
  void HandleGetRemoteControlStatus(const base::ListValue& args);
  void HandleSetRemoteControlEnabled(const base::ListValue& args);
  void HandleApproveRemoteControlDevice(const base::ListValue& args);
  void HandleRevokeRemoteControlDevice(const base::ListValue& args);
  void HandleGetPortableExportOptions(const base::ListValue& args);
  void HandlePreparePortableExport(const base::ListValue& args);
  void HandleSavePortableExport(const base::ListValue& args);
  void HandleOpenPortableImport(const base::ListValue& args);
  void HandleCommitPortableImport(const base::ListValue& args);
  void OnPortableExportWritten(bool success);
  struct PortableImportReadback {
    std::optional<session::PortableWorkspaceStructure> structure;
  };
  static PortableImportReadback ReadPortableImportFile(base::FilePath path);
  void OnPortableImportRead(PortableImportReadback readback);
  void OnPortableImportCommitted(base::Value callback_id,
                                 SessionBridge::PortableImportResult result);

  // Workspace routing of external links (ahoi_settings_link_routing.cc). The
  // rules live in the main Profile's `ahoi.navigation.link_routing` pref.
  Profile* LinkRoutingProfile() const;
  std::vector<LinkRoutingWorkspace> LinkRoutingWorkspaces() const;
  base::DictValue BuildLinkRoutingStatus(std::string_view action,
                                         std::string_view error) const;
  void PushLinkRoutingStatus();
  void HandleGetLinkRouting(const base::ListValue& args);
  void HandleLinkRoutingAction(const base::ListValue& args);
  void HandleResolveLinkRoutingExample(const base::ListValue& args);

  // Website groups of the open tabs (ahoi_settings_site_groups.cc).
  Profile* SiteGroupsProfile() const;
  base::DictValue BuildSiteGroupsStatus(std::string_view error) const;
  void PushSiteGroupsStatus();
  void HandleGetSiteGroups(const base::ListValue& args);
  void HandleSiteGroupsAction(const base::ListValue& args);

  // Link-Peek switches (ahoi_settings_peek.cc), stored in this page's
  // Profile next to the sidebar's context-menu toggles.
  base::DictValue BuildPeekStatus() const;
  void PushPeekStatus();
  void HandleGetPeekSettings(const base::ListValue& args);
  void HandleSetPeekSetting(const base::ListValue& args);

  // The bundled uBlock Origin (ahoi_settings_ubo.cc, V2): its state, a
  // rejected or missing package, and "wiederherstellen".
  extensions::UboService* BundledUboService() const;
  base::DictValue BuildUboStatus() const;
  void HandleGetUboStatus(const base::ListValue& args);
  void HandleRestoreUbo(const base::ListValue& args);

  // Sidebar and navigation switches (ahoi_settings_view_switches.cc), the
  // same prefs as the Space menu's "Ansicht ›".
  base::DictValue BuildViewSwitchStatus() const;
  void PushViewSwitchStatus();
  void HandleGetViewSwitches(const base::ListValue& args);
  void HandleSetViewSwitch(const base::ListValue& args);
  // Background motion level (ahoi_settings_background_motion.cc, #120).
  base::DictValue BuildBackgroundMotionStatus() const;
  void PushBackgroundMotionStatus();
  void HandleGetBackgroundMotion(const base::ListValue& args);
  void HandleSetBackgroundMotion(const base::ListValue& args);

  // Clean copied links and the command bar's calculator and `*.new`
  // shortcuts (ahoi_settings_quick_answers.cc), stored in this page's
  // Profile.
  base::DictValue BuildQuickAnswerStatus() const;
  void PushQuickAnswerStatus();
  void HandleGetQuickAnswerSettings(const base::ListValue& args);
  void HandleSetQuickAnswerSetting(const base::ListValue& args);

  // Safari handoff lists (ahoi_settings_media_handoff.cc), device-local prefs
  // of this page's Profile that the in-tab notice adds to.
  base::DictValue BuildMediaHandoffStatus() const;
  void PushMediaHandoffStatus();
  void HandleGetMediaHandoffSites(const base::ListValue& args);
  void HandleRemoveMediaHandoffSite(const base::ListValue& args);

  // Keyboard shortcut editor (ahoi_settings_shortcuts.cc). Bindings live in
  // this page's Profile.
  base::DictValue BuildShortcutStatus(std::string_view action,
                                      std::string_view error_label) const;
  void PushShortcutStatus();
  void HandleGetShortcuts(const base::ListValue& args);
  void HandleShortcutAction(const base::ListValue& args);
  void HandleSetShortcutRecording(const base::ListValue& args);
  // Pauses Ahoi's shortcuts, reserved main-menu keys and the system-wide
  // Quick Window hotkey while a key is recorded; ends by itself after 30 s.
  void SetShortcutRecording(bool active);

  // Local browser control endpoint (ACP/1). The page owns the switch, the
  // one-time token display, the scope grants and the audit view; the socket,
  // hashing and keychain writes stay in ahoi/browser/control.
  base::DictValue BuildControlStatus(std::string_view action) const;
  void PushControlStatus(std::string_view action);
  // Tells the page when the keychain refused a token it has just shown.
  void OnControlTokenStored(const std::string& token_id, bool stored);
  void HandleGetControlStatus(const base::ListValue& args);
  void HandleSetControlEnabled(const base::ListValue& args);
  void HandleSetControlSilentInstall(const base::ListValue& args);
  void HandleRotateControlToken(const base::ListValue& args);
  void HandleSetControlScope(const base::ListValue& args);
  void HandleRevokeControlToken(const base::ListValue& args);
  void HandleDisconnectControlClients(const base::ListValue& args);
  // The live endpoint of this page's Profile, or null while it is off.
  control::ControlService* ControlEndpoint() const;

  enum class PortableDialogPurpose { kNone, kExportSave, kImportOpen };

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<sync::ProfileSyncService> sync_service_ = nullptr;
  base::CallbackListSubscription bookmark_status_subscription_;
  bool observing_sync_service_ = false;
  scoped_refptr<ui::SelectFileDialog> portable_file_dialog_;
  PortableDialogPurpose portable_dialog_purpose_ = PortableDialogPurpose::kNone;
  std::string portable_export_token_;
  std::string portable_export_json_;
  bool portable_export_writing_ = false;
  bool portable_import_reading_ = false;
  bool portable_import_committing_ = false;
  std::string portable_import_token_;
  std::optional<session::PortableWorkspaceStructure> portable_import_structure_;
  std::shared_ptr<std::atomic<bool>> portable_import_lease_;
  // Observes the routing pref when this page's Profile is the main Profile,
  // so a "Für diese Website merken" choice appears without a reload.
  PrefChangeRegistrar link_routing_pref_registrar_;
  PrefChangeRegistrar site_groups_pref_registrar_;
  // Shows a Peek switch flipped in the sidebar menu without a reload.
  PrefChangeRegistrar peek_pref_registrar_;
  // Shows a sidebar switch flipped in the Space menu without a reload.
  PrefChangeRegistrar view_switch_pref_registrar_;
  PrefChangeRegistrar background_motion_pref_registrar_;
  // Shows a switch flipped in another settings tab without a reload.
  PrefChangeRegistrar quick_answer_pref_registrar_;
  // Shows a site added from the in-tab notice without a reload.
  PrefChangeRegistrar media_handoff_pref_registrar_;
  // Shows a binding changed in another settings tab without a reload.
  PrefChangeRegistrar shortcut_pref_registrar_;
  base::OneShotTimer shortcut_recording_timeout_;
  // Whether this handler suspended global shortcut handling (and so must
  // resume it); another owner's suspension is left alone.
  bool shortcut_handling_suspended_ = false;
  // Shows install progress and errors of the bundled uBO without a reload.
  base::ScopedObservation<extensions::UboService,
                          extensions::UboService::Observer>
      ubo_observation_{this};
  base::WeakPtrFactory<AhoiSettingsHandler> weak_factory_{this};
};

}  // namespace ahoi::settings

#endif  // AHOI_BROWSER_UI_SETTINGS_AHOI_SETTINGS_HANDLER_H_
