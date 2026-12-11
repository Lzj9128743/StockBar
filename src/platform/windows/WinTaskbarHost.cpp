#include "WinTaskbarHost.h"
#include "WinThemeHelper.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QScreen>
#include <algorithm>
#include <cmath>
#include <dwmapi.h>

namespace stockdeepin {

namespace {

bool IsTaskbarAutoHidden(HWND tray_hwnd, const RECT& tray_rc) {
    if (!IsWindowVisible(tray_hwnd)) return true;
    HMONITOR mon = MonitorFromWindow(tray_hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;

    // 自动隐藏的任务栏滑出屏幕后，露在屏幕内的高度/宽度仅有 1~4 像素
    int vis_w = std::min(tray_rc.right, mi.rcMonitor.right) - std::max(tray_rc.left, mi.rcMonitor.left);
    int vis_h = std::min(tray_rc.bottom, mi.rcMonitor.bottom) - std::max(tray_rc.top, mi.rcMonitor.top);
    return (vis_w < 12 || vis_h < 12);
}

} // namespace

WinTaskbarHost::WinTaskbarHost(StockService* service, UINT open_settings_msg, QWidget* parent)
    : QWidget(parent, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
      service_(service),
      open_settings_msg_(open_settings_msg) {
    taskbar_created_msg_ = RegisterWindowMessageW(L"TaskbarCreated");

    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setMouseTracking(true);

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 2, 6, 2);
    lay->setSpacing(0);

    ticker_ = new StockTickerWidget(service_, this);
    ticker_->setFixedHeight(36);
    lay->addWidget(ticker_);

    tooltip_ = new StockTooltipWidget(service_, nullptr);
    tooltip_->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    tooltip_->setAttribute(Qt::WA_ShowWithoutActivating, true);
    tooltip_->SetStandaloneStyled(true);

    connect(ticker_, &StockTickerWidget::settingsRequested, this, &WinTaskbarHost::OpenSettingsDialog);
    connect(ticker_, &StockTickerWidget::geometryNeedsUpdate, this, [this]() { SyncTaskbarLayout(); });
    connect(ticker_, &StockTickerWidget::hoveredChanged, this, [this](bool hovered) {
        if (hovered) {
            tooltip_show_timer_.start();
        } else {
            tooltip_show_timer_.stop();
            if (tooltip_) tooltip_->hide();
        }
    });

    tooltip_show_timer_.setSingleShot(true);
    tooltip_show_timer_.setInterval(420);
    connect(&tooltip_show_timer_, &QTimer::timeout, this, [this]() { ShowTooltipSmart(); });

    ticker_->installEventFilter(this);

    // 系统托盘图标与右键菜单
    tray_icon_ = new QSystemTrayIcon(CreateAppIcon(), this);
    tray_icon_->setToolTip(QStringLiteral("StockBar - 全球实时股票行情\n左键单击打开设置，右键管理任务栏选项"));
    connect(tray_icon_, &QSystemTrayIcon::activated, this, &WinTaskbarHost::OnTrayActivated);
    auto* tray_menu = new QMenu(this);
    connect(tray_menu, &QMenu::aboutToShow, this, [this, tray_menu]() {
        tray_menu->clear();
        PopulateContextMenu(*tray_menu);
    });
    tray_icon_->setContextMenu(tray_menu);
    tray_icon_->show();

    SyncThemeAndAccent();
    show();
    ApplyNoActivateStyle();
    SyncTaskbarLayout();

    sync_timer_.setInterval(450);
    connect(&sync_timer_, &QTimer::timeout, this, &WinTaskbarHost::OnSyncTimer);
    sync_timer_.start();

    // 启动 15 秒后静默检查一次 GitHub Releases（24小时限频 + ETag 防限流）
    QTimer::singleShot(15000, this, [this]() {
        UpdateDialog::CheckSilentlyAsync(service_, this);
    });
}

WinTaskbarHost::~WinTaskbarHost() {
    sync_timer_.stop();
    RestoreWin10TaskListSpace();
    if (tray_icon_) tray_icon_->hide();
    delete tooltip_;
}

QIcon WinTaskbarHost::CreateAppIcon() {
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(24, 34, 52));
    p.drawRoundedRect(QRect(4, 4, 56, 56), 14, 14);

