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
ICON_DST="${DATA_HOME}/icons/hicolor/scalable/apps/basalt-manager.svg"
DESKTOP_DST="${DATA_HOME}/applications/basalt-manager.desktop"

mkdir -p "${BIN_DIR}" "${LOCALES_DST}" "$(dirname "${ICON_DST}")" "$(dirname "${DESKTOP_DST}")"

install -m 0755 "${BIN_SRC}" "${BIN_DIR}/basalt-manager"
cp -f "${ROOT_DIR}/locales/"*.json "${LOCALES_DST}/"
install -m 0644 "${ROOT_DIR}/pics/app-icon.svg" "${ICON_DST}"

cat > "${DESKTOP_DST}" <<EOF
[Desktop Entry]
Type=Application
Name=Basalt Manager
GenericName=Local LLM Engine Manager
Comment=Lightweight C++/Qt6 tray and control center for the Basalt inference engine
Exec=${BIN_DIR}/basalt-manager
Icon=basalt-manager
Terminal=false
Categories=Utility;Development;System;
Keywords=basalt;llm;ai;inference;model;
StartupNotify=true
EOF

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "${DATA_HOME}/applications" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f "${DATA_HOME}/icons/hicolor" >/dev/null 2>&1 || true
fi

echo "Installed basalt-manager into XDG user directories:"
echo "  Binary:  ${BIN_DIR}/basalt-manager"
echo "  Locales: ${LOCALES_DST}"
echo "  Icon:    ${ICON_DST}"
echo "  Desktop: ${DESKTOP_DST}"
