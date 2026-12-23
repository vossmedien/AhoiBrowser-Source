// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_service.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/live_preview/source_consent.h"
#include "ahoi/browser/live_preview/tab_picture_capturer.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/profile_sync_prefs.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "ui/base/idle/idle.h"

namespace ahoi::live_preview {
namespace {

constexpr size_t kMaxSessions = 4;
constexpr base::TimeDelta kRenameCheckInterval = base::Minutes(10);
constexpr base::TimeDelta kAllowedStartLifetime = base::Seconds(30);
constexpr base::TimeDelta kRefusalAfterDecline = base::Seconds(30);

class TabFeed final : public PictureFeed {
 public:
  TabFeed(content::WebContents* contents,
          SourceHost::PictureCallback on_picture,
          base::OnceClosure on_ended)
      : capturer_(contents, std::move(on_picture), std::move(on_ended)) {
    capturer_.Start();
  }

  void OnPictureShown() override { capturer_.OnPictureShown(); }

 private:
  TabPictureCapturer capturer_;
};

}  // namespace

LivePreviewService::LivePreviewService(Profile* profile,
                                       sync::ProfileSyncService* sync,
                                       SessionBridge* session)
    : profile_(profile), sync_(sync), session_(session) {
  prefs_.Init(profile_->GetPrefs());
  prefs_.Add(sync::kLivePreviewEnabledPref,
             base::BindRepeating(&LivePreviewService::UpdateListener,
                                 base::Unretained(this)));
  sync_observation_.Observe(sync_);
  ReadKey();
}

LivePreviewService::~LivePreviewService() = default;

// static
GURL LivePreviewService::PreviewUrl(const base::Uuid& page_id,
                                    const base::Uuid& device_id) {
  return GURL(base::StrCat({content::kChromeUIScheme, "://", kPreviewHost,
                            "/?page=", page_id.AsLowercaseString(),
                            "&device=", device_id.AsLowercaseString()}));
}

void LivePreviewService::AllowStart(const base::Uuid& page_id,
                                    const base::Uuid& device_id) {
  allowed_starts_[{page_id, device_id}] = base::TimeTicks::Now();
}

bool LivePreviewService::TakeAllowedStart(const base::Uuid& page_id,
                                          const base::Uuid& device_id) {
  const auto found = allowed_starts_.find({page_id, device_id});
  if (found == allowed_starts_.end()) {
    return false;
  }
  const bool fresh =
      base::TimeTicks::Now() - found->second < kAllowedStartLifetime;
  allowed_starts_.erase(found);
  return fresh;
}

std::unique_ptr<PreviewViewer> LivePreviewService::CreateViewer(
    const base::Uuid& page_id,
    const base::Uuid& device_id,
    PreviewViewer::StateCallback on_state,
    PreviewViewer::PictureCallback on_picture) {
  if (!key_ || !sync_ || !OwnDeviceName(device_id)) {
    return nullptr;
  }
  return std::make_unique<PreviewViewer>(
      *key_, device_id,
      Request{.page_id = page_id, .viewer_device_id = sync_->local_device_id()},
      base::BindRepeating(&SearchForLink, *key_), std::move(on_state),
      std::move(on_picture));
}

std::u16string LivePreviewService::DeviceName(const base::Uuid& device_id) {
  return OwnDeviceName(device_id).value_or(std::u16string());
}

void LivePreviewService::SetPicture(
    const base::UnguessableToken& page,
    scoped_refptr<base::RefCountedMemory> jpeg) {
  if (jpeg) {
    pictures_[page.ToString()] = std::move(jpeg);
  } else {
    pictures_.erase(page.ToString());
  }
}

scoped_refptr<base::RefCountedMemory> LivePreviewService::GetPicture(
    const std::string& page) {
  const auto found = pictures_.find(page);
  return found == pictures_.end() ? nullptr : found->second;
}

base::WeakPtr<LivePreviewService> LivePreviewService::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

void LivePreviewService::Shutdown() {
  weak_factory_.InvalidateWeakPtrs();
  listener_.reset();
  sessions_.clear();
  pictures_.clear();
  rename_timer_.Stop();
  prefs_.Reset();
  sync_observation_.Reset();
  key_.reset();
  session_ = nullptr;
  sync_ = nullptr;
  profile_ = nullptr;
}

void LivePreviewService::OnAhoiDeviceTabsChanged(
    const sync::DeviceTabsSnapshot& snapshot) {
  for (const auto& session : sessions_) {
    session->Recheck();
  }
  if (!key_) {
    ReadKey();
  }
}

void LivePreviewService::OnAhoiSyncStatusChanged(
    const sync::SyncTransportStatus& status) {
  ReadKey();
}

std::optional<std::u16string> LivePreviewService::OwnDeviceName(
    const base::Uuid& device_id) {
  if (!sync_ || device_id == sync_->local_device_id()) {
    return std::nullopt;
  }
  const std::vector<sync::DeviceRecord>& devices = sync_->snapshot().devices;
  const auto device =
      std::ranges::find(devices, device_id, &sync::DeviceRecord::id);
  if (device == devices.end() || device->retired || device->tombstone) {
    return std::nullopt;
  }
  return base::UTF8ToUTF16(device->display_name);
}

std::optional<std::string> LivePreviewService::LocalDocument(
    const base::Uuid& page_id) {
  content::WebContents* const contents = FindTab(page_id);
  if (!contents || contents->IsBeingDestroyed() || contents->IsCrashed()) {
    return std::nullopt;
  }
  const GURL& url = contents->GetLastCommittedURL();
  // The listing of a folder shows its path and the names of other files.
  if (!url.SchemeIsFile() || url.path().ends_with('/')) {
    return std::nullopt;
  }
  return url.GetWithoutRef().spec();
}

bool LivePreviewService::MayAsk() {
  return std::ranges::none_of(sessions_, &SourceSession::active);
}

void LivePreviewService::OnDeclined() {
  refusing_until_ = base::TimeTicks::Now() + kRefusalAfterDecline;
}

bool LivePreviewService::IsRefusing() {
  return base::TimeTicks::Now() < refusing_until_;
}

bool LivePreviewService::IsScreenLocked() {
  return ui::CheckIdleStateIsLocked();
}

std::unique_ptr<Holder> LivePreviewService::Ask(
    const base::Uuid& page_id,
    const std::u16string& device_name,
    base::OnceCallback<void(bool)> answer) {
  return AskToShowTab(FindTab(page_id), device_name, std::move(answer));
}

std::unique_ptr<Holder> LivePreviewService::ShowNotice(
    const base::Uuid& page_id,
    const std::u16string& device_name,
    base::OnceClosure on_stop) {
  return ShowTabIsShown(FindTab(page_id), device_name, std::move(on_stop));
}

std::unique_ptr<PictureFeed> LivePreviewService::Capture(
    const base::Uuid& page_id,
    PictureCallback on_picture,
    base::OnceClosure on_ended) {
  return std::make_unique<TabFeed>(FindTab(page_id), std::move(on_picture),
                                   std::move(on_ended));
}

void LivePreviewService::ReadKey() {
  if (!sync_) {
    return;
  }
  if (reading_key_) {
    read_key_again_ = true;
    return;
  }
  reading_key_ = true;
  sync_->ReadDeviceLinkKey(
      base::BindOnce(&LivePreviewService::OnKey, weak_factory_.GetWeakPtr()));
}

void LivePreviewService::OnKey(std::optional<LinkKey> key) {
  reading_key_ = false;
  if (std::exchange(read_key_again_, false)) {
    ReadKey();
    return;
  }
  if (key_ == key) {
    return;
  }
  key_ = key;
  listener_.reset();
  service_name_.clear();
  UpdateListener();
}

void LivePreviewService::UpdateListener() {
  if (!key_ || !sync_ ||
      !profile_->GetPrefs()->GetBoolean(sync::kLivePreviewEnabledPref)) {
    listener_.reset();
    service_name_.clear();
    rename_timer_.Stop();
    // Turning the feature off ends what is being shown right now.
    std::vector<SourceSession*> open;
    for (const auto& session : sessions_) {
      open.push_back(session.get());
    }
    for (SourceSession* session : open) {
      session->Stop();
    }
    return;
  }
  std::string name =
      ServiceName(*key_, sync_->local_device_id(), base::Time::Now());
  if (listener_ && name == service_name_) {
    return;
  }
  service_name_ = std::move(name);
  listener_.reset();
  listener_ = ListenForLinks(*key_, service_name_,
                             base::BindRepeating(&LivePreviewService::OnLink,
                                                 weak_factory_.GetWeakPtr()));
  if (!rename_timer_.IsRunning()) {
    rename_timer_.Start(FROM_HERE, kRenameCheckInterval,
                        base::BindRepeating(&LivePreviewService::UpdateListener,
                                            base::Unretained(this)));
  }
}

void LivePreviewService::OnLink(std::unique_ptr<Link> link) {
  if (sessions_.size() >= kMaxSessions) {
    return;
  }
  sessions_.push_back(std::make_unique<SourceSession>(
      std::move(link), *this,
      base::BindOnce(&LivePreviewService::OnSessionDone,
                     weak_factory_.GetWeakPtr())));
  sessions_.back()->Start();
}

void LivePreviewService::OnSessionDone(SourceSession* session) {
  std::erase_if(sessions_, [session](const auto& candidate) {
    return candidate.get() == session;
  });
}

content::WebContents* LivePreviewService::FindTab(
    const base::Uuid& page_id) const {
  tabs::TabInterface* const tab =
      session_ ? session_->FindTabByTreeNodeId(page_id) : nullptr;
  return tab ? tab->GetContents() : nullptr;
}

}  // namespace ahoi::live_preview
