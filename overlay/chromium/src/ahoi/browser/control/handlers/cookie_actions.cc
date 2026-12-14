// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/cookie_actions.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/i18n/time_formatting.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "net/cookies/canonical_cookie.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "url/gurl.h"

namespace ahoi::control::cookie_actions {
namespace {

// The cookie decides the match: a host-only cookie must not be reported for a
// subdomain, which a plain suffix check would do. `IsDomainMatch` is the same
// predicate the network stack uses to decide whether to send it.
bool CookieMatchesUrl(const net::CanonicalCookie& cookie, const GURL& url) {
  const std::string_view host = url.host();
  return !host.empty() && cookie.IsDomainMatch(host);
}

// The published result shape carries no value field on purpose: a cookie value
// is a credential. Everything below reads only the metadata.
base::DictValue ToRedactedDict(const net::CanonicalCookie& cookie) {
  base::DictValue entry;
  entry.Set("name", cookie.Name());
  entry.Set("domain", cookie.Domain());
  entry.Set("path", cookie.Path());
  entry.Set("secure", cookie.SecureAttribute());
  entry.Set("httpOnly", cookie.IsHttpOnly());
  if (cookie.ExpiryDate().is_null()) {
    // A session cookie has no expiry; the schema allows null for exactly this.
    entry.Set("expiresAt", base::Value());
  } else {
    entry.Set("expiresAt", base::TimeFormatAsIso8601(cookie.ExpiryDate()));
  }
  return entry;
}

}  // namespace

void DeveloperCookies(Profile* profile,
                      content::WebContents* contents,
                      const ControlParams& params,
                      DeferredCompletion done) {
  if (!profile) {
    std::move(done).Run(ControlResult::Error("internal", "no profile"));
    return;
  }
  if (const base::Value* tab_id = params.Find("tabId");
      tab_id && !tab_id->is_string()) {
    std::move(done).Run(
        ControlResult::Error("invalid_params", "tabId must be a string"));
    return;
  }
  GURL filter;
  if (const std::string* url = params.FindString("url")) {
    filter = GURL(*url);
    if (!filter.is_valid()) {
      std::move(done).Run(
          ControlResult::Error("invalid_params", "url is not a valid URL"));
      return;
    }
  } else if (contents) {
    // Without an explicit URL the tab's committed origin decides, which is what
    // the tool's summary promises ("die Cookies des Tabs").
    filter = contents->GetLastCommittedURL();
  }
  // Without a target the filter would pass the whole jar, which is not what the
  // tool promises.
  if (!filter.is_valid()) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "name a url or a tab with a committed page"));
    return;
  }

  // A tab can live in its own website session with an isolated jar; reading the
  // profile's default partition there would report another session's metadata.
  content::StoragePartition* partition = nullptr;
  if (contents) {
    if (content::RenderFrameHost* main = contents->GetPrimaryMainFrame()) {
      partition = main->GetStoragePartition();
    }
  }
  if (!partition) {
    partition = profile->GetDefaultStoragePartition();
  }
  network::mojom::CookieManager* manager =
      partition ? partition->GetCookieManagerForBrowserProcess() : nullptr;
  if (!manager) {
    std::move(done).Run(ControlResult::Error(
        "internal", "the cookie manager is not available for this profile"));
    return;
  }

  // The mojo reply arrives on this sequence, so the completion can be captured
  // directly; nothing here blocks the UI thread while the store answers.
  manager->GetAllCookies(base::BindOnce(
      [](GURL filter, DeferredCompletion done,
         const std::vector<net::CanonicalCookie>& cookies) {
        base::ListValue listed;
        for (const net::CanonicalCookie& cookie : cookies) {
          if (!CookieMatchesUrl(cookie, filter)) {
            continue;
          }
          listed.Append(ToRedactedDict(cookie));
        }
        base::DictValue result;
        result.Set("cookies", std::move(listed));
        std::move(done).Run(ControlResult::Success(std::move(result)));
      },
      std::move(filter), std::move(done)));
}

}  // namespace ahoi::control::cookie_actions
