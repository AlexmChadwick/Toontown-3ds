#!/usr/bin/env bash
# Write the client release version (VERSION) and source commit to a C header.
# The file is replaced only when its content changes, so make rebuilds only what includes it.
#
#   tools/release/build_info.sh build/build_version.h
#
# A tracked change that is not committed adds -dirty; packaging refuses such a build.
set -euo pipefail
out=${1:?usage: build_info.sh OUTPUT}
root=$(cd "$(dirname "$0")/../.." && pwd)
version=$(tr -d ' \r\n' < "$root/VERSION")
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "error: VERSION must be MAJOR.MINOR.MICRO" >&2; exit 1; }
commit=$(git -C "$root" rev-parse HEAD 2>/dev/null || echo unknown)
if [ "$commit" != unknown ] &&
   [ -n "$(git -C "$root" status --porcelain --untracked-files=no --ignore-submodules=dirty)" ]; then
  commit="$commit-dirty"
fi
mkdir -p "$(dirname "$out")"
tmp=$(mktemp "$out.XXXXXX")
printf '#pragma once\n#define TT_CLIENT_VERSION "%s"\n#define TT_SOURCE_COMMIT "%s"\n' "$version" "$commit" > "$tmp"
if cmp -s "$tmp" "$out"; then rm -f "$tmp"; else mv "$tmp" "$out"; fi
