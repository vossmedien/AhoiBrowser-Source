// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/settings/shortcut_settings_model.h"

#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

#include "base/check.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "components/prefs/pref_service.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace ahoi::settings {

namespace {

using shortcuts::ConflictKind;
using shortcuts::ShortcutCategory;
using shortcuts::ShortcutCommand;

bool German() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

std::string Text(const char* de, const char* en) {
  return std::string(German() ? de : en);
}

std::string Title(const ShortcutCommand& command) {
  return base::UTF16ToUTF8(shortcuts::CommandTitle(command));
}

std::string CategoryId(ShortcutCategory category) {
  switch (category) {
    case ShortcutCategory::kBrowser:
      return "browser";
    case ShortcutCategory::kTab:
      return "tab";
    case ShortcutCategory::kWorkspace:
      return "workspace";
    case ShortcutCategory::kSplit:
      return "split";
    case ShortcutCategory::kSidebar:
      return "sidebar";
  }
}

std::string CategoryLabel(ShortcutCategory category) {
  switch (category) {
    case ShortcutCategory::kBrowser:
      return Text("Browser", "Browser");
    case ShortcutCategory::kTab:
      return Text("Tabs", "Tabs");
    case ShortcutCategory::kWorkspace:
      return Text("Workspaces", "Workspaces");
    case ShortcutCategory::kSplit:
      return Text("Split", "Split");
    case ShortcutCategory::kSidebar:
      return Text("Seitenleiste", "Sidebar");
  }
}

base::ListValue KeyTexts(const std::vector<ui::Accelerator>& accelerators) {
  base::ListValue list;
  for (const ui::Accelerator& accelerator : accelerators) {
    list.Append(shortcuts::ShortcutKeyText(accelerator));
  }
  return list;
}

base::DictValue GuideShortcut(const shortcuts::Overrides& overrides,
                              std::string_view id) {
  const ShortcutCommand* const command = shortcuts::FindCommand(id);
  CHECK(command);
  base::DictValue shortcut;
  shortcut.Set("id", command->id);
  shortcut.Set("title", Title(*command));
  shortcut.Set("keys",
               KeyTexts(shortcuts::EffectiveAccelerators(overrides, id)));
  return shortcut;
}

base::ListValue GuideShortcuts(const shortcuts::Overrides& overrides,
                               std::initializer_list<std::string_view> ids) {
  base::ListValue shortcuts;
  for (const std::string_view id : ids) {
    shortcuts.Append(GuideShortcut(overrides, id));
  }
  return shortcuts;
}

base::ListValue GuideChapters(const shortcuts::Overrides& overrides) {
  base::ListValue chapters;
  const auto add = [&chapters, &overrides](std::string_view id,
                                            const char* title_de,
                                            const char* title_en,
                                            const char* text_de,
                                            const char* text_en,
                                            std::initializer_list<std::string_view>
                                                shortcuts) {
    base::DictValue chapter;
    chapter.Set("id", id);
    chapter.Set("title", Text(title_de, title_en));
    chapter.Set("description", Text(text_de, text_en));
    chapter.Set("shortcuts", GuideShortcuts(overrides, shortcuts));
    chapters.Append(std::move(chapter));
  };
  add("tabs", "Tabs", "Tabs",
      "Neue Tabs, gespeicherte Seiten und die zuletzt verwendete Seite "
      "bleiben im aktuellen Arbeitsbereich zusammen.",
      "New tabs, saved pages and the last used page stay together in the "
      "current Workspace.",
      {shortcuts::kCommandBarNewTab, shortcuts::kSaveTab,
       shortcuts::kSwitchToLastUsedTab});
  add("folders", "Ordner verschieben", "Move folders",
      "Ziehe Ordner in der Seitenleiste an ihre neue Position. Die "
      "Einfügemarkierung zeigt, wohin du sie loslassen kannst.",
      "Drag folders in the sidebar to their new position. The insertion "
      "marker shows where you can drop them.",
      {shortcuts::kNewGroup, shortcuts::kNewGroupWithTab,
       shortcuts::kNewTabInGroup});
  add("split", "Geteilte Ansicht", "Split View",
      "Öffne eine geteilte Ansicht für Seiten nebeneinander. Wechsle den "
      "aktiven Bereich oder hebe die Teilung wieder auf.",
      "Open Split View for pages side by side. Move focus between panes or "
      "remove the split again.",
      {shortcuts::kOpenSplit, std::string(shortcuts::kSplitPanePrefix) + "1",
       shortcuts::kSplitRemove});
  add("devices", "Geräte", "Devices",
      "Tabs anderer genehmigter Geräte erscheinen in der Seitenleiste. Öffne "
      "einen Eintrag, um auf diesem Mac weiterzuarbeiten.",
      "Tabs from other approved devices appear in the sidebar. Open an entry "
      "to continue on this Mac.",
      {});
  add("security", "Sicherheit und privat", "Security and private browsing",
      "Private Fenster und ihre Daten bleiben lokal. Unter Einstellungen > "
      "Ahoi > Synchronisierung steuerst du, welche Daten geteilt werden.",
      "Private windows and their data stay local. Settings > Ahoi > Sync lets "
      "you control which data is shared.",
      {});
  add("commands", "Befehle", "Commands",
      "Die Command Bar sucht und öffnet Seiten oder führt Befehle aus. Für "
      "einen neuen Tab öffnest du sie direkt im neuen Kontext.",
      "The Command Bar searches and opens pages or runs commands. For a new "
      "tab, open it directly in the new context.",
      {shortcuts::kCommandBar, shortcuts::kCommandBarNewTab});
  return chapters;
}

// A helper line under commands whose key behaves differently from the rest.
std::string Hint(std::string_view id) {
  if (id == shortcuts::kQuickWindow) {
    return Text("Wirkt systemweit, auch wenn Ahoi im Hintergrund ist.",
                "Works system-wide, even when Ahoi is in the background.");
  }
  if (id == shortcuts::kFocusAddressBar) {
    return Text("Zeigt die Navigationsleiste und markiert die Adresse; "
                "Tippen ersetzt sie. ⇧⌘T öffnet weiter geschlossene Tabs.",
                "Shows the navigation bar and selects the address; typing "
                "replaces it. ⇧⌘T still reopens closed tabs.");
  }
  if (id == shortcuts::kTabSwitcher) {
    return Text("Zeigt die offenen Tabs dieses Workspace; Pfeiltasten wählen, "
                "↵ öffnet, W schließt.",
                "Shows this Workspace's open tabs; arrow keys choose, Return "
                "opens, W closes.");
  }
  if (id == shortcuts::kSidebarUndo) {
    return Text("Nur wenn die Seitenleiste etwas zurücknehmen kann; sonst "
                "gilt das normale Rückgängig.",
                "Only when the sidebar has something to undo; otherwise the "
                "normal Undo applies.");
  }
  if (id == shortcuts::kCommandBar || id == shortcuts::kCommandBarNewTab ||
      id == shortcuts::kSaveTab) {
    return Text("Die Menüleiste zeigt dieselbe Taste.",
                "The menu bar shows the same key.");
  }
  return std::string();
}

base::DictValue Labels() {
  base::DictValue labels;
  labels.Set("title", Text("Tastenkürzel", "Keyboard shortcuts"));
  labels.Set("description",
             Text("Gilt für Menü und Command Bar.",
                  "Applies to menus and the command bar."));
  labels.Set("search", Text("Befehl suchen", "Search commands"));
  labels.Set("change", Text("Ändern", "Change"));
  labels.Set("recording",
             Text("Neue Tastenkombination drücken – Esc bricht ab",
                  "Press the new key combination – Esc cancels"));
  labels.Set("unbind", Text("Entfernen", "Remove"));
  labels.Set("reset", Text("Standard", "Default"));
  labels.Set("resetAll",
             Text("Alle auf Standard zurücksetzen", "Reset all to defaults"));
  labels.Set("none", Text("Keine Taste", "No key"));
  labels.Set("fixed",
             Text("Feste Taste", "Fixed key"));
  labels.Set("customized", Text("Geändert", "Changed"));
  labels.Set("defaultIs", Text("Standard:", "Default:"));
  labels.Set("noMatch", Text("Kein Befehl gefunden.", "No command found."));
  labels.Set("guideTitle", Text("Handbuch", "Guide"));
  labels.Set("guideDescription",
             Text("Die wichtigsten Abläufe, jederzeit wieder hier.",
                  "The most important workflows, always available here."));
  labels.Set("guideSearch",
             Text("Handbuch und Tastenkürzel durchsuchen",
                  "Search guide and keyboard shortcuts"));
  labels.Set("guideNoMatch",
             Text("Kein Kapitel oder Befehl gefunden.",
                  "No chapter or command found."));
  labels.Set("guideShortcuts", Text("Tastenkürzel", "Keyboard shortcuts"));
  labels.Set(
      "guideReopen",
      Text("Wieder öffnen: Einstellungen > Ahoi > Handbuch.",
           "Reopen: Settings > Ahoi > Guide."));
  return labels;
}

std::optional<ui::Accelerator> AcceleratorFromPayload(
    const base::DictValue& payload) {
  const std::optional<int> key = payload.FindInt("keyCode");
  if (!key || *key <= 0 || *key > 0xFF) {
    return std::nullopt;
  }
  int modifiers = 0;
  if (payload.FindBool("cmd").value_or(false)) {
    modifiers |= ui::EF_COMMAND_DOWN;
  }
  if (payload.FindBool("ctrl").value_or(false)) {
    modifiers |= ui::EF_CONTROL_DOWN;
  }
  if (payload.FindBool("alt").value_or(false)) {
    modifiers |= ui::EF_ALT_DOWN;
  }
  if (payload.FindBool("shift").value_or(false)) {
    modifiers |= ui::EF_SHIFT_DOWN;
  }
  return ui::Accelerator(static_cast<ui::KeyboardCode>(*key), modifiers);
}

}  // namespace

