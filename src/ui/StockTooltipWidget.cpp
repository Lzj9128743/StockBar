#include "StockTooltipWidget.h"

#include <QPainter>
#include <QPalette>
#include <QShowEvent>

namespace stockdeepin {

namespace {

QString EscapeHtml(const std::string& utf8) {
    return QString::fromStdString(utf8).toHtmlEscaped();
}

} // namespace

StockTooltipWidget::StockTooltipWidget(StockService* service, QWidget* parent)
    : QWidget(parent), service_(service) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(0);

    content_label_ = new QLabel(this);
    content_label_->setTextFormat(Qt::RichText);
    content_label_->setWordWrap(false);
    content_label_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(content_label_);
}

void StockTooltipWidget::SetDarkThemeOverride(std::optional<bool> dark_mode) {
    dark_theme_override_ = dark_mode;
}

void StockTooltipWidget::SetStandaloneStyled(bool styled) {
    standalone_styled_ = styled;
    setAttribute(Qt::WA_TranslucentBackground, styled);
}

bool StockTooltipWidget::IsDarkTheme() const {
    if (dark_theme_override_.has_value()) return *dark_theme_override_;
    return palette().color(QPalette::WindowText).lightness() > 128;
}

void StockTooltipWidget::paintEvent(QPaintEvent* event) {
    if (standalone_styled_) {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool dark = IsDarkTheme();
        p.setBrush(dark ? QColor(26, 29, 36, 245) : QColor(255, 255, 255, 248));
        p.setPen(dark ? QColor(255, 255, 255, 38) : QColor(15, 23, 42, 34));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 8, 8);
        return;
    }
    QWidget::paintEvent(event);
}

void StockTooltipWidget::showEvent(QShowEvent* event) {
    RefreshContent();
    QWidget::showEvent(event);
}

