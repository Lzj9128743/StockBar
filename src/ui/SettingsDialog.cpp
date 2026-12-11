#include "SettingsDialog.h"
#include "UpdateDialog.h"
#include "core/AppVersion.h"
#include "core/ConfigManager.h"
#include "core/QuoteProvider.h"

#include <QColorDialog>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMetaObject>
#include <QPalette>
#include <QPointer>
#include <QScrollArea>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <thread>

namespace stockdeepin {

namespace {

std::optional<double> ParseOptionalDouble(const QLineEdit* edit) {
    if (!edit) return std::nullopt;
    QString t = edit->text().trimmed();
    if (t.isEmpty()) return std::nullopt;
    bool ok = false;
    double v = t.toDouble(&ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}

void StepOptionalLineEdit(QLineEdit* edit, double delta, double default_start) {
    if (!edit) return;
    QString t = edit->text().trimmed();
    bool ok = false;
    double cur = t.toDouble(&ok);
    double next = ok ? (cur + delta) : default_start;
    // 保留 1 位小数，避免浮点尾数
    next = std::round(next * 10.0) / 10.0;
    edit->setText(QString::number(next, 'f', 1));
}

} // namespace

SettingsDialog::SettingsDialog(
    const PluginConfig& initial_config,
    const std::vector<DisplayQuote>& live_quotes,
    QWidget* parent,
    StockService* service_for_update)
    : QDialog(parent), config_(initial_config), service_for_update_(service_for_update) {
    ConfigManager::ClampConfig(config_);
    for (const auto& dq : live_quotes) {
        live_quotes_[dq.quote.secid] = dq.quote;
    }

    setWindowTitle(QStringLiteral("StockBar - 全球实时股票行情设置"));
    resize(860, 650);
    setMinimumSize(760, 560);

    preview_dark_ = palette().color(QPalette::Window).lightness() < 128;

    BuildUi();
    ApplyThemeStyle();
    LoadGlobalSettingsToUi();
    PopulateWatchlist();
    if (!config_.watchlist.empty()) {
        list_watchlist_->setCurrentRow(0);
    } else {
        LoadSelectedItemToEditor();
    }
    UpdatePreview();

    preview_timer_.setInterval(650);
    connect(&preview_timer_, &QTimer::timeout, this, &SettingsDialog::OnPreviewTimerTick);
    preview_timer_.start();
}

void SettingsDialog::BuildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // ================= 顶部可折叠任务栏实时预览区 =================
    preview_box_ = new QFrame(this);
    preview_box_->setObjectName("CardFrame");
    auto* prev_outer = new QVBoxLayout(preview_box_);
    prev_outer->setContentsMargins(12, 8, 12, 8);
    prev_outer->setSpacing(6);

    auto* prev_head = new QHBoxLayout();
    auto* lbl_prev_title = new QLabel(QStringLiteral("任务栏实时预览"), preview_box_);
    lbl_prev_title->setObjectName("SectionTitle");
    prev_head->addWidget(lbl_prev_title);
    prev_head->addStretch();

    btn_preview_dark_ = new QPushButton(QStringLiteral("深色任务栏"), preview_box_);
    btn_preview_dark_->setCheckable(true);
    btn_preview_dark_->setChecked(preview_dark_);
    btn_preview_dark_->setObjectName("ChipBtn");
    connect(btn_preview_dark_, &QPushButton::clicked, this, [this]() {
        preview_dark_ = true;
        btn_preview_dark_->setChecked(true);
        btn_preview_light_->setChecked(false);
        UpdatePreview();
    });

    btn_preview_light_ = new QPushButton(QStringLiteral("浅色任务栏"), preview_box_);
    btn_preview_light_->setCheckable(true);
    btn_preview_light_->setChecked(!preview_dark_);
    btn_preview_light_->setObjectName("ChipBtn");
    connect(btn_preview_light_, &QPushButton::clicked, this, [this]() {
        preview_dark_ = false;
        btn_preview_dark_->setChecked(false);
        btn_preview_light_->setChecked(true);
        UpdatePreview();
    });

    btn_preview_alert_ = new QPushButton(QStringLiteral("模拟预警闪烁"), preview_box_);
    btn_preview_alert_->setCheckable(true);
    btn_preview_alert_->setObjectName("ChipBtn");
    connect(btn_preview_alert_, &QPushButton::toggled, this, [this](bool on) {
        preview_mock_alert_ = on;
        preview_flash_phase_ = on;
        UpdatePreview();
    });

    btn_preview_toggle_ = new QPushButton(config_.hide_preview ? QStringLiteral("展开预览") : QStringLiteral("收起预览"), preview_box_);
    btn_preview_toggle_->setObjectName("ChipBtn");
    connect(btn_preview_toggle_, &QPushButton::clicked, this, &SettingsDialog::OnTogglePreviewCollapsed);

    prev_head->addWidget(btn_preview_dark_);
    prev_head->addWidget(btn_preview_light_);
    prev_head->addWidget(btn_preview_alert_);
    prev_head->addWidget(btn_preview_toggle_);
    prev_outer->addLayout(prev_head);

    preview_body_ = new QWidget(preview_box_);
    auto* prev_body_lay = new QHBoxLayout(preview_body_);
    prev_body_lay->setContentsMargins(0, 2, 0, 2);
    auto* lbl_prev_hint = new QLabel(QStringLiteral("所见即所得：修改显示模式、配色、极简涨跌或量能行后即时更新"), preview_body_);
    lbl_prev_hint->setObjectName("MutedText");
    prev_body_lay->addWidget(lbl_prev_hint);
    prev_body_lay->addStretch();

    taskbar_mock_frame_ = new QFrame(preview_body_);
    taskbar_mock_frame_->setObjectName("TaskbarMock");
    auto* mock_lay = new QHBoxLayout(taskbar_mock_frame_);
    mock_lay->setContentsMargins(8, 3, 8, 3);
    preview_ticker_ = new StockTickerWidget(nullptr, taskbar_mock_frame_);
    preview_ticker_->SetPreviewMode(true);
    preview_ticker_->setFixedHeight(40);
    mock_lay->addWidget(preview_ticker_);
    prev_body_lay->addWidget(taskbar_mock_frame_);
    prev_outer->addWidget(preview_body_);
    preview_body_->setVisible(!config_.hide_preview);
    btn_preview_dark_->setVisible(!config_.hide_preview);
    btn_preview_light_->setVisible(!config_.hide_preview);
    btn_preview_alert_->setVisible(!config_.hide_preview);

