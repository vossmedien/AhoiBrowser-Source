// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/live_preview_ui.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/live_preview/live_preview_page.h"
#include "ahoi/browser/live_preview/live_preview_service.h"
#include "ahoi/browser/live_preview/live_preview_service_factory.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/ref_counted_memory.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/unguessable_token.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

namespace ahoi::live_preview {
namespace {

constexpr std::string_view kPicturePath = "picture.jpg?";

bool IsGerman() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

std::u16string Text(const char16_t* de, const char16_t* en) {
  return IsGerman() ? de : en;
}

base::Uuid UuidFromQuery(const GURL& url, std::string_view name) {
  std::string value;
  return net::GetValueForKeyInQuery(url, name, &value)
             ? base::Uuid::ParseLowercase(value)
             : base::Uuid();
}

bool IsOwnPath(const std::string& path) {
  return true;  // Everything under this host is served here.
}

void Serve(base::WeakPtr<LivePreviewService> service,
           const std::string& path,
           content::WebUIDataSource::GotDataCallback callback) {
  if (path.starts_with(kPicturePath)) {
    const std::vector<std::string> parts =
        base::SplitString(path.substr(kPicturePath.size()), "&",
                          base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
    std::move(callback).Run(service ? service->GetPicture(parts[0]) : nullptr);
    return;
  }
  std::string_view text;
  if (path == "app.css") {
    text = kPageCss;
  } else if (path == "app.js") {
    text = kPageScript;
  } else if (path.empty() || path.starts_with("?")) {
    text = kPageHtml;
  }
  std::move(callback).Run(
      base::MakeRefCounted<base::RefCountedString>(std::string(text)));
}

struct Message {
  std::u16string title;
  std::u16string text;
};

Message MessageFor(ViewerState state, const std::u16string& device) {
  switch (state) {
    case ViewerState::kIdle:
      return {
          Text(u"Live-Vorschau anfragen", u"Ask for a live preview"),
          base::StrCat({Text(u"Der Tab ist auf „", u"The tab is on “"), device,
                        Text(u"“ offen. Dort wird die Vorschau freigegeben.",
                             u"”. The preview is allowed there.")})};
    case ViewerState::kSearching:
      return {base::StrCat({Text(u"„", u"“"), device,
                            Text(u"“ wird gesucht", u"” is being located")}),
              Text(u"Beide Macs müssen im selben Netzwerk sein.",
                   u"Both Macs must be in the same network.")};
    case ViewerState::kAsking:
      return {Text(u"Warte auf Freigabe", u"Waiting for approval"),
              base::StrCat({Text(u"Bestätige auf „", u"Confirm on “"), device,
                            Text(u"“, dass der Tab gezeigt werden darf.",
                                 u"” that the tab may be shown.")})};
    case ViewerState::kLive:
      return {Text(u"Das erste Bild kommt gleich",
                   u"The first picture is on its way"),
              std::u16string()};
    case ViewerState::kDenied:
      return {Text(u"Nicht freigegeben", u"Not allowed"),
              base::StrCat({Text(u"Die Anfrage wurde auf „",
                                 u"The request was declined on “"),
                            device, Text(u"“ abgelehnt.", u"”.")})};
    case ViewerState::kPageGone:
      return {
          Text(u"Der Tab ist nicht mehr da", u"The tab is gone"),
          base::StrCat({Text(u"Er wurde auf „", u"It was closed on “"), device,
                        Text(u"“ geschlossen oder zeigt jetzt etwas anderes.",
                             u"” or shows something else now.")})};
    case ViewerState::kStopped:
      return {Text(u"Vorschau beendet", u"Preview ended"),
              Text(u"Du kannst sie erneut anfragen.", u"You can ask again.")};
    case ViewerState::kBusy:
      return {Text(u"Gerade belegt", u"Busy right now"),
              base::StrCat({Text(u"„", u"“"), device,
                            Text(u"“ zeigt schon einen anderen Tab.",
                                 u"” is already showing another tab.")})};
    case ViewerState::kUnreachable:
      return {base::StrCat(
                  {Text(u"„", u"“"), device,
                   Text(u"“ ist nicht erreichbar", u"” can't be reached")}),
              Text(u"Prüfe auf dem anderen Mac, ob er eingeschaltet und im "
                   u"selben Netzwerk ist und ob in den Einstellungen unter "
                   u"AhoiBrowser › Sync „Lokale Tabs auf meinen anderen Macs "
                   u"zeigen“ an ist.",
                   u"On the other Mac, check that it is on, in the same "
                   u"network, and that “Show local tabs on my other Macs” is "
                   u"on in Settings › AhoiBrowser › Sync.")};
  }
}

class LivePreviewHandler final : public content::WebUIMessageHandler {
 public:
  LivePreviewHandler(base::WeakPtr<LivePreviewService> service,
                     base::Uuid page_id,
                     base::Uuid device_id)
      : service_(std::move(service)),
        page_id_(std::move(page_id)),
        device_id_(std::move(device_id)) {}
  ~LivePreviewHandler() override { ForgetPicture(); }

  // content::WebUIMessageHandler:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "ready", base::BindRepeating(&LivePreviewHandler::OnReady,
                                     base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "ask", base::BindRepeating(&LivePreviewHandler::OnAsk,
                                   base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "stop", base::BindRepeating(&LivePreviewHandler::OnStop,
                                    base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "shown", base::BindRepeating(&LivePreviewHandler::OnShown,
                                     base::Unretained(this)));
  }
  void OnJavascriptDisallowed() override {
    viewer_.reset();
    ForgetPicture();
  }

 private:
  void OnReady(const base::ListValue& args) {
    AllowJavascript();
    if (service_ && page_id_.is_valid() && device_id_.is_valid() &&
        service_->TakeAllowedStart(page_id_, device_id_)) {
      Ask();
    } else {
      ShowState(ViewerState::kIdle);
    }
  }
  void OnAsk(const base::ListValue& args) {
    AllowJavascript();
    Ask();
  }
  void OnStop(const base::ListValue& args) {
    AllowJavascript();
    viewer_.reset();
    ForgetPicture();
    ShowState(ViewerState::kStopped);
  }
  void OnShown(const base::ListValue& args) {
    if (viewer_ && picture_open_) {
      picture_open_ = false;
      viewer_->OnPictureShown();
    }
  }

  void Ask() {
    // Unretained: the viewer is owned here and calls back only while it lives.
    viewer_ = service_ && page_id_.is_valid() && device_id_.is_valid()
                  ? service_->CreateViewer(
                        page_id_, device_id_,
                        base::BindRepeating(&LivePreviewHandler::ShowState,
                                            base::Unretained(this)),
                        base::BindRepeating(&LivePreviewHandler::ShowPicture,
                                            base::Unretained(this)))
                  : nullptr;
    if (viewer_) {
      viewer_->Start();
    } else {
      ShowState(ViewerState::kUnreachable);
    }
  }

  void ShowState(ViewerState state) {
    if (!IsJavascriptAllowed()) {
      return;
    }
    const bool live = state == ViewerState::kLive;
    const bool running = live || state == ViewerState::kSearching ||
                         state == ViewerState::kAsking;
    if (!running) {
      ForgetPicture();
    }
    std::u16string device =
        service_ ? service_->DeviceName(device_id_) : std::u16string();
    const bool known = !device.empty();
    if (!known) {
      device = Text(u"Anderer Mac", u"Other Mac");
    }
    const Message message = MessageFor(state, device);
    web_ui()->OverrideTitle(
        base::StrCat({Text(u"Live-Vorschau · ", u"Live preview · "), device}));
    CallJavascriptFunction(
        "ahoiPreview.state",
        base::DictValue()
            .Set("language", IsGerman() ? "de" : "en")
            .Set("live", live)
            .Set("status",
                 base::StrCat({live ? u"Live · " : u"", device,
                               Text(u" · Nur Ansicht", u" · View only")}))
            .Set("title", message.title)
            .Set("text", message.text)
            .Set("ask", running || !known
                            ? std::u16string()
                            : Text(u"Vorschau anfragen", u"Ask for preview"))
            .Set("stop", running ? Text(u"Beenden", u"Stop") : std::u16string())
            .Set("alt", base::StrCat({Text(u"Live-Bild des Tabs auf ",
                                           u"Live picture of the tab on "),
                                      device})));
  }

  void ShowPicture(std::vector<uint8_t> jpeg) {
    if (!IsJavascriptAllowed() || !service_) {
      return;
    }
    service_->SetPicture(
        token_, base::MakeRefCounted<base::RefCountedBytes>(std::move(jpeg)));
    picture_open_ = true;
    CallJavascriptFunction(
        "ahoiPreview.picture",
        base::Value(base::StrCat({kPicturePath, token_.ToString(), "&",
                                  base::NumberToString(++picture_number_)})));
  }

  void ForgetPicture() {
    picture_open_ = false;
    if (service_) {
      service_->SetPicture(token_, nullptr);
    }
  }

  const base::WeakPtr<LivePreviewService> service_;
  const base::Uuid page_id_;
  const base::Uuid device_id_;
  const base::UnguessableToken token_ = base::UnguessableToken::Create();
  int picture_number_ = 0;
  bool picture_open_ = false;
  std::unique_ptr<PreviewViewer> viewer_;
};

}  // namespace

LivePreviewUI::LivePreviewUI(content::WebUI* web_ui, const GURL& url)
    : content::WebUIController(web_ui) {
  Profile* const profile = Profile::FromWebUI(web_ui);
  LivePreviewService* const service =
      LivePreviewServiceFactory::GetForProfile(profile);
  base::WeakPtr<LivePreviewService> weak =
      service ? service->GetWeakPtr() : nullptr;
  content::WebUIDataSource* const source =
      content::WebUIDataSource::CreateAndAdd(profile, kPreviewHost);
  source->SetRequestFilter(base::BindRepeating(&IsOwnPath),
                           base::BindRepeating(&Serve, weak));
  web_ui->AddMessageHandler(std::make_unique<LivePreviewHandler>(
      std::move(weak), UuidFromQuery(url, "page"),
      UuidFromQuery(url, "device")));
}

LivePreviewUI::~LivePreviewUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(LivePreviewUI)

LivePreviewUIConfig::LivePreviewUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kPreviewHost) {}

bool LivePreviewUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  return LivePreviewServiceFactory::GetForProfile(
             Profile::FromBrowserContext(browser_context)) != nullptr;
}

}  // namespace ahoi::live_preview
