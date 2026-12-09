#!/usr/bin/env bash
set -euo pipefail

# 在 Linux (Deepin 20 / Debian / Ubuntu) 环境下构建 Stock-deb (stock-deb) .deb 安装包
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VERSION:-1.1.2}"
ARCH="${ARCH:-$(dpkg --print-architecture 2>/dev/null || echo amd64)}"
BUILD_DIR="${ROOT_DIR}/build-deb"
PKG_ROOT="${BUILD_DIR}/pkgroot"
DIST_DIR="${ROOT_DIR}/dist"

echo "=== Building Stock-deb (stock-deb) v${VERSION} (${ARCH}) .deb ==="

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_QT_TARGETS=ON \
    -DBUILD_TESTS=ON \
    ${CMAKE_EXTRA_ARGS:-}

cmake --build "${BUILD_DIR}" --parallel "$(nproc)"
(cd "${BUILD_DIR}" && ctest --output-on-failure)

rm -rf "${PKG_ROOT}"
DESTDIR="${PKG_ROOT}" cmake --build "${BUILD_DIR}" --target install

mkdir -p "${PKG_ROOT}/DEBIAN" "${DIST_DIR}"

INSTALLED_SIZE="$(du -sk "${PKG_ROOT}/usr" | awk '{print $1}')"

cat > "${PKG_ROOT}/DEBIAN/control" <<EOF
Package: stock-deb
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${ARCH}
Installed-Size: ${INSTALLED_SIZE}
Depends: libc6 (>= 2.28), libstdc++6 (>= 8), libcurl4, libqt5core5a (>= 5.11.0), libqt5gui5 (>= 5.11.0), libqt5widgets5 (>= 5.11.0)
Recommends: dde-dock
Replaces: stock-deepin
Conflicts: stock-deepin
Maintainer: Stock-deb <noreply@github.com>
Description: Global real-time stock & index taskbar monitor for Deepin 20 / UOS 20
 Lightweight native taskbar ticker and standalone floating monitor for Deepin 20 / UOS 20.
 Supports A-shares, HK, US, global indices (Nikkei 225, KOSPI, TWII, HSI, NDX, DAX, FTSE),
 real-time turnover/volume vs yesterday same-time delta, CN total turnover, alerts & flashing.
EOF

cat > "${PKG_ROOT}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
# 刷新 dde-dock（由当前桌面会话 startdde 自动拉起加载新插件）
if command -v pkill >/dev/null 2>&1; then
    pkill -x dde-dock >/dev/null 2>&1 || true
fi
exit 0
EOF

cat > "${PKG_ROOT}/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
    if command -v pkill >/dev/null 2>&1; then
        pkill -x dde-dock >/dev/null 2>&1 || true
    fi
fi
exit 0
EOF

chmod 0755 "${PKG_ROOT}/DEBIAN/postinst" "${PKG_ROOT}/DEBIAN/postrm"

OUT_DEB="${DIST_DIR}/stock-deb_${VERSION}_${ARCH}.deb"
dpkg-deb --build --root-owner-group "${PKG_ROOT}" "${OUT_DEB}"
echo "[OK] Built package: ${OUT_DEB}"
ls -lh "${OUT_DEB}"
