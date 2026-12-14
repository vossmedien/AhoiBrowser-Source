// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SITE_FAVICON_FETCHER_H_
#define AHOI_BROWSER_UI_SIDEBAR_SITE_FAVICON_FETCHER_H_

#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"
#include "url/origin.h"

class SkBitmap;

namespace favicon {
class FaviconService;
}

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace ahoi::sidebar {

// Loads the icon a site publishes itself when the local favicon database has
// none, for example for a saved page or another device's tab that was never
// opened on this Mac. The request carries no cookies, credentials or
// referrer and never goes to a third-party icon service. A found icon is
// stored as an on-demand favicon, so the next lookup is local.
class SiteFaviconFetcher {
 public:
  using Callback = base::OnceCallback<void(const GURL& page_url,
                                           const gfx::Image& image)>;

  // Icon paths tried at the page's origin, in order.
  static std::vector<GURL> CandidateIconUrls(const GURL& page_url);
  // Icons declared by <link rel="icon"|"shortcut icon"|"apple-touch-icon">
  // in `html`, resolved against `base_url` (http/https only, at most 4).
  static std::vector<GURL> DeclaredIconUrls(std::string_view html,
                                            const GURL& base_url);

  SiteFaviconFetcher(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      favicon::FaviconService* favicon_service);
  SiteFaviconFetcher(const SiteFaviconFetcher&) = delete;
  SiteFaviconFetcher& operator=(const SiteFaviconFetcher&) = delete;
  ~SiteFaviconFetcher();

  // Each origin is tried at most once per fetcher. `callback` only runs when
  // an icon was found.
  void Fetch(const GURL& page_url, Callback callback);

 private:
  struct Job {
    Job();
    Job(Job&&);
    Job& operator=(Job&&);
    ~Job();

    GURL page_url;
    std::vector<GURL> candidates;
    size_t next_candidate = 0;
    // Last resort after the fixed paths: the icons the page itself declares
    // (redirects to another domain or a CDN, e.g. .de -> .com).
    bool page_declarations_tried = false;
    Callback callback;
    std::unique_ptr<network::SimpleURLLoader> loader;
  };

  void StartQueuedJobs();
  void StartNextCandidate(std::unique_ptr<Job> job);
  void OnDownloaded(Job* job, std::optional<std::string> body);
  void OnDecoded(std::unique_ptr<Job> job,
                 const GURL& icon_url,
                 const SkBitmap& bitmap);
  std::unique_ptr<Job> TakeActive(Job* job);
  void FinishJob();
  void StartPageDeclarationFetch(std::unique_ptr<Job> job);
  void OnPageDownloaded(Job* raw_job, std::optional<std::string> body);

  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  raw_ptr<favicon::FaviconService> favicon_service_;
  std::set<url::Origin> attempted_origins_;
  std::deque<std::unique_ptr<Job>> queued_;
  std::vector<std::unique_ptr<Job>> active_;
  size_t running_ = 0;
  base::WeakPtrFactory<SiteFaviconFetcher> weak_ptr_factory_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SITE_FAVICON_FETCHER_H_
