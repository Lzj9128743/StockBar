#pragma once

#include "core/StockService.h"

#include <QColor>
#include <QTimer>
#include <QWidget>
#include <optional>

namespace stockdeepin {

class StockTickerWidget : public QWidget {
    Q_OBJECT

public:
    // 实时运行模式（绑定 StockService）
    explicit StockTickerWidget(StockService* service, QWidget* parent = nullptr);
    ~StockTickerWidget() override = default;

    // 预览模式（供设置窗口顶部实时任务栏预览条使用）
    void SetPreviewMode(bool enabled);
    void SetPreviewSnapshot(const RenderSnapshot& snap, bool dark_mode, bool flash_highlight);

    // 外部可手动触发一次刷新（如配置刚变更）
    void RefreshNow();

    // 外部覆盖深/浅色主题（Windows 任务栏由 SystemUsesLightTheme 决定，Linux 留空自动跟随系统调色板）
    void SetDarkThemeOverride(std::optional<bool> dark_mode);

    // 设置任务栏方向（横向：左右三列；竖向：左右侧任务栏专属上下三行堆叠卡片）
    void SetOrientation(Qt::Orientation orientation);
    Qt::Orientation Orientation() const { return orientation_; }
    void SetVerticalWidth(int width_px);

    // 当前是否检测到深色任务栏主题
    bool IsDarkTheme() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void settingsRequested();
    void geometryNeedsUpdate();
    void hoveredChanged(bool hovered);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void enterEvent(QEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private slots:
    void OnTickTimer();
    void OnSingleClickTimeout();

private:
    QFont ComputeRenderFont(int height_px, DisplayMode mode) const;
    QFont ComputeVerticalFont(int width_px) const;
    int ComputeRequiredWidth(const RenderSnapshot& snap, const QFont& render_font) const;
    int ComputeRequiredVerticalHeight(const RenderSnapshot& snap, int width_px) const;
    void PaintVertical(QPainter& p, int w, int h, const RenderSnapshot& snap, bool dark_mode, bool flash_now);
    void SyncSystemThemeColor();

    StockService* service_ = nullptr;
    QTimer tick_timer_;
    QTimer single_click_timer_;

    bool preview_mode_ = false;
    RenderSnapshot preview_snapshot_;
    bool preview_dark_mode_ = true;
    bool preview_flash_highlight_ = false;
    std::optional<bool> dark_theme_override_;

    Qt::Orientation orientation_ = Qt::Horizontal;
    int vertical_width_px_ = 56;

    bool flash_highlight_ = false;
    mutable uint64_t cached_width_ver_ = 0;
    mutable int cached_width_px_ = 168;
    mutable int cached_vert_height_px_ = 96;
};

} // namespace stockdeepin
