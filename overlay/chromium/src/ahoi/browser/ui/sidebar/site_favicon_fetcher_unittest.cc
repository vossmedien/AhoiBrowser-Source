// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/site_favicon_fetcher.h"

#include <vector>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

TEST(SiteFaviconFetcherTest, AsksOnlyThePagesOwnOrigin) {
  const std::vector<GURL> candidates = SiteFaviconFetcher::CandidateIconUrls(
      GURL("https://www.example.test:8443/deep/page?q=secret#frag"));
  ASSERT_EQ(2u, candidates.size());
  EXPECT_EQ(GURL("https://www.example.test:8443/favicon.ico"), candidates[0]);
  EXPECT_EQ(GURL("https://www.example.test:8443/apple-touch-icon.png"),
            candidates[1]);
}

TEST(SiteFaviconFetcherTest, RefusesNonWebAndCredentialedPages) {
  EXPECT_TRUE(SiteFaviconFetcher::CandidateIconUrls(GURL("chrome://newtab/"))
                  .empty());
  EXPECT_TRUE(
      SiteFaviconFetcher::CandidateIconUrls(GURL("file:///tmp/page.html"))
          .empty());
  EXPECT_TRUE(SiteFaviconFetcher::CandidateIconUrls(
                  GURL("https://user:pass@example.test/"))
                  .empty());
  EXPECT_TRUE(SiteFaviconFetcher::CandidateIconUrls(GURL()).empty());
}

TEST(SiteFaviconFetcherTest, ReadsIconsThePageDeclares) {
  const std::vector<GURL> icons = SiteFaviconFetcher::DeclaredIconUrls(
      R"html(<html><head><LINK href="https://cdn.example.test/a/apple.png"
           rel="apple-touch-icon" sizes="180x180">
         <link rel='mask-icon' href='/mask.svg'>
         <link rel=stylesheet href=/style.css>
         <link rel="shortcut icon" href="/img/favicon-48.png">
         <link rel="icon" href="javascript:alert(1)"></head>)html",
      GURL("https://www.example.test/start"));
  ASSERT_EQ(2u, icons.size());
  EXPECT_EQ(GURL("https://cdn.example.test/a/apple.png"), icons[0]);
  EXPECT_EQ(GURL("https://www.example.test/img/favicon-48.png"), icons[1]);
}

TEST(SiteFaviconFetcherTest, DeclaredIconsNeedAWebBase) {
  EXPECT_TRUE(SiteFaviconFetcher::DeclaredIconUrls(
                  R"(<link rel="icon" href="/f.png">)", GURL("file:///x.html"))
                  .empty());
  EXPECT_TRUE(SiteFaviconFetcher::DeclaredIconUrls("<link rel=icon", GURL(
                  "https://example.test/")).empty());
}

}  // namespace
}  // namespace ahoi::sidebar
