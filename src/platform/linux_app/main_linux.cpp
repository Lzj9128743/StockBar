#include "core/AppVersion.h"
#include "core/ConfigManager.h"
#include "core/StockService.h"
#include "ui/SettingsDialog.h"
#include "ui/StockTickerWidget.h"
#include "ui/StockTooltipWidget.h"
#include "ui/UpdateDialog.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <iostream>

using namespace stockdeepin;

namespace {

// 独立桌面底部悬浮盯盘条窗口（不依赖 dde-dock 也可单独运行）
class FloatingTickerWindow : public QWidget {
public:
    explicit FloatingTickerWindow(StockService* service)
        : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
          service_(service) {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setMouseTracking(true);

        auto* lay = new QHBoxLayout(this);
        lay->setContentsMargins(10, 4, 10, 4);
        lay->setSpacing(0);

        ticker_ = new StockTickerWidget(service_, this);
        ticker_->setFixedHeight(40);
        lay->addWidget(ticker_);

        tooltip_ = new StockTooltipWidget(service_, nullptr);
        tooltip_->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        tooltip_->setAttribute(Qt::WA_ShowWithoutActivating, true);
        tooltip_->SetStandaloneStyled(true);

        connect(ticker_, &StockTickerWidget::settingsRequested, this, [this]() { OpenSettings(); });
        connect(ticker_, &StockTickerWidget::geometryNeedsUpdate, this, [this]() { adjustSize(); });
        connect(ticker_, &StockTickerWidget::hoveredChanged, this, [this](bool hovered) {
            if (hovered) {
                tooltip_show_timer_.start();
            } else {
                tooltip_show_timer_.stop();
                tooltip_->hide();
            }
        });

        tooltip_show_timer_.setSingleShot(true);
        tooltip_show_timer_.setInterval(450);
        connect(&tooltip_show_timer_, &QTimer::timeout, this, [this]() { ShowTooltipAbove(); });

        ticker_->installEventFilter(this);
        adjustSize();
        PlaceNearBottomRight();
    }

