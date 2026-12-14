// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_TAB_ARCHIVE_REASON_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_TAB_ARCHIVE_REASON_H_

#include <string>

namespace tabs {
class TabInterface;
}

namespace ahoi::control {

// Names why the product refuses to archive `tab` right now, for the
// `conflict` answer of `tab.archive`: `active-tab`, `loading`, or the
// ResourcePolicyService block reason (`visible-pane`, `audible`, ...). It only
// reads existing state and never decides anything itself.
std::string ArchiveRefusalReason(tabs::TabInterface* tab);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_TAB_ARCHIVE_REASON_H_