base::DictValue BuildShortcutState(const shortcuts::Overrides& overrides,
                                   bool can_change) {
  base::ListValue commands;
  for (const ShortcutCommand& command : shortcuts::Catalog()) {
    base::DictValue item;
    item.Set("id", command.id);
    item.Set("category", CategoryId(command.category));
    item.Set("categoryLabel", CategoryLabel(command.category));
    item.Set("title", Title(command));
    item.Set("keys", KeyTexts(shortcuts::EffectiveAccelerators(overrides,
                                                               command.id)));
    item.Set("defaultKeys", KeyTexts(command.defaults));
    item.Set("customized", overrides.contains(command.id));
    item.Set("rebindable", command.rebindable);
    item.Set("hint", Hint(command.id));
    commands.Append(std::move(item));
  }
  base::DictValue state;
  state.Set("labels", Labels());
  state.Set("guide", GuideChapters(overrides));
  state.Set("commands", std::move(commands));
  state.Set("canChange", can_change);
  return state;
}

ShortcutActionResult ApplyShortcutAction(
    PrefService* prefs,
    std::string_view action,
    const base::DictValue& payload,
    const shortcuts::ConflictSources& sources) {
  if (action == "resetAll") {
    shortcuts::ResetAll(prefs);
    return {};
  }
  const std::string* id = payload.FindString("id");
  if (!id) {
    return {.error = "invalidRequest"};
  }
  if (!shortcuts::FindCommand(*id)) {
    return {.error = "unknownCommand"};
  }
  if (action == "set") {
    const std::optional<ui::Accelerator> accelerator =
        AcceleratorFromPayload(payload);
    if (!accelerator) {
      return {.error = "invalidRequest"};
    }
    ShortcutActionResult result;
    if (!shortcuts::SetBinding(prefs, *id, *accelerator, sources,
                               &result.conflict)) {
      result.error = result.conflict.kind == ConflictKind::kNone
                         ? "writeFailed"
                         : "conflict";
    }
    return result;
  }
  if (action == "unbind") {
    return shortcuts::Unbind(prefs, *id) ? ShortcutActionResult()
                                         : ShortcutActionResult{
                                               .error = "writeFailed"};
  }
  if (action == "reset") {
    if (shortcuts::ResetToDefault(prefs, *id)) {
      return {};
    }
    // The default key now belongs to another command.
    return {.error = "conflict",
            .conflict = {.kind = ConflictKind::kOtherCommand}};
  }
  return {.error = "invalidRequest"};
}

