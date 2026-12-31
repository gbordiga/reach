#!/usr/bin/env bash
set -euo pipefail

# Builds Uplink + uplink-cli in MSYS2 UCRT64, stages Qt/QML/DLL dependencies,
# CA certificates, and licenses, then produces both a portable .zip and an
# Inno Setup installer .exe.

VERSION="${1:-}"
if [[ -z "$VERSION" ]]; then
  echo "Usage: $0 <version> [build-dir] [staging-dir] [dist-dir]" >&2
  exit 1
fi
BUILD_DIR="${2:-build-win}"
STAGING_DIR="${3:-staging-win}"
DIST_DIR="${4:-dist-win}"
UCRT_PREFIX="${MINGW_PREFIX:-/ucrt64}"
ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"

cd "$ROOT_DIR"
rm -rf "$STAGING_DIR" "$DIST_DIR"
mkdir -p "$STAGING_DIR" "$DIST_DIR"

# Generate multi-resolution Windows icon from share/uplink.svg when tooling is available.
ICON_ARGS=()
CMAKE_ICON_ARGS=()
ICON_PATH="$ROOT_DIR/$BUILD_DIR/uplink.ico"
mkdir -p "$BUILD_DIR"
if command -v magick >/dev/null 2>&1; then
  magick -background none "$ROOT_DIR/share/uplink.svg" \
    -define icon:auto-resize=256,128,64,48,32,16 "$ICON_PATH"
elif command -v rsvg-convert >/dev/null 2>&1 && command -v convert >/dev/null 2>&1; then
  rsvg-convert -w 256 -h 256 "$ROOT_DIR/share/uplink.svg" -o "$BUILD_DIR/uplink-256.png"
  convert "$BUILD_DIR/uplink-256.png" -define icon:auto-resize=256,128,64,48,32,16 "$ICON_PATH"
fi
if [[ -f "$ICON_PATH" ]]; then
  ICON_ARGS+=("/DAppIconFile=$(cygpath -w "$ICON_PATH")")
  CMAKE_ICON_ARGS+=("-DUPLINK_WIN_ICON=$ICON_PATH")
fi

echo "==> Configuring and building Uplink v$VERSION"
cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF \
  "${CMAKE_ICON_ARGS[@]}"
cmake --build "$BUILD_DIR" -j"$(nproc)"

echo "==> Copying executables"
cp "$BUILD_DIR/uplink.exe" "$STAGING_DIR/"
cp "$BUILD_DIR/uplink-cli.exe" "$STAGING_DIR/"

echo "==> Running windeployqt"
WINDEPLOYQT=""
for candidate in windeployqt6 windeployqt "$UCRT_PREFIX/bin/windeployqt6.exe" "$UCRT_PREFIX/bin/windeployqt.exe"; do
  if command -v "$candidate" >/dev/null 2>&1; then
    WINDEPLOYQT="$candidate"
    break
  fi
done
if [[ -z "$WINDEPLOYQT" ]]; then
  echo "windeployqt6 not found in PATH" >&2
  exit 1
fi
"$WINDEPLOYQT" --release --no-translations --qmldir "$ROOT_DIR/src" "$STAGING_DIR/uplink.exe"

# MSYS2 Qt is built with prefix paths such as share/qt6/qml and share/qt6/plugins.
# windeployqt lays files out as ./qml and ./platforms next to the executable, but
# developer MSYS2 builds do not ship qt.conf, so the relocated binary still looks
# under share/qt6 and Main.qml fails with "QtQuick.Controls plugin not found".
echo "==> Writing qt.conf for the relocated Windows layout"
cat > "$STAGING_DIR/qt.conf" <<'EOF'
[Paths]
Prefix = .
Plugins = .
QmlImports = qml
EOF
if [[ ! -f "$STAGING_DIR/qml/QtQuick/Controls/qtquickcontrols2plugin.dll" ]]; then
  echo "windeployqt did not deploy QtQuick.Controls into $STAGING_DIR/qml" >&2
  exit 1
fi

