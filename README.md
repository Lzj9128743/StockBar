# 全球实时股票行情 Deepin 任务栏版 (`Stock-deb`)

专为 **Deepin 20 / 统信 UOS 20（x86_64）** 打造的**独立、轻量、极简**全球股票与指数实时监测小工具。

无需依赖 TrafficMonitor 等第三方宿主软件：安装后直接原生嵌入 Deepin 底部任务栏（`dde-dock`），同时提供独立桌面悬浮盯盘条与图形化设置入口，完整复刻 [TrafficMonitor-Stock](https://github.com/Lzj9128743/TrafficMonitor-Stock) v1.1.1 的全部核心能力。

---

## 核心特性

- **原生嵌入 Deepin 20 / UOS 20 底部任务栏（同时附带独立悬浮条）**：
  - 安装 `.deb` 或运行一键脚本后直接常驻底部任务栏，支持高效模式/时尚模式、深浅色主题自动适配、系统强调色跟随、鼠标拖拽调序、任务栏右键菜单快速开关。
  - 同时提供独立可执行工具 `stock-deb`：可直接启动**独立底部悬浮盯盘条**，或通过 `stock-deb --settings`（以及应用启动器图标）打开设置中心，保存后任务栏实时热加载生效。
- **全市场覆盖**：支持 **A股、港股、美股** 及 **全球主流指数**（上证、恒生、纳斯达克、日经225、韩国KOSPI、台湾加权、德国DAX、富时100等），主源东方财富单次批量拉取 + 腾讯财经自动降级兜底。
- **最小空间、最高信息密度（全列表防截断零抖动）**：
  - 原样保留接口原始价格小数精度，按全自选列表三列最大宽度单调锁存槽位宽度（不截断、实时跳价零抖动）。
  - 支持 **双行双股滚动（默认） / 双行单股极窄滚动 / 单行紧凑滚动** 3 种模式，逐条循环滚动（如 3 股双行：`(1,2) → (2,3) → (3,1)`）。
  - 支持 **极简涨跌（省略 `%`）** 与右侧 **3px 滚动进度条**（可跟随系统主题色或自定义取色）。
- **实时成交额/量与较昨日同时刻秒级对比**：
  - 支持 **成交额（亿/万亿）** 与 **成交量（手/股）** 自由切换，自动拉取昨日 1 分钟分时基线并执行**秒级线性插值**，实时计算较昨日同时刻增减百分比。
  - 支持一键添加内置 **「沪深北总成交额」**（实时汇总沪市 + 深市 + 北交所），也支持每只自选股独立开启 **「附带量能行」**（任务栏橙黄色名称区分、放量红/缩量绿，无缝参与逐条滚动）。
- **灵活的刷新时段与预警闪烁**：
  - 支持 **全天更新** 与 **仅 A 股开盘期间刷新**（工作日北京时间 `09:15–11:32` / `12:58–15:05`，收盘后保留收盘价并自动停止预警显示）。
  - 单股独立配置 **现价上限 / 现价下限 / 涨幅上限(%) / 跌幅下限(%)**，触发时任务栏高亮闪烁提醒（支持总开关与手动静默，回归正常区间自动重置）。
- **纯 Qt5 轻量设置中心（零 WebEngine 重依赖）**：
  - 顶部内置 **可折叠实时任务栏预览条**（深/浅色切换 + 模拟预警闪烁），支持 **在线搜股、卡片拖拽排序、一键加沪深北总成交额、单股简称与预警编辑**，完美兼容 Deepin 20 / UOS 20（Qt 5.11 ~ 5.15）。

---

## 任务栏快捷交互

| 操作 | 效果 |
| :--- | :--- |
| **鼠标悬停** | 弹出彩色全量总览气泡卡片（全部自选股现价、涨跌幅、成交额/量、较昨日同时刻增减%、预警说明） |
| **鼠标滚轮上下** | 手动向上/向下逐条切换股票 |
| **左键单击** | 暂停 / 恢复自动滚动 |
| **左键双击** | 打开「自选股与预警设置」窗口 |
| **右键单击** | 打开快捷菜单（设置 / 立即刷新 / 切换显示模式 / 暂停滚动 / 预警开关 / 静默预警 / A股开盘刷新策略） |

---

## 安装方法（Deepin 20 / 统信 UOS 20 x86_64）

### 方式一：直接下载安装 `.deb` 包（最快捷）

前往 [GitHub Releases](https://github.com/Lzj9128743/Stock-deb/releases/latest) 下载最新的 `stock-deb_<版本>_amd64.deb`，然后双击安装或在终端执行：

```bash
sudo apt install ./stock-deb_1.1.2_amd64.deb
```

> **提示**：预编译 `.deb` 默认按 Deepin 20 主流的 `dde-dock` API `1.2.3` 打包；若部分早期 UOS 20 系统的 `dde-dock` 接口版本号不同（例如 `1.1.1` / `1.2` / `1.2.1`），请直接使用下方方式二在本机一键编译安装，脚本会自动读取本机精确版本。

### 方式二：源码一键编译安装（自动匹配本机 Qt 与 dde-dock 接口版本）

在 Deepin 20 / UOS 20 终端执行：

```bash
git clone https://github.com/Lzj9128743/Stock-deb.git
cd Stock-deb
chmod +x scripts/install.sh scripts/uninstall.sh scripts/build_deb.sh
./scripts/install.sh
```

脚本会自动完成：
1. 安装编译依赖（`build-essential cmake pkg-config libcurl4-openssl-dev qtbase5-dev dde-dock-dev`）。
2. 自动读取本机 `/usr/include/dde-dock/constants.h` 中的 `DOCK_PLUGIN_API_VERSION` 生成精准匹配的插件元数据。
3. 编译核心库、任务栏模块与独立小工具，并运行核心单元测试。
4. 安装到 `/usr/lib/dde-dock/plugins/libstock-deb-dock.so` 与 `/usr/bin/stock-deb`，自动刷新底部任务栏。

如需卸载：
```bash
./scripts/uninstall.sh
```

如需在本机自行打包 `.deb`（可选传入 `CMAKE_EXTRA_ARGS="-DDDE_DOCK_API_VERSION=1.1.1"`）：
```bash
./scripts/build_deb.sh
sudo apt install ./dist/stock-deb_1.1.2_amd64.deb
```

---

## 配置文件位置

默认保存在：`~/.config/stock-deb/config.json`（与 Windows 版 `TrafficMonitorStock.json` 字段结构完全兼容，可直接迁移复用）。

---

## 目录结构

```text
Stock-deb/
├── src/
│   ├── core/       # 跨平台纯 C++17 核心引擎（行情拉取/基线插值/预警/滚动/配置）
│   ├── ui/         # 纯 Qt5 任务栏自绘控件、悬停富文本卡片、设置中心
│   ├── dock/       # Deepin 20 / UOS 20 dde-dock 任务栏原生模块
│   └── app/        # stock-deb 独立底部悬浮条 & --settings 入口
├── third_party/    # nlohmann/json 与 Deepin 20 dde-dock 兜底接口头文件
├── packaging/      # stock-deb.desktop 桌面启动器与矢量图标
├── scripts/        # install.sh / uninstall.sh / build_deb.sh
├── tests/          # 核心引擎单元测试与实网冒烟校验 (--live)
└── .github/workflows/build.yml
```
