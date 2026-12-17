#!/bin/sh
# The SP-16 release ZIP: Plugins/Nexus.clap and PluginDocs/hdslave Nexus-docs/ (the control guide and its pictures,
# the plug-in licence, the third-party notices and every licence), made by the sp16plugins packager, which
# checks that the .clap is a 32-bit ARM ELF file and the stick's layout.
#   tools/package-sp16.sh <sp16plugins checkout> build/Nexus-sp16.clap build/Nexus-<version>.zip
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 <sp16plugins checkout> <unit .clap> <output.zip>" >&2
    exit 2
fi
case "$3" in
    *.zip) ;;
    *) echo "Output must have a .zip extension" >&2; exit 2 ;;
esac
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$stage/docs/licenses"
cp "$2" "$stage/Nexus.clap"
cp "$repo"/docs/control-guides/sp16/README.md "$repo"/docs/control-guides/sp16/*.png "$stage/docs/"
cp "$repo/LICENSE.txt" "$repo/THIRD_PARTY.md" "$stage/docs/"
cp "$repo"/licenses/*.txt "$stage/docs/licenses/"
cp "$repo/third_party/clap/LICENSE" "$stage/docs/licenses/MIT-CLAP.txt"
cat > "$stage/docs/INSTALL.txt" <<'TEXT'
Unzip this archive at the root of the USB stick you start DriftOS from.
The plug-in is Plugins/Nexus.clap; pick it on a PLUGIN track.
TEXT
sh "$1/template/package.sh" --name "hdslave Nexus" "$stage/Nexus.clap" "$stage/docs" "$3"