    root->addWidget(preview_box_);

    // ================= 主体左右双栏 =================
    auto* main_row = new QHBoxLayout();
    main_row->setSpacing(12);

    // ---- 左侧面板：搜索与自选股列表 ----
    auto* left_card = new QFrame(this);
    left_card->setObjectName("CardFrame");
    auto* left_lay = new QVBoxLayout(left_card);
    left_lay->setContentsMargins(12, 10, 12, 10);
    left_lay->setSpacing(8);

    auto* left_head = new QHBoxLayout();
    auto* lbl_wl = new QLabel(QStringLiteral("自选股与全球指数"), left_card);
    lbl_wl->setObjectName("SectionTitle");
    lbl_watch_count_ = new QLabel(left_card);
    lbl_watch_count_->setObjectName("MutedText");
    left_head->addWidget(lbl_wl);
    left_head->addStretch();
    left_head->addWidget(lbl_watch_count_);
    left_lay->addLayout(left_head);

    auto* search_row = new QHBoxLayout();
    search_row->setSpacing(6);
    edit_search_ = new QLineEdit(left_card);
    edit_search_->setPlaceholderText(QStringLiteral("输入名称/拼音/代码搜索，或 sh600519 / hk00700 / usAAPL 回车添加"));
    connect(edit_search_, &QLineEdit::returnPressed, this, &SettingsDialog::OnSearchTriggered);
    btn_search_ = new QPushButton(QStringLiteral("搜索"), left_card);
    btn_search_->setObjectName("PrimaryBtn");
    connect(btn_search_, &QPushButton::clicked, this, &SettingsDialog::OnSearchTriggered);
    search_row->addWidget(edit_search_, 1);
    search_row->addWidget(btn_search_);
    left_lay->addLayout(search_row);

    lbl_search_status_ = new QLabel(left_card);
    lbl_search_status_->setObjectName("MutedText");
    lbl_search_status_->setVisible(false);
    left_lay->addWidget(lbl_search_status_);

    list_search_results_ = new QListWidget(left_card);
    list_search_results_->setMaximumHeight(130);
    list_search_results_->setVisible(false);
    connect(list_search_results_, &QListWidget::itemClicked, this, &SettingsDialog::OnSearchResultActivated);
    connect(list_search_results_, &QListWidget::itemActivated, this, &SettingsDialog::OnSearchResultActivated);
    left_lay->addWidget(list_search_results_);

    auto* quick_row = new QHBoxLayout();
    btn_add_cn_total_ = new QPushButton(QStringLiteral("+ 一键添加「沪深北总成交额」"), left_card);
    btn_add_cn_total_->setObjectName("ChipBtn");
    connect(btn_add_cn_total_, &QPushButton::clicked, this, &SettingsDialog::OnAddCnTotalClicked);
    auto* lbl_drag_tip = new QLabel(QStringLiteral("支持拖拽卡片调整滚动顺序"), left_card);
    lbl_drag_tip->setObjectName("MutedText");
    quick_row->addWidget(btn_add_cn_total_);
    quick_row->addStretch();
    quick_row->addWidget(lbl_drag_tip);
    left_lay->addLayout(quick_row);

    list_watchlist_ = new QListWidget(left_card);
    list_watchlist_->setDragDropMode(QAbstractItemView::InternalMove);
    list_watchlist_->setDefaultDropAction(Qt::MoveAction);
    list_watchlist_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_watchlist_->setSpacing(2);
    connect(list_watchlist_, &QListWidget::currentRowChanged, this, &SettingsDialog::OnWatchlistSelectionChanged);
    connect(list_watchlist_->model(), &QAbstractItemModel::rowsMoved, this, &SettingsDialog::OnWatchlistRowsMoved);
    left_lay->addWidget(list_watchlist_, 1);

    auto* list_ops = new QHBoxLayout();
    btn_move_up_ = new QPushButton(QStringLiteral("上移"), left_card);
    btn_move_down_ = new QPushButton(QStringLiteral("下移"), left_card);
    btn_delete_ = new QPushButton(QStringLiteral("删除选中"), left_card);
    btn_delete_->setObjectName("DangerBtn");
    connect(btn_move_up_, &QPushButton::clicked, this, &SettingsDialog::OnMoveUpClicked);
    connect(btn_move_down_, &QPushButton::clicked, this, &SettingsDialog::OnMoveDownClicked);
    connect(btn_delete_, &QPushButton::clicked, this, &SettingsDialog::OnDeleteItemClicked);
    list_ops->addWidget(btn_move_up_);
    list_ops->addWidget(btn_move_down_);
    list_ops->addStretch();
    list_ops->addWidget(btn_delete_);
    left_lay->addLayout(list_ops);

    main_row->addWidget(left_card, 13);

    // ---- 右侧面板：单股配置 + 全局设置（放入滚动区保证小屏完整可用） ----
    auto* right_scroll = new QScrollArea(this);
    right_scroll->setWidgetResizable(true);
    right_scroll->setFrameShape(QFrame::NoFrame);
    auto* right_container = new QWidget(right_scroll);
    auto* right_lay = new QVBoxLayout(right_container);
    right_lay->setContentsMargins(0, 0, 2, 0);
    right_lay->setSpacing(10);

    // 卡片 1：当前选中标的配置
    auto* item_card = new QFrame(right_container);
    item_card->setObjectName("CardFrame");
    auto* item_lay = new QVBoxLayout(item_card);
    item_lay->setContentsMargins(12, 10, 12, 10);
    item_lay->setSpacing(8);

    lbl_selected_title_ = new QLabel(QStringLiteral("选中标的配置"), item_card);
    lbl_selected_title_->setObjectName("SectionTitle");
    item_lay->addWidget(lbl_selected_title_);

