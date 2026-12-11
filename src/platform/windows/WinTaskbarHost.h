#pragma once

#include "core/StockService.h"
#include "ui/SettingsDialog.h"
#include "ui/StockTickerWidget.h"
#include "ui/StockTooltipWidget.h"
#include "ui/UpdateDialog.h"

#include <QIcon>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>
#include <windows.h>

namespace stockdeepin {

// Windows 10/11 原生任务栏贴靠与独立悬浮双模式宿主（零依赖 TrafficMonitor）
class WinTaskbarHost : public QWidget {
    Q_OBJECT

public:
    explicit WinTaskbarHost(StockService* service, UINT open_settings_msg, QWidget* parent = nullptr);
    ~WinTaskbarHost() override;

    void OpenSettingsDialog();
    void OpenUpdateDialog();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;

private slots:
    void OnSyncTimer();
    void OnTrayActivated(QSystemTrayIcon::ActivationReason reason);

private:
    enum class TaskbarEdge { Bottom, Top, Left, Right };

    void ApplyNoActivateStyle();
    void SyncThemeAndAccent();
    void SyncTaskbarLayout();
    void ReserveWin10TaskListSpace(HWND rebar_hwnd, HWND task_list_hwnd, int reserve_px, bool horizontal);
    void RestoreWin10TaskListSpace();
    void PlaceFloatingNearBottomRight();
    void ShowTooltipSmart();
    void PopulateContextMenu(class QMenu& menu);
    void ShowContextMenu(const QPoint& global_pos);
    static QIcon CreateAppIcon();

    StockService* service_ = nullptr;
    StockTickerWidget* ticker_ = nullptr;
    StockTooltipWidget* tooltip_ = nullptr;
    QPointer<SettingsDialog> settings_dialog_;
    QPointer<UpdateDialog> update_dialog_;
    QSystemTrayIcon* tray_icon_ = nullptr;

    QTimer sync_timer_;
    QTimer tooltip_show_timer_;

    UINT taskbar_created_msg_ = 0;
    UINT open_settings_msg_ = 0;

    bool dragging_ = false;
    QPoint drag_offset_;
    bool floating_placed_ = false;
    bool last_floating_mode_ = false;
    bool hidden_by_fullscreen_ = false;
    TaskbarEdge taskbar_edge_ = TaskbarEdge::Bottom;

    // Windows 10 任务栏图标区让位追踪（退出或切换方向/悬浮时无损恢复）
    HWND win10_reserved_tasklist_ = nullptr;
    int win10_reserved_px_ = 0;
    bool win10_reserved_horizontal_ = true;
};

} // namespace stockdeepin
