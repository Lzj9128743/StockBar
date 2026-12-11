#include "StockTickerWidget.h"

#include <QApplication>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QResizeEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace stockdeepin {

namespace {

constexpr int kScrollBarWidth = 3;
constexpr int kScrollBarRightMargin = 2;
constexpr int kScrollBarReserved = 7; // 2px 左间距 + 3px 条宽 + 2px 右边距

int TextAdvance(const QFontMetrics& fm, const QString& s) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    return fm.horizontalAdvance(s);
#else
    return fm.width(s);
#endif
}

struct PaletteColors {
    QColor name_color;
    QColor vol_name_color;
    QColor price_color;
    QColor flat_color;
    QColor muted_color;
    QColor up_color;
    QColor down_color;
    QColor alert_up_bg;
    QColor alert_down_bg;
    QColor alert_fg;
    QColor track_color;
    QColor thumb_color;
};

PaletteColors MakePalette(bool dark_mode, const RenderSnapshot& snap) {
    PaletteColors p;
    QColor red = dark_mode ? QColor(255, 96, 96) : QColor(214, 38, 38);
    QColor green = dark_mode ? QColor(72, 224, 132) : QColor(18, 148, 68);
    QColor red_bg(205, 42, 42, 225);
    QColor green_bg(22, 138, 72, 225);

    p.name_color = dark_mode ? QColor(220, 224, 232) : QColor(50, 56, 66);
    p.vol_name_color = dark_mode ? QColor(255, 183, 77) : QColor(217, 119, 6);
    p.price_color = dark_mode ? QColor(246, 248, 252) : QColor(20, 22, 26);
    p.flat_color = dark_mode ? QColor(196, 200, 208) : QColor(90, 96, 106);
    p.muted_color = dark_mode ? QColor(145, 150, 160) : QColor(122, 128, 138);
    p.alert_fg = QColor(255, 255, 255);
    p.track_color = dark_mode ? QColor(118, 126, 142, 160) : QColor(182, 190, 204, 180);

    uint32_t custom_rgb = 0;
    if (!snap.scroll_bar_color.empty() && ParseHexColor(snap.scroll_bar_color, custom_rgb)) {
        p.thumb_color = QColor(RgbRed(custom_rgb), RgbGreen(custom_rgb), RgbBlue(custom_rgb));
    } else if (snap.has_theme_color) {
        p.thumb_color = QColor(RgbRed(snap.theme_color), RgbGreen(snap.theme_color), RgbBlue(snap.theme_color));
    } else {
        p.thumb_color = dark_mode ? QColor(96, 184, 255) : QColor(37, 99, 235);
    }

    const bool red_up = (snap.color_scheme == ColorScheme::ChinaRedUp);
    p.up_color = red_up ? red : green;
    p.down_color = red_up ? green : red;
    p.alert_up_bg = red_up ? red_bg : green_bg;
    p.alert_down_bg = red_up ? green_bg : red_bg;
    return p;
}

QColor PickEntryPctColor(const DisplayQuote& dq, VolumeMetric vm, const PaletteColors& pal) {
    if (!dq.quote.valid) return pal.muted_color;
    double pct = 0.0;
    if (dq.is_volume_row) {
        bool has = (vm == VolumeMetric::Volume) ? dq.quote.has_vol_delta : dq.quote.has_amt_delta;
        if (!has) return pal.muted_color;
        pct = (vm == VolumeMetric::Volume) ? dq.quote.vol_delta_pct : dq.quote.amt_delta_pct;
    } else {
        pct = dq.quote.change_pct;
    }
    if (pct > 0.0001) return pal.up_color;
    if (pct < -0.0001) return pal.down_color;
    return pal.flat_color;
}

QString GetEntryLabel(const DisplayQuote& dq, VolumeMetric vm, size_t max_chars = 5) {
    const auto& q = dq.quote;
    std::string raw = !q.alias.empty() ? q.alias : (!q.name.empty() ? q.name : q.secid);
    if (!dq.is_volume_row) {
        return QString::fromStdString(MakeCompactName(raw, max_chars));
    }
    if (q.secid == kSecidCnTotalTurnover) {
        if (!q.alias.empty()) return QString::fromStdString(MakeCompactName(q.alias, max_chars));
        return (vm == VolumeMetric::Volume) ? QStringLiteral("总成交量") : QStringLiteral("总成交额");
    }
    std::string suffix = (vm == VolumeMetric::Volume) ? "量" : "额";
    std::string base = MakeCompactName(raw, max_chars > 1 ? max_chars - 1 : 1);
    return QString::fromStdString(base + suffix);
}

