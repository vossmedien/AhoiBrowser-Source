// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/startup/first_run_dialog.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/ui/startup/first_run_flow.h"
#include "ahoi/browser/ui/startup/first_run_presets.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/pref_names.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/prefs/pref_service.h"
#include "ui/base/base_window.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/simple_combobox_model.h"
#include "ui/base/window_open_disposition.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi::startup {

namespace {

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kFirstRunSourceComboboxId);

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

std::u16string DefaultShortcutText(std::string_view id) {
  const shortcuts::ShortcutCommand* const command = shortcuts::FindCommand(id);
  if (!command || command->defaults.empty()) {
    return {};
  }
  return base::UTF8ToUTF16(shortcuts::ShortcutKeyText(command->defaults[0]));
}

std::u16string GettingStartedDescription() {
  const std::u16string address_bar =
      DefaultShortcutText(shortcuts::kCommandBar);
  const std::u16string new_tab =
      DefaultShortcutText(shortcuts::kCommandBarNewTab);
  return base::StrCat(
      {Text(u"Zum Start: Arbeitsbereiche halten Themen zusammen, die "
            u"geteilte Ansicht zeigt Seiten nebeneinander. Mit ",
            u"To start: Workspaces keep related tabs together, and Split "
            u"View shows pages side by side. Use "),
       address_bar,
       Text(u" suchst oder öffnest du hier; ", u" to search or open here; "),
       new_tab,
       Text(u" öffnet einen neuen Tab. Die vollständige, durchsuchbare Liste "
            u"findest du jederzeit in Einstellungen > Ahoi > Tastenkürzel.",
            u" opens a new tab. The complete searchable list is always in "
            u"Settings > Ahoi > Keyboard shortcuts.")});
}

// One setup run in one window. It travels from step to step inside the
// callback of the step that is showing.
struct FirstRunSession {
  base::WeakPtr<BrowserWindowInterface> browser;
  FirstRunFlow flow;
};

enum class StepResult {
  kAccepted,
  kSkipped,
  kDismissed,
};

using StepCallback =
    base::OnceCallback<void(StepResult result, size_t selected_index)>;

// Owned by the DialogModel, so it outlives every button callback.
class StepDelegate final : public ui::DialogModelDelegate {
 public:
  StepDelegate(bool has_source_combobox, StepCallback done)
      : has_source_combobox_(has_source_combobox), done_(std::move(done)) {}

  StepDelegate(const StepDelegate&) = delete;
  StepDelegate& operator=(const StepDelegate&) = delete;

  // A native widget can disappear without a button or close action. That is
  // not consent to anything, so the setup ends.
  ~StepDelegate() override { Finish(StepResult::kDismissed, 0); }

  void OnAccept() {
    size_t selected_index = 0;
    if (has_source_combobox_) {
      selected_index = dialog_model()
                           ->GetComboboxByUniqueId(kFirstRunSourceComboboxId)
                           ->selected_index();
    }
    Finish(StepResult::kAccepted, selected_index);
  }

  void OnSkip() { Finish(StepResult::kSkipped, 0); }

  void OnClose() { Finish(StepResult::kDismissed, 0); }

 private:
  void Finish(StepResult result, size_t selected_index) {
    if (!done_) {
      return;
    }
    // The next step is another modal dialog on the same window; it must not
    // open while this one is still closing.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(done_), result, selected_index));
  }

  const bool has_source_combobox_;
  StepCallback done_;
};

// "Step 2 of 3: <title>".
std::u16string StepTitle(int step_number, const std::u16string& title) {
  return base::StrCat({Text(u"Schritt ", u"Step "),
                       base::NumberToString16(step_number),
                       Text(u" von ", u" of "),
                       base::NumberToString16(kFirstRunStepCount), u": ",
                       title});
}

// One paragraph per line: an introduction, then one line per setting.
std::vector<std::u16string> PresetDescription(FirstRunPresetKind kind) {
  switch (kind) {
    case FirstRunPresetKind::kArcLike:
      return {
          Text(u"Ahoi verhält sich dann so, wie du es von einem Browser mit "
               u"Seitenleiste kennst:",
               u"Ahoi then behaves the way you know it from a sidebar "
               u"browser:"),
          Text(u"• Der Lesezeichen-Bereich der Seitenleiste ist ausgeblendet.",
               u"• The bookmarks section of the sidebar is hidden."),
          Text(u"• Beim Start geht es mit der letzten Sitzung weiter.",
               u"• Every start continues the last session."),
          Text(u"• Links aus gespeicherten Seiten und Umschalt-Klicks öffnen "
               u"eine Vorschau.",
               u"• Links leaving saved pages and Shift-clicks open a "
               u"preview."),
      };
    case FirstRunPresetKind::kClassic:
      return {
          Text(u"Ahoi verhält sich dann so, wie du es von einem klassischen "
               u"Browser kennst:",
               u"Ahoi then behaves the way you know it from a classic "
               u"browser:"),
          Text(u"• Der Lesezeichen-Bereich der Seitenleiste bleibt sichtbar.",
               u"• The bookmarks section of the sidebar stays visible."),
          Text(u"• Beim Start fragt Ahoi, ob die letzte Sitzung weitergehen "
               u"soll.",
               u"• At start Ahoi asks whether to continue the last session."),
          Text(u"• Links öffnen ohne Vorschau; Umschalt-Klick öffnet ein "
               u"neues Fenster.",
               u"• Links open without a preview; Shift-click opens a new "
               u"window."),
      };
  }
  return {};
}

