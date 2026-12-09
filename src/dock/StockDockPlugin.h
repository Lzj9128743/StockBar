#pragma once

#include "core/StockService.h"
#include "ui/SettingsDialog.h"
#include "ui/StockTickerWidget.h"
#include "ui/StockTooltipWidget.h"

#include <pluginsiteminterface.h>

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QScopedPointer>
#include <QTimer>

namespace stockdeepin {

class StockDockPlugin : public QObject, public PluginsItemInterface {
    Q_OBJECT
    Q_INTERFACES(PluginsItemInterface)
    Q_PLUGIN_METADATA(IID "com.deepin.dock.PluginsItemInterface" FILE "stock-deepin.json")

public:
    explicit StockDockPlugin(QObject* parent = nullptr);
    ~StockDockPlugin() override;

    const QString pluginName() const override;
    const QString pluginDisplayName() const override;
    void init(PluginProxyInterface* proxyInter) override;

    QWidget* itemWidget(const QString& itemKey) override;
    QWidget* itemTipsWidget(const QString& itemKey) override;

    const QString itemContextMenu(const QString& itemKey) override;
    void invokedMenuItem(const QString& itemKey, const QString& menuId, const bool checked) override;

    int itemSortKey(const QString& itemKey) override;
    void setSortKey(const QString& itemKey, const int order) override;

    bool pluginIsAllowDisable() override { return true; }
    bool pluginIsDisable() override;
    void pluginStateSwitched() override;

    PluginSizePolicy pluginSizePolicy() const override { return PluginsItemInterface::Custom; }

    void displayModeChanged(const Dock::DisplayMode displayMode) override;
    void positionChanged(const Dock::Position position) override;

private slots:
    void OpenSettingsDialog();
    void OnConfigFileChanged();

private:
    void LoadPlugin();
    void UnloadPlugin();
    void SetupConfigWatcher();

    StockService service_;
    QScopedPointer<StockTickerWidget> ticker_widget_;
    QScopedPointer<StockTooltipWidget> tooltip_widget_;
    QPointer<SettingsDialog> settings_dialog_;
    QFileSystemWatcher config_watcher_;
    QTimer reload_debounce_timer_;
    bool loaded_ = false;
    bool saving_internal_ = false;
};

} // namespace stockdeepin
