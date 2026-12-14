// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/site_favicon_fetcher.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/time/time.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/referrer_policy.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/data_decoder/public/mojom/image_decoder.mojom.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/size.h"

namespace ahoi::sidebar {

namespace {

constexpr size_t kMaximumConcurrentFetches = 4;
constexpr size_t kMaximumIconBytes = 256 * 1024;
constexpr int kDecodedIconEdge = 64;
constexpr size_t kMaximumPageBytes = 256 * 1024;
constexpr size_t kMaximumDeclaredIcons = 4;
constexpr base::TimeDelta kRequestTimeout = base::Seconds(10);

std::string ToLowerAscii(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return lower;
}

// Value of `name="..."` (or single quotes / unquoted) inside one tag.
std::string_view AttributeValue(std::string_view tag,
                                std::string_view lower_tag,
                                std::string_view name) {
  size_t at = 0;
  while ((at = lower_tag.find(name, at)) != std::string_view::npos) {
    const bool starts_word =
        at == 0 || std::isspace(static_cast<unsigned char>(lower_tag[at - 1]));
    size_t pos = at + name.size();
    while (pos < tag.size() && std::isspace(static_cast<unsigned char>(tag[pos]))) {
      ++pos;
    }
    if (!starts_word || pos >= tag.size() || tag[pos] != '=') {
      at += name.size();
      continue;
    }
    ++pos;
    while (pos < tag.size() && std::isspace(static_cast<unsigned char>(tag[pos]))) {
      ++pos;
    }
    if (pos >= tag.size()) {
      return {};
    }
    const char quote = tag[pos];
    if (quote == '"' || quote == '\'') {
      const size_t end = tag.find(quote, pos + 1);
      return end == std::string_view::npos ? std::string_view()
                                           : tag.substr(pos + 1, end - pos - 1);
    }
    size_t end = pos;
    while (end < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end])) &&
           tag[end] != '>') {
      ++end;
    }
    return tag.substr(pos, end - pos);
  }
  return {};
}

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("ahoi_sidebar_site_favicon", R"(
      semantics {
        sender: "AhoiBrowser sidebar"
        description:
          "Loads the icon a website publishes at its own origin "
          "(/favicon.ico, /apple-touch-icon.png) for a sidebar row whose page "
          "has no locally stored favicon, such as a saved page or a tab from "
          "another of the user's devices. If neither path holds an image, the "
          "page itself is read once (at most 256 KiB, not rendered) for the "
          "icons it declares with <link rel=icon>, which may live on a CDN."
        trigger:
          "A sidebar row for an http(s) page, or the destination of an opt-in "
          "command bar web suggestion, is shown and the local favicon "
          "database has no icon for it. Each origin is tried once per window."
        data: "No user data. Requests carry no cookies, credentials or referrer."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting: "None; the request only reaches the row's own website and "
          "the icon host that website names."
        policy_exception_justification:
          "Icon of a page the user saved, opened elsewhere or is offered."
      })");

}  // namespace

SiteFaviconFetcher::Job::Job() = default;
SiteFaviconFetcher::Job::Job(Job&&) = default;
SiteFaviconFetcher::Job& SiteFaviconFetcher::Job::operator=(Job&&) = default;
SiteFaviconFetcher::Job::~Job() = default;

// static
std::vector<GURL> SiteFaviconFetcher::CandidateIconUrls(const GURL& page_url) {
  if (!page_url.is_valid() || !page_url.SchemeIsHTTPOrHTTPS() ||
      page_url.has_username() || page_url.has_password() ||
      page_url.HostNoBrackets().empty()) {
    return {};
  }
  const GURL origin = page_url.DeprecatedGetOriginAsURL();
  return {origin.Resolve("/favicon.ico"),
          origin.Resolve("/apple-touch-icon.png")};
}

// static
std::vector<GURL> SiteFaviconFetcher::DeclaredIconUrls(std::string_view html,
                                                       const GURL& base_url) {
  std::vector<GURL> icons;
  if (!base_url.is_valid() || !base_url.SchemeIsHTTPOrHTTPS()) {
    return icons;
  }
  const std::string lower = ToLowerAscii(html);
  size_t at = 0;
  while (icons.size() < kMaximumDeclaredIcons &&
         (at = lower.find("<link", at)) != std::string::npos) {
    const size_t end = lower.find('>', at);
    if (end == std::string::npos) {
      break;
    }
    const std::string_view tag = html.substr(at, end - at);
    const std::string_view lower_tag =
        std::string_view(lower).substr(at, end - at);
    at = end;
    const std::string rel = ToLowerAscii(AttributeValue(tag, lower_tag, "rel"));
    if (rel.find("icon") == std::string::npos ||
        rel.find("mask-icon") != std::string::npos) {
      continue;
    }
    const std::string_view href = AttributeValue(tag, lower_tag, "href");
    const GURL icon = base_url.Resolve(href);
    if (!href.empty() && icon.is_valid() && icon.SchemeIsHTTPOrHTTPS() &&
        !icon.has_username() && !icon.has_password() &&
        std::ranges::find(icons, icon) == icons.end()) {
      icons.push_back(icon);
    }
  }
  return icons;
}

SiteFaviconFetcher::SiteFaviconFetcher(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    favicon::FaviconService* favicon_service)
    : url_loader_factory_(std::move(url_loader_factory)),
      favicon_service_(favicon_service) {}

SiteFaviconFetcher::~SiteFaviconFetcher() = default;

