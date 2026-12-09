#pragma once

#include "core/StockService.h"

#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

namespace stockdeepin {

// 悬停全量总览气泡卡片（供 dde-dock itemTipsWidget 与独立模式悬停窗共用）
class StockTooltipWidget : public QWidget {
    Q_OBJECT

public:
    explicit StockTooltipWidget(StockService* service, QWidget* parent = nullptr);
    ~StockTooltipWidget() override = default;

    // 刷新所有自选股的实时富文本表格（悬停显示前自动调用）
    void RefreshContent();

protected:
    void showEvent(QShowEvent* event) override;

private:
    StockService* service_ = nullptr;
    QLabel* content_label_ = nullptr;
};

} // namespace stockdeepin
