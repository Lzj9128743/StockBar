#!/usr/bin/env bash
set -euo pipefail

# Deepin 20 / 统信 UOS 20 一键本地编译、测试并安装脚本
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"

echo "============================================================"
echo "  全球实时股票行情 Deepin 任务栏版 (stock-deepin) 一键安装"
echo "============================================================"

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "[ERROR] 本脚本需在 Deepin 20 / UOS 20 Linux 环境下运行。"
    exit 1
fi

if [[ "${SKIP_APT:-0}" != "1" ]]; then
    echo "[1/5] 安装编译依赖 (cmake / g++ / Qt5 / libcurl / dde-dock-dev)..."
    sudo apt-get update
    # dde-dock-dev 在部分精简镜像中可能未预装或名称不同，失败时自动回退仓库自带 Deepin 20 兼容头
    sudo apt-get install -y build-essential cmake pkg-config libcurl4-openssl-dev qtbase5-dev || true
    sudo apt-get install -y dde-dock-dev || echo "[WARN] 未找到 dde-dock-dev，将使用仓库内置 Deepin 20 兼容接口头。"
fi

echo "[2/5] 配置 CMake 工程..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_QT_TARGETS=ON \
    -DBUILD_TESTS=ON

echo "[3/5] 编译核心库、任务栏模块与独立小工具..."
cmake --build "${BUILD_DIR}" --parallel "$(nproc)"

echo "[4/5] 运行核心引擎单元测试..."
(cd "${BUILD_DIR}" && ctest --output-on-failure)

echo "[5/5] 安装到系统目录并刷新 Deepin 底部任务栏..."
sudo cmake --build "${BUILD_DIR}" --target install

if pgrep -x dde-dock >/dev/null 2>&1; then
    echo "正在重启 dde-dock 以加载任务栏行情模块..."
    pkill -x dde-dock || true
    sleep 1
fi

echo ""
echo "[OK] 安装完成！"
echo "  - 底部任务栏：已自动嵌入「全球实时股票行情」（也可右键任务栏 -> 插件中开关）"
echo "  - 交互方式：滚轮切股 | 左键暂停 | 双击打开设置 | 右键完整菜单 | 悬停查看全量行情"
echo "  - 独立入口：应用启动器搜索「全球实时股票行情」，或终端运行 stock-deepin / stock-deepin --settings"
echo "  - 配置文件：~/.config/stock-deepin/config.json"