QString GetEntryMainValue(const DisplayQuote& dq, VolumeMetric vm) {
    const auto& q = dq.quote;
    if (!q.valid) return QStringLiteral("--");
    if (!dq.is_volume_row) {
        return QString::fromStdString(FormatPriceText(q));
    }
    if (vm == VolumeMetric::Volume) {
        return q.has_volume ? QString::fromStdString(FormatCompactVolume(q.volume)) : QStringLiteral("--");
    }
    return q.has_amount ? QString::fromStdString(FormatCompactTurnover(q.amount)) : QStringLiteral("--");
}

QString GetEntryPctPart(const DisplayQuote& dq, VolumeMetric vm, bool omit_percent) {
    const auto& q = dq.quote;
    if (!q.valid) return QString();
    if (!dq.is_volume_row) {
        return QString::fromStdString(FormatCompactPct(q.change_pct, omit_percent));
    }
    if (vm == VolumeMetric::Volume) {
        return q.has_vol_delta ? QString::fromStdString(FormatCompactPct(q.vol_delta_pct, omit_percent))
                               : QStringLiteral("--");
    }
    return q.has_amt_delta ? QString::fromStdString(FormatCompactPct(q.amt_delta_pct, omit_percent))
                           : QStringLiteral("--");
}

QString BuildStableValueTemplate(const DisplayQuote& dq, VolumeMetric vm) {
    const auto& q = dq.quote;
    if (dq.is_volume_row) {
        QString actual = GetEntryMainValue(dq, vm);
        if (actual == QStringLiteral("--")) return QStringLiteral("8888亿");
        QString tmpl;
        tmpl.reserve(actual.size());
        for (QChar ch : actual) {
            tmpl.append(ch.isDigit() ? QChar('8') : ch);
        }
        return (tmpl.size() < 5) ? QStringLiteral("8888亿") : tmpl;
    }

    if (!q.valid) return QStringLiteral("8888.88");
    double ap = std::fabs(q.price);
    QString tmpl = (ap >= 100000.0) ? QStringLiteral("888888.88")
                 : (ap >= 10000.0)  ? QStringLiteral("88888.88")
                 : (ap >= 1000.0)   ? QStringLiteral("8888.88")
                 : (ap >= 100.0)    ? QStringLiteral("888.88")
                 : (ap >= 10.0)     ? QStringLiteral("88.88")
                                    : QStringLiteral("8.888");
    QString raw = QString::fromStdString(FormatPriceText(q));
    if (raw.size() > tmpl.size()) {
        QString wider;
        wider.reserve(raw.size());
        for (QChar ch : raw) wider.append(ch.isDigit() ? QChar('8') : ch);
        return wider;
    }
    return tmpl;
}

bool ShouldFlashItem(const DisplayQuote& dq, const RenderSnapshot& snap, bool flash_highlight) {
    return snap.alert_flash_enabled && flash_highlight && dq.alert.triggered && !dq.alert.acknowledged;
}

bool ShouldShowScrollBar(const RenderSnapshot& snap) {
    if (!snap.show_scroll_bar) return false;
    const size_t page_size = (snap.display_mode == DisplayMode::DoubleLineDual) ? 2 : 1;
    return snap.total_count > page_size;
}

struct ColumnMetrics {
    int name_w = 0;
    int price_w = 0;
    int pct_w = 0;
};

