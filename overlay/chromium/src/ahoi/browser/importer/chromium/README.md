# Browser import sources

Feeds Chromium's standard "Import bookmarks and settings" dialog (patch
`0098-ahoi-browser-import-sources.patch`) on macOS:

- `browser_import_sources` lists every readable profile of Google Chrome,
  Brave, Vivaldi and Microsoft Edge (from each browser's `Local State`), and
  names installed browsers whose data macOS privacy protection does not let
  AhoiBrowser read. macOS 27 refuses such reads without a prompt; Chromium's
  own Safari/Firefox detection then silently finds nothing. The dialog shows
  those browsers disabled with an "Open Full Disk Access" button.
- `profile_reader` runs in the sandbox-free profile import utility process.
  It reads `Bookmarks` (HTTP(S), FTP and file URLs) and visible HTTP(S)
  history from a private temporary copy of `History`, bounded to 100 000
  entries each. Source profiles are never written; passwords, cookies,
  extensions and settings are not imported.

Installation detection uses Launch Services by bundle identifier and grants no
access by itself. Tests: `ahoi_chromium_import_unittests`.
