#!/bin/sh
# The SP-16 release ZIP, whose contents are dragged into the stick's Plugins folder: Nexus.clap and Nexus/docs/ (the
# control guide and its pictures, the plug-in licence, the third-party notices and every licence). The sp16plugins
# packager makes it and checks that the .clap is a 32-bit ARM ELF file.
#   tools/package-sp16.sh <sp16plugins checkout> [<unit .clap> [<output.zip>]]
# Without them: build/Nexus-sp16.clap, into build/Nexus-<version>-SP-16.zip.
set -eu
if [ "$#" -lt 1 ] || [ "$#" -gt 3 ]; then
    echo "Usage: $0 <sp16plugins checkout> [<unit .clap> [<output.zip>]]" >&2
    exit 2
fi
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
version=$(sed -n 's/^SP16_VERSION := //p' "$repo/Makefile")
clap=${2:-$repo/build/Nexus-sp16.clap}
out=${3:-$repo/build/Nexus-$version-SP-16.zip}
if [ "$(basename -- "$out")" != "Nexus-$version-SP-16.zip" ]; then
    echo "Name the ZIP Nexus-$version-SP-16.zip" >&2
    exit 2
fi
guide=$repo/docs/control-guides/sp16
LC_ALL=C grep -aFq "$version" "$clap" || { echo "$clap is not version $version: build it again" >&2; exit 1; }
grep -Fq "$version" "$guide/README.md" || { echo "The SP-16 guide does not say $version" >&2; exit 1; }
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$stage/docs/licenses"
cp "$clap" "$stage/Nexus.clap"
cp "$guide/README.md" "$guide"/*.png "$stage/docs/"
cp "$repo/LICENSE.txt" "$stage/docs/"
cp "$repo"/licenses/*.txt "$stage/docs/licenses/"
cp "$repo/third_party/clap/LICENSE" "$stage/docs/licenses/MIT-CLAP.txt"
# The unit's build has no Melodee page: its header's notice and licence, and that page's font, stay out. What changed in
# Plaits is in the repository.
rm "$stage/docs/licenses/MIT-melodee-screen.txt" "$stage/docs/licenses/OFL-departure-mono.txt"
grep -v -e '^| `src/melodee_screen.h` |' -e '^| Departure Mono |' "$repo/THIRD_PARTY.md" \
    | sed 's|(third_party/clap/LICENSE)|(licenses/MIT-CLAP.txt)|; s|(third_party/eurorack/NOTES.md)|(https://github.com/hdslave/hdslave-Nexus-Synth/blob/main/third_party/eurorack/NOTES.md)|' \
    > "$stage/docs/THIRD_PARTY.md"
cat > "$stage/docs/INSTALL.txt" <<TEXT
hdslave Nexus $version for SP-16

1. Unzip this file on your computer.
2. On the USB stick you start DriftOS from, open the Plugins folder. If the
   stick has none, make it at the root of the stick.
3. Drag these two into the Plugins folder:
     Nexus.clap
     Nexus   (a folder: this file, the guide and the licenses are in it)
   If the computer asks, replace the older copies of these two.
4. Eject the stick before you pull it out.

In DriftOS, pick hdslave Nexus on a PLUGIN track. README.md is the guide to its
controls.

Older releases kept the guide in PluginDocs/hdslave Nexus-docs on the
stick. You can delete that folder.
TEXT
# Nothing of another device's (SPEC 2.5): not in the binary, not in the text.
if LC_ALL=C grep -aEq 'melodee\.screen|sample\.screen|pad_layout' "$stage/Nexus.clap" \
    || LC_ALL=C grep -aiE 'mpc|melodee|akai' "$stage"/docs/*.md "$stage"/docs/*.txt; then
    echo "The SP-16 ZIP would carry another device's screen or text" >&2
    exit 1
fi
sh "$1/template/package.sh" "$stage/Nexus.clap" "$stage/docs" "$out"