ColumnMetrics ComputeColumns(const RenderSnapshot& snap, const QFontMetrics& fm) {
    ColumnMetrics m;
    auto inspect_entry = [&](const DisplayQuote& dq) {
        m.name_w = std::max(m.name_w, TextAdvance(fm, GetEntryLabel(dq, snap.volume_metric, 5)));
        m.price_w = std::max(m.price_w, TextAdvance(fm, BuildStableValueTemplate(dq, snap.volume_metric)));
        double pct = dq.is_volume_row
            ? ((snap.volume_metric == VolumeMetric::Volume) ? dq.quote.vol_delta_pct : dq.quote.amt_delta_pct)
            : dq.quote.change_pct;
        if (dq.quote.valid && std::fabs(pct) >= 10.0) {
            m.pct_w = std::max(m.pct_w, TextAdvance(fm, snap.compact_percent ? QStringLiteral("-88.88")
                                                                             : QStringLiteral("-88.88%")));
        }
    };

    if (!snap.all_entries.empty()) {
        for (const auto& e : snap.all_entries) inspect_entry(e);
    } else {
        for (const auto& dq : snap.visible_items) inspect_entry(dq);
    }

    if (m.price_w == 0) m.price_w = TextAdvance(fm, QStringLiteral("8888.88"));
    m.pct_w = std::max(m.pct_w, TextAdvance(fm, snap.compact_percent ? QStringLiteral("-8.88")
                                                                     : QStringLiteral("-8.88%")));
    return m;
}

void DrawCompactLine(
    QPainter& p,
    const QFontMetrics& fm,
    int x, int y, int w, int h,
    const DisplayQuote& dq,
    const PaletteColors& pal,
    const RenderSnapshot& snap,
    const ColumnMetrics& cols,
    bool flash_highlight) {
    const bool flashing = ShouldFlashItem(dq, snap, flash_highlight);
    if (flashing) {
        QColor bg = (dq.alert.direction == AlertDirection::Down) ? pal.alert_down_bg : pal.alert_up_bg;
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(QRect(x + 1, y + 1, std::max(1, w - 2), std::max(1, h - 2)), 3, 3);
    }

    QString label = GetEntryLabel(dq, snap.volume_metric, 5);
    QString price = GetEntryMainValue(dq, snap.volume_metric);
    QString pct = GetEntryPctPart(dq, snap.volume_metric, snap.compact_percent);

    const int pad = 3;
    const int gap_mid = 5;
    const int gap_left = 4;
    int inner_x = x + pad;
    int inner_w = std::max(1, w - pad * 2);

    int pct_w = pct.isEmpty() ? 0 : std::min(inner_w, cols.pct_w + 1);
    int rem_after_pct = std::max(0, inner_w - pct_w - (pct_w > 0 ? gap_mid : 0));
    int price_w = std::min(rem_after_pct, cols.price_w + 1);
    int name_w = std::max(0, rem_after_pct - price_w - gap_left);

    QColor base_name_col = dq.is_volume_row ? pal.vol_name_color : pal.name_color;
    QColor name_col = flashing ? pal.alert_fg : base_name_col;
    QColor price_col = flashing ? pal.alert_fg : (dq.quote.valid ? pal.price_color : pal.muted_color);
    QColor pct_col = flashing ? pal.alert_fg : PickEntryPctColor(dq, snap.volume_metric, pal);

    if (name_w >= 12) {
        p.setPen(name_col);
        QString elided = fm.elidedText(label, Qt::ElideRight, name_w);
        p.drawText(QRect(inner_x, y, name_w, h), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, elided);
    }
    int price_x = inner_x + inner_w - pct_w - (pct_w > 0 ? gap_mid : 0) - price_w;
    if (price_w > 0) {
        p.setPen(price_col);
        p.drawText(QRect(price_x, y, price_w, h), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, price);
    }
    if (pct_w > 0) {
        p.setPen(pct_col);
        p.drawText(QRect(inner_x + inner_w - pct_w, y, pct_w, h), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, pct);
    }
}

void DrawScrollBar(QPainter& p, int x, int y, int w, int h, const RenderSnapshot& snap, const PaletteColors& pal) {
    if (!ShouldShowScrollBar(snap) || h < 10 || snap.total_count <= 1) return;
    const size_t total = snap.total_count;
    const size_t cur = snap.page_index % total;

    int bar_x = x + w - kScrollBarWidth - kScrollBarRightMargin;
    int bar_y = y + 4;
    int bar_h = std::max(6, h - 8);
    int thumb_h = std::min(bar_h, std::max(6, static_cast<int>(bar_h / total)));
    int travel = std::max(0, bar_h - thumb_h);
    int thumb_y = bar_y + static_cast<int>((travel * cur) / (total - 1));

    p.setPen(Qt::NoPen);
    p.setBrush(pal.track_color);
    p.drawRoundedRect(QRect(bar_x, bar_y, kScrollBarWidth, bar_h), 1.5, 1.5);
    p.setBrush(pal.thumb_color);
    p.drawRoundedRect(QRect(bar_x, thumb_y, kScrollBarWidth, thumb_h), 1.5, 1.5);
}

