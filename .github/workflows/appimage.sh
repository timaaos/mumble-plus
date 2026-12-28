#!/usr/bin/env bash
# Package the existing native Linux build. Run from the repository root.
set -euo pipefail

ARCH="$(uname -m)"
export ARCH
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
if [[ -n "${QT_ROOT_DIR:-}" ]]; then
    QMAKE="$QT_ROOT_DIR/bin/qmake"
else
    QMAKE="$(command -v qmake6)"
fi
export QMAKE
# linuxdeploy-plugin-qt defaults to XCB. Include the Wayland platform
# plugins from this Qt build and the matching shell/graphics integrations.
qt_plugins=$("$QMAKE" -query QT_INSTALL_PLUGINS)
# linuxdeploy scans every SQL driver, including ones with proprietary dependencies.
# Expose just SQLite to its qmake queries without modifying the cached Qt SDK.
export DEPLOY_QMAKE="$QMAKE" DEPLOY_PLUGINS="$work/qt-plugins"
mkdir -p "$DEPLOY_PLUGINS/sqldrivers"
cp -L "$qt_plugins/sqldrivers/libqsqlite.so" "$DEPLOY_PLUGINS/sqldrivers/"
for directory in "$qt_plugins"/*; do
    [[ -d "$directory" && ${directory##*/} != sqldrivers ]] || continue
    ln -s "$directory" "$DEPLOY_PLUGINS/"
done
QMAKE="$work/qmake"
cat > "$QMAKE" <<'EOF'
#!/usr/bin/env bash
set -eo pipefail
if [[ $1 == -query ]]; then
    if [[ ${2:-} == QT_INSTALL_PLUGINS ]]; then
        echo "$DEPLOY_PLUGINS"
    else
        "$DEPLOY_QMAKE" "$@" | awk '/^QT_INSTALL_PLUGINS:/ {$0 = "QT_INSTALL_PLUGINS:" ENVIRON["DEPLOY_PLUGINS"]} {print}'
    fi
else
    exec "$DEPLOY_QMAKE" "$@"
fi
EOF
chmod +x "$QMAKE"
wayland_plugins=()
for plugin in "$qt_plugins"/platforms/libqwayland*.so; do
    if [[ -f "$plugin" ]]; then
        wayland_plugins+=("${plugin##*/}")
    fi
done
if (( ${#wayland_plugins[@]} == 0 )); then
    echo "No Qt Wayland platform plugin in $qt_plugins/platforms" >&2
    exit 1
fi
EXTRA_PLATFORM_PLUGINS=$(IFS=';'; echo "${wayland_plugins[*]}")
export EXTRA_PLATFORM_PLUGINS
export EXTRA_QT_MODULES="waylandcompositor;multimedia"
mkdir -p "$app/usr/plugins/multimedia"
cp -L "$qt_plugins"/multimedia/*.so "$app/usr/plugins/multimedia/"
test -f "$app/usr/plugins/multimedia/libffmpegmediaplugin.so"
export LDAI_OUTPUT="$build/MumblePlus-$ARCH.AppImage"
"./linuxdeploy-$ARCH.AppImage" --appdir "$app" -d MumblePlus.desktop -i mumbleplus.png \
    --plugin qt --output appimage
test -s "$LDAI_OUTPUT"
test -s "$app/usr/plugins/sqldrivers/libqsqlite.so"
# Exercise the bundled backend without the runner's Qt or library search paths.
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH QML2_IMPORT_PATH QML_IMPORT_PATH LD_LIBRARY_PATH
export QT_MEDIA_BACKEND=ffmpeg
# Exercise the packaged X11 backend even on a headless runner.
QT_DEBUG_PLUGINS=0 QT_QPA_PLATFORM=xcb timeout 60 xvfb-run -a "$LDAI_OUTPUT" --check-video

# Test native Wayland independently of Xwayland and host Qt plugins.
(
    unset DISPLAY WAYLAND_SOCKET
    export XDG_RUNTIME_DIR="$work/runtime" WAYLAND_DISPLAY=mumbleplus-test
    mkdir -m 700 "$XDG_RUNTIME_DIR"
    weston --backend=headless-backend.so --no-config --idle-time=0 --socket="$WAYLAND_DISPLAY" &
    compositor=$!
    trap 'kill "$compositor" 2>/dev/null || true; wait "$compositor" || true' EXIT
    for _ in {1..100}; do
        [[ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]] && break
        kill -0 "$compositor" || exit 1
        sleep 0.1
    done
    test -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY"
    QT_DEBUG_PLUGINS=0 QT_QPA_PLATFORM=wayland timeout 60 "$LDAI_OUTPUT" --check-video
)
