// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::media_handoff {
namespace {

TEST(MediaHandoffPolicyTest, RejectsNonWebAddresses) {
  for (const char* input : {"", "not a URL", "file:///tmp/video.mp4",
                            "javascript:alert(1)", "data:text/html,hello",
                            "chrome://settings", "about:blank",
                            "https://", "ftp://example.test/video"}) {
    EXPECT_FALSE(SanitizePageURL(GURL(input))) << input;
  }
}

TEST(MediaHandoffPolicyTest, RemovesUserinfoWithoutChangingPageTarget) {
  for (const char* input : {
           "https://user:password@example.test/watch?id=12#t=4",
           "https://user@example.test/watch?id=12#t=4",
           "https://:password@example.test/watch?id=12#t=4",
           "https://u%40name:p%3Ass@example.test/watch?id=12#t=4"}) {
    const auto result = SanitizePageURL(GURL(input));
    ASSERT_TRUE(result);
    EXPECT_EQ("https://example.test/watch?id=12#t=4", result->spec());
    EXPECT_FALSE(result->has_username());
    EXPECT_FALSE(result->has_password());
  }
}

TEST(MediaHandoffPolicyTest, PreservesHTTPAndHTTPSAddressesAndSource) {
  for (const char* input : {"http://example.test:8080/a%2Fb?q=x%26y#part",
                            "https://[::1]:8443/watch?x=1&x=2#t=20"}) {
    const GURL source(input);
    const auto result = SanitizePageURL(source);
    ASSERT_TRUE(result);
    EXPECT_EQ(source, *result);
    EXPECT_EQ(input, source.spec());
    EXPECT_EQ(result, SanitizePageURL(*result));
  }
}

TEST(MediaHandoffPolicyTest, KnowsListedServicesAndTheirSubdomains) {
  for (const char* input :
       {"https://www.netflix.com/", "https://netflix.com/browse",
        "https://www.disneyplus.com/de-de", "https://www.primevideo.com/",
        "https://open.spotify.com/track/1", "https://tv.apple.com/de",
        "https://play.max.com/", "https://www.paramountplus.com/",
        "https://www.dazn.com/de-DE/home", "http://www.netflix.com/"}) {
    EXPECT_TRUE(IsKnownDrmService(GURL(input))) << input;
  }
  for (const char* input :
       {"https://www.apple.com/", "https://spotify.com/", "https://www.youtube.com/",
        "https://notnetflix.com/", "https://netflix.com.example.test/",
        "file:///netflix.com", "chrome://netflix.com", "not a URL"}) {
    EXPECT_FALSE(IsKnownDrmService(GURL(input))) << input;
  }
}

TEST(MediaHandoffPolicyTest, SiteIsTheServiceEntryOrRegistrableDomain) {
  EXPECT_EQ("netflix.com", SiteForURL(GURL("https://www.netflix.com/browse")));
  EXPECT_EQ("tv.apple.com", SiteForURL(GURL("https://tv.apple.com/de/show")));
  EXPECT_EQ("open.spotify.com",
            SiteForURL(GURL("https://open.spotify.com/album/1")));
  EXPECT_EQ("example.co.uk", SiteForURL(GURL("https://a.b.EXAMPLE.co.uk/x")));
  EXPECT_EQ("127.0.0.1", SiteForURL(GURL("http://127.0.0.1:8765/h264.html")));
  EXPECT_EQ("localhost", SiteForURL(GURL("http://localhost/")));
  EXPECT_EQ("", SiteForURL(GURL("file:///tmp/a.mp4")));
  EXPECT_EQ("", SiteForURL(GURL("about:blank")));
}

TEST(MediaHandoffPolicyTest, KnowsTheAppleStoreCheckoutPaths) {
  for (const char* input : {
           "https://secure.store.apple.com/shop/signIn",
           "https://secure6.store.apple.com/de/shop/signIn?ssi=1AAABx",
           "https://secure7.store.apple.com/uk/shop/signIn?ssi=1AAABx",
           "https://secure7.store.apple.com/de/shop/signInx?_a=guestLogin",
           "https://secure1.store.apple.com/shop/checkout?_s=Shipping-init",
           "https://secure2.store.apple.com/ca/fr/shop/checkout/start",
           "https://secure6.store.apple.com/DE/Shop/SIGNIN",
           "https://secure6.store.apple.com/shop/541",
           "https://secure6.store.apple.com/shop/go/404"}) {
    EXPECT_TRUE(IsAppleStoreCheckout(GURL(input), 0)) << input;
    EXPECT_TRUE(IsAppleStoreCheckout(GURL(input), 200)) << input;
    // The checkout is not a DRM service and keeps the apple.com site.
    EXPECT_FALSE(IsKnownDrmService(GURL(input))) << input;
    EXPECT_EQ("apple.com", SiteForURL(GURL(input))) << input;
  }
}

TEST(MediaHandoffPolicyTest, SuccessfulApplePayAndGuestCheckoutStayInAhoi) {
  const GURL sign_in("https://secure7.store.apple.com/de/shop/signIn");
  const GURL guest("https://secure7.store.apple.com/de/shop/checkout");
  const GURL pay("https://secure7.store.apple.com/de/shop/apw/checkout");
  for (const auto& url : {sign_in, guest, pay}) {
    EXPECT_TRUE(IsAppleStoreCheckout(url, 200));
    EXPECT_FALSE(ShouldOfferAppleStoreHandoff(url, 200, {sign_in, url}));
    EXPECT_FALSE(ShouldOfferAppleStoreHandoff(url, 0, {}));
    EXPECT_TRUE(ShouldOfferAppleStoreHandoff(url, 541, {}));
    EXPECT_TRUE(ShouldOfferAppleStoreHandoff(url, 404, {}));
  }
}

TEST(MediaHandoffPolicyTest, OnlyOffersSafariForStoreCheckoutErrors) {
  const GURL rejected("https://secure6.store.apple.com/de/shop/541");
  const GURL redirect("https://secure6.store.apple.com/de/shop/go/404");
  const GURL missing("https://www.apple.com/de/shop/404");
  const GURL bag("https://www.apple.com/de/shop/bag");
  EXPECT_TRUE(ShouldOfferAppleStoreHandoff(rejected, 200, {}));
  EXPECT_TRUE(ShouldOfferAppleStoreHandoff(redirect, 200, {}));
  EXPECT_TRUE(ShouldOfferAppleStoreHandoff(missing, 200, {redirect, missing}));
  EXPECT_FALSE(ShouldOfferAppleStoreHandoff(missing, 404, {bag, missing}));
  EXPECT_FALSE(ShouldOfferAppleStoreHandoff(bag, 200, {redirect, bag}));
  EXPECT_FALSE(ShouldOfferAppleStoreHandoff(
      GURL("https://example.test/de/shop/404"), 404, {redirect}));
  EXPECT_FALSE(ShouldOfferAppleStoreHandoff(
      GURL("https://secure6.store.apple.com/de/shop/signIn/orders"), 404, {}));
}

TEST(MediaHandoffPolicyTest, KnowsA541AnswerOnlyOnTheCheckoutHost) {
  for (const char* input :
       {"https://secure6.store.apple.com/de/shop/bag",
        "https://secure7.store.apple.com/",
        "https://secure.store.apple.com/x"}) {
    EXPECT_FALSE(IsAppleStoreCheckout(GURL(input), 200)) << input;
    EXPECT_TRUE(IsAppleStoreCheckout(GURL(input), kAppleStoreRejectedStatus))
        << input;
  }
  for (const char* input :
       {"https://www.apple.com/de/shop/signIn",
        "https://www.apple.com/shop/541",
        "https://tv.apple.com/de", "https://apple.com/",
        "https://store.apple.com/de/shop/signIn",
        "http://secure6.store.apple.com/de/shop/signIn"}) {
    EXPECT_FALSE(IsAppleStoreCheckout(GURL(input), kAppleStoreRejectedStatus))
        << input;
    EXPECT_FALSE(ShouldOfferAppleStoreHandoff(GURL(input), 541, {})) << input;
  }
}

TEST(MediaHandoffPolicyTest, LeavesTheRestOfAppleComAlone) {
  for (const char* input : {
           // The store, the bag and every other apple.com page stay in Ahoi.
           "https://www.apple.com/", "https://www.apple.com/de/shop/bag",
           "https://www.apple.com/de/shop/buy-iphone",
           "https://www.apple.com/de/shop/bagx/checkout_now?_a=checkout",
           "https://www.apple.com/de/shop/404",
           "https://secure6.store.apple.com/de/shop/bag",
           "https://secure6.store.apple.com/de/shop/signInfo",
           // Order status and account pages sign in, but are no checkout.
           "https://secure6.store.apple.com/de/shop/signIn/orders",
           "https://secure6.store.apple.com/shop/signIn/account",
           "https://secure6.store.apple.com/shop/541/x",
           "https://secure6.store.apple.com/shop/go/bag",
           "https://www.apple.com/shop/go/404",
           "https://secure6.store.apple.com/de/de/de/shop/signIn",
           "https://secure6.store.apple.com/signIn",
           "https://store.apple.com/shop/checkout",
           "https://securex.store.apple.com/shop/signIn",
           "https://notsecure6.store.apple.com/shop/signIn",
           "https://secure6.store.apple.com.example.test/shop/signIn",
           "https://secure6.apple.com/shop/signIn",
           "file:///shop/signIn", "not a URL"}) {
    EXPECT_FALSE(IsAppleStoreCheckout(GURL(input), 0)) << input;
  }
  // tv.apple.com stays the listed DRM service it was.
  for (const char* input : {"https://tv.apple.com/de",
                            "https://tv.apple.com/shop/checkout"}) {
    EXPECT_FALSE(IsAppleStoreCheckout(GURL(input), 0)) << input;
    EXPECT_FALSE(IsAppleStoreCheckout(GURL(input), kAppleStoreRejectedStatus))
        << input;
    EXPECT_TRUE(IsKnownDrmService(GURL(input))) << input;
    EXPECT_EQ("tv.apple.com", SiteForURL(GURL(input))) << input;
  }
}

TEST(MediaHandoffPolicyTest, ContinuesInTheBagOfTheSameStoreRegion) {
  EXPECT_EQ("https://www.apple.com/de/shop/bag",
            AppleStoreBagURL(
                GURL("https://secure6.store.apple.com/de/shop/signIn?ssi=x"))
                .spec());
  EXPECT_EQ("https://www.apple.com/shop/bag",
            AppleStoreBagURL(GURL("https://secure7.store.apple.com/shop/541"))
                .spec());
  EXPECT_EQ("https://www.apple.com/ca/fr/shop/bag",
            AppleStoreBagURL(
                GURL("https://secure2.store.apple.com/CA/fr/shop/checkout"))
                .spec());
  // No session value of the checkout address is carried over.
  EXPECT_FALSE(
      AppleStoreBagURL(GURL("https://secure6.store.apple.com/uk/shop/"
                            "signInx?ssi=secret&_a=guestLogin"))
          .has_query());
  // The store's 404 page after a rejected checkout keeps its region.
  EXPECT_EQ("https://www.apple.com/de/shop/bag",
            AppleStoreBagURL(GURL("https://www.apple.com/de/shop/404"))
                .spec());
  // A 541 answer outside a store path still continues in the US bag.
  EXPECT_EQ("https://www.apple.com/shop/bag",
            AppleStoreBagURL(GURL("https://secure6.store.apple.com/")).spec());
}

}  // namespace
}  // namespace ahoi::media_handoff