void DrawHorizontalScrollBar(QPainter& p, int x, int y, int w, int h, const RenderSnapshot& snap, const PaletteColors& pal) {
    if (!ShouldShowScrollBar(snap) || w < 14 || snap.total_count <= 1) return;
    const size_t total = snap.total_count;
    const size_t cur = snap.page_index % total;

    int bar_x = x + 4;
    int bar_w = std::max(8, w - 8);
    int bar_y = y + h - kScrollBarWidth - 2;
    int thumb_w = std::min(bar_w, std::max(6, static_cast<int>(bar_w / total)));
    int travel = std::max(0, bar_w - thumb_w);
    int thumb_x = bar_x + static_cast<int>((travel * cur) / (total - 1));

    p.setPen(Qt::NoPen);
    p.setBrush(pal.track_color);
    p.drawRoundedRect(QRect(bar_x, bar_y, bar_w, kScrollBarWidth), 1.5, 1.5);
    p.setBrush(pal.thumb_color);
    p.drawRoundedRect(QRect(thumb_x, bar_y, thumb_w, kScrollBarWidth), 1.5, 1.5);
}

} // namespace

StockTickerWidget::StockTickerWidget(StockService* service, QWidget* parent)
    : QWidget(parent), service_(service) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    single_click_timer_.setSingleShot(true);
    single_click_timer_.setInterval(220);
    connect(&single_click_timer_, &QTimer::timeout, this, &StockTickerWidget::OnSingleClickTimeout);

    tick_timer_.setInterval(500);
    connect(&tick_timer_, &QTimer::timeout, this, &StockTickerWidget::OnTickTimer);
    if (service_ != nullptr) {
        SyncSystemThemeColor();
        tick_timer_.start();
    }
}

void StockTickerWidget::SetPreviewMode(bool enabled) {
    preview_mode_ = enabled;
    if (preview_mode_) {
        tick_timer_.stop();
    } else if (service_ != nullptr) {
        tick_timer_.start();
    }
    updateGeometry();
    update();
}

void StockTickerWidget::SetPreviewSnapshot(const RenderSnapshot& snap, bool dark_mode, bool flash_highlight) {
    preview_snapshot_ = snap;
    preview_dark_mode_ = dark_mode;
    preview_flash_highlight_ = flash_highlight;
    cached_width_ver_ = 0; // 预览模式实时更新尺寸
    updateGeometry();
    update();
}

void StockTickerWidget::RefreshNow() {
    if (preview_mode_ || !service_) return;
    SyncSystemThemeColor();
    int old_w = cached_width_px_;
    int old_h = cached_vert_height_px_;
    QSize sz = sizeHint();
    if ((orientation_ == Qt::Horizontal && sz.width() != old_w) ||
        (orientation_ == Qt::Vertical && sz.height() != old_h)) {
        updateGeometry();
        emit geometryNeedsUpdate();
    }
    update();
}

void StockTickerWidget::SetOrientation(Qt::Orientation orientation) {
    if (orientation_ == orientation) return;
    orientation_ = orientation;
    if (orientation_ == Qt::Vertical) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    } else {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    }
    cached_width_ver_ = 0;
    updateGeometry();
    emit geometryNeedsUpdate();
    update();
}

void StockTickerWidget::SetVerticalWidth(int width_px) {
    int clamped = std::clamp(width_px, 36, 140);
    if (vertical_width_px_ == clamped) return;
    vertical_width_px_ = clamped;
    if (orientation_ == Qt::Vertical) {
        updateGeometry();
        emit geometryNeedsUpdate();
        update();
    }
}

void StockTickerWidget::SetDarkThemeOverride(std::optional<bool> dark_mode) {
    if (dark_theme_override_ != dark_mode) {
        dark_theme_override_ = dark_mode;
        update();
    }
}