    QPen line_pen(QColor(239, 68, 68), 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(line_pen);
    QPolygonF poly;
    poly << QPointF(14, 42) << QPointF(25, 31) << QPointF(34, 36) << QPointF(49, 19);
    p.drawPolyline(poly);
    p.drawLine(QPointF(41, 19), QPointF(49, 19));
    p.drawLine(QPointF(49, 19), QPointF(49, 27));

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(72, 224, 132));
    p.drawRoundedRect(QRect(14, 48, 10, 4), 2, 2);
    p.setBrush(QColor(255, 183, 77));
    p.drawRoundedRect(QRect(27, 48, 12, 4), 2, 2);
    p.setBrush(QColor(255, 96, 96));
    p.drawRoundedRect(QRect(42, 48, 8, 4), 2, 2);
    return QIcon(pm);
}

void WinTaskbarHost::ApplyNoActivateStyle() {
    HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd) return;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    ex |= (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
}

void WinTaskbarHost::SyncThemeAndAccent() {
    const bool taskbar_dark = WinThemeHelper::IsTaskbarDark();
    ticker_->SetDarkThemeOverride(taskbar_dark);
    if (tooltip_) tooltip_->SetDarkThemeOverride(taskbar_dark);

    uint32_t accent_rgb = 0;
    if (service_ && WinThemeHelper::GetAccentColorRgb(accent_rgb)) {
        service_->SetHostThemeColor(accent_rgb);
    }
}

void WinTaskbarHost::ReserveWin10TaskListSpace(HWND rebar_hwnd, HWND task_list_hwnd, int reserve_px, bool horizontal) {
    if (!rebar_hwnd || !task_list_hwnd || reserve_px <= 0) return;
    if (win10_reserved_tasklist_ && win10_reserved_horizontal_ != horizontal) {
        RestoreWin10TaskListSpace();
    }
    RECT rebar_rc{}, list_rc{};
    if (!GetWindowRect(rebar_hwnd, &rebar_rc) || !GetWindowRect(task_list_hwnd, &list_rc)) return;

    POINT top_left{list_rc.left, list_rc.top};
    ScreenToClient(rebar_hwnd, &top_left);

    if (horizontal) {
        int rebar_w = rebar_rc.right - rebar_rc.left;
        int max_list_w = std::max<int>(120, rebar_w - reserve_px - 6);
        int cur_list_w = list_rc.right - list_rc.left;
        if (cur_list_w > max_list_w) {
            MoveWindow(task_list_hwnd, top_left.x, top_left.y, max_list_w, list_rc.bottom - list_rc.top, TRUE);
            win10_reserved_tasklist_ = task_list_hwnd;
            win10_reserved_px_ = reserve_px;
            win10_reserved_horizontal_ = true;
        }
    } else {
        int rebar_h = rebar_rc.bottom - rebar_rc.top;
        int max_list_h = std::max<int>(120, rebar_h - reserve_px - 6);
        int cur_list_h = list_rc.bottom - list_rc.top;
        if (cur_list_h > max_list_h) {
            MoveWindow(task_list_hwnd, top_left.x, top_left.y, list_rc.right - list_rc.left, max_list_h, TRUE);
            win10_reserved_tasklist_ = task_list_hwnd;
            win10_reserved_px_ = reserve_px;
            win10_reserved_horizontal_ = false;
        }
    }
}

void WinTaskbarHost::RestoreWin10TaskListSpace() {
    if (!win10_reserved_tasklist_ || !IsWindow(win10_reserved_tasklist_)) {
        win10_reserved_tasklist_ = nullptr;
        win10_reserved_px_ = 0;
        return;
    }
    HWND parent = GetParent(win10_reserved_tasklist_);
    RECT parent_rc{}, list_rc{};
    if (parent && GetWindowRect(parent, &parent_rc) && GetWindowRect(win10_reserved_tasklist_, &list_rc)) {
        POINT top_left{list_rc.left, list_rc.top};
        ScreenToClient(parent, &top_left);
        if (win10_reserved_horizontal_) {
            int restored_w = std::max<int>(120, static_cast<int>(parent_rc.right - parent_rc.left - top_left.x));
            MoveWindow(win10_reserved_tasklist_, top_left.x, top_left.y, restored_w, list_rc.bottom - list_rc.top, TRUE);
        } else {
            int restored_h = std::max<int>(120, static_cast<int>(parent_rc.bottom - parent_rc.top - top_left.y));
            MoveWindow(win10_reserved_tasklist_, top_left.x, top_left.y, list_rc.right - list_rc.left, restored_h, TRUE);
        }
    }
    win10_reserved_tasklist_ = nullptr;
    win10_reserved_px_ = 0;
}

void WinTaskbarHost::PlaceFloatingNearBottomRight() {
    QScreen* screen = QApplication::primaryScreen();
    if (!screen) return;
    QRect avail = screen->availableGeometry();
    int x = avail.right() - width() - 16;
    int y = avail.bottom() - height() - 12;
    move(std::max(avail.left(), x), std::max(avail.top(), y));
    floating_placed_ = true;
}

void WinTaskbarHost::SyncTaskbarLayout() {
    if (!service_ || !ticker_) return;
    const PluginConfig cfg = service_->GetConfig();

    if (cfg.win_floating_mode) {
        if (!last_floating_mode_) {
            RestoreWin10TaskListSpace();
            last_floating_mode_ = true;
            ticker_->SetOrientation(Qt::Horizontal);
            ticker_->setMinimumWidth(0);
            ticker_->setMaximumWidth(QWIDGETSIZE_MAX);
            if (auto* lay = layout()) lay->setContentsMargins(10, 4, 10, 4);
            ticker_->setFixedHeight(40);
            adjustSize();
            if (!floating_placed_) PlaceFloatingNearBottomRight();
        } else {
            adjustSize();
        }
        if (hidden_by_fullscreen_) {
            hidden_by_fullscreen_ = false;
            show();
        }
        update();
        return;
    }

    if (last_floating_mode_) {
        last_floating_mode_ = false;
        if (auto* lay = layout()) lay->setContentsMargins(6, 2, 6, 2);
    }

    HWND tray_hwnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tray_hwnd) return;

