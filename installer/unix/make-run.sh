#!/bin/sh
# Packs install.sh and the built artefacts into one self-extracting file:
#   installer/unix/make-run.sh <artefact dir> <out.run>
# The artefact dir is build/DawCam_artefacts/Release or a folder holding DawCam.vst3 etc.
# Users run:  sh DawCam-<version>-linux.run [install.sh options]
# Everything after the file name goes to install.sh (--system, --vst3-dir, --uninstall ...).

set -eu

[ $# -eq 2 ] || { echo "usage: $0 <artefact dir> <out.run>" >&2; exit 1; }
src=$1
out=$2
here=$(cd "$(dirname "$0")" && pwd)

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

cp "$here/install.sh" "$stage/install.sh"
for name in VST3/DawCam.vst3 Standalone/DawCam AU/DawCam.component \
            Standalone/DawCam.app AAX/DawCam.aaxplugin \
            DawCam.vst3 DawCam DawCam.component DawCam.app DawCam.aaxplugin; do
    if [ -e "$src/$name" ] && [ ! -e "$stage/$(basename "$name")" ]; then
        cp -R "$src/$name" "$stage/"
    fi
done
[ -e "$stage/DawCam.vst3" ] || { echo "no DawCam.vst3 in $src" >&2; exit 1; }

# The stub finds the payload after the __PAYLOAD__ line, so it does not need a byte count.
cat > "$out" <<'EOF'
#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
line=$(awk '/^__PAYLOAD__$/ { print NR + 1; exit }' "$0")
tail -n +"$line" "$0" | tar -xzf - -C "$tmp"
sh "$tmp/install.sh" --source "$tmp" "$@"
exit $?
__PAYLOAD__
EOF
(cd "$stage" && tar -czf - .) >> "$out"
chmod 755 "$out"
echo "wrote $out"