    auto* item_form = new QFormLayout();
    item_form->setSpacing(6);
    item_form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    edit_alias_ = new QLineEdit(item_card);
    edit_alias_->setPlaceholderText(QStringLiteral("留空则使用官方名称"));
    connect(edit_alias_, &QLineEdit::textEdited, this, &SettingsDialog::OnItemDetailEdited);
    item_form->addRow(QStringLiteral("任务栏简称:"), edit_alias_);

    chk_show_vol_row_ = new QCheckBox(QStringLiteral("任务栏附带橙黄量能行（成交额/量 + 较昨同时%）"), item_card);
    connect(chk_show_vol_row_, &QCheckBox::toggled, this, &SettingsDialog::OnItemDetailEdited);
    item_form->addRow(QString(), chk_show_vol_row_);

    chk_alert_enabled_ = new QCheckBox(QStringLiteral("启用该标的的价格/涨跌幅预警"), item_card);
    connect(chk_alert_enabled_, &QCheckBox::toggled, this, &SettingsDialog::OnItemDetailEdited);
    item_form->addRow(QString(), chk_alert_enabled_);

    auto* val_price = new QDoubleValidator(-1e12, 1e12, 4, item_card);
    auto* val_pct = new QDoubleValidator(-1000.0, 1000.0, 2, item_card);

    auto make_alert_row = [&](QLineEdit*& edit, const QString& placeholder, QDoubleValidator* val, bool with_step, double default_v) {
        auto* row_w = new QWidget(item_card);
        auto* hl = new QHBoxLayout(row_w);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(4);
        edit = new QLineEdit(row_w);
        edit->setValidator(val);
        edit->setPlaceholderText(placeholder);
        connect(edit, &QLineEdit::textEdited, this, &SettingsDialog::OnItemDetailEdited);
        hl->addWidget(edit, 1);
        if (with_step) {
            auto* b_minus = new QPushButton(QStringLiteral("-0.5"), row_w);
            b_minus->setFixedWidth(40);
            b_minus->setObjectName("ChipBtn");
            auto* b_plus = new QPushButton(QStringLiteral("+0.5"), row_w);
            b_plus->setFixedWidth(40);
            b_plus->setObjectName("ChipBtn");
            connect(b_minus, &QPushButton::clicked, this, [this, edit, default_v]() {
                StepOptionalLineEdit(edit, -0.5, default_v);
                OnItemDetailEdited();
            });
            connect(b_plus, &QPushButton::clicked, this, [this, edit, default_v]() {
                StepOptionalLineEdit(edit, +0.5, default_v);
                OnItemDetailEdited();
            });
            hl->addWidget(b_minus);
            hl->addWidget(b_plus);
        }
        return row_w;
    };

    item_form->addRow(QStringLiteral("现价上限 ≥:"), make_alert_row(edit_price_high_, QStringLiteral("留空不限"), val_price, false, 0.0));
    item_form->addRow(QStringLiteral("现价下限 ≤:"), make_alert_row(edit_price_low_, QStringLiteral("留空不限"), val_price, false, 0.0));
    item_form->addRow(QStringLiteral("涨幅上限 ≥(%):"), make_alert_row(edit_pct_high_, QStringLiteral("如 3.0"), val_pct, true, 3.0));
    item_form->addRow(QStringLiteral("跌幅下限 ≤(%):"), make_alert_row(edit_pct_low_, QStringLiteral("如 -3.0"), val_pct, true, -3.0));

    item_lay->addLayout(item_form);
    right_lay->addWidget(item_card);

    // 卡片 2：全局显示与刷新设置
    auto* global_card = new QFrame(right_container);
    global_card->setObjectName("CardFrame");
    auto* global_lay = new QVBoxLayout(global_card);
    global_lay->setContentsMargins(12, 10, 12, 10);
    global_lay->setSpacing(8);

    auto* lbl_gl = new QLabel(QStringLiteral("全局显示、量能与刷新策略"), global_card);
    lbl_gl->setObjectName("SectionTitle");
    global_lay->addWidget(lbl_gl);

    auto* gl_form = new QFormLayout();
    gl_form->setSpacing(6);
    gl_form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    combo_display_mode_ = new QComboBox(global_card);
    combo_display_mode_->addItem(QStringLiteral("双行双股滚动（默认 · 高密度）"), static_cast<int>(DisplayMode::DoubleLineDual));
    combo_display_mode_->addItem(QStringLiteral("双行单股极窄滚动"), static_cast<int>(DisplayMode::DoubleLineSingle));
    combo_display_mode_->addItem(QStringLiteral("单行紧凑滚动"), static_cast<int>(DisplayMode::SingleLine));
    connect(combo_display_mode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QStringLiteral("显示模式:"), combo_display_mode_);

    combo_color_scheme_ = new QComboBox(global_card);
    combo_color_scheme_->addItem(QStringLiteral("中式（红涨绿跌）"), static_cast<int>(ColorScheme::ChinaRedUp));
    combo_color_scheme_->addItem(QStringLiteral("国际（绿涨红跌）"), static_cast<int>(ColorScheme::IntlGreenUp));
    connect(combo_color_scheme_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QStringLiteral("涨跌配色:"), combo_color_scheme_);

    combo_volume_metric_ = new QComboBox(global_card);
    combo_volume_metric_->addItem(QStringLiteral("成交额（亿 / 万亿）"), static_cast<int>(VolumeMetric::Amount));
    combo_volume_metric_->addItem(QStringLiteral("成交量（手 / 股）"), static_cast<int>(VolumeMetric::Volume));
    connect(combo_volume_metric_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QStringLiteral("量能口径:"), combo_volume_metric_);

    combo_refresh_schedule_ = new QComboBox(global_card);
    combo_refresh_schedule_->addItem(QStringLiteral("全天更新（适合全球市场）"), static_cast<int>(RefreshSchedule::AllDay));
    combo_refresh_schedule_->addItem(QStringLiteral("仅 A 股开盘期间刷新（收盘停预警）"), static_cast<int>(RefreshSchedule::AShareMarketOnly));
    connect(combo_refresh_schedule_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QStringLiteral("刷新时段:"), combo_refresh_schedule_);

