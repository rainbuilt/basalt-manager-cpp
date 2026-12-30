#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN_SRC="${ROOT_DIR}/build/basalt-manager"

if [[ ! -x "${BIN_SRC}" ]]; then
    echo "Binary not found at ${BIN_SRC}. Run scripts/build-podman.sh first." >&2
    exit 1
fi

DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
BIN_DIR="$HOME/.local/bin"
LOCALES_DST="${DATA_HOME}/basalt-manager/locales"
HICOLOR_DIR="${DATA_HOME}/icons/hicolor"
SVG_ICON_DST="${HICOLOR_DIR}/scalable/apps/basalt-manager.svg"
PNG_ICON_256="${HICOLOR_DIR}/256x256/apps/basalt-manager.png"
DESKTOP_DST="${DATA_HOME}/applications/basalt-manager.desktop"

mkdir -p "${BIN_DIR}" "${LOCALES_DST}" "$(dirname "${SVG_ICON_DST}")" "$(dirname "${DESKTOP_DST}")"

install -m 0755 "${BIN_SRC}" "${BIN_DIR}/basalt-manager"
cp -f "${ROOT_DIR}/locales/"*.json "${LOCALES_DST}/"
install -m 0644 "${ROOT_DIR}/pics/app-icon.svg" "${SVG_ICON_DST}"

# Export crisp multi-size PNG icons (16..512) into hicolor using the binary's Qt6 SVG renderer
QT_QPA_PLATFORM=offscreen "${BIN_DIR}/basalt-manager" --export-icons "${HICOLOR_DIR}"

# Remove stale icon-theme.cache if no local index.theme exists (an empty cache breaks KIconLoader)
if [[ ! -f "${HICOLOR_DIR}/index.theme" && -f "${HICOLOR_DIR}/icon-theme.cache" ]]; then
    rm -f "${HICOLOR_DIR}/icon-theme.cache"
fi

# Point desktop entry directly to the 256x256 PNG so KRunner/Plasma show it immediately
ICON_FIELD="basalt-manager"
if [[ -f "${PNG_ICON_256}" ]]; then
    ICON_FIELD="${PNG_ICON_256}"
fi

cat > "${DESKTOP_DST}" <<EOF
[Desktop Entry]
Type=Application
Name=Basalt Manager
GenericName=Local LLM Engine Manager
Comment=Lightweight C++/Qt6 tray and control center for the Basalt inference engine
Exec=${BIN_DIR}/basalt-manager
TryExec=${BIN_DIR}/basalt-manager
Icon=${ICON_FIELD}
Terminal=false
Categories=Utility;Development;System;
Keywords=basalt;llm;ai;inference;model;
StartupNotify=true
StartupWMClass=basalt-manager
EOF

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "${DATA_HOME}/applications" >/dev/null 2>&1 || true
fi
if [[ -f "${HICOLOR_DIR}/index.theme" ]] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f "${HICOLOR_DIR}" >/dev/null 2>&1 || true
fi
if command -v kbuildsycoca6 >/dev/null 2>&1; then
    kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi

echo "Installed basalt-manager into XDG user directories:"
echo "  Binary:  ${BIN_DIR}/basalt-manager"
echo "  Locales: ${LOCALES_DST}"
echo "  Icons:   ${SVG_ICON_DST} + PNGs (16..512px)"
echo "  Desktop: ${DESKTOP_DST}"