    ~FloatingTickerWindow() override {
        delete tooltip_;
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool dark = ticker_->IsDarkTheme();
        p.setBrush(dark ? QColor(24, 26, 32, 232) : QColor(242, 245, 250, 238));
        p.setPen(dark ? QColor(255, 255, 255, 36) : QColor(15, 23, 42, 32));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 9, 9);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == ticker_) {
            if (event->type() == QEvent::MouseButtonPress) {
                auto* me = static_cast<QMouseEvent*>(event);
                if (me->button() == Qt::RightButton) {
                    ShowContextMenu(me->globalPos());
                    return true;
                }
                if (me->button() == Qt::MiddleButton ||
                    (me->button() == Qt::LeftButton && (me->modifiers() & Qt::AltModifier))) {
                    dragging_ = true;
                    drag_offset_ = me->globalPos() - frameGeometry().topLeft();
                    tooltip_->hide();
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

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            dragging_ = true;
            drag_offset_ = event->globalPos() - frameGeometry().topLeft();
            tooltip_->hide();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            ShowContextMenu(event->globalPos());
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (dragging_) {
            move(event->globalPos() - drag_offset_);
            event->accept();
            return;
        }
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        dragging_ = false;
        QWidget::mouseReleaseEvent(event);
    }

private:
    void PlaceNearBottomRight() {
        QScreen* screen = QApplication::primaryScreen();
        if (!screen) return;
        QRect avail = screen->availableGeometry();
        int x = avail.right() - width() - 16;
        int y = avail.bottom() - height() - 10;
        move(std::max(avail.left(), x), std::max(avail.top(), y));
    }

    void ShowTooltipAbove() {
        if (!tooltip_ || dragging_) return;
        tooltip_->RefreshContent();
        tooltip_->adjustSize();
        QPoint anchor = mapToGlobal(QPoint(0, 0));
        int tx = anchor.x() + (width() - tooltip_->width()) / 2;
        int ty = anchor.y() - tooltip_->height() - 8;
        if (QScreen* screen = QApplication::primaryScreen()) {
            QRect g = screen->availableGeometry();
            tx = std::clamp(tx, g.left() + 8, std::max(g.left() + 8, g.right() - tooltip_->width() - 8));
            if (ty < g.top() + 8) ty = anchor.y() + height() + 8;
        }
        tooltip_->move(tx, ty);
        tooltip_->show();
    }

    void OpenSettings() {
        tooltip_->hide();
        SettingsDialog dlg(service_->GetConfig(), service_->GetAllDisplayQuotes(), this, service_);
        if (dlg.exec() == QDialog::Accepted) {
            service_->UpdateConfig(dlg.GetUpdatedConfig(), true);
            ticker_->RefreshNow();
            adjustSize();
        }
    }

    void OpenUpdate() {
        tooltip_->hide();
        UpdateDialog dlg(service_, std::nullopt, this);
        dlg.exec();
    }

    void ShowContextMenu(const QPoint& global_pos) {
        tooltip_->hide();
        const PluginConfig cfg = service_->GetConfig();
        QMenu menu(this);
        connect(menu.addAction(QStringLiteral("自选股与预警设置...")), &QAction::triggered, this, [this]() { OpenSettings(); });
        connect(menu.addAction(QStringLiteral("立即刷新行情")), &QAction::triggered, this, [this]() { service_->RequestImmediateRefresh(); });
        connect(menu.addAction(QStringLiteral("切换紧凑模式 (双行双股/双行单股/单行)")), &QAction::triggered, this, [this]() {
            service_->CycleDisplayMode();
            ticker_->RefreshNow();
            adjustSize();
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

        connect(menu.addAction(QStringLiteral("静默当前预警闪烁")), &QAction::triggered, this, [this]() { service_->AcknowledgeAlerts(); });

        QAction* act_ashare = menu.addAction(QStringLiteral("仅A股开盘期间刷新"));
        act_ashare->setCheckable(true);
        act_ashare->setChecked(cfg.refresh_schedule == RefreshSchedule::AShareMarketOnly);
        connect(act_ashare, &QAction::triggered, this, [this]() { service_->ToggleRefreshSchedule(); });

        menu.addSeparator();
        connect(menu.addAction(QStringLiteral("检查更新...")), &QAction::triggered, this, [this]() { OpenUpdate(); });
        connect(menu.addAction(QStringLiteral("贴近屏幕右下角")), &QAction::triggered, this, [this]() { PlaceNearBottomRight(); });
        connect(menu.addAction(QStringLiteral("退出独立悬浮条")), &QAction::triggered, this, []() { QApplication::quit(); });
        menu.exec(global_pos);
    }

    StockService* service_ = nullptr;
    StockTickerWidget* ticker_ = nullptr;
    StockTooltipWidget* tooltip_ = nullptr;
    QTimer tooltip_show_timer_;
    bool dragging_ = false;
    QPoint drag_offset_;
};

void PrintUsage() {
    std::cout << "stockbar (StockBar) - 跨平台全球实时股票行情小工具\n"
              << "用法:\n"
              << "  stockbar              启动独立桌面底部悬浮盯盘条（支持边缘/Alt+左键拖动）\n"
              << "  stockbar --settings   直接打开自选股与预警设置窗口（保存后实时同步到任务栏）\n"
              << "  stockbar --help       显示帮助信息\n";
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("stockbar"));
    app.setApplicationVersion(QString::fromLatin1(kAppVersion));

    bool settings_only = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--settings" || arg == "-s") {
            settings_only = true;
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        }
    }

    const std::string cfg_path = DefaultConfigPath();
    StockService service;
    service.Start(cfg_path);

    if (settings_only) {
        // 打开设置页时直接读取最新配置（后台同步拉取实时价）
        SettingsDialog dlg(service.GetConfig(), service.GetAllDisplayQuotes(), nullptr, &service);
        if (dlg.exec() == QDialog::Accepted) {
            service.UpdateConfig(dlg.GetUpdatedConfig(), true);
        }
        service.Stop();
        return 0;
    }

    FloatingTickerWindow win(&service);
    win.show();
    int ret = app.exec();
    service.Stop();
    return ret;
}
