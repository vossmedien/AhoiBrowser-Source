// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_SERVICE_H_
#define AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_SERVICE_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/live_preview/live_preview_link.h"
#include "ahoi/browser/live_preview/live_preview_protocol.h"
#include "ahoi/browser/live_preview/preview_viewer.h"
#include "ahoi/browser/live_preview/source_session.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/unguessable_token.h"
#include "base/uuid.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "url/gurl.h"

class Profile;

namespace content {
class WebContents;
}

namespace ahoi {
class SessionBridge;
}

namespace ahoi::live_preview {

inline constexpr char kPreviewHost[] = "ahoi-live-preview";

// Shows open local files of this Mac on the user's other Macs, and theirs
// here. Off until the user turns it on; every request is asked again. Reaches
// only devices with the same sync key in the same network.
class LivePreviewService final : public KeyedService,
                                 public sync::ProfileSyncService::Observer,
                                 public SourceHost {
 public:
  LivePreviewService(Profile* profile,
                     sync::ProfileSyncService* sync,
                     SessionBridge* session);
  LivePreviewService(const LivePreviewService&) = delete;
  LivePreviewService& operator=(const LivePreviewService&) = delete;
  ~LivePreviewService() override;

  // The address of the preview of a tab of another device.
  static GURL PreviewUrl(const base::Uuid& page_id,
                         const base::Uuid& device_id);

  // A click in the sidebar starts the preview once without another click. A
  // reload or a restored window asks again.
  void AllowStart(const base::Uuid& page_id, const base::Uuid& device_id);
  bool TakeAllowedStart(const base::Uuid& page_id, const base::Uuid& device_id);

  // Null while this Mac has no sync key.
  std::unique_ptr<PreviewViewer> CreateViewer(
      const base::Uuid& page_id,
      const base::Uuid& device_id,
      PreviewViewer::StateCallback on_state,
      PreviewViewer::PictureCallback on_picture);
  // Empty for an unknown or revoked device.
  std::u16string DeviceName(const base::Uuid& device_id);

  // The latest picture of an open preview page, served to that page only.
  void SetPicture(const base::UnguessableToken& page,
                  scoped_refptr<base::RefCountedMemory> jpeg);
  scoped_refptr<base::RefCountedMemory> GetPicture(const std::string& page);

  base::WeakPtr<LivePreviewService> GetWeakPtr();

  // KeyedService:
  void Shutdown() override;

  // sync::ProfileSyncService::Observer:
  void OnAhoiDeviceTabsChanged(
      const sync::DeviceTabsSnapshot& snapshot) override;
  void OnAhoiSyncStatusChanged(
      const sync::SyncTransportStatus& status) override;

  // SourceHost:
  std::optional<std::u16string> OwnDeviceName(
      const base::Uuid& device_id) override;
  std::optional<std::string> LocalDocument(const base::Uuid& page_id) override;
  bool MayAsk() override;
  void OnDeclined() override;
  bool IsRefusing() override;
  bool IsScreenLocked() override;
  std::unique_ptr<Holder> Ask(const base::Uuid& page_id,
                              const std::u16string& device_name,
                              base::OnceCallback<void(bool)> answer) override;
  std::unique_ptr<Holder> ShowNotice(const base::Uuid& page_id,
                                     const std::u16string& device_name,
                                     base::OnceClosure on_stop) override;
  std::unique_ptr<PictureFeed> Capture(const base::Uuid& page_id,
                                       PictureCallback on_picture,
                                       base::OnceClosure on_ended) override;

 private:
  void ReadKey();
  void OnKey(std::optional<LinkKey> key);
  void UpdateListener();
  void OnLink(std::unique_ptr<Link> link);
  void OnSessionDone(SourceSession* session);
  content::WebContents* FindTab(const base::Uuid& page_id) const;

  raw_ptr<Profile> profile_;
  raw_ptr<sync::ProfileSyncService> sync_;
  raw_ptr<SessionBridge> session_;
  std::optional<LinkKey> key_;
  bool reading_key_ = false;
  // The key may have changed since the reading began.
  bool read_key_again_ = false;
  base::TimeTicks refusing_until_;
  std::string service_name_;
  std::unique_ptr<LinkListener> listener_;
  std::vector<std::unique_ptr<SourceSession>> sessions_;
  base::flat_map<std::pair<base::Uuid, base::Uuid>, base::TimeTicks>
      allowed_starts_;
  base::flat_map<std::string, scoped_refptr<base::RefCountedMemory>> pictures_;
  // The announced name changes every day.
  base::RepeatingTimer rename_timer_;
  PrefChangeRegistrar prefs_;
  base::ScopedObservation<sync::ProfileSyncService,
                          sync::ProfileSyncService::Observer>
      sync_observation_{this};
  base::WeakPtrFactory<LivePreviewService> weak_factory_{this};
};

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_SERVICE_H_
