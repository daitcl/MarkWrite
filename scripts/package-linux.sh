#!/usr/bin/env bash
# Package a portable Linux tar.gz for MarkWrite using the Qt installation
# referenced by QT_ROOT_DIR (or QTDIR). Run from anywhere after a Release build.
set -euo pipefail

VERSION="${1:-0.4.0}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
QT_ROOT="${QT_ROOT_DIR:-${QTDIR:-}}"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
BIN="${BIN:-$BUILD_DIR/MarkWrite}"

if [[ -z "$QT_ROOT" || ! -d "$QT_ROOT" ]]; then
  echo "error: QT_ROOT_DIR (or QTDIR) is not set to a valid Qt prefix" >&2
  exit 1
fi
if [[ ! -x "$BIN" ]]; then
  echo "error: built executable not found: $BIN" >&2
  exit 1
fi

export LD_LIBRARY_PATH="$QT_ROOT/lib:$QT_ROOT/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"

BUNDLE_NAME="MarkWrite-${VERSION}-linux-x86_64"
BUNDLE="$ROOT/dist/$BUNDLE_NAME"
TARBALL="$ROOT/dist/${BUNDLE_NAME}.tar.gz"

rm -rf "$BUNDLE"
mkdir -p "$BUNDLE"/{lib,plugins,libexec,resources,translations}
cp "$BIN" "$BUNDLE/MarkWrite"
chmod +x "$BUNDLE/MarkWrite"

cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY_NOTICES.md" "$BUNDLE/"
cp -R "$ROOT/licenses" "$BUNDLE/licenses"

cat > "$BUNDLE/qt.conf" <<'EOF'
[Paths]
Prefix=.
Libraries=lib
Plugins=plugins
LibraryExecutables=libexec
Resources=resources
Translations=translations
EOF

cat > "$BUNDLE/libexec/qt.conf" <<'EOF'
[Paths]
Prefix=..
Libraries=lib
Plugins=plugins
LibraryExecutables=libexec
Resources=resources
Translations=translations
EOF

copy_qt_libs() {
  local target="$1"
  ldd "$target" 2>/dev/null | awk '{for (i = 1; i <= NF; ++i) if ($i == "=>") { print $(i + 1); break }}' | while read -r lib; do
    [[ -n "$lib" && "$lib" == "$QT_ROOT"/* && -f "$lib" ]] || continue
    cp -nL "$lib" "$BUNDLE/lib/" || true
  done
}

copy_qt_libs "$BUNDLE/MarkWrite"

HELPER=""
for candidate in "$QT_ROOT/libexec/QtWebEngineProcess" "$QT_ROOT/bin/QtWebEngineProcess" "$QT_ROOT/lib/QtWebEngineProcess"; do
  if [[ -x "$candidate" ]]; then
    HELPER="$candidate"
    break
  fi
done
if [[ -n "$HELPER" ]]; then
  cp -L "$HELPER" "$BUNDLE/libexec/QtWebEngineProcess"
  chmod +x "$BUNDLE/libexec/QtWebEngineProcess"
  copy_qt_libs "$BUNDLE/libexec/QtWebEngineProcess"
else
  echo "warning: QtWebEngineProcess not found under $QT_ROOT" >&2
fi

for plugin_dir in \
  platforms xcbglintegrations imageformats iconengines networkinformation \
  platforminputcontexts platformthemes tls egldeviceintegrations generic \
  wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration; do
  if [[ -d "$QT_ROOT/plugins/$plugin_dir" ]]; then
    cp -R "$QT_ROOT/plugins/$plugin_dir" "$BUNDLE/plugins/"
  fi
done

if [[ -d "$QT_ROOT/resources" ]]; then
  cp -R "$QT_ROOT/resources/." "$BUNDLE/resources/"
fi
if [[ -d "$QT_ROOT/translations/qtwebengine_locales" ]]; then
  cp -R "$QT_ROOT/translations/qtwebengine_locales" "$BUNDLE/translations/"
fi
for qm in qtbase_zh_CN.qm qt_zh_CN.qm; do
  if [[ -f "$QT_ROOT/translations/$qm" ]]; then
    cp "$QT_ROOT/translations/$qm" "$BUNDLE/translations/"
  fi
done

if command -v patchelf >/dev/null 2>&1; then
  patchelf --set-rpath '$ORIGIN/lib' "$BUNDLE/MarkWrite"
  if [[ -f "$BUNDLE/libexec/QtWebEngineProcess" ]]; then
    patchelf --set-rpath '$ORIGIN/../lib' "$BUNDLE/libexec/QtWebEngineProcess"
  fi
  while IFS= read -r -d '' lib; do
    patchelf --set-rpath '$ORIGIN' "$lib" || true
  done < <(find "$BUNDLE/lib" -maxdepth 1 -type f \( -name '*.so' -o -name '*.so.*' \) -print0)
else
  echo "warning: patchelf not found; binary may keep build-time Qt rpath" >&2
fi

rm -f "$TARBALL"
tar -C "$ROOT/dist" -czf "$TARBALL" "$BUNDLE_NAME"
echo "Created $TARBALL"