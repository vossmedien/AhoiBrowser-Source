# First-run setup

Concept for issue #66 (P8). A new user reaches a set-up window in at most
three steps: which browser they come from, defaults that match it, and the
import from it. Every step can be skipped.

## When it appears

Once, in the first window of an empty data directory. All of these must hold
(`ShouldShowFirstRun` in `first_run_flow.h`):

| Condition | Source of truth |
| --- | --- |
| The data directory was empty | Chromium's first-run sentinel was absent (`chrome::startup::IsFirstRun::kYes`) |
| The browser process is starting | `chrome::startup::IsProcessStartup::kYes` |
| The profile was created by this launch | `Profile::IsNewProfile()` |
| A regular profile | not incognito, guest or system |
| The launch does not name what to open | no URL, file, app, automation or kiosk switch (`HasExplicitAhoiStartupIntent`) |

Chromium writes the sentinel during the first launch, so the setup is not
offered again: not after a restart, not if the user quits in the middle, and
not for a second profile added to a used data directory. `--no-first-run`
suppresses it, which keeps automation and the E2E fixtures unchanged. There is
no separate "setup done" preference.

The setup does not replace the start question ("continue last session or
start empty"): a first run has no session, and the startup policy already
defers to Chromium there.

## The three steps

Each step is a window-modal dialog on the first browser window with two
buttons. The title carries "Step n of 3".

| Step | Question | Accept | Skip |
| --- | --- | --- | --- |
| 1 Previous browser | "Which browser have you been using?" with one list: Arc, Google Chrome, Brave, Vivaldi, Microsoft Edge, Safari, Firefox, Zen | "Continue": go to step 2 | End the setup. Nothing is changed. |
| 2 Defaults | The settings the chosen browser maps to, listed in words | "Apply": write them, go to step 3 | Go to step 3 without writing anything |
| 3 Import | What the importer for the chosen browser brings over and what it does not | "Open import": open the standard import surface for that browser | End the setup |

Closing a step (close button, Escape, or the window going away) ends the
setup. Closing is not consent to the steps behind it, so nothing further is
written or opened.

Skipping step 1 ends the setup because the later steps depend on its answer.
The import stays available under Settings at any time.

The order and the skip rules are the state machine `FirstRunFlow`
(`first_run_flow.h`), tested without UI in `first_run_flow_unittest.cc`.

## Defaults per previous browser

Two presets. Arc and Zen are sidebar browsers and get the Arc-like preset;
Chrome, Brave, Vivaldi, Edge, Safari and Firefox get the classic one.

| Setting | Preference | Product default | Arc-like (Arc, Zen) | Classic (Chrome and the others) |
| --- | --- | --- | --- | --- |
| Sidebar: bookmarks section | `ahoi.appearance.bookmark_shelf_visible` | shown | hidden | shown |
| Tabs at start | `ahoi.session.startup_mode` | ask | continue the last session | not written: stays "ask" |
| Tabs: a link leaving a saved page | `ahoi.peek.auto_from_saved_pages` | opens a preview | opens a preview | replaces the page, no preview |
| Tabs: Shift-click on a link | `ahoi.peek.shift_click` | opens a preview | opens a preview | opens a new window (Chromium's meaning) |

Why these values:

- Arc has no bookmark bar; its sidebar holds the saved pages. A Chrome user
  looks for bookmarks first, so the section stays visible.
- Arc always reopens its windows. Chrome's own default is a new tab page, but
  silently dropping the session would be a loss, so the classic preset leaves
  Ahoi's start question in place.
- Peek is Arc's behaviour for links out of pinned pages and for Shift-click.
  In Chrome a link navigates and Shift-click opens a new window.

`ApplyFirstRunPreset` (`first_run_presets.h`) writes the values as stored user
choices, so a later change of a product default does not move them. A managed
preference keeps its value, and the bookmarks section is not written while a
policy on Chromium's bookmark bar decides it. Every setting stays changeable
in Settings and in the sidebar menu. Tests: `first_run_presets_unittest.cc`.

## Import per previous browser

Step 3 does not import anything itself. It opens the existing standard import
surface, `chrome://settings/importData?ahoiSource=<key>`, where the user
chooses the data and starts the import. Each source keeps its own importer and
its own safeguards.

| Previous browser | Importer | Brings over | Never imported |
| --- | --- | --- | --- |
| Arc | `importer/arc` (preview, then backup and import confirmation) | Spaces, folders, saved pages | passwords, cookies, form data |
| Google Chrome, Brave, Vivaldi, Microsoft Edge | `importer/chromium` | bookmarks, history | passwords, cookies, extensions, settings, form data, search engines |
| Zen | `importer/zen` | bookmarks, history, form entries | passwords, Spaces |
| Safari, Firefox | Chromium's own importers | what the import surface offers for that source | — |

Passwords need an explicit choice. No Ahoi importer reads them. Chromium's
Firefox importer can, and Chromium preselects that checkbox; "Open import"
therefore clears `import_dialog_saved_passwords` before it opens the import
surface, so passwords are imported only if the user ticks them there. This
covers the setup's own path. Patch 0120 registers the preference with
`false`, so opening the import from Settings without the setup starts with
passwords off as well.

Step 1 does not look at the disk, so it also offers browsers that are not
installed. The import surface then opens on its first available source and
reports what it could not read.

The step-1 name of a Chromium-family browser equals the name its importer
gives the source (`first_run_sources_unittest.cc`).

## Privacy

No account, no sign-in, no telemetry. The answer to step 1 is not stored; only
the accepted defaults are, as ordinary preferences. The setup reads no data of
another browser: discovery and reading happen in the import surface after the
user opens it.

## Not part of this slice

- Texts live in the code in German and English, selected by the UI locale,
  like other Ahoi dialogs outside the resource bundle.
- Choosing a theme, a default-browser prompt and a tour are not part of the
  three steps.
- The iOS app gets its own first-run design; the draft is in issue #66.