bool StockTickerWidget::IsDarkTheme() const {
    if (preview_mode_) return preview_dark_mode_;
    if (dark_theme_override_.has_value()) return *dark_theme_override_;
    // 在 Deepin 20 dde-dock 中，深色任务栏下 WindowText 偏浅（亮度 > 128），浅色任务栏下偏深
    QColor fg = palette().color(QPalette::WindowText);
    if (fg.isValid()) {
        return fg.lightness() > 128;
    }
    QColor bg = palette().color(QPalette::Window);
    return bg.lightness() < 128;
}

void StockTickerWidget::SyncSystemThemeColor() {
    if (!service_) return;
    QColor accent = palette().color(QPalette::Highlight);
    if (!accent.isValid() && qApp) {
        accent = qApp->palette().color(QPalette::Highlight);
    }
    if (accent.isValid()) {
        service_->SetHostThemeColor(MakeRgb(
            static_cast<uint8_t>(accent.red()),
            static_cast<uint8_t>(accent.green()),
            static_cast<uint8_t>(accent.blue())));
    }
}

QFont StockTickerWidget::ComputeRenderFont(int height_px, DisplayMode mode) const {
    QFont f = font();
    int px = 12;
    if (mode == DisplayMode::SingleLine) {
        px = std::clamp(height_px / 3 + 2, 11, 16);
    } else {
        // 双行模式在 Deepin 40px 高效任务栏下每行约 19px，用 11~12px 字号清晰不裁切
        int half = std::max(14, height_px / 2);
        px = std::clamp(half - 6, 10, 14);
    }
    f.setPixelSize(px);
    return f;
}

int StockTickerWidget::ComputeRequiredWidth(const RenderSnapshot& snap, const QFont& render_font) const {
    QFontMetrics fm(render_font);
    const int bar_space = ShouldShowScrollBar(snap) ? kScrollBarReserved : 0;
    ColumnMetrics cols = ComputeColumns(snap, fm);

    if (snap.display_mode == DisplayMode::DoubleLineSingle) {
        int line1 = cols.name_w + 6 + TextAdvance(fm, QStringLiteral("88/88"));
        int line2 = cols.price_w + 6 + cols.pct_w;
        return std::max(98, std::max(line1, line2) + 10 + bar_space);
    }
    return std::max(132, 6 + cols.name_w + 5 + cols.price_w + 6 + cols.pct_w + 6 + bar_space);
}

QFont StockTickerWidget::ComputeVerticalFont(int width_px) const {
    QFont f = font();
    int px = (width_px < 48) ? 9 : ((width_px < 60) ? 10 : 11);
    f.setPixelSize(px);
    return f;
}

int StockTickerWidget::ComputeRequiredVerticalHeight(const RenderSnapshot& snap, int width_px) const {
    QFont vf = ComputeVerticalFont(width_px);
    QFontMetrics fm(vf);
    const int row_h = fm.height() + 1;
    const int card_h = row_h * 3 + 4;
    const size_t cards = (snap.display_mode == DisplayMode::DoubleLineDual && snap.total_count >= 2) ? 2 : 1;
    const bool has_bar = ShouldShowScrollBar(snap);
    int total_h = static_cast<int>(cards) * card_h + (cards > 1 ? 3 : 0) + (has_bar ? 7 : 0) + 4;
    return std::max(44, total_h);
}

QSize StockTickerWidget::sizeHint() const {
    RenderSnapshot snap = preview_mode_ ? preview_snapshot_
                                        : (service_ ? service_->GetRenderSnapshot() : RenderSnapshot{});

    if (orientation_ == Qt::Vertical) {
        const int w = std::clamp((width() >= 36 && width() <= 140) ? width() : vertical_width_px_, 36, 140);
        int h = ComputeRequiredVerticalHeight(snap, w);
        cached_vert_height_px_ = h;
        return QSize(w, h);
    }

    const int h = (height() >= 24) ? height() : 40;
    QFont rf = ComputeRenderFont(h, snap.display_mode);
    int measured = ComputeRequiredWidth(snap, rf);

    if (preview_mode_) {
        return QSize(measured, h);
    }

    // 单调水位锁存：配置未变更时宽度只增不缩，杜绝实时跳价造成任务栏图标抖动
    if (cached_width_ver_ != snap.config_version) {
        cached_width_ver_ = snap.config_version;
        cached_width_px_ = measured;
    } else if (measured > cached_width_px_) {
        cached_width_px_ = measured;
    }
    return QSize(cached_width_px_, h);
}

