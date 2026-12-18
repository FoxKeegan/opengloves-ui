#!/usr/bin/env bash
# Build the OpenGloves UI for Linux as a browser app served by the sidecar (no Tauri / webkit2gtk needed).
#   linux/build.sh            -> dist-linux/ (sidecar, libopenvr_api.so, public/, opengloves-ui launcher)
#   linux/build.sh --install  -> also installs to ~/.local/share/opengloves/ui, ~/.local/bin/opengloves-ui and a menu entry
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# The 2022 toolchain (routify 2 / rollup 2) needs Node 16; fetch it through npx if the system Node is newer.
NODE="node"
if [ "$(node -p 'process.versions.node.split(".")[0]')" -gt 16 ]; then NODE="npx -y node@16"; fi

[ -d sidecar/libraries/asio/asio ] || git submodule update --init sidecar/libraries/asio
[ -d node_modules ] || npx -y yarn@1.22.22 install --frozen-lockfile --ignore-scripts --ignore-engines --non-interactive

$NODE node_modules/.bin/routify -b
UI_TARGET=browser $NODE node_modules/.bin/rollup -c

cmake -S sidecar -B sidecar/build -DCMAKE_BUILD_TYPE=Release
cmake --build sidecar/build --parallel

rm -rf dist-linux
mkdir -p dist-linux
cp sidecar/build/sidecar-x86_64-unknown-linux-gnu dist-linux/opengloves-ui-sidecar
cp sidecar/build/libopenvr_api.so dist-linux/
cp -r public dist-linux/public
rm -f dist-linux/public/build/*.map
cp linux/opengloves-ui dist-linux/
echo "Built dist-linux/ - run dist-linux/opengloves-ui (SteamVR must be running or will be started)."

if [ "${1:-}" = "--install" ]; then
  DEST="${XDG_DATA_HOME:-$HOME/.local/share}/opengloves/ui"
  rm -rf "$DEST"; mkdir -p "$DEST" "$HOME/.local/bin" "${XDG_DATA_HOME:-$HOME/.local/share}/applications"
  cp -r dist-linux/. "$DEST/"
  ln -sf "$DEST/opengloves-ui" "$HOME/.local/bin/opengloves-ui"
  cp src-tauri/icons/128x128.png "$DEST/icon.png"
  cat > "${XDG_DATA_HOME:-$HOME/.local/share}/applications/opengloves-ui.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=OpenGloves UI
Comment=Configure the OpenGloves / LucidGloves SteamVR driver
Exec=$DEST/opengloves-ui
Icon=$DEST/icon.png
Categories=Utility;Settings;
Terminal=false
DESKTOP
  echo "Installed to $DEST (launcher: opengloves-ui, and an 'OpenGloves UI' menu entry)."
fi
