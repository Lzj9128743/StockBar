#pragma once

#include "core/StockService.h"

#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>
#include <optional>

namespace stockdeepin {

// 悬停全量总览气泡卡片（供 dde-dock itemTipsWidget、Windows 任务栏与独立悬浮模式共用）
class StockTooltipWidget : public QWidget {
    Q_OBJECT

public:
    explicit StockTooltipWidget(StockService* service, QWidget* parent = nullptr);
    ~StockTooltipWidget() override = default;

    void SetDarkThemeOverride(std::optional<bool> dark_mode);
    void SetStandaloneStyled(bool styled);

    // 刷新所有自选股的实时富文本表格（悬停显示前自动调用）
    void RefreshContent();

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    bool IsDarkTheme() const;

    StockService* service_ = nullptr;
    QLabel* content_label_ = nullptr;
    std::optional<bool> dark_theme_override_;
    bool standalone_styled_ = false;
};

} // namespace stockdeepin