QSize StockTickerWidget::minimumSizeHint() const {
    return sizeHint();
}

void StockTickerWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0) return;

    RenderSnapshot snap = preview_mode_ ? preview_snapshot_
                                        : (service_ ? service_->GetRenderSnapshot() : RenderSnapshot{});
    const bool dark_mode = IsDarkTheme();
    const bool flash_now = preview_mode_ ? preview_flash_highlight_ : flash_highlight_;
    if (orientation_ == Qt::Vertical) {
        PaintVertical(p, w, h, snap, dark_mode, flash_now);
        return;
    }

    const PaletteColors pal = MakePalette(dark_mode, snap);

    QFont rf = ComputeRenderFont(h, snap.display_mode);
    p.setFont(rf);
    QFontMetrics fm(rf);

    if (snap.visible_items.empty()) {
        p.setPen(pal.muted_color);
        QString msg = snap.loading ? QStringLiteral("行情加载中...") : QStringLiteral("双击添加自选股");
        p.drawText(QRect(2, 0, w - 4, h), Qt::AlignCenter | Qt::TextSingleLine, msg);
        return;
    }

    const int line_h = fm.height();
    const bool can_double_line = (h >= line_h * 2 - 2) || (h >= 28);
    const bool has_bar = ShouldShowScrollBar(snap);
    const int content_w = std::max(1, w - (has_bar ? kScrollBarReserved : 0));
    ColumnMetrics cols = ComputeColumns(snap, fm);

    bool visible_alert_flashing = false;
    for (const auto& dq : snap.visible_items) {
        if (ShouldFlashItem(dq, snap, flash_now)) {
            visible_alert_flashing = true;
            break;
        }
    }

    if (snap.display_mode == DisplayMode::DoubleLineDual && can_double_line) {
        int half = h / 2;
        DrawCompactLine(p, fm, 0, 0, content_w, half, snap.visible_items[0], pal, snap, cols, flash_now);
        if (snap.visible_items.size() >= 2) {
            DrawCompactLine(p, fm, 0, half, content_w, h - half, snap.visible_items[1], pal, snap, cols, flash_now);
        }
    } else if (snap.display_mode == DisplayMode::DoubleLineSingle && can_double_line) {
        const auto& dq = snap.visible_items[0];
        const bool flashing = ShouldFlashItem(dq, snap, flash_now);
        if (flashing) {
            QColor bg = (dq.alert.direction == AlertDirection::Down) ? pal.alert_down_bg : pal.alert_up_bg;
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(QRect(1, 1, std::max(1, content_w - 2), std::max(1, h - 2)), 3, 3);
        }
        int half = h / 2;
        int pad = 3;
        QString name = GetEntryLabel(dq, snap.volume_metric, 5);
        QString price = GetEntryMainValue(dq, snap.volume_metric);
        QString pct = GetEntryPctPart(dq, snap.volume_metric, snap.compact_percent);

        QColor base_name_col = dq.is_volume_row ? pal.vol_name_color : pal.name_color;
        QColor name_col = flashing ? pal.alert_fg : base_name_col;
        QColor price_col = flashing ? pal.alert_fg : (dq.quote.valid ? pal.price_color : pal.muted_color);
        QColor pct_col = flashing ? pal.alert_fg : PickEntryPctColor(dq, snap.volume_metric, pal);
        QColor idx_col = flashing ? pal.alert_fg : pal.muted_color;

        if (snap.total_count > 1) {
            QString idx_str = QString("%1/%2").arg(snap.page_index + 1).arg(snap.total_count);
            int right_w = std::min(content_w / 2, TextAdvance(fm, idx_str) + 2);
            int left_w = std::max(0, content_w - pad * 2 - right_w - 2);
            p.setPen(name_col);
            p.drawText(QRect(pad, 0, left_w, half), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                       fm.elidedText(name, Qt::ElideRight, left_w));
            p.setPen(idx_col);
            p.drawText(QRect(content_w - pad - right_w, 0, right_w, half),
                       Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, idx_str);
        } else {
            p.setPen(name_col);
            p.drawText(QRect(pad, 0, content_w - pad * 2, half),
                       Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, name);
        }

        int inner_w = std::max(1, content_w - pad * 2);
        int pct_w = pct.isEmpty() ? 0 : std::min(inner_w, TextAdvance(fm, pct) + 1);
        int price_w = std::max(0, inner_w - pct_w - (pct_w > 0 ? 4 : 0));
        if (price_w > 0) {
            p.setPen(price_col);
            p.drawText(QRect(pad, half, price_w, h - half),
                       Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, price);
        }
        if (pct_w > 0) {
            p.setPen(pct_col);
            p.drawText(QRect(pad + inner_w - pct_w, half, pct_w, h - half),
                       Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, pct);
        }
    } else {
        DrawCompactLine(p, fm, 0, 0, content_w, h, snap.visible_items[0], pal, snap, cols, flash_now);
    }

    if (has_bar) DrawScrollBar(p, 0, 0, w, h, snap, pal);

    // 存在非当前屏的未静默预警时，右上角绘制 3x3 提示点
    if (snap.any_active_alert && !visible_alert_flashing && flash_now) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.alert_up_bg);
        p.drawEllipse(QRect(content_w - 5, 2, 4, 4));
    }
}

