#!/usr/bin/env bash
# Sync clean public AhoiBrowser source and publish open-codec notarized DMG release.
set -euo pipefail
if [[ "${OSS_PUBLISH_SKIP:-0}" == "1" ]]; then
  echo "publish-oss: skipped (OSS_PUBLISH_SKIP=1)"
  exit 0
fi
exec "$HOME/.local/bin/oss-publish" ahoi-browser "$@"