    RECT tray_rc{};
    if (!GetWindowRect(tray_hwnd, &tray_rc)) return;

    // 全屏应用或自动隐藏任务栏时自动避让隐藏
    if (IsTaskbarAutoHidden(tray_hwnd, tray_rc) || WinThemeHelper::IsFullscreenAppActive(tray_hwnd)) {
        if (isVisible()) {
            if (tooltip_) tooltip_->hide();
            hide();
            hidden_by_fullscreen_ = true;
        }
        return;
    }
    if (hidden_by_fullscreen_ || !isVisible()) {
        hidden_by_fullscreen_ = false;
        show();
        ApplyNoActivateStyle();
    }

    const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
    const int tray_phys_w = tray_rc.right - tray_rc.left;
    const int tray_phys_h = tray_rc.bottom - tray_rc.top;
    const bool horizontal = (tray_phys_w >= tray_phys_h);

    // 识别任务栏所处屏幕边缘（下 / 上 / 左 / 右），用于竖向布局与气泡防出屏弹出方向
    HMONITOR mon = MonitorFromWindow(tray_hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
        if (horizontal) {
            taskbar_edge_ = (tray_rc.top > (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2)
                                ? TaskbarEdge::Bottom : TaskbarEdge::Top;
        } else {
            taskbar_edge_ = (tray_rc.left < (mi.rcMonitor.left + mi.rcMonitor.right) / 2)
                                ? TaskbarEdge::Left : TaskbarEdge::Right;
        }
    } else {
        taskbar_edge_ = horizontal ? TaskbarEdge::Bottom : TaskbarEdge::Left;
    }

    HWND notify_hwnd = FindWindowExW(tray_hwnd, nullptr, L"TrayNotifyWnd", nullptr);
    HWND rebar_hwnd = FindWindowExW(tray_hwnd, nullptr, L"ReBarWindow32", nullptr);
    HWND task_list_hwnd = rebar_hwnd ? FindWindowExW(rebar_hwnd, nullptr, L"MSTaskSwWClass", nullptr) : nullptr;

    int phys_x = tray_rc.left;
    int phys_y = tray_rc.top;

    if (horizontal) {
        ticker_->SetOrientation(Qt::Horizontal);
        if (auto* lay = layout()) lay->setContentsMargins(6, 2, 6, 2);

        int target_logical_h = std::clamp(static_cast<int>(std::lround(tray_phys_h / dpr)) - 4, 28, 60);
        ticker_->setMinimumWidth(0);
        ticker_->setMaximumWidth(QWIDGETSIZE_MAX);
        if (ticker_->height() != target_logical_h) {
            ticker_->setFixedHeight(target_logical_h);
        }
        int target_logical_w = ticker_->sizeHint().width() + 12;
        if (width() != target_logical_w || height() != target_logical_h + 4) {
            resize(target_logical_w, target_logical_h + 4);
        }

        const int self_phys_w = static_cast<int>(std::lround(width() * dpr));
        const int self_phys_h = static_cast<int>(std::lround(height() * dpr));
        phys_x = tray_rc.right - self_phys_w - 8;
        phys_y = tray_rc.top + (tray_phys_h - self_phys_h) / 2;

        if (cfg.win_dock_left) {
            RestoreWin10TaskListSpace();
            HWND start_hwnd = FindWindowExW(tray_hwnd, nullptr, L"Start", nullptr);
            int left_edge = tray_rc.left + static_cast<int>(std::lround(12 * dpr));
            if (start_hwnd && IsWindowVisible(start_hwnd)) {
                RECT sr{};
                if (GetWindowRect(start_hwnd, &sr) && sr.right < tray_rc.left + tray_phys_w / 3) {
                    left_edge = sr.right + static_cast<int>(std::lround(8 * dpr));
                }
            }
            phys_x = left_edge;
        } else {
            if (notify_hwnd && IsWindowVisible(notify_hwnd)) {
                RECT nr{};
                if (GetWindowRect(notify_hwnd, &nr)) {
                    phys_x = nr.left - self_phys_w - static_cast<int>(std::lround(6 * dpr));
                }
            }
            if (!WinThemeHelper::IsWindows11OrGreater() && rebar_hwnd && task_list_hwnd) {
                ReserveWin10TaskListSpace(rebar_hwnd, task_list_hwnd,
                                          self_phys_w + static_cast<int>(std::lround(8 * dpr)), true);
            }
        }

        phys_x += static_cast<int>(std::lround(cfg.win_offset_x * dpr));
        phys_x = std::clamp(phys_x, static_cast<int>(tray_rc.left + 2),
                            std::max<int>(static_cast<int>(tray_rc.left + 2), static_cast<int>(tray_rc.right - self_phys_w - 2)));
    } else {
        // 左右两侧竖向任务栏：自动切换为纵向三行堆叠卡片，紧贴系统托盘区正上方并让出应用区高度
        ticker_->SetOrientation(Qt::Vertical);
        if (auto* lay = layout()) lay->setContentsMargins(2, 2, 2, 2);

        int avail_logical_w = std::clamp(static_cast<int>(std::lround(tray_phys_w / dpr)) - 4, 38, 120);
        ticker_->SetVerticalWidth(avail_logical_w);
        int target_logical_h = ticker_->sizeHint().height();
        ticker_->setFixedSize(avail_logical_w, target_logical_h);

        int host_w = avail_logical_w + 4;
        int host_h = target_logical_h + 4;
        if (width() != host_w || height() != host_h) {
            resize(host_w, host_h);
        }

        const int self_phys_w = static_cast<int>(std::lround(width() * dpr));
        const int self_phys_h = static_cast<int>(std::lround(height() * dpr));
        phys_x = tray_rc.left + (tray_phys_w - self_phys_w) / 2;

        if (cfg.win_dock_left) {
            // 竖向模式下“靠左/靠上”停靠在开始按钮下方
            RestoreWin10TaskListSpace();
            HWND start_hwnd = FindWindowExW(tray_hwnd, nullptr, L"Start", nullptr);
            int top_edge = tray_rc.top + static_cast<int>(std::lround(48 * dpr));
            if (start_hwnd && IsWindowVisible(start_hwnd)) {
                RECT sr{};
                if (GetWindowRect(start_hwnd, &sr)) {
                    top_edge = sr.bottom + static_cast<int>(std::lround(6 * dpr));
                }
            }
            phys_y = top_edge;
        } else {
            // 默认停靠在竖向系统托盘（时钟/通知区）正上方
            phys_y = tray_rc.bottom - self_phys_h - static_cast<int>(std::lround(8 * dpr));
            if (notify_hwnd && IsWindowVisible(notify_hwnd)) {
                RECT nr{};
                if (GetWindowRect(notify_hwnd, &nr)) {
                    phys_y = nr.top - self_phys_h - static_cast<int>(std::lround(6 * dpr));
                }
            }
            if (!WinThemeHelper::IsWindows11OrGreater() && rebar_hwnd && task_list_hwnd) {
                ReserveWin10TaskListSpace(rebar_hwnd, task_list_hwnd,
                                          self_phys_h + static_cast<int>(std::lround(8 * dpr)), false);
            }
        }

        phys_y += static_cast<int>(std::lround(cfg.win_offset_x * dpr));
        phys_y = std::clamp(phys_y, static_cast<int>(tray_rc.top + 2),
                            std::max<int>(static_cast<int>(tray_rc.top + 2), static_cast<int>(tray_rc.bottom - self_phys_h - 2)));
    }

    HWND self_hwnd = reinterpret_cast<HWND>(winId());
    if (self_hwnd) {
        SetWindowPos(self_hwnd, HWND_TOPMOST, phys_x, phys_y, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    update();
}

void WinTaskbarHost::OnSyncTimer() {
    SyncThemeAndAccent();
    SyncTaskbarLayout();
}

void WinTaskbarHost::OnTrayActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        OpenSettingsDialog();
    }
}

void WinTaskbarHost::paintEvent(QPaintEvent* /*event*/) {
    if (!service_ || !ticker_) return;
    if (!service_->GetConfig().win_floating_mode) {
        // 嵌入任务栏模式：完全透明，仅绘制行情文本与预警高亮，完美融入 Win10/11 任务栏背景
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool dark = ticker_->IsDarkTheme();
    p.setBrush(dark ? QColor(24, 26, 32, 232) : QColor(242, 245, 250, 238));
    p.setPen(dark ? QColor(255, 255, 255, 36) : QColor(15, 23, 42, 32));
    p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 9, 9);
}

bool WinTaskbarHost::eventFilter(QObject* watched, QEvent* event) {
    if (watched == ticker_) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::RightButton) {
                ShowContextMenu(me->globalPos());
                return true;
            }
            if (service_ && service_->GetConfig().win_floating_mode &&
                (me->button() == Qt::MiddleButton ||
                 (me->button() == Qt::LeftButton && (me->modifiers() & Qt::AltModifier)))) {
                dragging_ = true;
                drag_offset_ = me->globalPos() - frameGeometry().topLeft();
                if (tooltip_) tooltip_->hide();
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && dragging_) {
            auto* me = static_cast<QMouseEvent*>(event);
            move(me->globalPos() - drag_offset_);
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease && dragging_) {
            dragging_ = false;
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void WinTaskbarHost::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton) {
        ShowContextMenu(event->globalPos());
        event->accept();
        return;
    }
    if (service_ && service_->GetConfig().win_floating_mode && event->button() == Qt::LeftButton) {
        dragging_ = true;
        drag_offset_ = event->globalPos() - frameGeometry().topLeft();
        if (tooltip_) tooltip_->hide();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void WinTaskbarHost::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        move(event->globalPos() - drag_offset_);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void WinTaskbarHost::mouseReleaseEvent(QMouseEvent* event) {
    dragging_ = false;
    QWidget::mouseReleaseEvent(event);
}

bool WinTaskbarHost::nativeEvent(const QByteArray& eventType, void* message, long* result) {
    Q_UNUSED(eventType);
    MSG* msg = static_cast<MSG*>(message);
    if (msg) {
        if (taskbar_created_msg_ != 0 && msg->message == taskbar_created_msg_) {
            // explorer.exe 重启后重新恢复挂载与托盘图标
            win10_reserved_tasklist_ = nullptr;
            if (tray_icon_) tray_icon_->show();
            SyncTaskbarLayout();
        } else if (open_settings_msg_ != 0 && msg->message == open_settings_msg_) {
            OpenSettingsDialog();
            if (result) *result = 0;
            return true;
        } else if (msg->message == WM_SETTINGCHANGE || msg->message == WM_DISPLAYCHANGE ||
                   msg->message == WM_DWMCOLORIZATIONCOLORCHANGED) {
            SyncThemeAndAccent();
            SyncTaskbarLayout();
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}

void WinTaskbarHost::ShowTooltipSmart() {
    if (!tooltip_ || dragging_ || !isVisible()) return;
    tooltip_->SetDarkThemeOverride(ticker_->IsDarkTheme());
    tooltip_->RefreshContent();
    tooltip_->adjustSize();

    QPoint anchor = mapToGlobal(QPoint(0, 0));
    int tx = anchor.x() + (width() - tooltip_->width()) / 2;
    int ty = anchor.y() - tooltip_->height() - 8;

    const bool floating = service_ && service_->GetConfig().win_floating_mode;
    if (!floating) {
        if (taskbar_edge_ == TaskbarEdge::Top) {
            ty = anchor.y() + height() + 8;
        } else if (taskbar_edge_ == TaskbarEdge::Left) {
            tx = anchor.x() + width() + 8;
            ty = anchor.y() + (height() - tooltip_->height()) / 2;
        } else if (taskbar_edge_ == TaskbarEdge::Right) {
            tx = anchor.x() - tooltip_->width() - 8;
            ty = anchor.y() + (height() - tooltip_->height()) / 2;
        }
    }

    QScreen* screen = QApplication::screenAt(anchor);
    if (!screen) screen = QApplication::primaryScreen();
    if (screen) {
        QRect g = screen->geometry();
        tx = std::clamp(tx, g.left() + 8, std::max<int>(g.left() + 8, g.right() - tooltip_->width() - 8));
        ty = std::clamp(ty, g.top() + 8, std::max<int>(g.top() + 8, g.bottom() - tooltip_->height() - 8));
    }
    tooltip_->move(tx, ty);
    tooltip_->show();
}

void WinTaskbarHost::OpenSettingsDialog() {
    if (tooltip_) tooltip_->hide();
    if (settings_dialog_) {
        settings_dialog_->show();
        settings_dialog_->raise();
        settings_dialog_->activateWindow();
        return;
    }

    auto* dlg = new SettingsDialog(service_->GetConfig(), service_->GetAllDisplayQuotes(), nullptr, service_);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    settings_dialog_ = dlg;

    connect(dlg, &QDialog::accepted, this, [this, dlg]() {
        service_->UpdateConfig(dlg->GetUpdatedConfig(), true);
        ticker_->RefreshNow();
        SyncTaskbarLayout();
    });

    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void WinTaskbarHost::OpenUpdateDialog() {
    if (tooltip_) tooltip_->hide();
    if (update_dialog_) {
        update_dialog_->show();
        update_dialog_->raise();
        update_dialog_->activateWindow();
        return;
    }
    auto* dlg = new UpdateDialog(service_, std::nullopt, nullptr);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    update_dialog_ = dlg;
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void WinTaskbarHost::PopulateContextMenu(QMenu& menu) {
    const PluginConfig cfg = service_->GetConfig();

    connect(menu.addAction(QStringLiteral("自选股与预警设置...")), &QAction::triggered,
            this, &WinTaskbarHost::OpenSettingsDialog);
    connect(menu.addAction(QStringLiteral("立即刷新行情")), &QAction::triggered,
            this, [this]() { service_->RequestImmediateRefresh(); });
    connect(menu.addAction(QStringLiteral("切换紧凑模式 (双行双股/双行单股/单行)")), &QAction::triggered,
            this, [this]() {
                service_->CycleDisplayMode();
                ticker_->RefreshNow();
                SyncTaskbarLayout();
            });

    menu.addSeparator();
    QAction* act_pause = menu.addAction(QStringLiteral("暂停自动滚动"));
    act_pause->setCheckable(true);
    act_pause->setChecked(cfg.pause_rotation);
    connect(act_pause, &QAction::triggered, this, [this]() { service_->TogglePauseRotation(); });

    QAction* act_flash = menu.addAction(QStringLiteral("开启预警闪烁"));
    act_flash->setCheckable(true);
    act_flash->setChecked(cfg.alert_flash_enabled);
    connect(act_flash, &QAction::triggered, this, [this]() { service_->ToggleAlertFlash(); });

    connect(menu.addAction(QStringLiteral("静默当前预警闪烁")), &QAction::triggered,
            this, [this]() { service_->AcknowledgeAlerts(); });

    QAction* act_ashare = menu.addAction(QStringLiteral("仅A股开盘期间刷新"));
    act_ashare->setCheckable(true);
    act_ashare->setChecked(cfg.refresh_schedule == RefreshSchedule::AShareMarketOnly);
    connect(act_ashare, &QAction::triggered, this, [this]() { service_->ToggleRefreshSchedule(); });

    menu.addSeparator();
    QMenu* pos_menu = menu.addMenu(QStringLiteral("任务栏位置与模式"));
    QAction* act_docked = pos_menu->addAction(QStringLiteral("嵌入底部任务栏（默认）"));
    act_docked->setCheckable(true);
    act_docked->setChecked(!cfg.win_floating_mode);
    connect(act_docked, &QAction::triggered, this, [this]() {
        auto c = service_->GetConfig();
        c.win_floating_mode = false;
        service_->UpdateConfig(c, true);
        SyncTaskbarLayout();
    });

    QAction* act_float = pos_menu->addAction(QStringLiteral("独立悬浮盯盘条（可拖动）"));
    act_float->setCheckable(true);
    act_float->setChecked(cfg.win_floating_mode);
    connect(act_float, &QAction::triggered, this, [this]() {
        auto c = service_->GetConfig();
        c.win_floating_mode = true;
        service_->UpdateConfig(c, true);
        SyncTaskbarLayout();
    });

    pos_menu->addSeparator();
    QAction* act_right = pos_menu->addAction(QStringLiteral("停靠在系统托盘左侧（靠右）"));
    act_right->setCheckable(true);
    act_right->setChecked(!cfg.win_dock_left);
    act_right->setEnabled(!cfg.win_floating_mode);
    connect(act_right, &QAction::triggered, this, [this]() {
        auto c = service_->GetConfig();
        c.win_dock_left = false;
        c.win_offset_x = 0;
        service_->UpdateConfig(c, true);
        SyncTaskbarLayout();
    });

    QAction* act_left = pos_menu->addAction(QStringLiteral("停靠在任务栏左侧"));
    act_left->setCheckable(true);
    act_left->setChecked(cfg.win_dock_left);
    act_left->setEnabled(!cfg.win_floating_mode);
    connect(act_left, &QAction::triggered, this, [this]() {
        auto c = service_->GetConfig();
        c.win_dock_left = true;
        c.win_offset_x = 0;
        service_->UpdateConfig(c, true);
        SyncTaskbarLayout();
    });

    pos_menu->addSeparator();
    auto add_shift = [&](const QString& label, int delta, bool reset) {
        QAction* act = pos_menu->addAction(label);
        act->setEnabled(!cfg.win_floating_mode);
        connect(act, &QAction::triggered, this, [this, delta, reset]() {
            auto c = service_->GetConfig();
            c.win_offset_x = reset ? 0 : (c.win_offset_x + delta);
            service_->UpdateConfig(c, true);
            SyncTaskbarLayout();
        });
    };
    add_shift(QStringLiteral("向左微调 20px"), -20, false);
    add_shift(QStringLiteral("向右微调 20px"), +20, false);
    add_shift(QStringLiteral("重置水平偏移"), 0, true);

    QAction* act_autostart = menu.addAction(QStringLiteral("开机自动启动"));
    act_autostart->setCheckable(true);
    act_autostart->setChecked(WinThemeHelper::IsAutoStartEnabled());
    connect(act_autostart, &QAction::triggered, this, [](bool checked) {
        WinThemeHelper::SetAutoStartEnabled(checked);
    });

    connect(menu.addAction(QStringLiteral("检查更新...")), &QAction::triggered,
            this, &WinTaskbarHost::OpenUpdateDialog);

    menu.addSeparator();
    connect(menu.addAction(QStringLiteral("退出 StockBar")), &QAction::triggered,
            this, []() { QApplication::quit(); });
}

void WinTaskbarHost::ShowContextMenu(const QPoint& global_pos) {
    if (tooltip_) tooltip_->hide();
    QMenu menu(this);
    PopulateContextMenu(menu);
    menu.exec(global_pos);
}

} // namespace stockdeepin
