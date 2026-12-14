// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_PREFS_H_
#define AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_PREFS_H_

#include <string>
#include <string_view>
#include <vector>

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace ahoi::media_handoff {

// Sites (SiteForURL) whose pages always open in Safari ("Immer für diese
// Website"). Device-local: not in the Ahoi Sync setting catalogue.
inline constexpr char kSafariSitesPref[] = "ahoi.media_handoff.safari_sites";
// Sites whose notice the user switched off ("Nicht mehr fragen").
inline constexpr char kNoNoticeSitesPref[] =
    "ahoi.media_handoff.no_notice_sites";

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// `pref` is kSafariSitesPref or kNoNoticeSitesPref. Empty sites are ignored.
bool HasSite(const PrefService& prefs, const char* pref, std::string_view site);
// Returns false when the site was already listed or is empty.
bool AddSite(PrefService& prefs, const char* pref, std::string_view site);
// Returns false when the site was not listed.
bool RemoveSite(PrefService& prefs, const char* pref, std::string_view site);
std::vector<std::string> Sites(const PrefService& prefs, const char* pref);

}  // namespace ahoi::media_handoff

#endif  // AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_PREFS_H_
