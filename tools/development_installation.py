#!/usr/bin/env python3
"""Install a verified Ahoi development bundle for installed-app E2E work."""

from __future__ import annotations

import argparse
import os
import pathlib
import sys
from typing import Callable, Optional

from release.common import (
    ReleaseError,
    bundle_identity,
    load_json,
    read_bundle_plist,
    sha256_file,
    run,
)
from release.signing import verify_signed_app
from verify_macos_entitlements import development_acceptance_policy, load_policy
from release.installation import (
    CopyBundle,
    RenameBundle,
    ProcessInspector,
    install_verified_app_transaction,
    reserve_installer_artifact_output,
)


ROOT = pathlib.Path(__file__).resolve().parents[1]
INSTALL_PATH = pathlib.Path("/Applications/AhoiBrowser.app")
VERIFY_SCRIPT = ROOT / "scripts/verify-built-app.sh"

BundleCheck = Callable[[pathlib.Path], None]


def _development_bundle_policy() -> dict:
    product = load_json(ROOT / "config/product.json")
    if not isinstance(product, dict):
        raise ReleaseError("config/product.json must contain an object")
    name = product.get("name")
    identifier = product.get("bundleId")
    if not isinstance(name, str) or not name:
        raise ReleaseError("product name is missing")
    if not isinstance(identifier, str) or not identifier:
        raise ReleaseError("product bundle ID is missing")
    return {
        "name": name,
        "identifier": identifier,
        "buildProfile": "dev",
    }


def _require_verifier_script(path: pathlib.Path) -> str:
    if (
        not path.is_absolute()
        or path.is_symlink()
        or not path.is_file()
        or path.resolve(strict=True) != path
        or not os.access(path, os.X_OK)
    ):
        raise ReleaseError(f"development verifier must be a canonical executable: {path}")
    return sha256_file(path)


def verify_development_bundle(app: pathlib.Path) -> None:
    """Apply the repository's complete stamped/signed build verification contract."""
    if "AHOI_SYNC_ACCEPTANCE_SCOPE_ID" in read_bundle_plist(app):
        raise ReleaseError("isolated CloudKit candidate requires --acceptance-scope")
    run([str(VERIFY_SCRIPT), str(app)], cwd=ROOT)


def sync_capability(app: pathlib.Path) -> str:
    """Name whether the bundle carries the CloudKit signing contract."""
    if not (app / "Contents/embedded.provisionprofile").exists():
        return "provider-free"
    stamps = read_bundle_plist(app)
    if (stamps.get("AhoiMacCloudKitSigningProfile") != "cloudkit-development" or
            not stamps.get("AHOI_CLOUDKIT_CONTAINER_ID")):
        return "provider-free"
    return "cloudkit-development"


