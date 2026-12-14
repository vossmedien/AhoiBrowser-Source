# ADR 0015: linked Workspaces share one isolated Profile

Status: accepted 2026-11-09 (user decision: Spaces can be "linked" so that they
use one single profile). Extends [ADR 0011](0011-optional-isolated-workspace-profiles.md);
ADR 0011 stays as written and this record changes only its 1:1 mapping.
Implementation is open; plan
[`docs/plans/2026-11-09-funktionsluecken-umsetzung.md`](../plans/2026-11-09-funktionsluecken-umsetzung.md),
project V6.

## Context

ADR 0011 maps one isolated Workspace to exactly one Chromium Profile
("One isolated Workspace maps to one Profile"), and
`overlay/chromium/src/ahoi/browser/session/isolated_profile_registry.h` keeps
that 1:1 entry in `ahoi.isolated_profiles`. A user who wants one work identity
with several work Workspaces therefore has to choose between the shared normal
Profile and one separate Profile per Workspace.

## Decision

The 1:1 rule of ADR 0011 becomes 1:N.
An isolated Profile carries one or more Workspaces. Workspaces in the same
isolated Profile are *linked*: they share everything that Profile holds
(cookies, site storage, history, passwords, extensions, permissions, settings,
bookmarks) and nothing with other Profiles. Level `shared` keeps meaning "the
normal Profile", which already carries many Workspaces (ADR 0002).

- The creation dialog for level `isolated` offers "new Profile" or one of the
  existing isolated Profiles by its user-visible name. The Profile gets a name
  of its own; it is no longer derived from a single Workspace.
- `ahoi.isolated_profiles` (Local State) keys entries by Profile directory and
  lists that Profile's Workspace IDs in the process-wide order. Existing 1:1
  entries are read as Profiles with one Workspace; no migration rewrites user
  data.
- Moving a tab between Workspaces of the same Profile is an ordinary
  structure move: tabs and `WebContents` stay. Moving across Profiles keeps the
  rules above (URL reopens, sessions do not move).
- Deleting a Workspace deletes its structure only. The Profile is deleted
  through Chromium's profile deletion path only when its last Workspace is
  deleted, after a confirmation that names the data being removed.
- "Link to Profile …" converts an existing Workspace by the same export/import
  path as today. Structure moves; logins and site data do not.
- Sync namespaces stay per Profile, so linked Workspaces sync inside the same
  namespace. Mobile presents all Workspaces of one isolated Profile with the
  same `WKWebsiteDataStore`.
- The UI names the Profile on every Workspace that is not `shared`, so a user
  can see which Workspaces are linked.

## Consequences

- The registry format and its tests change; the reader accepts the old 1:1
  entries unchanged.
- The deletion confirmation of ADR 0011 applies only to the last Workspace of a
  Profile.
- ADR 0011 is owned by the `crest-hardening` lane (`config/agent-lanes.json`),
  so this extension lives in its own record instead of an addendum there.