void SiteFaviconFetcher::Fetch(const GURL& page_url, Callback callback) {
  if (!url_loader_factory_ || !callback) {
    return;
  }
  std::vector<GURL> candidates = CandidateIconUrls(page_url);
  if (candidates.empty() ||
      !attempted_origins_.insert(url::Origin::Create(page_url)).second) {
    return;
  }
  auto job = std::make_unique<Job>();
  job->page_url = page_url;
  job->candidates = std::move(candidates);
  job->callback = std::move(callback);
  queued_.push_back(std::move(job));
  StartQueuedJobs();
}

void SiteFaviconFetcher::StartQueuedJobs() {
  while (running_ < kMaximumConcurrentFetches && !queued_.empty()) {
    std::unique_ptr<Job> job = std::move(queued_.front());
    queued_.pop_front();
    ++running_;
    StartNextCandidate(std::move(job));
  }
}

void SiteFaviconFetcher::StartNextCandidate(std::unique_ptr<Job> job) {
  if (job->next_candidate >= job->candidates.size()) {
    if (!job->page_declarations_tried) {
      StartPageDeclarationFetch(std::move(job));
      return;
    }
    FinishJob();
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = job->candidates[job->next_candidate];
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->referrer_policy = net::ReferrerPolicy::NO_REFERRER;
  request->load_flags = net::LOAD_DO_NOT_SAVE_COOKIES;
  job->loader =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  job->loader->SetTimeoutDuration(kRequestTimeout);
  Job* const raw_job = job.get();
  active_.push_back(std::move(job));
  raw_job->loader->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&SiteFaviconFetcher::OnDownloaded,
                     weak_ptr_factory_.GetWeakPtr(), raw_job),
      kMaximumIconBytes);
}

void SiteFaviconFetcher::StartPageDeclarationFetch(std::unique_ptr<Job> job) {
  job->page_declarations_tried = true;
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = job->page_url.DeprecatedGetOriginAsURL();
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->referrer_policy = net::ReferrerPolicy::NO_REFERRER;
  request->load_flags = net::LOAD_DO_NOT_SAVE_COOKIES;
  job->loader =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  job->loader->SetTimeoutDuration(kRequestTimeout);
  // Pages commonly exceed the cap; the <head> with its icons comes first.
  job->loader->SetAllowPartialResults(true);
  Job* const raw_job = job.get();
  active_.push_back(std::move(job));
  raw_job->loader->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&SiteFaviconFetcher::OnPageDownloaded,
                     weak_ptr_factory_.GetWeakPtr(), raw_job),
      kMaximumPageBytes);
}

void SiteFaviconFetcher::OnPageDownloaded(Job* raw_job,
                                          std::optional<std::string> body) {
  std::unique_ptr<Job> job = TakeActive(raw_job);
  if (!job) {
    return;
  }
  const GURL final_url = job->loader->GetFinalURL();
  job->loader.reset();
  std::vector<GURL> declared;
  if (body && !body->empty()) {
    declared = DeclaredIconUrls(*body, final_url.is_valid()
                                           ? final_url
                                           : job->page_url);
  }
  job->candidates = std::move(declared);
  job->next_candidate = 0;
  StartNextCandidate(std::move(job));
}

std::unique_ptr<SiteFaviconFetcher::Job> SiteFaviconFetcher::TakeActive(
    Job* job) {
  const auto it = std::ranges::find(active_, job, &std::unique_ptr<Job>::get);
  if (it == active_.end()) {
    return nullptr;
  }
  std::unique_ptr<Job> owned = std::move(*it);
  active_.erase(it);
  return owned;
}

void SiteFaviconFetcher::OnDownloaded(Job* raw_job,
                                      std::optional<std::string> body) {
  std::unique_ptr<Job> job = TakeActive(raw_job);
  if (!job) {
    return;
  }
  const GURL icon_url = job->candidates[job->next_candidate];
  ++job->next_candidate;
  job->loader.reset();
  if (!body || body->empty()) {
    StartNextCandidate(std::move(job));
    return;
  }
  const std::string bytes = std::move(*body);
  data_decoder::DecodeImageIsolated(
      base::as_byte_span(bytes), data_decoder::mojom::ImageCodec::kDefault,
      /*shrink_to_fit=*/true, kMaximumIconBytes,
      gfx::Size(kDecodedIconEdge, kDecodedIconEdge),
      base::BindOnce(&SiteFaviconFetcher::OnDecoded,
                     weak_ptr_factory_.GetWeakPtr(), std::move(job),
                     icon_url));
}

void SiteFaviconFetcher::OnDecoded(std::unique_ptr<Job> job,
                                   const GURL& icon_url,
                                   const SkBitmap& bitmap) {
  if (bitmap.drawsNothing() || bitmap.width() <= 0 || bitmap.height() <= 0) {
    StartNextCandidate(std::move(job));
    return;
  }
  const gfx::Image image = gfx::Image::CreateFrom1xBitmap(bitmap);
  if (favicon_service_) {
    favicon_service_->SetOnDemandFavicons(job->page_url, icon_url,
                                          favicon_base::IconType::kFavicon,
                                          image, base::DoNothing());
  }
  std::move(job->callback).Run(job->page_url, image);
  FinishJob();
}

void SiteFaviconFetcher::FinishJob() {
  if (running_ > 0) {
    --running_;
  }
  StartQueuedJobs();
}

}  // namespace ahoi::sidebar