def install_development_app(
    app: pathlib.Path,
    *,
    output: pathlib.Path,
    required_install_path: pathlib.Path = INSTALL_PATH,
    verifier: BundleCheck = verify_development_bundle,
    copy_bundle: Optional[CopyBundle] = None,
    exchange_bundle: Optional[RenameBundle] = None,
    move_exclusive: Optional[RenameBundle] = None,
    process_inspector: Optional[ProcessInspector] = None,
    acceptance_scope: Optional[pathlib.Path] = None,
    allow_without_sync: bool = False,
) -> dict:
    """Verify, atomically activate, reverify, and receipt one AhoiDev bundle."""
    provider_free = sync_capability(app) == "provider-free"
    # The installed working app is the user's daily profile: a provider-free
    # bundle there turns Ahoi Sync off in every profile without any visible
    # error. Refuse instead of warning, and keep the deliberate exception
    # explicit in argv and in the receipt.
    if provider_free and required_install_path == INSTALL_PATH and not allow_without_sync:
        raise ReleaseError(
            "refusing to install a provider-free bundle at "
            f"{INSTALL_PATH}: it has no CloudKit entitlements and would stop "
            "Ahoi Sync in every profile; install through "
            "scripts/install-dev-app-cloudkit.sh, or pass --without-sync to "
            "accept the loss of Sync on purpose"
        )
    verifier_sha256 = _require_verifier_script(VERIFY_SCRIPT)
    scope_binding = None
    entitlement_policy = ROOT / "config/macos-entitlements.json"
    if acceptance_scope is not None:
        if verifier is not verify_development_bundle:
            raise ReleaseError("acceptance scope requires the canonical signature verifier")
        try:
            scoped = development_acceptance_policy(
                load_policy(entitlement_policy), acceptance_scope, "cloudkit-development"
            )
        except (SystemExit, OSError, ValueError) as error:
            raise ReleaseError(str(error)) from error
        scope_binding = scoped["acceptanceScope"]
        policy_sha256 = sha256_file(entitlement_policy)
        expected_team = os.environ.get("AHOI_TEAM_ID", "")
        expected_authority = os.environ.get("AHOI_CODESIGN_IDENTITY", "")
        if not expected_team or not expected_authority:
            raise ReleaseError("scoped install requires AHOI_TEAM_ID and AHOI_CODESIGN_IDENTITY")

        def verify_scoped_bundle(target: pathlib.Path) -> None:
            if (sha256_file(acceptance_scope) != scope_binding["sha256"] or
                    sha256_file(entitlement_policy) != policy_sha256):
                raise ReleaseError("Development scope or entitlement policy changed")
            verify_signed_app(
                target,
                expected_team=expected_team,
                expected_authority=expected_authority,
                policy_path=entitlement_policy,
                signing_profile_name="cloudkit-development",
                acceptance_scope=acceptance_scope,
            )
            if (sha256_file(acceptance_scope) != scope_binding["sha256"] or
                    sha256_file(entitlement_policy) != policy_sha256):
                raise ReleaseError("Development scope or entitlement policy changed during verification")

        verifier = verify_scoped_bundle
    artifact_reservation = reserve_installer_artifact_output(
        output,
        app=app,
        required_install_path=required_install_path,
        name="development installation receipt",
    )

    def pinned_verifier(target: pathlib.Path) -> None:
        if _require_verifier_script(VERIFY_SCRIPT) != verifier_sha256:
            raise ReleaseError("development verifier changed before execution")
        verifier(target)
        if _require_verifier_script(VERIFY_SCRIPT) != verifier_sha256:
            raise ReleaseError("development verifier changed during execution")

    def finalize(target: pathlib.Path, installation: dict) -> dict:
        pinned_verifier(target)
        installed_identity = bundle_identity(target)
        receipt = {
            "schemaVersion": 1,
            "kind": "development-installation-receipt",
            "releaseEvidenceEligible": False,
            "bundle": installed_identity,
            "verification": {
                "semantics": "scripts/verify-built-app.sh",
                "scriptSha256": verifier_sha256,
                "candidateVerifiedBeforeStaging": True,
                "sameVolumeCopyVerified": True,
                "installedBundleVerifiedAfterActivation": True,
            },
            "installation": installation,
        }
        if scope_binding is not None:
            receipt["verification"]["acceptanceScope"] = scope_binding
            receipt["verification"]["entitlementPolicySha256"] = policy_sha256
            receipt["verification"]["cloudKitSigningProfile"] = "cloudkit-development"
        receipt["syncCapability"] = {
            "cloudKitEntitlements": "absent" if provider_free else "present",
            "explicitWithoutSync": bool(provider_free and allow_without_sync),
        }
        if _require_verifier_script(VERIFY_SCRIPT) != verifier_sha256:
            raise ReleaseError(
                "development verifier changed before receipt publication"
            )
        artifact_reservation.publish_json(receipt)
        return receipt

    transaction_arguments = {}
    for name, value in (
        ("copy_bundle", copy_bundle),
        ("exchange_bundle", exchange_bundle),
        ("move_exclusive", move_exclusive),
        ("process_inspector", process_inspector),
    ):
        if value is not None:
            transaction_arguments[name] = value

    try:
        return install_verified_app_transaction(
            app,
            expected_bundle=_development_bundle_policy(),
            required_install_path=required_install_path,
            verify_candidate=pinned_verifier,
            verify_staged_bundle=pinned_verifier,
            finalize_installation=finalize,
            artifact_reservation=artifact_reservation,
            **transaction_arguments,
        )
    except BaseException:
        if not artifact_reservation.closed:
            artifact_reservation.abort()
        raise


def sync_capability_warning(app: pathlib.Path) -> Optional[str]:
    """Name the silent consequence of installing a provider-free bundle."""
    if (app / "Contents/embedded.provisionprofile").exists():
        return None
    return (
        "warning: installed without CloudKit entitlements, so Ahoi Sync stays off "
        "in every profile; use scripts/install-dev-app-cloudkit.sh to keep it"
    )


def parser() -> argparse.ArgumentParser:
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument(
        "--app",
        required=True,
        help="absolute canonical path to the signed AhoiDev/AhoiBrowser.app",
    )
    result.add_argument(
        "--output",
        required=True,
        help="new immutable JSON receipt path outside /Applications",
    )
    result.add_argument("--acceptance-scope", type=pathlib.Path,
                        help="same isolated Development scope JSON as preparation/signing")
    result.add_argument("--without-sync", action="store_true",
                        help="deliberately install a provider-free bundle; Ahoi Sync "
                             "then stays off in every profile and the receipt records it")
    return result


def main(argv: Optional[list[str]] = None) -> int:
    arguments = parser().parse_args(argv)
    candidate = pathlib.Path(arguments.app)
    if not candidate.is_absolute():
        print("development install error: --app must be absolute", file=sys.stderr)
        return 2
    output = pathlib.Path(arguments.output).resolve()
    try:
        install_development_app(candidate, output=output,
                                acceptance_scope=arguments.acceptance_scope,
                                allow_without_sync=arguments.without_sync)
    except ReleaseError as error:
        print(f"development install error: {error}", file=sys.stderr)
        return 2
    print(f"installed verified AhoiDev at {INSTALL_PATH}")
    if arguments.without_sync:
        warning = sync_capability_warning(INSTALL_PATH)
        if warning:
            print(warning, file=sys.stderr)
    print(f"development installation receipt: {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