    auto* interval_row = new QWidget(global_card);
    auto* interval_lay = new QHBoxLayout(interval_row);
    interval_lay->setContentsMargins(0, 0, 0, 0);
    interval_lay->setSpacing(6);
    spin_refresh_sec_ = new QSpinBox(interval_row);
    spin_refresh_sec_->setRange(3, 60);
    spin_refresh_sec_->setSuffix(QStringLiteral(" 秒"));
    connect(spin_refresh_sec_, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::OnGlobalSettingEdited);
    spin_rotate_sec_ = new QSpinBox(interval_row);
    spin_rotate_sec_->setRange(2, 60);
    spin_rotate_sec_->setSuffix(QStringLiteral(" 秒"));
    connect(spin_rotate_sec_, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsDialog::OnGlobalSettingEdited);
    interval_lay->addWidget(new QLabel(QStringLiteral("拉取:"), interval_row));
    interval_lay->addWidget(spin_refresh_sec_);
    interval_lay->addSpacing(8);
    interval_lay->addWidget(new QLabel(QStringLiteral("滚动:"), interval_row));
    interval_lay->addWidget(spin_rotate_sec_);
    interval_lay->addStretch();
    gl_form->addRow(QStringLiteral("刷新/轮播:"), interval_row);

    chk_alert_flash_ = new QCheckBox(QStringLiteral("开启任务栏预警高亮闪烁提醒"), global_card);
    connect(chk_alert_flash_, &QCheckBox::toggled, this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QString(), chk_alert_flash_);

    chk_compact_pct_ = new QCheckBox(QStringLiteral("极简涨跌（省略 % 符号以节省任务栏宽度）"), global_card);
    connect(chk_compact_pct_, &QCheckBox::toggled, this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QString(), chk_compact_pct_);

    chk_show_scrollbar_ = new QCheckBox(QStringLiteral("多股滚动时显示右侧 3px 进度条"), global_card);
    connect(chk_show_scrollbar_, &QCheckBox::toggled, this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QString(), chk_show_scrollbar_);

    chk_auto_check_update_ = new QCheckBox(QStringLiteral("启动后自动向 GitHub 检查新版本（24小时限频）"), global_card);
    connect(chk_auto_check_update_, &QCheckBox::toggled, this, &SettingsDialog::OnGlobalSettingEdited);
    gl_form->addRow(QString(), chk_auto_check_update_);

    // 滚动条自定义颜色行
    auto* col_row = new QWidget(global_card);
    auto* col_lay = new QHBoxLayout(col_row);
    col_lay->setContentsMargins(0, 0, 0, 0);
    col_lay->setSpacing(5);

    btn_scroll_auto_ = new QPushButton(QStringLiteral("跟随系统"), col_row);
    btn_scroll_auto_->setCheckable(true);
    btn_scroll_auto_->setObjectName("ChipBtn");
    connect(btn_scroll_auto_, &QPushButton::clicked, this, [this]() { SetScrollBarColor(""); });
    col_lay->addWidget(btn_scroll_auto_);

    const std::vector<std::string> presets = {"#60B8FF", "#F59E0B", "#22C55E", "#EF4444", "#A855F7"};
    for (const auto& hex : presets) {
        auto* dot = new QPushButton(col_row);
        dot->setFixedSize(20, 20);
        dot->setCursor(Qt::PointingHandCursor);
        dot->setToolTip(QString::fromStdString(hex));
        connect(dot, &QPushButton::clicked, this, [this, hex]() { SetScrollBarColor(hex); });
        col_lay->addWidget(dot);
        scroll_preset_btns_.push_back({dot, hex});
    }

    btn_scroll_custom_ = new QPushButton(QStringLiteral("自定义..."), col_row);
    btn_scroll_custom_->setObjectName("ChipBtn");
    connect(btn_scroll_custom_, &QPushButton::clicked, this, &SettingsDialog::OnPickCustomScrollColor);
    col_lay->addWidget(btn_scroll_custom_);
    col_lay->addStretch();
    gl_form->addRow(QStringLiteral("进度条颜色:"), col_row);

    global_lay->addLayout(gl_form);
    right_lay->addWidget(global_card);
    right_lay->addStretch();

    right_scroll->setWidget(right_container);
    main_row->addWidget(right_scroll, 11);
    root->addLayout(main_row, 1);

