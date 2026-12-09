#!/usr/bin/env bash
set -euo pipefail

echo "正在卸载 Stock-deb (stock-deb)..."
sudo rm -f /usr/lib/dde-dock/plugins/libstock-deb-dock.so
sudo rm -f /usr/bin/stock-deb
sudo rm -f /usr/share/applications/stock-deb.desktop
sudo rm -f /usr/share/icons/hicolor/scalable/apps/stock-deb.svg

# 顺带清理早期测试版本可能遗留的旧文件名
sudo rm -f /usr/lib/dde-dock/plugins/libstock-deepin-dock.so
sudo rm -f /usr/bin/stock-deepin
sudo rm -f /usr/share/applications/stock-deepin.desktop
sudo rm -f /usr/share/icons/hicolor/scalable/apps/stock-deepin.svg

if pgrep -x dde-dock >/dev/null 2>&1; then
    echo "正在刷新 Deepin 底部任务栏..."
    pkill -x dde-dock || true
fi

echo "[OK] 卸载完成。用户自选股配置 ~/.config/stock-deb/config.json 已保留（如需清除请手动删除）。"