std::u16string ImportDescription(FirstRunImporter importer) {
  switch (importer) {
    case FirstRunImporter::kArc:
      return Text(
          u"Ahoi kann deine Spaces, Ordner und gespeicherten Seiten "
          u"übernehmen. Du siehst vorher eine Vorschau und bestätigst den "
          u"Import. Passwörter und Cookies werden nicht importiert.",
          u"Ahoi can bring over your Spaces, folders and saved pages. You "
          u"see a preview first and confirm the import. Passwords and "
          u"cookies are not imported.");
    case FirstRunImporter::kChromiumFamily:
      return Text(
          u"Ahoi kann Lesezeichen und Verlauf übernehmen. Passwörter, "
          u"Cookies, Erweiterungen und Einstellungen werden nicht "
          u"importiert. Im Import wählst du, was übernommen wird.",
          u"Ahoi can bring over bookmarks and history. Passwords, cookies, "
          u"extensions and settings are not imported. In the import you "
          u"choose what is brought over.");
    case FirstRunImporter::kZen:
      return Text(
          u"Ahoi kann Lesezeichen, Verlauf und Formulareingaben übernehmen. "
          u"Passwörter und Spaces werden nicht importiert. Im Import wählst "
          u"du, was übernommen wird.",
          u"Ahoi can bring over bookmarks, history and form entries. "
          u"Passwords and Spaces are not imported. In the import you choose "
          u"what is brought over.");
    case FirstRunImporter::kChromiumBuiltIn:
      return Text(
          u"Im Import siehst du, welche Daten übernommen werden können, und "
          u"wählst sie aus. Passwörter sind nicht vorausgewählt.",
          u"The import shows which data can be brought over and lets you "
          u"choose. Passwords are not preselected.");
  }
  return std::u16string();
}

// Opens the standard import surface for the chosen browser. The user still
// chooses the data and starts the import there.
void OpenImport(BrowserWindowInterface* browser, FirstRunSource source) {
  // Passwords are imported only when the user ticks them in the import.
  PrefService* const prefs = browser->GetProfile()->GetPrefs();
  const PrefService::Preference* const passwords =
      prefs->FindPreference(prefs::kImportDialogSavedPasswords);
  if (passwords && passwords->IsUserModifiable()) {
    prefs->SetBoolean(prefs::kImportDialogSavedPasswords, false);
  }
  browser->OpenGURL(GURL(GetFirstRunImportUrl(source)),
                    WindowOpenDisposition::kNewForegroundTab);
}

bool ShowStep(std::unique_ptr<FirstRunSession> session);

void OnStepDone(std::unique_ptr<FirstRunSession> session,
                StepResult result,
                size_t selected_index) {
  BrowserWindowInterface* const browser = session->browser.get();
  if (!browser || browser->IsDeleteScheduled()) {
    return;
  }
  FirstRunFlow& flow = session->flow;
  switch (result) {
    case StepResult::kDismissed:
      flow.Dismiss();
      return;
    case StepResult::kSkipped:
      flow.Skip();
      break;
    case StepResult::kAccepted:
      switch (flow.step()) {
        case FirstRunStep::kSource:
          if (selected_index >= kFirstRunSources.size() ||
              !flow.ChooseSource(kFirstRunSources[selected_index])) {
            return;
          }
          break;
        case FirstRunStep::kPreset:
          if (!flow.AcceptPreset()) {
            return;
          }
          ApplyFirstRunPreset(browser->GetProfile()->GetPrefs(),
                              GetFirstRunPreset(*flow.source()));
          break;
        case FirstRunStep::kImport:
          if (!flow.AcceptImport()) {
            return;
          }
          OpenImport(browser, *flow.source());
          break;
        case FirstRunStep::kDone:
          return;
      }
      break;
  }
  ShowStep(std::move(session));
}