    // ================= 底部操作栏 =================
    auto* foot = new QHBoxLayout();
    auto* btn_reset = new QPushButton(QStringLiteral("恢复默认清单"), this);
    connect(btn_reset, &QPushButton::clicked, this, &SettingsDialog::OnResetDefaultClicked);
    auto* btn_check_upd = new QPushButton(QStringLiteral("检查更新 (v%1)").arg(QString::fromLatin1(kAppVersion)), this);
    connect(btn_check_upd, &QPushButton::clicked, this, [this]() {
        auto* dlg = new UpdateDialog(service_for_update_, std::nullopt, this);
        dlg->setAttribute(Qt::WA_DeleteOnClose, true);
        dlg->show();
    });
    auto* btn_cancel = new QPushButton(QStringLiteral("取消"), this);
    connect(btn_cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto* btn_save = new QPushButton(QStringLiteral("保存并生效"), this);
    btn_save->setObjectName("PrimaryBtn");
    btn_save->setDefault(true);
    connect(btn_save, &QPushButton::clicked, this, [this]() {
        OnItemDetailEdited();
        OnGlobalSettingEdited();
        ConfigManager::ClampConfig(config_);
        accept();
    });

    foot->addWidget(btn_reset);
    foot->addWidget(btn_check_upd);
    foot->addStretch();
    foot->addWidget(btn_cancel);
    foot->addWidget(btn_save);
    root->addLayout(foot);
}

void SettingsDialog::ApplyThemeStyle() {
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    QString qss = dark ? QStringLiteral(R"(
        QDialog { background: #14161B; color: #F1F5F9; }
        QFrame#CardFrame { background: #1E2128; border: 1px solid rgba(255,255,255,0.09); border-radius: 10px; }
        QLabel#SectionTitle { font-size: 13px; font-weight: 600; color: #F8FAFC; }
        QLabel#MutedText { font-size: 11px; color: #94A3B8; }
        QLineEdit, QComboBox, QSpinBox, QListWidget {
            background: #252932; color: #F1F5F9; border: 1px solid rgba(255,255,255,0.14);
            border-radius: 6px; padding: 4px 7px;
        }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border-color: #3B82F6; }
        QListWidget::item { padding: 5px 8px; border-radius: 6px; }
        QListWidget::item:selected { background: rgba(59,130,246,0.28); color: #FFFFFF; }
        QPushButton {
            background: #252932; color: #E2E8F0; border: 1px solid rgba(255,255,255,0.14);
            border-radius: 6px; padding: 5px 12px;
        }
        QPushButton:hover { border-color: #60A5FA; }
        QPushButton#PrimaryBtn { background: #2563EB; color: #FFFFFF; border: none; font-weight: 600; }
        QPushButton#PrimaryBtn:hover { background: #3B82F6; }
        QPushButton#DangerBtn { color: #FCA5A5; border-color: rgba(239,68,68,0.45); }
        QPushButton#DangerBtn:hover { background: rgba(239,68,68,0.18); }
        QPushButton#ChipBtn { padding: 3px 9px; font-size: 11px; }
        QPushButton#ChipBtn:checked { background: rgba(59,130,246,0.22); color: #93C5FD; border-color: #3B82F6; }
        QScrollArea { background: transparent; }
        QScrollArea > QWidget > QWidget { background: transparent; }
    )") : QStringLiteral(R"(
        QDialog { background: #F3F5F9; color: #0F172A; }
        QFrame#CardFrame { background: #FFFFFF; border: 1px solid rgba(15,23,42,0.10); border-radius: 10px; }
        QLabel#SectionTitle { font-size: 13px; font-weight: 600; color: #0F172A; }
        QLabel#MutedText { font-size: 11px; color: #64748B; }
        QLineEdit, QComboBox, QSpinBox, QListWidget {
            background: #F8FAFC; color: #0F172A; border: 1px solid rgba(15,23,42,0.16);
            border-radius: 6px; padding: 4px 7px;
        }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border-color: #2563EB; background: #FFFFFF; }
        QListWidget::item { padding: 5px 8px; border-radius: 6px; }
        QListWidget::item:selected { background: rgba(37,99,235,0.14); color: #0F172A; }
        QPushButton {
            background: #F8FAFC; color: #1E293B; border: 1px solid rgba(15,23,42,0.16);
            border-radius: 6px; padding: 5px 12px;
        }
        QPushButton:hover { border-color: #2563EB; }
        QPushButton#PrimaryBtn { background: #2563EB; color: #FFFFFF; border: none; font-weight: 600; }
        QPushButton#PrimaryBtn:hover { background: #1D4ED8; }
        QPushButton#DangerBtn { color: #DC2626; border-color: rgba(220,38,38,0.35); }
        QPushButton#DangerBtn:hover { background: rgba(220,38,38,0.08); }
        QPushButton#ChipBtn { padding: 3px 9px; font-size: 11px; }
        QPushButton#ChipBtn:checked { background: rgba(37,99,235,0.12); color: #2563EB; border-color: #2563EB; }
        QScrollArea { background: transparent; }
        QScrollArea > QWidget > QWidget { background: transparent; }
    )");
    setStyleSheet(qss);
}

void SettingsDialog::PopulateWatchlist() {
    syncing_ui_ = true;
    int prev_row = list_watchlist_->currentRow();
    list_watchlist_->clear();

    for (const auto& item : config_.watchlist) {
        QString title = QString::fromStdString(!item.alias.empty() ? item.alias : item.secid);
        QString extra;

        auto qit = live_quotes_.find(item.secid);
        if (qit != live_quotes_.end() && qit->second.valid) {
            const auto& q = qit->second;
            if (item.alias.empty() && !q.name.empty()) {
                title = QString::fromStdString(q.name);
            }
            if (item.secid == kSecidCnTotalTurnover) {
                std::string v = (config_.volume_metric == VolumeMetric::Volume)
                    ? FormatCompactVolume(q.volume)
                    : FormatCompactTurnover(q.amount);
                extra = QString("  |  %1").arg(QString::fromStdString(v));
                if (config_.volume_metric == VolumeMetric::Volume && q.has_vol_delta) {
                    extra += QString(" (%1)").arg(QString::fromStdString(FormatCompactPct(q.vol_delta_pct)));
                } else if (config_.volume_metric == VolumeMetric::Amount && q.has_amt_delta) {
                    extra += QString(" (%1)").arg(QString::fromStdString(FormatCompactPct(q.amt_delta_pct)));
                }
            } else {
                extra = QString("  |  %1  %2")
                            .arg(QString::fromStdString(FormatPriceText(q)))
                            .arg(QString::fromStdString(FormatCompactPct(q.change_pct)));
            }
        }

        QString tags;
        if (item.secid == kSecidCnTotalTurnover) tags += QStringLiteral(" [全市场量能]");
        else if (item.show_volume_row) tags += QStringLiteral(" [量能行]");
        if (item.alert.HasAnyCondition()) tags += QStringLiteral(" [预警]");

        QString line = QString("%1 (%2)%3%4")
                           .arg(title)
                           .arg(QString::fromStdString(item.secid))
                           .arg(extra)
                           .arg(tags);

        auto* li = new QListWidgetItem(line, list_watchlist_);
        li->setData(Qt::UserRole, QString::fromStdString(item.secid));
    }

    lbl_watch_count_->setText(QStringLiteral("共 %1 只").arg(config_.watchlist.size()));
    if (!config_.watchlist.empty()) {
        int row = std::clamp(prev_row, 0, static_cast<int>(config_.watchlist.size()) - 1);
        list_watchlist_->setCurrentRow(row);
    }
    syncing_ui_ = false;
}

void SettingsDialog::LoadSelectedItemToEditor() {
    syncing_ui_ = true;
    int row = list_watchlist_->currentRow();
    const bool valid = (row >= 0 && row < static_cast<int>(config_.watchlist.size()));

    edit_alias_->setEnabled(valid);
    chk_show_vol_row_->setEnabled(valid);
    chk_alert_enabled_->setEnabled(valid);
    edit_price_high_->setEnabled(valid);
    edit_price_low_->setEnabled(valid);
    edit_pct_high_->setEnabled(valid);
    edit_pct_low_->setEnabled(valid);
    btn_move_up_->setEnabled(valid && row > 0);
    btn_move_down_->setEnabled(valid && row + 1 < static_cast<int>(config_.watchlist.size()));
    btn_delete_->setEnabled(valid);

    if (!valid) {
        lbl_selected_title_->setText(QStringLiteral("选中标的配置（未选择）"));
        edit_alias_->clear();
        chk_show_vol_row_->setChecked(false);
        chk_alert_enabled_->setChecked(false);
        edit_price_high_->clear();
        edit_price_low_->clear();
        edit_pct_high_->clear();
        edit_pct_low_->clear();
        syncing_ui_ = false;
        return;
    }

    const auto& item = config_.watchlist[static_cast<size_t>(row)];
    const bool is_cn_total = (item.secid == kSecidCnTotalTurnover);
    lbl_selected_title_->setText(QStringLiteral("选中标的：%1").arg(QString::fromStdString(item.secid)));
    edit_alias_->setText(QString::fromStdString(item.alias));
    chk_show_vol_row_->setChecked(is_cn_total ? true : item.show_volume_row);
    chk_show_vol_row_->setEnabled(!is_cn_total);
    chk_alert_enabled_->setChecked(item.alert.enabled);

    edit_price_high_->setText(item.alert.price_high.has_value()
        ? QString::fromStdString(FormatNumberClean(*item.alert.price_high)) : QString());
    edit_price_low_->setText(item.alert.price_low.has_value()
        ? QString::fromStdString(FormatNumberClean(*item.alert.price_low)) : QString());
    edit_pct_high_->setText(item.alert.change_pct_high.has_value()
        ? QString::fromStdString(FormatNumberClean(*item.alert.change_pct_high)) : QString());
    edit_pct_low_->setText(item.alert.change_pct_low.has_value()
        ? QString::fromStdString(FormatNumberClean(*item.alert.change_pct_low)) : QString());

    syncing_ui_ = false;
}

void SettingsDialog::LoadGlobalSettingsToUi() {
    syncing_ui_ = true;
    auto select_combo = [](QComboBox* cb, int val) {
        int idx = cb->findData(val);
        if (idx >= 0) cb->setCurrentIndex(idx);
    };
    select_combo(combo_display_mode_, static_cast<int>(config_.display_mode));
    select_combo(combo_color_scheme_, static_cast<int>(config_.color_scheme));
    select_combo(combo_volume_metric_, static_cast<int>(config_.volume_metric));
    select_combo(combo_refresh_schedule_, static_cast<int>(config_.refresh_schedule));

    spin_refresh_sec_->setValue(config_.refresh_interval_sec);
    spin_rotate_sec_->setValue(config_.rotate_interval_sec);
    chk_alert_flash_->setChecked(config_.alert_flash_enabled);
    chk_compact_pct_->setChecked(config_.compact_percent);
    chk_show_scrollbar_->setChecked(config_.show_scroll_bar);
    chk_auto_check_update_->setChecked(config_.auto_check_update);
    UpdateScrollColorButtons();
    syncing_ui_ = false;
}

void SettingsDialog::UpdateScrollColorButtons() {
    btn_scroll_auto_->setChecked(config_.scroll_bar_color.empty());
    for (const auto& pair : scroll_preset_btns_) {
        bool selected = (config_.scroll_bar_color == pair.second);
        pair.first->setStyleSheet(QString(
            "QPushButton { background: %1; border: %2; border-radius: 10px; padding: 0; }")
            .arg(QString::fromStdString(pair.second))
            .arg(selected ? "2px solid #FFFFFF" : "1px solid rgba(128,128,128,0.4)"));
    }
    if (!config_.scroll_bar_color.empty()) {
        btn_scroll_custom_->setText(QString::fromStdString(config_.scroll_bar_color));
    } else {
        btn_scroll_custom_->setText(QStringLiteral("自定义..."));
    }
}

void SettingsDialog::SetScrollBarColor(const std::string& hex) {
    config_.scroll_bar_color = hex;
    UpdateScrollColorButtons();
    UpdatePreview();
}

void SettingsDialog::UpdatePreview() {
    if (!preview_ticker_ || !taskbar_mock_frame_) return;

    taskbar_mock_frame_->setStyleSheet(preview_dark_
        ? QStringLiteral("QFrame#TaskbarMock { background: #181A1F; border: 1px solid rgba(255,255,255,0.14); border-radius: 8px; }")
        : QStringLiteral("QFrame#TaskbarMock { background: #E9EEF5; border: 1px solid rgba(15,23,42,0.14); border-radius: 8px; }"));

    RenderSnapshot snap;
    snap.display_mode = config_.display_mode;
    snap.color_scheme = config_.color_scheme;
    snap.volume_metric = config_.volume_metric;
    snap.alert_flash_enabled = config_.alert_flash_enabled || preview_mock_alert_;
    snap.compact_percent = config_.compact_percent;
    snap.show_scroll_bar = config_.show_scroll_bar;
    snap.scroll_bar_color = config_.scroll_bar_color;
    snap.loading = false;

    QColor accent = palette().color(QPalette::Highlight);
    if (accent.isValid()) {
        snap.has_theme_color = true;
        snap.theme_color = MakeRgb(
            static_cast<uint8_t>(accent.red()),
            static_cast<uint8_t>(accent.green()),
            static_cast<uint8_t>(accent.blue()));
    }

    // 生成真实预览条目（优先使用实时行情，无数据时用清晰示例值）
    for (size_t i = 0; i < config_.watchlist.size(); ++i) {
        const auto& w = config_.watchlist[i];
        StockQuote q;
        auto qit = live_quotes_.find(w.secid);
        if (qit != live_quotes_.end() && qit->second.valid) {
            q = qit->second;
        } else {
            q.secid = w.secid;
            q.name = w.alias.empty() ? w.secid : w.alias;
            q.price = (i % 2 == 0) ? 3610.65 : 349.20;
            q.price_text = (i % 2 == 0) ? "3610.65" : "349.20";
            q.change_pct = (i % 2 == 0) ? 0.68 : -0.51;
            q.amount = 1.48e12;
            q.volume = 8.6e8;
            q.has_amount = true;
            q.has_volume = true;
            q.amt_delta_pct = 12.35;
            q.vol_delta_pct = 9.42;
            q.has_amt_delta = true;
            q.has_vol_delta = true;
            q.valid = true;
        }
        q.alias = w.alias;

        AlertState st;
        if (preview_mock_alert_ && snap.all_entries.empty()) {
            st.triggered = true;
            st.direction = AlertDirection::Up;
        }

        if (w.secid == kSecidCnTotalTurnover) {
            DisplayQuote dq{q, st, true};
            snap.all_entries.push_back(std::move(dq));
        } else {
            snap.all_entries.push_back(DisplayQuote{q, st, false});
            if (w.show_volume_row) {
                snap.all_entries.push_back(DisplayQuote{q, AlertState{}, true});
            }
        }
    }

    snap.total_count = snap.all_entries.size();
    const size_t visible_slots = (snap.display_mode == DisplayMode::DoubleLineDual) ? 2 : 1;
    for (size_t i = 0; i < std::min(visible_slots, snap.all_entries.size()); ++i) {
        snap.visible_items.push_back(snap.all_entries[i]);
    }
    snap.any_active_alert = preview_mock_alert_;

    preview_ticker_->SetPreviewSnapshot(snap, preview_dark_, preview_mock_alert_ && preview_flash_phase_);
}

void SettingsDialog::AddWatchItem(const std::string& secid, const std::string& alias) {
    if (secid.empty()) return;
    for (size_t i = 0; i < config_.watchlist.size(); ++i) {
        if (config_.watchlist[i].secid == secid) {
            list_watchlist_->setCurrentRow(static_cast<int>(i));
            return;
        }
    }
    WatchItem w;
    w.secid = secid;
    w.alias = alias;
    config_.watchlist.push_back(std::move(w));
    PopulateWatchlist();
    list_watchlist_->setCurrentRow(static_cast<int>(config_.watchlist.size()) - 1);
    LoadSelectedItemToEditor();
    UpdatePreview();
}

void SettingsDialog::OnSearchTriggered() {
    const std::string kw = edit_search_->text().trimmed().toStdString();
    if (kw.empty()) {
        list_search_results_->setVisible(false);
        lbl_search_status_->setVisible(false);
        return;
    }

    // 若直接输入了标准代码格式（如 sh600519 / hk00700 / 100.N225），仍然联网搜全称，同时提供快捷添加项
    const uint64_t seq = ++search_seq_;
    lbl_search_status_->setText(QStringLiteral("正在搜索「%1」...").arg(QString::fromStdString(kw)));
    lbl_search_status_->setVisible(true);
    btn_search_->setEnabled(false);

    QPointer<SettingsDialog> self(this);
    std::thread([self, kw, seq]() {
        auto results = QuoteProvider::SearchSymbols(kw, 12, 5000);
        std::string norm = QuoteProvider::NormalizeInputToSecid(kw);
        if (!norm.empty()) {
            bool exists = false;
            for (const auto& c : results) {
                if (c.secid == norm) {
                    exists = true;
                    break;
                }
            }
            if (!exists) {
                SearchCandidate direct;
                direct.secid = norm;
                direct.code = kw;
                direct.name = kw;
                direct.market_type = "直接代码";
                results.insert(results.begin(), std::move(direct));
            }
        }

        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, seq, results]() {
            if (!self || seq != self->search_seq_) return;
            self->btn_search_->setEnabled(true);
            self->search_candidates_ = results;
            self->list_search_results_->clear();

            if (self->search_candidates_.empty()) {
                self->lbl_search_status_->setText(QStringLiteral("未找到匹配标的，可尝试输入代码如 sh600519 / hk00700 / usAAPL / 100.N225"));
                self->list_search_results_->setVisible(false);
                return;
            }

            self->lbl_search_status_->setText(QStringLiteral("点击下方结果添加到自选列表（共 %1 条）:").arg(self->search_candidates_.size()));
            for (size_t i = 0; i < self->search_candidates_.size(); ++i) {
                const auto& c = self->search_candidates_[i];
                QString text = QString("+  %1  [%2]  (%3)")
                                   .arg(QString::fromStdString(c.name))
                                   .arg(QString::fromStdString(c.market_type.empty() ? c.code : c.market_type))
                                   .arg(QString::fromStdString(c.secid));
                auto* li = new QListWidgetItem(text, self->list_search_results_);
                li->setData(Qt::UserRole, static_cast<int>(i));
            }
            self->list_search_results_->setVisible(true);
        }, Qt::QueuedConnection);
    }).detach();
}

void SettingsDialog::OnSearchResultActivated(QListWidgetItem* item) {
    if (!item) return;
    int idx = item->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= static_cast<int>(search_candidates_.size())) return;
    const auto& c = search_candidates_[static_cast<size_t>(idx)];
    std::string alias = (c.secid == kSecidCnTotalTurnover) ? "总成交额" : MakeCompactName(c.name, 4);
    AddWatchItem(c.secid, alias);
    list_search_results_->setVisible(false);
    lbl_search_status_->setText(QStringLiteral("已添加：%1 (%2)").arg(QString::fromStdString(c.name), QString::fromStdString(c.secid)));
    edit_search_->clear();
}

void SettingsDialog::OnAddCnTotalClicked() {
    AddWatchItem(kSecidCnTotalTurnover, "两市额");
}

void SettingsDialog::OnWatchlistSelectionChanged(int /*row*/) {
    if (syncing_ui_) return;
    LoadSelectedItemToEditor();
}

void SettingsDialog::OnWatchlistRowsMoved() {
    if (syncing_ui_) return;
    std::vector<WatchItem> reordered;
    reordered.reserve(config_.watchlist.size());

    for (int i = 0; i < list_watchlist_->count(); ++i) {
        std::string sid = list_watchlist_->item(i)->data(Qt::UserRole).toString().toStdString();
        auto it = std::find_if(config_.watchlist.begin(), config_.watchlist.end(),
                               [&](const WatchItem& w) { return w.secid == sid; });
        if (it != config_.watchlist.end()) {
            reordered.push_back(*it);
        }
    }
    if (reordered.size() == config_.watchlist.size()) {
        config_.watchlist = std::move(reordered);
        LoadSelectedItemToEditor();
        UpdatePreview();
    }
}

void SettingsDialog::OnMoveUpClicked() {
    int row = list_watchlist_->currentRow();
    if (row <= 0 || row >= static_cast<int>(config_.watchlist.size())) return;
    std::swap(config_.watchlist[static_cast<size_t>(row)], config_.watchlist[static_cast<size_t>(row - 1)]);
    PopulateWatchlist();
    list_watchlist_->setCurrentRow(row - 1);
    LoadSelectedItemToEditor();
    UpdatePreview();
}

void SettingsDialog::OnMoveDownClicked() {
    int row = list_watchlist_->currentRow();
    if (row < 0 || row + 1 >= static_cast<int>(config_.watchlist.size())) return;
    std::swap(config_.watchlist[static_cast<size_t>(row)], config_.watchlist[static_cast<size_t>(row + 1)]);
    PopulateWatchlist();
    list_watchlist_->setCurrentRow(row + 1);
    LoadSelectedItemToEditor();
    UpdatePreview();
}

void SettingsDialog::OnDeleteItemClicked() {
    int row = list_watchlist_->currentRow();
    if (row < 0 || row >= static_cast<int>(config_.watchlist.size())) return;
    config_.watchlist.erase(config_.watchlist.begin() + row);
    PopulateWatchlist();
    if (!config_.watchlist.empty()) {
        list_watchlist_->setCurrentRow(std::min(row, static_cast<int>(config_.watchlist.size()) - 1));
    }
    LoadSelectedItemToEditor();
    UpdatePreview();
}

void SettingsDialog::OnItemDetailEdited() {
    if (syncing_ui_) return;
    int row = list_watchlist_->currentRow();
    if (row < 0 || row >= static_cast<int>(config_.watchlist.size())) return;

    auto& item = config_.watchlist[static_cast<size_t>(row)];
    item.alias = edit_alias_->text().trimmed().toStdString();
    if (item.secid != kSecidCnTotalTurnover) {
        item.show_volume_row = chk_show_vol_row_->isChecked();
    }
    item.alert.enabled = chk_alert_enabled_->isChecked();
    item.alert.price_high = ParseOptionalDouble(edit_price_high_);
    item.alert.price_low = ParseOptionalDouble(edit_price_low_);
    item.alert.change_pct_high = ParseOptionalDouble(edit_pct_high_);
    item.alert.change_pct_low = ParseOptionalDouble(edit_pct_low_);

    // 更新当前列表项文本标签，保持焦点不丢失
    syncing_ui_ = true;
    if (auto* li = list_watchlist_->item(row)) {
        QString title = QString::fromStdString(!item.alias.empty() ? item.alias : item.secid);
        QString tags;
        if (item.secid == kSecidCnTotalTurnover) tags += QStringLiteral(" [全市场量能]");
        else if (item.show_volume_row) tags += QStringLiteral(" [量能行]");
        if (item.alert.HasAnyCondition()) tags += QStringLiteral(" [预警]");
        li->setText(QString("%1 (%2)%3").arg(title, QString::fromStdString(item.secid), tags));
    }
    syncing_ui_ = false;
    UpdatePreview();
}

void SettingsDialog::OnGlobalSettingEdited() {
    if (syncing_ui_) return;
    config_.display_mode = static_cast<DisplayMode>(combo_display_mode_->currentData().toInt());
    config_.color_scheme = static_cast<ColorScheme>(combo_color_scheme_->currentData().toInt());
    config_.volume_metric = static_cast<VolumeMetric>(combo_volume_metric_->currentData().toInt());
    config_.refresh_schedule = static_cast<RefreshSchedule>(combo_refresh_schedule_->currentData().toInt());
    config_.refresh_interval_sec = spin_refresh_sec_->value();
    config_.rotate_interval_sec = spin_rotate_sec_->value();
    config_.alert_flash_enabled = chk_alert_flash_->isChecked();
    config_.compact_percent = chk_compact_pct_->isChecked();
    config_.show_scroll_bar = chk_show_scrollbar_->isChecked();
    config_.auto_check_update = chk_auto_check_update_->isChecked();
    UpdatePreview();
}

void SettingsDialog::OnPickCustomScrollColor() {
    QColor init(96, 184, 255);
    uint32_t cur_rgb = 0;
    if (!config_.scroll_bar_color.empty() && ParseHexColor(config_.scroll_bar_color, cur_rgb)) {
        init = QColor(RgbRed(cur_rgb), RgbGreen(cur_rgb), RgbBlue(cur_rgb));
    }
    QColor picked = QColorDialog::getColor(init, this, QStringLiteral("选择滚动条颜色"));
    if (picked.isValid()) {
        SetScrollBarColor(FormatHexColor(MakeRgb(
            static_cast<uint8_t>(picked.red()),
            static_cast<uint8_t>(picked.green()),
            static_cast<uint8_t>(picked.blue()))));
    }
}

void SettingsDialog::OnResetDefaultClicked() {
    if (QMessageBox::question(this, QStringLiteral("恢复默认"),
                              QStringLiteral("确定恢复默认全球指数自选清单与默认显示配置吗？")) != QMessageBox::Yes) {
        return;
    }
    config_ = ConfigManager::CreateDefaultConfig();
    LoadGlobalSettingsToUi();
    PopulateWatchlist();
    if (!config_.watchlist.empty()) list_watchlist_->setCurrentRow(0);
    LoadSelectedItemToEditor();
    UpdatePreview();
}

void SettingsDialog::OnTogglePreviewCollapsed() {
    config_.hide_preview = !config_.hide_preview;
    preview_body_->setVisible(!config_.hide_preview);
    btn_preview_dark_->setVisible(!config_.hide_preview);
    btn_preview_light_->setVisible(!config_.hide_preview);
    btn_preview_alert_->setVisible(!config_.hide_preview);
    btn_preview_toggle_->setText(config_.hide_preview ? QStringLiteral("展开预览") : QStringLiteral("收起预览"));
}

void SettingsDialog::OnPreviewTimerTick() {
    if (!preview_mock_alert_) return;
    preview_flash_phase_ = !preview_flash_phase_;
    UpdatePreview();
}

} // namespace stockdeepin