std::string ShortcutErrorLabel(const ShortcutActionResult& result) {
  if (result.error.empty()) {
    return std::string();
  }
  if (result.error != "conflict") {
    return result.error == "unknownCommand"
               ? Text("Diesen Befehl gibt es nicht mehr.",
                      "This command no longer exists.")
               : Text("Die Änderung konnte nicht gespeichert werden.",
                      "The change could not be saved.");
  }
  switch (result.conflict.kind) {
    case ConflictKind::kOtherCommand: {
      const ShortcutCommand* other =
          shortcuts::FindCommand(result.conflict.other_command_id);
      if (!other) {
        return Text("Die Standardtaste gehört jetzt einem anderen Befehl. "
                    "Entferne sie dort zuerst.",
                    "The default key now belongs to another command. Remove "
                    "it there first.");
      }
      return base::StrCat(
          {Text("Diese Taste nutzt bereits „", "This key is already used by “"),
           Title(*other),
           Text("“. Entferne sie dort zuerst.", "”. Remove it there first.")});
    }
    case ConflictKind::kBrowserCommand:
      return Text("Diese Taste gehört einem Browserbefehl.",
                  "This key belongs to a browser command.");
    case ConflictKind::kExtension:
      return Text("Diese Taste nutzt eine Erweiterung. Ändere sie unter "
                  "chrome://extensions/shortcuts.",
                  "An extension uses this key. Change it at "
                  "chrome://extensions/shortcuts.");
    case ConflictKind::kReservedBySystem:
      return Text("macOS nutzt diese Taste bereits (Systemeinstellungen > "
                  "Tastatur > Tastaturkurzbefehle). Wähle eine andere.",
                  "macOS already uses this key (System Settings > Keyboard "
                  "> Keyboard Shortcuts). Choose another one.");
    case ConflictKind::kInvalid:
      return Text("Nutze ⌘, ⌃ oder eine Funktionstaste; ⌥ allein tippt "
                  "Sonderzeichen.",
                  "Use ⌘, ⌃ or a function key; ⌥ alone types characters.");
    case ConflictKind::kNotRebindable:
      return Text("Dieser Befehl hat eine feste Taste.",
                  "This command has a fixed key.");
    case ConflictKind::kNone:
      return std::string();
  }
}

}  // namespace ahoi::settings
