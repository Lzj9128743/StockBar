#include <StockDockPlugin.h>
#include "core/ConfigManager.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QVariant>

namespace stockdeepin {

namespace {

constexpr const char* kPluginKey = "stockbar";
constexpr const char* kPluginStateKey = "enable";

} // namespace

StockDockPlugin::StockDockPlugin(QObject* parent) : QObject(parent) {
    reload_debounce_timer_.setSingleShot(true);
    reload_debounce_timer_.setInterval(250);
    connect(&reload_debounce_timer_, &QTimer::timeout, this, &StockDockPlugin::OnConfigFileChanged);

    connect(&config_watcher_, &QFileSystemWatcher::fileChanged, this, [this]() {
        if (!saving_internal_) reload_debounce_timer_.start();
    });
    connect(&config_watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() {
        if (!saving_internal_) reload_debounce_timer_.start();
    });
}

StockDockPlugin::~StockDockPlugin() {
    UnloadPlugin();
}

const QString StockDockPlugin::pluginName() const {
    return QString::fromLatin1(kPluginKey);
}

const QString StockDockPlugin::pluginDisplayName() const {
    return QStringLiteral("全球实时股票行情");
}

void StockDockPlugin::init(PluginProxyInterface* proxyInter) {
    m_proxyInter = proxyInter;
    if (!pluginIsDisable()) {
        LoadPlugin();
    }
}

void StockDockPlugin::LoadPlugin() {
    if (loaded_) return;
    loaded_ = true;

    const std::string cfg_path = DefaultConfigPath();
    service_.Start(cfg_path);
    SetupConfigWatcher();

    ticker_widget_.reset(new StockTickerWidget(&service_));
    tooltip_widget_.reset(new StockTooltipWidget(&service_));
    SyncOrientationFromDock();

    connect(ticker_widget_.data(), &StockTickerWidget::settingsRequested,
            this, &StockDockPlugin::OpenSettingsDialog);
    connect(ticker_widget_.data(), &StockTickerWidget::geometryNeedsUpdate,
            this, [this]() {
                if (m_proxyInter) {
                    m_proxyInter->itemUpdate(this, pluginName());
                }
            });

    if (m_proxyInter) {
        m_proxyInter->itemAdded(this, pluginName());
    }

    QTimer::singleShot(15000, this, [this]() {
        if (loaded_ && ticker_widget_) {
            UpdateDialog::CheckSilentlyAsync(&service_, ticker_widget_.data());
        }
    });
}

void StockDockPlugin::UnloadPlugin() {
    if (!loaded_) return;
    loaded_ = false;
    if (settings_dialog_) {
        settings_dialog_->close();
    }
    if (update_dialog_) {
        update_dialog_->close();
    }
    if (m_proxyInter) {
        m_proxyInter->itemRemoved(this, pluginName());
    }
    service_.Stop();
    ticker_widget_.reset();
    tooltip_widget_.reset();
}

void StockDockPlugin::SetupConfigWatcher() {
    const QString cfg_file = QString::fromStdString(service_.GetConfigPath());
    if (cfg_file.isEmpty()) return;
    QFileInfo fi(cfg_file);
    QString dir_path = fi.absolutePath();
    if (!dir_path.isEmpty() && QDir(dir_path).exists() && !config_watcher_.directories().contains(dir_path)) {
        config_watcher_.addPath(dir_path);
    }
    if (fi.exists() && !config_watcher_.files().contains(cfg_file)) {
        config_watcher_.addPath(cfg_file);
    }
}

void StockDockPlugin::OnConfigFileChanged() {
    if (!loaded_ || saving_internal_) return;
    service_.ReloadConfigFromDisk();
    SetupConfigWatcher();
    if (ticker_widget_) {
        ticker_widget_->RefreshNow();
    }
}

QWidget* StockDockPlugin::itemWidget(const QString& /*itemKey*/) {
    return ticker_widget_.data();
}

QWidget* StockDockPlugin::itemTipsWidget(const QString& /*itemKey*/) {
    if (tooltip_widget_) {
        tooltip_widget_->RefreshContent();
    }
    return tooltip_widget_.data();
}

const QString StockDockPlugin::itemContextMenu(const QString& /*itemKey*/) {
    const PluginConfig cfg = service_.GetConfig();

    QList<QVariant> items;
    auto push_item = [&](const QString& id, const QString& text) {
        QMap<QString, QVariant> m;
        m["itemId"] = id;
        m["itemText"] = text;
        m["isActive"] = true;
        items.push_back(m);
    };

    push_item("open_settings", QStringLiteral("自选股与预警设置..."));
    push_item("refresh_now", QStringLiteral("立即刷新行情"));

    QString mode_name;
    switch (cfg.display_mode) {
    case DisplayMode::DoubleLineDual:   mode_name = QStringLiteral("双行双股"); break;
    case DisplayMode::DoubleLineSingle: mode_name = QStringLiteral("双行单股"); break;
    case DisplayMode::SingleLine:       mode_name = QStringLiteral("单行紧凑"); break;
    }
    push_item("cycle_mode", QStringLiteral("切换紧凑模式 (当前: %1)").arg(mode_name));
    push_item("toggle_pause", cfg.pause_rotation ? QStringLiteral("✓ 暂停自动滚动") : QStringLiteral("暂停自动滚动"));
    push_item("toggle_flash", cfg.alert_flash_enabled ? QStringLiteral("✓ 开启预警闪烁") : QStringLiteral("开启预警闪烁"));
    push_item("ack_alerts", QStringLiteral("静默当前预警闪烁"));
    push_item("toggle_ashare", cfg.refresh_schedule == RefreshSchedule::AShareMarketOnly
                                   ? QStringLiteral("✓ 仅A股开盘期间刷新")
                                   : QStringLiteral("仅A股开盘期间刷新"));
    push_item("check_update", QStringLiteral("检查更新..."));

    QMap<QString, QVariant> menu;
    menu["items"] = items;
    menu["checkableMenu"] = false;
    menu["singleCheck"] = false;
    return QString::fromUtf8(QJsonDocument::fromVariant(menu).toJson(QJsonDocument::Compact));
}

void StockDockPlugin::invokedMenuItem(const QString& /*itemKey*/, const QString& menuId, const bool /*checked*/) {
    saving_internal_ = true;
    if (menuId == "open_settings") {
        saving_internal_ = false;
        OpenSettingsDialog();
        return;
    } else if (menuId == "refresh_now") {
        service_.RequestImmediateRefresh();
    } else if (menuId == "cycle_mode") {
        service_.CycleDisplayMode();
    } else if (menuId == "toggle_pause") {
        service_.TogglePauseRotation();
    } else if (menuId == "toggle_flash") {
        service_.ToggleAlertFlash();
    } else if (menuId == "ack_alerts") {
        service_.AcknowledgeAlerts();
    } else if (menuId == "toggle_ashare") {
        service_.ToggleRefreshSchedule();
    } else if (menuId == "check_update") {
        saving_internal_ = false;
        OpenUpdateDialog();
        return;
    }
    saving_internal_ = false;

    if (ticker_widget_) {
        ticker_widget_->RefreshNow();
    }
}

int StockDockPlugin::itemSortKey(const QString& itemKey) {
    if (!m_proxyInter) return 1;
    const QString key = QString("pos_%1_%2").arg(itemKey).arg(static_cast<int>(displayMode()));
    return m_proxyInter->getValue(this, key, 1).toInt();
}

void StockDockPlugin::setSortKey(const QString& itemKey, const int order) {
    if (!m_proxyInter) return;
    const QString key = QString("pos_%1_%2").arg(itemKey).arg(static_cast<int>(displayMode()));
    m_proxyInter->saveValue(this, key, order);
}

bool StockDockPlugin::pluginIsDisable() {
    if (!m_proxyInter) return false;
    return !(m_proxyInter->getValue(this, kPluginStateKey, true).toBool());
}

void StockDockPlugin::pluginStateSwitched() {
    if (!m_proxyInter) return;
    const bool new_enabled = pluginIsDisable();
    m_proxyInter->saveValue(this, kPluginStateKey, new_enabled);
    if (new_enabled) {
        LoadPlugin();
    } else {
        UnloadPlugin();
    }
}

void StockDockPlugin::SyncOrientationFromDock() {
    if (!ticker_widget_) return;
    const Dock::Position pos = position();
    const bool vertical = (pos == Dock::Left || pos == Dock::Right);
    ticker_widget_->SetOrientation(vertical ? Qt::Vertical : Qt::Horizontal);
}

void StockDockPlugin::displayModeChanged(const Dock::DisplayMode /*displayMode*/) {
    SyncOrientationFromDock();
    if (ticker_widget_) {
        ticker_widget_->RefreshNow();
    }
    if (m_proxyInter && loaded_) {
        m_proxyInter->itemUpdate(this, pluginName());
    }
}

void StockDockPlugin::positionChanged(const Dock::Position /*position*/) {
    SyncOrientationFromDock();
    if (ticker_widget_) {
        ticker_widget_->RefreshNow();
    }
    if (m_proxyInter && loaded_) {
        m_proxyInter->itemUpdate(this, pluginName());
    }
}

void StockDockPlugin::OpenSettingsDialog() {
    if (settings_dialog_) {
        settings_dialog_->show();
        settings_dialog_->raise();
        settings_dialog_->activateWindow();
        return;
    }

    // 使用非阻塞窗口而非 modal exec()，避免设置窗口打开期间冻结整个 Deepin 任务栏
    auto* dlg = new SettingsDialog(service_.GetConfig(), service_.GetAllDisplayQuotes(), nullptr, &service_);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    settings_dialog_ = dlg;

    connect(dlg, &QDialog::accepted, this, [this, dlg]() {
        saving_internal_ = true;
        service_.UpdateConfig(dlg->GetUpdatedConfig(), true);
        saving_internal_ = false;
        SetupConfigWatcher();
        if (ticker_widget_) {
            ticker_widget_->RefreshNow();
        }
    });

    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void StockDockPlugin::OpenUpdateDialog() {
    if (update_dialog_) {
        update_dialog_->show();
        update_dialog_->raise();
        update_dialog_->activateWindow();
        return;
    }
    auto* dlg = new UpdateDialog(&service_, std::nullopt, nullptr);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    update_dialog_ = dlg;
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

} // namespace stockdeepin