void StockTickerWidget::PaintVertical(
    QPainter& p,
    int w, int h,
    const RenderSnapshot& snap,
    bool dark_mode,
    bool flash_now) {
    const PaletteColors pal = MakePalette(dark_mode, snap);
    QFont vf = ComputeVerticalFont(w);
    p.setFont(vf);
    QFontMetrics fm(vf);

    if (snap.visible_items.empty()) {
        p.setPen(pal.muted_color);
        p.drawText(QRect(2, 0, std::max(1, w - 4), h), Qt::AlignCenter | Qt::TextWordWrap,
                   snap.loading ? QStringLiteral("加载中") : QStringLiteral("双击\n设置"));
        return;
    }

    const bool has_bar = ShouldShowScrollBar(snap);
    const int bar_h = has_bar ? 7 : 0;
    const int content_h = std::max(12, h - bar_h - 2);
    const size_t cards = (snap.display_mode == DisplayMode::DoubleLineDual && snap.visible_items.size() >= 2) ? 2 : 1;
    const int sep_h = (cards > 1) ? 3 : 0;
    const int card_h = std::max(12, (content_h - sep_h) / static_cast<int>(cards));
    const int inner_w = std::max(1, w - 4);
    const bool auto_compact_pct = snap.compact_percent || (w < 54);

    auto draw_fit_center = [&](int y, int rh, const QString& text, const QColor& col) {
        p.setPen(col);
        QFont draw_font = vf;
        QFontMetrics cur_fm(draw_font);
        if (TextAdvance(cur_fm, text) > inner_w && draw_font.pixelSize() > 8) {
            draw_font.setPixelSize(draw_font.pixelSize() - 1);
            cur_fm = QFontMetrics(draw_font);
        }
        p.setFont(draw_font);
        QString final_text = cur_fm.elidedText(text, Qt::ElideRight, inner_w);
        p.drawText(QRect(2, y, inner_w, rh), Qt::AlignCenter | Qt::TextSingleLine, final_text);
        p.setFont(vf);
    };

    bool visible_alert_flashing = false;
    int cur_y = 2;
    for (size_t i = 0; i < cards; ++i) {
        const auto& dq = snap.visible_items[i];
        const bool flashing = ShouldFlashItem(dq, snap, flash_now);
        if (flashing) {
            visible_alert_flashing = true;
            QColor bg = (dq.alert.direction == AlertDirection::Down) ? pal.alert_down_bg : pal.alert_up_bg;
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(QRect(1, cur_y, std::max(1, w - 2), std::max(1, card_h - 1)), 3, 3);
        }

        const int r1 = card_h / 3;
        const int r2 = card_h / 3;
        const int r3 = std::max(1, card_h - r1 - r2);

        const size_t max_name_chars = (w < 50) ? 3 : 4;
        QString label = GetEntryLabel(dq, snap.volume_metric, max_name_chars);
        QString price = GetEntryMainValue(dq, snap.volume_metric);
        QString pct = GetEntryPctPart(dq, snap.volume_metric, auto_compact_pct);

        QColor base_name_col = dq.is_volume_row ? pal.vol_name_color : pal.name_color;
        QColor name_col = flashing ? pal.alert_fg : base_name_col;
        QColor price_col = flashing ? pal.alert_fg : (dq.quote.valid ? pal.price_color : pal.muted_color);
        QColor pct_col = flashing ? pal.alert_fg : PickEntryPctColor(dq, snap.volume_metric, pal);

        draw_fit_center(cur_y, r1, label, name_col);
        draw_fit_center(cur_y + r1, r2, price, price_col);
        if (!pct.isEmpty()) {
            draw_fit_center(cur_y + r1 + r2, r3, pct, pct_col);
        }

        cur_y += card_h;
        if (i + 1 < cards) {
            p.setPen(Qt::NoPen);
            p.setBrush(dark_mode ? QColor(255, 255, 255, 34) : QColor(15, 23, 42, 28));
            p.drawRect(QRect(6, cur_y + 1, std::max(2, w - 12), 1));
            cur_y += sep_h;
        }
    }

    if (has_bar) {
        DrawHorizontalScrollBar(p, 0, 0, w, h, snap, pal);
    }

    if (snap.any_active_alert && !visible_alert_flashing && flash_now) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.alert_up_bg);
        p.drawEllipse(QRect(w - 6, 2, 4, 4));
    }
}

