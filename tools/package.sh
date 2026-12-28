#!/bin/bash
# Package Frank for a release: build and test it with vst/build.sh, then zip the folder an MPC loads
# into dist/, with a SHA-256 checksum beside it. Nothing is committed, tagged or uploaded.
#   tools/package.sh                 refuses a working tree with uncommitted changes
#   tools/package.sh --allow-dirty   packages it anyway, for a dry run
# The zip, Frank-<version>-mpc-sdk.zip, unpacks to one folder, "Sample Found - VST - Frank", which goes
# into "VST2 Plugins" on an MPC drive. The Open MPC catalog reads a release by that name and that
# single folder, so neither changes. The version is read from the source, where it is declared twice,
# and the two have to agree.
set -euo pipefail
cd "$(dirname "$0")/.."
SKIN="Sample Found - VST - Frank"
BUILT="vst/build/VST2 Plugins/$SKIN"

[ "${1:-}" = "--allow-dirty" ] || [ -z "$(git status --porcelain)" ] ||
  { git status --short; echo "uncommitted changes: commit them first, or pass --allow-dirty for a dry run"; exit 1; }

# The comment on PLUG_VERSION has to open with major.minor.patch; anything after it is free.
VERSION=$(sed -nE 's|^#define PLUG_VERSION[[:space:]]+[0-9]+[[:space:]]*/\*[[:space:]]*([0-9]+\.[0-9]+\.[0-9]+)[^0-9.].*|\1|p' vst/generate_vst.c)
NUMBER=$(sed -nE 's|^#define PLUG_VERSION[[:space:]]+([0-9]+).*|\1|p' vst/generate_vst.c)
V_SKIN=$(sed -nE 's/^VERSION = "([0-9.]+)"$/\1/p' tools/make_skin.py)
IFS=. read -r MAJOR MINOR PATCH <<< "$VERSION"
if [ -z "$VERSION" ] || [ "$V_SKIN" != "$VERSION.0" ] || [ "$NUMBER" != $((MAJOR * 10000 + MINOR * 100 + PATCH)) ]; then
  echo "the version does not agree with itself:"
  echo "  vst/generate_vst.c   PLUG_VERSION: ${NUMBER:-(not found)}, its comment: ${VERSION:-(not found)}"
  echo "  tools/make_skin.py   VERSION: ${V_SKIN:-(not found)}"
  exit 1
fi
ZIP="Frank-$VERSION-mpc-sdk.zip"
echo "== packaging $ZIP"

vst/build.sh
for f in plugin.json version.xml VST/generate-arm32.so VST/generate-arm64.so "Plugin Skins/TUI.json"; do
  [ -f "$BUILT/$f" ] || { echo "the build did not write $f"; exit 1; }
done
grep -q "\"version\": \"$VERSION\"" "$BUILT/plugin.json" || { echo "plugin.json does not say $VERSION"; exit 1; }

echo "== zipping"
STAGE=dist/.stage
rm -rf "$STAGE" "dist/$ZIP" "dist/$ZIP.sha256"
mkdir -p "$STAGE"
cp -Rp "$BUILT" "$STAGE/"
cp -p LICENSE.md README.md "$STAGE/$SKIN/"      # the license and the dataset's credit travel with every copy
find "$STAGE" -name .DS_Store -delete
(cd "$STAGE" && zip -q -X -r "../$ZIP" "$SKIN")
rm -rf "$STAGE"
(cd dist && shasum -a 256 "$ZIP" > "$ZIP.sha256" && shasum -a 256 -c "$ZIP.sha256")
unzip -l "dist/$ZIP"
echo "upload dist/$ZIP and dist/$ZIP.sha256 with the release"
