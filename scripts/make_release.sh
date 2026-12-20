#!/bin/bash
# Builds a release image for T-Boot from a git tag: release-<tag>/t-router-<tag>-app.bin + SHA256SUMS
# Usage: scripts/make_release.sh v0.1.0
set -eo pipefail
TAG="$1"
[ -n "$TAG" ] || { echo "usage: $0 vX.Y.Z" >&2; exit 1; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
git -C "$ROOT" rev-parse -q --verify "refs/tags/$TAG" >/dev/null || { echo "no git tag $TAG" >&2; exit 1; }
WT="$(mktemp -d)"
trap 'git -C "$ROOT" worktree remove --force "$WT"' EXIT
git -C "$ROOT" worktree add -q --detach "$WT" "$TAG"
grep -q "PROJECT_VER \"${TAG#v}\"" "$WT/CMakeLists.txt" || { echo "version in CMakeLists.txt is not ${TAG#v}" >&2; exit 1; }
"$WT/scripts/check_rules.sh"
"$WT/scripts/build.sh"
OUT="$ROOT/release-$TAG"
mkdir -p "$OUT"
cp "$WT/build/t-router.bin" "$OUT/t-router-$TAG-app.bin"
(cd "$OUT" && sha256sum "t-router-$TAG-app.bin" | tee SHA256SUMS)