void StockTickerWidget::wheelEvent(QWheelEvent* event) {
    if (preview_mode_ || !service_) {
        QWidget::wheelEvent(event);
        return;
    }
    const int delta = event->angleDelta().y();
    if (delta > 0) {
        service_->StepRotation(-1);
        update();
        event->accept();
    } else if (delta < 0) {
        service_->StepRotation(+1);
        update();
        event->accept();
    } else {
        QWidget::wheelEvent(event);
    }
}

void StockTickerWidget::mousePressEvent(QMouseEvent* event) {
    if (!preview_mode_ && service_ && event->button() == Qt::LeftButton) {
        single_click_timer_.start();
        event->accept();
        return;
    }
    // 右键等事件交回父控件，以便 dde-dock 弹出原生右键菜单
    QWidget::mousePressEvent(event);
}

void StockTickerWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (!preview_mode_ && event->button() == Qt::LeftButton) {
        single_click_timer_.stop();
        emit settingsRequested();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void StockTickerWidget::enterEvent(QEvent* event) {
    emit hoveredChanged(true);
    QWidget::enterEvent(event);
}

void StockTickerWidget::leaveEvent(QEvent* event) {
    emit hoveredChanged(false);
    QWidget::leaveEvent(event);
}

void StockTickerWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (orientation_ == Qt::Vertical && event && event->size().width() >= 36) {
        int new_w = std::clamp(event->size().width(), 36, 140);
        if (vertical_width_px_ != new_w) {
            vertical_width_px_ = new_w;
            updateGeometry();
            emit geometryNeedsUpdate();
        }
    }
}

void StockTickerWidget::changeEvent(QEvent* event) {
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange ||
        event->type() == QEvent::StyleChange) {
        SyncSystemThemeColor();
        update();
    }
    QWidget::changeEvent(event);
}

void StockTickerWidget::OnTickTimer() {
    if (preview_mode_ || !service_) return;
    service_->OnTick(NowSteadyMs());
    flash_highlight_ = !flash_highlight_;

    int prev_w = cached_width_px_;
    int prev_h = cached_vert_height_px_;
    QSize sz = sizeHint();
    if ((orientation_ == Qt::Horizontal && sz.width() != prev_w) ||
        (orientation_ == Qt::Vertical && sz.height() != prev_h)) {
        updateGeometry();
        emit geometryNeedsUpdate();
    }
    update();
}

void StockTickerWidget::OnSingleClickTimeout() {
    if (!preview_mode_ && service_) {
        service_->TogglePauseRotation();
        update();
    }
}

} // namespace stockdeepin
