#!/usr/bin/env bash
set -euo pipefail

bundle_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)

BUILDX_NO_DEFAULT_ATTESTATIONS=1 exec docker compose \
    --env-file "$bundle_dir/compose.env" \
    -f "$bundle_dir/deploy/server/compose.yaml" \
    -f "$bundle_dir/workers.compose.json" \
    down --remove-orphans "$@"