void StockTooltipWidget::RefreshContent() {
    if (!service_ || !content_label_) return;

    const PluginConfig cfg = service_->GetConfig();
    const auto list = service_->GetAllDisplayQuotes();
    const bool in_ashare = IsNowAShareTradingTime();
    const bool alerts_visible = ShouldDisplayAlerts(cfg.refresh_schedule, in_ashare);
    const bool use_vol = (cfg.volume_metric == VolumeMetric::Volume);
    const bool red_up = (cfg.color_scheme == ColorScheme::ChinaRedUp);

    const bool dark = IsDarkTheme();
    const QString c_text = dark ? "#F1F5F9" : "#0F172A";
    const QString c_muted = dark ? "#94A3B8" : "#64748B";
    const QString c_orange = dark ? "#FFB74D" : "#D97706";
    const QString c_red = dark ? "#FF6060" : "#D62626";
    const QString c_green = dark ? "#48E084" : "#129444";
    const QString c_up = red_up ? c_red : c_green;
    const QString c_dn = red_up ? c_green : c_red;
    const QString c_border = dark ? "rgba(255,255,255,0.12)" : "rgba(15,23,42,0.12)";

    auto pick_pct_col = [&](double pct) -> QString {
        if (pct > 0.0001) return c_up;
        if (pct < -0.0001) return c_dn;
        return c_muted;
    };

    QString html;
    html += QString("<div style='font-size:12px; color:%1; line-height:1.45;'>").arg(c_text);
    html += "<div style='font-weight:600; margin-bottom:4px;'>全球实时行情";
    if (cfg.pause_rotation) {
        html += QString(" <span style='color:%1; font-weight:normal;'>[已暂停滚动]</span>").arg(c_orange);
    }
    if (cfg.refresh_schedule == RefreshSchedule::AShareMarketOnly && !in_ashare) {
        html += QString(" <span style='color:%1; font-weight:normal;'>[A股休市·暂停刷新]</span>").arg(c_muted);
    }
    if (!cfg.alert_flash_enabled) {
        html += QString(" <span style='color:%1; font-weight:normal;'>[闪烁已关]</span>").arg(c_muted);
    }
    html += "</div>";

    if (list.empty()) {
        html += QString("<div style='color:%1;'>未配置自选股，双击或右键设置添加</div>").arg(c_muted);
    } else {
        html += "<table cellspacing='0' cellpadding='2' style='border-collapse:collapse;'>";
        for (const auto& dq : list) {
            const auto& q = dq.quote;
            QString label = EscapeHtml(!q.name.empty() ? q.name : (!q.alias.empty() ? q.alias : q.secid));
            bool alert_hit = alerts_visible && dq.alert.triggered;

            html += "<tr>";
            // 列1：名称（量能标橙黄，预警加 [!]）
            QString name_col = dq.is_volume_row ? c_orange : c_text;
            QString badge = alert_hit
                ? QString("<span style='color:%1; font-weight:700;'>[!] </span>").arg(c_red)
                : QString();
            html += QString("<td style='padding-right:10px; color:%1; font-weight:%2;'>%3%4</td>")
                        .arg(name_col)
                        .arg(dq.is_volume_row ? "600" : "500")
                        .arg(badge)
                        .arg(label);

            if (!q.valid) {
                html += QString("<td colspan='3' style='color:%1;'>--</td>").arg(c_muted);
            } else if (q.secid == kSecidCnTotalTurnover) {
                QString val = use_vol
                    ? (q.has_volume ? EscapeHtml(FormatCompactVolume(q.volume)) : QStringLiteral("--"))
                    : (q.has_amount ? EscapeHtml(FormatCompactTurnover(q.amount)) : QStringLiteral("--"));
                html += QString("<td align='right' style='padding-right:8px; font-weight:600;'>%1</td>").arg(val);

                bool has_d = use_vol ? q.has_vol_delta : q.has_amt_delta;
                double d_pct = use_vol ? q.vol_delta_pct : q.amt_delta_pct;
                if (has_d) {
                    html += QString("<td colspan='2' align='right' style='color:%1; font-weight:600;'>较昨同时 %2</td>")
                                .arg(pick_pct_col(d_pct))
                                .arg(EscapeHtml(FormatCompactPct(d_pct)));
                } else {
                    html += QString("<td colspan='2' align='right' style='color:%1;'>--</td>").arg(c_muted);
                }
            } else {
                // 价格 + 涨跌幅
                html += QString("<td align='right' style='padding-right:8px;'>%1</td>")
                            .arg(EscapeHtml(FormatPriceText(q)));
                html += QString("<td align='right' style='padding-right:10px; color:%1; font-weight:600;'>%2</td>")
                            .arg(pick_pct_col(q.change_pct))
                            .arg(EscapeHtml(FormatCompactPct(q.change_pct)));

                // 量能 + 较昨同时
                QString vol_str;
                if (use_vol && q.has_volume) {
                    vol_str = QString("量 %1").arg(EscapeHtml(FormatCompactVolume(q.volume)));
                    if (q.has_vol_delta) {
                        vol_str += QString(" <span style='color:%1;'>(%2)</span>")
                                       .arg(pick_pct_col(q.vol_delta_pct))
                                       .arg(EscapeHtml(FormatCompactPct(q.vol_delta_pct)));
                    }
                } else if (!use_vol && q.has_amount) {
                    vol_str = QString("额 %1").arg(EscapeHtml(FormatCompactTurnover(q.amount)));
                    if (q.has_amt_delta) {
                        vol_str += QString(" <span style='color:%1;'>(%2)</span>")
                                       .arg(pick_pct_col(q.amt_delta_pct))
                                       .arg(EscapeHtml(FormatCompactPct(q.amt_delta_pct)));
                    }
                }
                if (alert_hit && !dq.alert.reason.empty()) {
                    if (!vol_str.isEmpty()) vol_str += " ";
                    vol_str += QString("<span style='color:%1;'>[%2]</span>")
                                   .arg(c_red)
                                   .arg(EscapeHtml(dq.alert.reason));
                }
                html += QString("<td style='color:%1;'>%2</td>").arg(c_muted).arg(vol_str);
            }
            html += "</tr>";
        }
        html += "</table>";
    }

    html += QString("<div style='margin-top:6px; padding-top:4px; border-top:1px solid %1; font-size:11px; color:%2;'>"
                    "滚轮切股 · 左键暂停 · 双击设置 · 右键菜单</div>")
                .arg(c_border)
                .arg(c_muted);
    html += "</div>";

    content_label_->setText(html);
    adjustSize();
}

} // namespace stockdeepin
