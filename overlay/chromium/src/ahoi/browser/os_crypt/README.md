# Safe Storage key guard

Issue #61. Keeps a Safe Storage key that is missing or unreadable for one
start from costing the user their passwords, cookies and extensions. It matters
most when the code signature changes (development to Developer ID, #44): macOS
then asks before it hands the item to the new signature, and a refused prompt
is an unreadable key.

This directory and `patches/chromium/0117-ahoi-safe-storage-key-guard.patch`
are written against Chromium `157.0.8103.79`
(`6dc9bc3bdaea5c35ed6d41fceab2f7a3a2227c4f`) on top of the roll stack of #56.
**The patch is not in `patches/chromium/series` yet and nothing here has been
compiled.** Integration follows "Integration after the roll" below.

Since #111 the patch is in `series` and rebased onto Chromium `159.0.8154.13`
(`4d790f9eb4c8abe65b8aaa3feba664e7c734ba56`): the guard covers both Keychain
branches, upstream's `key_tag_` and `pbkdf2_salt` are kept, and M159's
protection for a non-default data directory stays in force (see the M159 roll
in `patches/chromium/README.md`). The 157 analysis and the anchor table below
are the historical record; `config/patch-upstream-anchors.json` is
authoritative.

## What upstream 157 does

- `components/os_crypt/common/keychain_password_mac.mm:106-109`: a lookup that
  answers `errSecItemNotFound` creates a new random secret at once. Data
  encrypted with the previous secret is unreadable from then on.
- `crypto/apple/keychain_v2.mm:189-211`: `AddGenericPassword` looks the item up
  again and **updates** it when that lookup succeeds, so an item that was only
  briefly invisible is overwritten.
- `components/os_crypt/async/browser/keychain_key_provider.mm:51-58`: any other
  failure (refused prompt, locked keychain) reports
  `kTemporarilyUnavailable`; `os_crypt_async.cc:99-112` then hands out an
  `Encryptor` without that key and the start continues.
- `services/preferences/tracked/pref_hash_calculator.cc:193-231` ignores
  "temporarily unavailable" and reports `INVALID_ENCRYPTED`;
  `pref_hash_store_impl.cc:440-451` and `:605-637` trust only the encrypted
  hash once one is stored; `pref_hash_filter.cc:435-500` then resets the
  preference. `extensions.settings` is such a preference
  (`chrome/browser/prefs/chrome_pref_service_factory.cc:130`) and enforced on
  macOS (`:225-231`, `:259-264`), so every extension is removed.
- Saved passwords that do not decrypt are deleted
  (`kClearUndecryptablePasswords`, enabled on macOS,
  `password_features.cc:73-79`, `login_database.cc:2263-2269`); cookies that
  do not decrypt are dropped on load
  (`sqlite_persistent_cookie_store.cc:1048-1052`).

## What the guard does

1. **A Safe Storage item is written only for a data directory without profile
   data.** `HoldsNoProfileData()` decides once, when the guard is installed in
   `BrowserProcessImpl::PreMainMessageLoopRun()`, before this run creates a
   profile. Every doubt counts as existing data. Such a directory is marked
   as "no key handed out yet" and stays allowed until its first key, because
   a first start that ends without a key (locked keychain, cancelled prompt)
   still writes preferences. Allowed, the item gets a new random secret. The
   legacy `Chromium Safe Storage` secret of patch `0079` is not adopted any
   more while the guard is installed: the only directories that could need
   it hold data, and for those nothing may be written.
2. **The write never overwrites.** `KeychainV2::AddGenericPasswordIfAbsent()`
   is `SecItemAdd` alone. `errSecDuplicateItem` means the item is there after
   all; it is read and used.
3. **A secret is used only for the data directory it belongs to.** The item
   is one per macOS user, a data directory is not: a second directory, or a
   start after the item was lost, can leave another secret in the item.
   Each directory records an HMAC of its secret in `Ahoi Safe Storage Check`
   (`safe_storage_key_check.*`). A secret that does not match the record is
   treated like an unreadable key. A directory without a record gets one
   with the first key it is given under the guard. A record that exists but
   cannot be read or parsed is left alone and compares nothing.
4. **An unreadable or wrong key keeps OSCrypt pending.**
   `KeychainKeyProvider` reads up to four times, a second apart (not after a
   refused or cancelled prompt or a mismatch), and then asks the guard
   instead of reporting a missing key. The key callback is never run without
   a key, so the cookie store, the login database and the deferred check of
   the encrypted preference hashes do not proceed. The rest of the start is
   not held: upstream opens the profile and its windows without waiting for
   the key (`pref_hash_filter.cc:429-432`).
5. **The user gets a message** (`safe_storage_messages.cc`, English and
   German): what is wrong, that nothing was overwritten or deleted, "Try
   Again" or "Quit". Quit ends the process at once instead of shutting down
   in order. `--ahoi-safe-storage-no-dialog` skips the message: the status is
   logged and the process exits with a failure code.
6. **A tracked preference whose encrypted hash does not verify is kept when
   its HMAC still holds** (`pref_hash_store_impl.cc`). This matters for a
   directory whose key was already replaced before the guard existed, and
   for any path that still reaches the check with another key. The HMAC is
   bound to the device, not to the signature. Upstream already accepts a
   valid HMAC when no encrypted hash is stored, which is also the state a
   start without key leaves behind (`pref_hash_filter.cc:309-320` clears the
   encrypted hashes), so this accepts nothing an attacker could not already
   have by deleting the encrypted hash, and `kDisallowLegacyPrefMacFallback`
   switches both off together.

The guard does nothing with `--use-mock-keychain`: no real item is read or
written then.

There is deliberately no "start with a new key" button. A key that is gone for
good leaves the profile unstartable until the user moves the data directory
away; offering to continue would be the destructive path behind one click.
Whether Ahoi should ever offer that is an open product decision.

`--ahoi-safe-storage-test-item=<suffix>` (`[A-Za-z0-9-]{1,32}`, anything else
is a `CHECK`) makes the process use the item `Ahoi Safe Storage Test <suffix>`
and never adopt a legacy secret. It exists so that the E2E below never reads,
prompts for or changes the real item.

## Files

| File | Role |
| --- | --- |
| `safe_storage_data_dir.*` | "holds no profile data" probe, POSIX only |
| `safe_storage_key_check.*` | the record of a directory's secret |
| `safe_storage_messages.*` | status classification and the texts |
| `safe_storage_guard_mac.*` | installs gate, check and handler, shows the alert |
| `*_unittest.*` | `ahoi_os_crypt_unittests` |
| `DEPS` | allows `components/os_crypt` |

## Integration after the roll

Only after #56 has landed, and by the owner of the patch series:

1. Append to `patches/chromium/series`:

   ```text
   0117-ahoi-safe-storage-key-guard.patch
   ```

2. Add `"browser/os_crypt"` to the `foundation` layer in
   `config/overlay-layers.json`. Until then
   `python3 tools/check_overlay_layers.py` fails with
   `undeclared overlay areas: browser/os_crypt`.
3. Add the ledger section below to `patches/chromium/README.md`.
4. Regenerate the anchors:
   `python3 tools/patch_anchors.py generate --revision 6dc9bc3bdaea5c35ed6d41fceab2f7a3a2227c4f --output config/patch-upstream-anchors.json`,
   then `verify --composed`. Expected values are in "Anchors".
5. Make the journeys safe for the pending start. A browser that is started
   outside a GUI session cannot reach the login keychain
   (`errSecInteractionNotAllowed`, see `tools/desktop_e2e/browser_launch.sh`).
   Upstream continued without the key; with the guard such a start waits for
   an answer to the message. Journeys that start the browser directly, and
   journeys that write `Default/Preferences` before the start on a machine
   without the item, need `--use-mock-keychain`; every other unattended start
   should pass `--ahoi-safe-storage-no-dialog` so that it fails instead of
   waiting.
6. Build on the approved build host through the guarded script, run the unit tests, then the
   E2E plan.

Until steps 1 and 2 are done, two repository checks fail on a branch that
carries these files, and only these two:
`tools/check_overlay_layers.py` and
`test_product_patch_stack ... test_series_leads_with_the_foundation_layers`
(patch file without series entry).

### Ledger section

```markdown
## `0117-ahoi-safe-storage-key-guard.patch`

- **Owner:** Desktop (P3, issue #61).
- **Change:** a missing, unreadable or wrong Safe Storage key no longer
  destroys data. `KeychainPassword` writes an item only when the browser's
  gate allows it (data directory without profile data), only with a new
  random secret and only through the new add-only
  `KeychainV2::AddGenericPasswordIfAbsent`; with a gate the legacy secret of
  `0079` is not adopted. `KeychainKeyProvider` asks the installed check
  whether the secret belongs to the data directory, retries, keeps the key
  callback pending and asks the handler installed by
  `//ahoi/browser/os_crypt` instead of reporting a missing key;
  `PrefHashStoreImpl` keeps a tracked preference whose encrypted hash does not
  verify while its HMAC still holds. `--ahoi-safe-storage-test-item` selects a
  test item for E2E runs.
- **Safety:** fail-closed. No gate, check or handler installed means the
  behaviour of `0079` (unit tests, other embedders, `--use-mock-keychain`),
  except that the write is add-only. The HMAC fallback follows
  `kDisallowLegacyPrefMacFallback`.
- **Tests:** `ahoi_os_crypt_unittests`; upstream `KeychainPasswordTest.*`,
  `KeychainKeyProviderTest.*`, `PrefHashStoreImpl*`; E2E plan in
  `overlay/chromium/src/ahoi/browser/os_crypt/README.md`.
- **Rebase/removal:** last in `series`. Builds on `0079` (item name, legacy
  adoption) and `0091` (login keychain scope) in the same files. Derived from
  Helium and ARDIA, see `docs/THIRD_PARTY_REVIEW.md`.
```

### Anchors

`before` is the SHA-256 of the pristine 157.0.8103.79 file. `after` is the
composed file with `0117` on top of the roll stack at `45e4b54b`
(`cockpit/claude-618556a3`); for the five files that the roll stack already
patches, the composed file without `0117` was checked to equal the roll
branch's recorded `after`. A later change to those patches changes `after`;
the generator is authoritative.

| File | Patches | `before` | `after` |
| --- | --- | --- | --- |
| `chrome/browser/BUILD.gn` | 0001, 0057, 0060, 0096, 0114, 0117 | `d933e893d446407e1d7cd9ad925615e0f2f3930ce230b69d61ecd4b148cf41ba` | `88c2aba5ce1c691d7d38cb218a7c8aa61418c2d4407b9cf9652c4016e00ca03b` |
| `chrome/browser/DEPS` | 0001, 0117 | `3e6fa8e9662b39446ab190905bd1458281f0d3ec925afa2bc725a9dd800a3b09` | `b9703023369251d64bf7e8d11a2c5fcbb9cd507d2bd53fcf2e01154cdefb36bc` |
| `chrome/browser/browser_process_impl.cc` | 0117 (new) | `e2e9f2234b2009f0aace7834aa40907bf0440cf61b6a13e148b8c7c16006a52e` | `0e9b2736ab002928342bd5ef5f258f2d92fe7da98e43039a115a0ea8cb700069` |
| `components/os_crypt/async/browser/keychain_key_provider.h` | 0117 (new) | `3548807a8cfdf30b6017ad632f81bdd4e30eb35514cbce31089b4ff91b9d5801` | `326fbe04476802c1b78fd71e5d4cb84e7fedf7cc12465215504dda6079522594` |
| `components/os_crypt/async/browser/keychain_key_provider.mm` | 0117 (new) | `07f7a2bce138d25b9d8e09a9aa5c666a2f3d329461c7d200006c0da0e70a1c8f` | `15a5e6d5383db640fd174a4c7e117ac6f7e116f108f308e003657f300df8bdd4` |
| `components/os_crypt/common/keychain_password_mac.h` | 0079, 0117 | `5111cb7d813c51bd8066799bd6d77d47c481b58cca65a781e6a130783e811f58` | `1fa0ccd1750571b614a4e0110a456d245c9d8d79becd08e7b2422d2171ec8bfb` |
| `components/os_crypt/common/keychain_password_mac.mm` | 0079, 0117 | `dcf606d11c33974f57370e491b408232646f8ea8a55e2b5c513abf0dbc7a2214` | `9d161850e9cff3fe5257941b1e4d0e42f08f3fcff28564df5e2e4224b07a0568` |
| `crypto/apple/fake_keychain_v2.h` | 0117 (new) | `b348f6a590a5e8cd97d3d90f732fa671411be9167408e6d2a4b8386333ca0059` | `06033707c2d66ac0b3d92635692c1b73590919afd46cb50aa8b4fbfbac8b036b` |
| `crypto/apple/fake_keychain_v2.mm` | 0117 (new) | `6c05017e23268f84b777bc9f621159dcd86d51f0c8342be74bb1b32a6c233ffc` | `58ddea76a3ada9e964a244a5767e35b01b8657200da6527e0131c764c8424790` |
| `crypto/apple/keychain_v2.h` | 0117 (new) | `1e71d235db80dd7f8d5e3d61f7cbfd6b8834d47c4537df8a7e845ddf676ee8c4` | `ba3a948da8b0dfa7896ab4bbec6b69d2bdccb60ee285adae9126c121bb5095a9` |
| `crypto/apple/keychain_v2.mm` | 0091, 0117 | `dd959a1ba64772e742912238491bedeb47fe5570a31860593bf6d32cd5468cef` | `b618bb20387dba8784bfafcbfc99128625f0eeb91025bd3da309d16e4de2f053` |
| `services/preferences/tracked/pref_hash_store_impl.cc` | 0117 (new) | `2dcd825e025d5d60170ac7d23b2f09ce2ae4772d9c584608f81a07921cba355a` | `641749591a2bfb62bfdd5e8f988a083258353a58b3cba246a2871a39d7f0bef0` |
| `services/preferences/tracked/pref_hash_store_impl_unittest.cc` | 0117 (new) | `360c9df0fb89904c462eb5fb97327ed9082fb647ed9dd44418369a94351897a8` | `4854aef091cc6501b70ec7fd6c3f515ad1dbabdc09ba46dd9ab7857cd782a649` |

## What only the build can show

Verified without a Chromium tree: the patch applies with `git apply --check`
and no fuzz to pristine 157.0.8103.79 plus the roll stack's hunks for these
files; the data directory probe, the key check and the messages compile with
`-Wall -Wextra -Werror` against stubs and pass the cases of their unit tests,
including the HMAC against an independent `openssl` value. That compile does
not use Chromium's warning set. Two independent reviews read the patch and
the overlay against the 157 sources; the changes made after the second one
(the "no key yet" marker, the handling of an unusable record, the status
returned by the key check) were tested this way but not reviewed again.

Open until the candidate exists:

1. Everything compiles under Chromium's warnings (among them
   `-Wunsafe-buffer-usage` for `ahoi/`, which may object to `d_name` and to
   the raw `read`/`write` of the marker): the Objective-C++ guard, the
   changed upstream files, the four unit test files; GN target names,
   visibility and the `DEPS` rules (`checkdeps`).
2. Upstream tests still pass, in particular every `PrefHashStoreImpl*` and
   `PrefHashFilter*` case in `services_unittests` beyond the one expectation
   this patch changes, and `pref_hash_browsertest.cc`.
3. The data directory holds only what the probe expects when the guard is
   installed: `Local State`, `First Run`, Crashpad and component directories,
   the process singleton links, possibly `RunningChromeVersion`, and no
   profile file written by this run. An initial-preferences file that
   `first_run::ProcessInitialPreferences` copies to `Default/Preferences`
   before the guard would make a first start count as holding data; the
   repository contains no such file.
4. Every OSCrypt consumer waits for the key and none continues on a timeout:
   cookie store, login database, the deferred check of tracked preferences.
5. The alert appears while the profile's first window may already be open,
   and "Quit" leaves no half-written file. What the start wrote before the
   alert stays: preferences with a fresh HMAC and without encrypted hashes,
   session state, an exit type that makes the next start offer to restore
   pages.
6. The real Keychain answers as assumed: `errSecDuplicateItem` from
   `SecItemAdd` with the `0091` scope, and `errSecAuthFailed` or
   `errSecUserCanceled` for a refused prompt after a signature change.
7. After a start without key, the next start with the key keeps
   `extensions.settings`.
8. The guard's own wiring works. `safe_storage_guard_mac.mm` is in no test
   target: which directory counts as "no key yet", the skipped check for an
   unknown directory, `--use-mock-keychain` and the exit without message are
   first exercised by the browser build and the E2E plan (T8, T9).
9. No other code reads the Safe Storage secret. The sync OSCrypt backend is
   gone in 157 (`components/os_crypt/sync/os_crypt_mac.mm` does not exist at
   the tag); a grep for `KeychainPassword` in the tree confirms the callers.

## Known limits

- **Adoption of the legacy secret is off in the product.** A profile from
  before `0079` on a Mac that has only the `Chromium Safe Storage` item gets
  the "missing" message. Recovery by hand: copy the secret of that item into
  a new item `Ahoi Safe Storage`, account `Ahoi`. Whether such profiles still
  exist, and whether they deserve a guarded automatic path, is a decision for
  the owner of `0079`.
- **A directory without a record trusts the first secret it is given.** A
  profile from before the guard gets its record with its first key under
  the guard. If its item is lost before that, its start shows "missing" and
  writes no record; if any other, empty data directory is then started, a
  new item is created, and the profile's next start records and uses that
  wrong secret. Closing this needs a trial decryption of existing ciphertext
  (an encrypted preference hash or a cookie row) before a first record is
  written. That is not part of this patch; it is the recommended follow-up.
  The same sequence now also hits a profile from before `0079`, see above.
- A key that is permanently lost, or replaced, keeps Ahoi from starting with
  that data directory. That is the rule of the issue; recovery is a user
  decision.
- The alert is modal. An unattended start with an unreadable key waits for an
  answer unless it passes `--ahoi-safe-storage-no-dialog`.
- Quitting through the Dock or a logout while the alert is shown takes the
  orderly shutdown and writes preferences and session state. That is not
  destructive, see item 5 above.
- `0091` scopes only the exact names `Ahoi Safe Storage`/`Ahoi`. A test item
  is not scoped, so the E2E needs the real `HOME`.
- With `--user-data-dir` upstream never deletes undecryptable passwords
  (`login_database.cc:1035-1038`). The E2E therefore proves that the key is
  not replaced, that a wrong key is refused and that data stays readable; the
  deletion itself is covered by the rule that no consumer runs with a wrong
  or missing key.
- The guard is installed only while `kUseKeychainKeyProvider` is enabled, as
  it is by default. Without that feature there is no Keychain key provider.

## Unit tests on the candidate

```sh
autoninja -C out/<dir> ahoi/browser/os_crypt:ahoi_os_crypt_unittests \
  components_unittests services_unittests crypto_unittests
out/<dir>/ahoi_os_crypt_unittests
out/<dir>/components_unittests \
  --gtest_filter='KeychainPassword*:AhoiKeychainPassword*:KeychainKeyProvider*:OSCryptAsync*'
out/<dir>/services_unittests \
  --gtest_filter='PrefHashStoreImpl*:PrefHashFilter*:PrefHashCalculator*:Tracked*'
out/<dir>/crypto_unittests --gtest_filter='*Keychain*'
```

## E2E plan

Rules: a throwaway data directory through `--user-data-dir`, never a real
profile; always `--ahoi-safe-storage-test-item=<suffix>`; the only Safe
Storage items touched are `Ahoi Safe Storage Test E2E-A`, `... E2E-B` and
`... E2E-C`, which the candidate creates itself. Use a candidate without a
sync provider, so that the browser reads no other Keychain item either. No
step reads a secret; `security find-generic-password` without `-w` or `-g`
prints attributes only and does not prompt.

```sh
APP=<candidate>/AhoiBrowser.app/Contents/MacOS/AhoiBrowser
DIR="$(mktemp -d /tmp/ahoi-e2e-61.XXXXXX)"
find_item() { security find-generic-password -s "Ahoi Safe Storage Test $1" -a Ahoi; }
```

**T1 – empty data directory creates one key.** `find_item E2E-A` fails with
"could not be found" (exit 44). Start
`"$APP" --user-data-dir="$DIR/p" --ahoi-safe-storage-test-item=E2E-A`.
Expected: the browser opens without a message; `find_item E2E-A` succeeds;
note its `cdat` and `mdat`. Install one extension, sign in to a fixture site
that sets a persistent cookie, save one password. Quit normally.

**T2 – baseline.** Start again with the same arguments. Expected: no message,
the extension is installed and enabled, the site is still signed in, the saved
password is listed. Quit. Record the extension ID from `chrome://extensions`
and the row counts, read-only and only while the browser is not running:

```sh
sqlite3 "file:$DIR/p/Default/Network/Cookies?mode=ro" 'select count(*) from cookies'
sqlite3 "file:$DIR/p/Default/Login Data?mode=ro" 'select count(*) from logins'
```

**T3 – key missing with existing data.** Start the same directory with
`--ahoi-safe-storage-test-item=E2E-B`. Expected: after about three seconds the
"can't find its key" message, with "Try Again" and "Quit". The browser window
may already be open behind it. While it is shown: `find_item E2E-B` still
fails (no new item), `find_item E2E-A` shows the `mdat` from T1. "Try Again":
the message returns after about three seconds. "Quit": the process ends.
Afterwards `find_item E2E-B` still fails, the two row counts from T2 are
unchanged, and `"$DIR/p/Default/Extensions/<id>"` exists.

**T4 – key back.** Start with `E2E-A` again. Expected: no message; extension
installed and enabled, still signed in, saved password listed. This is the
proof that the start without key destroyed nothing, including the
`extensions.settings` hash.

**T5 – signature change with an installed extension.** Make a differently
signed copy of the candidate (the Developer ID build of #44 when it exists;
otherwise a copy re-signed ad hoc with
`codesign --force --deep --sign - "$DIR/Copy/AhoiBrowser.app"`). Compare the
`CDHash` lines of `codesign -dvvv` for both apps first: with equal hashes
macOS does not ask and the step shows nothing. Start the
copy with `--user-data-dir="$DIR/p" --ahoi-safe-storage-test-item=E2E-A`.
macOS asks whether the app may use `Ahoi Safe Storage Test E2E-A`.
- *Deny.* Expected: the "isn't allowed to read its key" message at once (no
  retries), `find_item E2E-A` unchanged (`mdat` from T1). "Quit". Then start
  the original candidate as in T4: extension, sign-in and password are all
  there.
- *Allow* (attended: macOS asks for the login keychain password, which only
  the user types). Expected: the copy starts without message; extension,
  sign-in and password are there.

**T6 – existing data never creates.** New directory `"$DIR/q"`, create
`"$DIR/q/Default/Preferences"` containing `{}` by hand, start with
`--ahoi-safe-storage-test-item=E2E-B`. Expected: the "can't find its key"
message; `find_item E2E-B` fails. "Quit".

**T7 – a key from another data directory is refused.** Start a new, empty
directory `"$DIR/r"` with `--ahoi-safe-storage-test-item=E2E-B`: it starts
without message and `find_item E2E-B` succeeds. Quit. Now start `"$DIR/p"`
with `E2E-B`. Expected: at once the "doesn't fit this data folder" message.
"Quit". The row counts from T2 are unchanged,
`"$DIR/p/Ahoi Safe Storage Check"` is unchanged, and a start of `"$DIR/p"`
with `E2E-A` shows extension, sign-in and password as in T4.

**T8 – unattended start.** Repeat the start of T7's last failing case with
`--ahoi-safe-storage-no-dialog`. Expected: no message, the process exits
with status 1 within a few seconds, the log names the status, and the checks
of T7 hold.

**T9 – a first start without key does not lock the directory out.** From an
SSH session to the same Mac, where a directly started browser cannot reach
the login keychain (`tools/desktop_e2e/browser_launch.sh`), start a new,
empty directory `"$DIR/s"` with `--ahoi-safe-storage-test-item=E2E-C
--ahoi-safe-storage-no-dialog`. Expected: the process exits with status 1
within a few seconds; `"$DIR/s/Ahoi Safe Storage Check"` holds exactly
`v1:none`; `find_item E2E-C`, run in the GUI session, fails. If the start
left no `"$DIR/s/Default/Preferences"`, create one containing `{}` by hand,
so that the directory counts as holding data. Now start `"$DIR/s"` with
`E2E-C` in the GUI session. Expected: no message; `find_item E2E-C`
succeeds; the check file now holds `v1:` and 64 hex digits. If the SSH start
created the item after all, the Keychain was reachable and the step proves
nothing: say so in the evidence instead of counting it as passed.

**Cleanup.** `security delete-generic-password -s "Ahoi Safe Storage Test
E2E-A" -a Ahoi`, the same for `E2E-B` and `E2E-C`, then remove the throwaway
directory by its literal path.
