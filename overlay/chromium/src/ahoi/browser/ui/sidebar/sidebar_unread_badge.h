// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_UNREAD_BADGE_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_UNREAD_BADGE_H_

#include <optional>
#include <string>
#include <string_view>

namespace ahoi::sidebar {

// A page title that announces unread items in front of its name, such as
// "(3) Inbox".
struct UnreadTitle {
  int count = 0;
  // The title without the announcement: "Inbox".
  std::u16string title;

  friend bool operator==(const UnreadTitle&, const UnreadTitle&) = default;
};

// Reads the unread count a page puts in front of its title: "(3) Inbox" is 3
// unread items of "Inbox". Only a leading "(N)" or "(N+)" with one to four
// digits, a count above zero and a title after it counts. "Dune (2021)",
// "(2021)", "(0) Inbox" and "(a) Notes" announce nothing. The title is the
// only source: nothing is fetched and no page script is asked.
std::optional<UnreadTitle> ParseUnreadTitle(std::u16string_view title);

// The badge text of `count`: the number itself up to 99, "99+" above.
std::u16string UnreadBadgeText(int count);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_UNREAD_BADGE_H_