// Shows the dialog of the current step. Returns false when the setup is done
// or the window is gone.
bool ShowStep(std::unique_ptr<FirstRunSession> session) {
  BrowserWindowInterface* const browser = session->browser.get();
  if (!browser || browser->IsDeleteScheduled() || !browser->GetWindow()) {
    return false;
  }
  const FirstRunStep step = session->flow.step();
  if (step == FirstRunStep::kDone) {
    return false;
  }
  const int step_number = session->flow.step_number();
  // Set from the second step on.
  const std::optional<FirstRunSource> source = session->flow.source();
  const std::u16string source_name =
      source ? std::u16string(GetFirstRunSourceInfo(*source).name)
             : std::u16string();

  auto delegate = std::make_unique<StepDelegate>(
      step == FirstRunStep::kSource,
      base::BindOnce(&OnStepDone, std::move(session)));
  StepDelegate* const delegate_ptr = delegate.get();
  ui::DialogModel::Builder builder(std::move(delegate));

  std::u16string title;
  std::u16string accept_label;
  switch (step) {
    case FirstRunStep::kSource: {
      std::vector<ui::SimpleComboboxModel::Item> items;
      items.reserve(kFirstRunSources.size());
      for (const FirstRunSource offered : kFirstRunSources) {
        items.emplace_back(
            std::u16string(GetFirstRunSourceInfo(offered).name));
      }
      builder
          .AddParagraph(ui::DialogModelLabel(Text(
              u"Welchen Browser hast du bisher benutzt? Ahoi schlägt dir "
              u"danach passende Voreinstellungen und den Import deiner Daten "
              u"vor. Jeden Schritt kannst du überspringen.",
              u"Which browser have you been using? Ahoi then suggests "
              u"matching defaults and the import of your data. You can skip "
              u"every step.")))
          .AddParagraph(ui::DialogModelLabel(GettingStartedDescription()))
          .AddCombobox(
              kFirstRunSourceComboboxId,
              Text(u"Bisheriger Browser", u"Previous browser"),
              std::make_unique<ui::SimpleComboboxModel>(std::move(items)))
          .SetInitiallyFocusedField(kFirstRunSourceComboboxId);
      title = Text(u"Willkommen bei AhoiBrowser", u"Welcome to AhoiBrowser");
      accept_label = Text(u"Weiter", u"Continue");
      break;
    }
    case FirstRunStep::kPreset:
      for (const std::u16string& line :
           PresetDescription(GetFirstRunSourceInfo(*source).preset)) {
        builder.AddParagraph(ui::DialogModelLabel(line));
      }
      builder.AddParagraph(ui::DialogModelLabel(
          Text(u"Alles lässt sich später in den Einstellungen ändern.",
               u"You can change all of it later in Settings.")));
      title = base::StrCat({Text(u"Voreinstellungen passend zu ",
                                 u"Defaults matching "),
                            source_name});
      accept_label = Text(u"Übernehmen", u"Apply");
      break;
    case FirstRunStep::kImport:
      builder.AddParagraph(ui::DialogModelLabel(
          ImportDescription(GetFirstRunSourceInfo(*source).importer)));
      title = base::StrCat({Text(u"Daten aus ", u"Import data from "),
                            source_name, Text(u" importieren", u"")});
      accept_label = Text(u"Import öffnen", u"Open import");
      break;
    case FirstRunStep::kDone:
      return false;
  }

  builder.SetTitle(StepTitle(step_number, title))
      .AddOkButton(base::BindOnce(&StepDelegate::OnAccept,
                                  base::Unretained(delegate_ptr)),
                   ui::DialogModel::Button::Params().SetLabel(accept_label))
      .AddCancelButton(base::BindOnce(&StepDelegate::OnSkip,
                                      base::Unretained(delegate_ptr)),
                       ui::DialogModel::Button::Params().SetLabel(
                           Text(u"Überspringen", u"Skip")))
      .SetCloseActionCallback(base::BindOnce(&StepDelegate::OnClose,
                                             base::Unretained(delegate_ptr)))
      .OverrideShowCloseButton(true);
  // If no widget can be attached, destroying the model ends the setup through
  // the delegate's destructor.
  return constrained_window::ShowBrowserModal(
             builder.Build(), browser->GetWindow()->GetNativeWindow()) !=
         nullptr;
}

}  // namespace

bool MaybeShowFirstRun(BrowserWindowInterface* browser,
                       const FirstRunLaunch& launch) {
  if (!browser || browser->IsDeleteScheduled() || !browser->GetWindow()) {
    return false;
  }
  Profile* const profile = browser->GetProfile();
  if (!profile) {
    return false;
  }
  const FirstRunEligibility eligibility{
      .is_first_run = launch.is_first_run,
      .is_process_startup = launch.is_process_startup,
      .is_new_profile = profile->IsNewProfile(),
      .is_regular_profile =
          profile->IsRegularProfile() && !profile->IsOffTheRecord(),
      .has_explicit_command_line_intent =
          launch.has_explicit_command_line_intent,
  };
  if (!ShouldShowFirstRun(eligibility)) {
    return false;
  }
  auto session = std::make_unique<FirstRunSession>();
  session->browser = browser->GetWeakPtr();
  return ShowStep(std::move(session));
}

}  // namespace ahoi::startup
