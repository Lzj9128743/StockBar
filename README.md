# 全球实时股票行情 Deepin 任务栏版 (`stock-deepin`)

专为 **Deepin 20 / 统信 UOS 20（x86_64）** 打造的**独立、轻量、极简**全球股票与指数实时监测小工具。

无需依赖 TrafficMonitor 等第三方宿主软件：安装后直接原生嵌入 Deepin 底部任务栏（`dde-dock`），同时提供独立桌面悬浮盯盘条与图形化设置入口，完整复刻 [TrafficMonitor-Stock](https://github.com/Lzj9128743/TrafficMonitor-Stock) v1.1.1 的全部核心能力。

---

## 核心特性

- **原生嵌入 Deepin 20 / UOS 20 底部任务栏（同时附带独立悬浮条）**：
  - 安装 `.deb` 或运行一键脚本后直接常驻底部任务栏，支持高效模式/时尚模式、深浅色主题自动适配、系统强调色跟随、鼠标拖拽调序、任务栏右键菜单快速开关。
  - 同时提供独立可执行工具 `stock-deepin`：可直接启动**独立底部悬浮盯盘条**，或通过 `stock-deepin --settings`（以及应用启动器图标）打开设置中心，保存后任务栏实时热加载生效。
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

### 方式一：源码一键编译安装（最推荐，自动匹配本机 Qt 与 dde-dock 接口版本）

将本仓库复制到 Deepin 20 / UOS 20 机器后，在项目根目录执行：

```bash
chmod +x scripts/install.sh scripts/uninstall.sh scripts/build_deb.sh
./scripts/install.sh
```

脚本会自动完成：
1. 安装编译依赖（`build-essential cmake pkg-config libcurl4-openssl-dev qtbase5-dev dde-dock-dev`）。
2. 自动读取本机 `/usr/include/dde-dock/constants.h` 中的 `DOCK_PLUGIN_API_VERSION` 生成精准匹配的插件元数据。
3. 编译核心库、任务栏模块与独立小工具，并运行核心单元测试。
4. 安装到 `/usr/lib/dde-dock/plugins/libstock-deepin-dock.so` 与 `/usr/bin/stock-deepin`，自动刷新底部任务栏。

如需卸载：
```bash
./scripts/uninstall.sh
```

### 方式二：安装 `.deb` 包（支持本地构建或 GitHub Actions 自动打包）

在 Deepin 20 上本地构建 `.deb`：
```bash
./scripts/build_deb.sh
sudo apt install ./dist/stock-deepin_1.1.1_amd64.deb
```

或者将本仓库推送至 GitHub 后，通过 **GitHub Actions**（`.github/workflows/build.yml`）在 `debian:buster`（glibc 2.28 / Qt5）容器中自动构建并下载 `stock-deepin-deepin20-amd64-deb` 安装包（打 `v*` 标签还会自动发布到 GitHub Releases）。

> **提示**：如遇到部分 UOS 20 早期版本 `dde-dock` 的 API 版本号与默认 `1.2.3` 不同（例如 `1.1.1` / `1.2` / `1.2.1`），使用方式一在目标机直接运行 `./scripts/install.sh` 会自动探测并匹配本机精确版本；或在构建 `.deb` 时传入 `CMAKE_EXTRA_ARGS="-DDDE_DOCK_API_VERSION=1.1.1"`。

---

## 配置文件位置

默认保存在：`~/.config/stock-deepin/config.json`（与 Windows 版 `TrafficMonitorStock.json` 字段结构完全兼容，可直接迁移复用）。

---

## 目录结构

```text
stock-deepin/
├── src/
│   ├── core/       # 跨平台纯 C++17 核心引擎（行情拉取/基线插值/预警/滚动/配置）
│   ├── ui/         # 纯 Qt5 任务栏自绘控件、悬停富文本卡片、设置中心
│   ├── dock/       # Deepin 20 / UOS 20 dde-dock 任务栏原生模块
│   └── app/        # stock-deepin 独立底部悬浮条 & --settings 入口
├── third_party/    # nlohmann/json 与 Deepin 20 dde-dock 兜底接口头文件
├── packaging/      # .desktop 桌面启动器与矢量图标
├── scripts/        # install.sh / uninstall.sh / build_deb.sh
├── tests/          # 核心引擎单元测试与实网冒烟校验 (--live)
└── .github/workflows/build.yml
```
