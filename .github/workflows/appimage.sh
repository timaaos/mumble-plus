#!/usr/bin/env bash
# Package the existing native Linux build. Run from the repository root.
set -euo pipefail

export ARCH="$(uname -m)"
case "$ARCH" in
    x86_64)
        deploy_hash=36afdc02a991409fc418c110ecc23b1d0e89b792b437551d64a165c585efb0a1
        qt_hash=cfc1055b2b9dbc08412b579f20990b7b41a17b61beaa5847dc9477c96c9e9617
        ;;
    aarch64)
        deploy_hash=25703f02796c400e02126d3caa844048f6bc9701e38a723e3f2644346ecec287
        qt_hash=d5b5a9020065cefda8c7af7c9500f686b23640eac50c88201a81752c6ee2e49c
        ;;
    *) echo "Unsupported architecture: $ARCH" >&2; exit 1 ;;
esac

build="$(realpath "${1:-build}")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
app="$work/AppDir"
mkdir -p "$app/usr/bin"
install -m 755 "$build/mumble" "$app/usr/bin/mumble"
if [[ -d "$build/plugins" ]]; then
    mkdir "$app/usr/bin/plugins"
    find "$build/plugins" -maxdepth 1 -name '*.so' -exec cp -L -t "$app/usr/bin/plugins" {} +
fi
install -Dm644 LICENSE "$app/usr/share/doc/MumblePlus/LICENSE"
sed 's/^Name=Mumble$/Name=MumblePlus/;s/^Icon=mumble$/Icon=mumbleplus/' "$build/auxiliary_files/info.mumble.Mumble.desktop" > "$work/MumblePlus.desktop"
cp icons/mumble_256x256.png "$work/mumbleplus.png"

cd "$work"
# Refresh both architecture checksums when updating the continuous releases.
fetch_tool() {
    local tool="$1" file="$1-$ARCH.AppImage"
    curl -fLsS --retry 3 -o "$file" "https://github.com/linuxdeploy/$tool/releases/download/continuous/$file"
    echo "$2  $file" | sha256sum -c -
    chmod +x "$file"
}
fetch_tool linuxdeploy "$deploy_hash"
fetch_tool linuxdeploy-plugin-qt "$qt_hash"
export PATH="$work:$PATH"
export APPIMAGE_EXTRACT_AND_RUN=1
export QMAKE="$(command -v qmake6)"
export LDAI_OUTPUT="$build/MumblePlus-$ARCH.AppImage"
"./linuxdeploy-$ARCH.AppImage" --appdir "$app" -d MumblePlus.desktop -i mumbleplus.png \
    --plugin qt --output appimage
test -s "$LDAI_OUTPUT"
# Exercise the packaged X11 backend even on a headless runner.
QT_DEBUG_PLUGINS=0 QT_QPA_PLATFORM=xcb timeout 60 xvfb-run -a "$LDAI_OUTPUT" --version
