// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_STARTUP_FIRST_RUN_PRESETS_H_
#define AHOI_BROWSER_UI_STARTUP_FIRST_RUN_PRESETS_H_

#include "ahoi/browser/ui/startup/first_run_flow.h"

class PrefService;

namespace ahoi::startup {

// Writes `preset` into the profile preferences. A preference an administrator
// manages keeps its value. Each written value is a stored user choice, so a
// later change of a product default does not move it.
void ApplyFirstRunPreset(PrefService* prefs, const FirstRunPreset& preset);

}  // namespace ahoi::startup

#endif  // AHOI_BROWSER_UI_STARTUP_FIRST_RUN_PRESETS_H_
