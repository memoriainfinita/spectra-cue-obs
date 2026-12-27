#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Packages the OBS plugin for installation on another Mac. The macOS counterpart
# of tools/package_plugin.ps1, with the same layout under dist/<date>/:
#   spectra-cue-obs-<date>-macos.pkg   the installer
#   spectra-cue-obs-<date>-macos.zip   the same files, for copying by hand
#
# Signed ad hoc unless these name identities in the keychain:
#   SPECTRA_SIGN_APP="Developer ID Application: ..."   the plugin
#   SPECTRA_SIGN_PKG="Developer ID Installer: ..."     the installer
set -eu

repo=$(cd "$(dirname "$0")/.." && pwd)
here="$repo/tools/macos"
built="$repo/host/build-plugin/RelWithDebInfo/spectra-cue-obs.plugin"
binary="$built/Contents/MacOS/spectra-cue-obs"
id=io.github.memoriainfinita.spectra-cue-obs

die() { echo "error: $*" >&2; exit 1; }

[ -f "$binary" ] || die "no plugin at $built. Build it first, see BUILDING.md"

# A plugin older than its sources is a stale binary, and it lies the same way on
# another machine as it does here. The tests never enter it.
newer=$(find "$repo/core" "$repo/host" \( -name 'build*' -o -name tests \) -prune -o \
    \( -name '*.cpp' -o -name '*.h' -o -name CMakeLists.txt \) -newer "$binary" -print | head -1)
[ -z "$newer" ] || die "the plugin is older than $newer. Rebuild before packaging"

for arch in arm64 x86_64; do
    lipo "$binary" -verify_arch "$arch" || die "the plugin has no $arch code"
done

version=$(sed -n 's/^project(spectra-host VERSION \([0-9.]*\).*/\1/p' "$repo/host/CMakeLists.txt")
[ -n "$version" ] || die "no project VERSION in host/CMakeLists.txt"

# The binary carries its own copy of the version, the one OBS logs. A build right
# after changing it can reuse the old object, and then only that copy is wrong.
thin=$(mktemp)
for arch in arm64 x86_64; do
    lipo "$binary" -thin "$arch" -output "$thin"
    LC_ALL=C tr '\000' '\n' < "$thin" | LC_ALL=C grep -a -F -x -c -- "$version" >/dev/null || {
        rm -f "$thin"
        die "the $arch code of the plugin does not say version $version. Build it again from scratch"
    }
done
rm -f "$thin"

# One folder per build. An earlier one of the same day is renamed, never
# overwritten. Windows and macOS builds live on different machines, but a dist
# carried over from the other one is kept the same way.
stamp=$(date +%Y-%m-%d)
out="$repo/dist/$stamp"
[ ! -e "$out" ] || mv "$out" "$out-prev-$(date +%H%M%S)"
staging="$out/spectra-cue-obs-$stamp-macos"
plugin="$staging/spectra-cue-obs.plugin"
mkdir -p "$staging"

# --- the plugin: what the code looks for and the licenses. The audio/, image/
# and video/ fixtures and the Node suite are development material.
ditto --noextattr "$built" "$plugin"
data="$plugin/Contents/Resources"
rm -rf "$data/audio" "$data/image" "$data/video" "$data/test-show.spectra" "$plugin/Contents/_CodeSignature"
find "$data/ui" -name '*.test.mjs' -delete
cp "$repo/LICENSE" "$data/LICENSE.txt"
cp "$repo/THIRD_PARTY_NOTICES.md" "$data/"
# What the OBS Plugin Manager shows; see the note in package_plugin.ps1.
cat > "$data/manifest.json" <<JSON
{
    "display_name": "Spectra Cue",
    "id": "spectra-cue-obs",
    "version": "$version",
    "description": "Cue-based show control for OBS Studio: audio, video, image and control cues.",
    "urls": {
        "repository": "https://github.com/memoriainfinita/spectra-cue-obs",
        "website": "https://github.com/memoriainfinita/spectra-cue-obs#readme",
        "support": "https://github.com/memoriainfinita/spectra-cue-obs/issues"
    }
}
JSON
# The debug map names every object file by its path on the machine that built it.
strip -S "$plugin/Contents/MacOS/spectra-cue-obs" 2>/dev/null
if [ -n "${SPECTRA_SIGN_APP:-}" ]; then
    codesign --force --options runtime --timestamp --sign "$SPECTRA_SIGN_APP" "$plugin"
else
    codesign --force --sign - "$plugin"
fi
codesign --verify --strict "$plugin"
if LC_ALL=C grep -rlF "$HOME" "$plugin"; then die "the files above name this machine's home folder"; fi

# --- the example shows, beside the plugin and not inside: a show gets edited and
# saved, and the next update replaces the plugin whole.
ditto --noextattr "$repo/examples/shows" "$staging/example-shows"
find "$staging/example-shows" \( -name '*.bak' -o -name '*.autosave' -o -name .DS_Store \) -delete

cp "$here/INSTALL.txt" "$staging/INSTALL.txt"
ditto -c -k --norsrc --keepParent "$staging" "$staging.zip"

# --- the installer. For the current user only, so it asks for no password.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/root" "$work/scripts"
ditto "$plugin" "$work/root/spectra-cue-obs.plugin"
cp "$here/scripts/postinstall" "$work/scripts/"
chmod 755 "$work/scripts/postinstall"
ditto "$staging/example-shows" "$work/scripts/example-shows"

# Not relocatable: otherwise the installer looks for any other copy of the
# bundle on the disk, one moved aside for instance, and updates that one.
pkgbuild --analyze --root "$work/root" "$work/component.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$work/component.plist"
plutil -replace 0.BundleIsVersionChecked -bool NO "$work/component.plist"
pkgbuild --root "$work/root" --component-plist "$work/component.plist" --scripts "$work/scripts" \
    --identifier "$id" --version "$version" \
    --install-location "/Library/Application Support/obs-studio/plugins" "$work/plugin.pkg" >/dev/null

sed -e "s/@ID@/$id/g" -e "s/@VERSION@/$version/g" "$here/distribution.xml" > "$work/distribution.xml"
if [ -n "${SPECTRA_SIGN_PKG:-}" ]; then set -- --sign "$SPECTRA_SIGN_PKG"; else set --; fi
productbuild --distribution "$work/distribution.xml" --resources "$here/resources" \
    --package-path "$work" "$@" "$staging.pkg" >/dev/null

du -h "$staging.pkg" "$staging.zip"
echo "version $version, $(find "$staging" -type f | wc -l | tr -d ' ') files, plugin built $(date -r "$binary" '+%Y-%m-%d %H:%M')"