echo "==> Collecting non-Qt runtime DLLs from $UCRT_PREFIX/bin"
copy_dll_closure() {
  local changed=1
  while [[ "$changed" -eq 1 ]]; do
    changed=0
    while IFS= read -r -d '' bin; do
      while IFS= read -r dll; do
        [[ -z "$dll" || ! -f "$dll" ]] && continue
        local base
        base="$(basename "$dll")"
        if [[ ! -f "$STAGING_DIR/$base" ]]; then
          cp "$dll" "$STAGING_DIR/$base"
          changed=1
        fi
      done < <(ldd "$bin" 2>/dev/null | awk -v prefix="$UCRT_PREFIX/bin/" '
        $3 ~ "^" prefix { print $3 }
      ')
    done < <(find "$STAGING_DIR" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
  done
}
copy_dll_closure

echo "==> Copying optional FreeRDP channel plugins"
if [[ -d "$UCRT_PREFIX/lib/freerdp3" ]]; then
  mkdir -p "$STAGING_DIR/freerdp3"
  cp -a "$UCRT_PREFIX/lib/freerdp3/." "$STAGING_DIR/freerdp3/"
  copy_dll_closure
fi

echo "==> Copying CA certificate bundle for VNC TLS"
for ca in \
  "$UCRT_PREFIX/etc/ssl/certs/ca-bundle.crt" \
  "$UCRT_PREFIX/ssl/certs/ca-certificates.crt" \
  "/etc/ssl/certs/ca-certificates.crt"; do
  if [[ -f "$ca" ]]; then
    cp "$ca" "$STAGING_DIR/ca-bundle.crt"
    break
  fi
done

echo "==> Copying licenses"
mkdir -p "$STAGING_DIR/licenses"
cp "$ROOT_DIR/LICENSE" "$STAGING_DIR/LICENSE.txt"
cp "$ROOT_DIR/LICENSE" "$STAGING_DIR/licenses/uplink-MIT.txt"
for pkg in freerdp libvncserver openssl zlib; do
  for lic_dir in "$UCRT_PREFIX/share/licenses/${pkg}"*; do
    if [[ -d "$lic_dir" ]]; then
      cp -a "$lic_dir" "$STAGING_DIR/licenses/"
    fi
  done
done

echo "==> Creating portable zip"
PORTABLE_ZIP="uplink-${VERSION}-windows-x86_64-portable.zip"
if command -v zip >/dev/null 2>&1; then
  (cd "$STAGING_DIR" && zip -qr "$ROOT_DIR/$DIST_DIR/$PORTABLE_ZIP" .)
else
  powershell.exe -NoProfile -Command \
    "Compress-Archive -Path '$(cygpath -w "$ROOT_DIR/$STAGING_DIR")\\*' -DestinationPath '$(cygpath -w "$ROOT_DIR/$DIST_DIR/$PORTABLE_ZIP")' -Force"
fi
cp "$DIST_DIR/$PORTABLE_ZIP" "$DIST_DIR/uplink-latest-windows-x86_64-portable.zip"

echo "==> Building Inno Setup installer"
ISCC=""
for candidate in \
  iscc \
  ISCC.exe \
  "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" \
  "/c/Program Files/Inno Setup 6/ISCC.exe"; do
  if [[ -x "$candidate" ]] || command -v "$candidate" >/dev/null 2>&1; then
    ISCC="$candidate"
    break
  fi
done
if [[ -z "$ISCC" ]]; then
  echo "Inno Setup compiler (ISCC.exe) not found" >&2
  exit 1
fi

SETUP_BASE="uplink-${VERSION}-windows-x86_64-setup"
MSYS2_ARG_CONV_EXCL='*' "$ISCC" \
  "/DAppVersion=${VERSION}" \
  "/DStagingDir=$(cygpath -w "$ROOT_DIR/$STAGING_DIR")" \
  "/DOutputDir=$(cygpath -w "$ROOT_DIR/$DIST_DIR")" \
  "/DOutputBaseFilename=${SETUP_BASE}" \
  "${ICON_ARGS[@]}" \
  "$(cygpath -w "$ROOT_DIR/packaging/windows/uplink.iss")"

cp "$DIST_DIR/${SETUP_BASE}.exe" "$DIST_DIR/uplink-latest-windows-x86_64-setup.exe"

echo "==> Windows release artifacts ready:"
ls -lh "$DIST_DIR"
