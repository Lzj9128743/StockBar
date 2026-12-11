#pragma once

#include "core/StockModels.h"
#include "ui/StockTickerWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <unordered_map>
#include <vector>

namespace stockdeepin {

class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    SettingsDialog(
        const PluginConfig& initial_config,
        const std::vector<DisplayQuote>& live_quotes,
        QWidget* parent = nullptr,
        StockService* service_for_update = nullptr);
    ~SettingsDialog() override = default;

    PluginConfig GetUpdatedConfig() const { return config_; }

private slots:
    void OnSearchTriggered();
    void OnSearchResultActivated(QListWidgetItem* item);
    void OnAddCnTotalClicked();
    void OnWatchlistSelectionChanged(int row);
    void OnWatchlistRowsMoved();
    void OnMoveUpClicked();
    void OnMoveDownClicked();
    void OnDeleteItemClicked();
    void OnItemDetailEdited();
    void OnGlobalSettingEdited();
    void OnPickCustomScrollColor();
    void OnResetDefaultClicked();
    void OnTogglePreviewCollapsed();
    void OnPreviewTimerTick();

private:
    void BuildUi();
    void ApplyThemeStyle();
    void PopulateWatchlist();
    void LoadSelectedItemToEditor();
    void LoadGlobalSettingsToUi();
    void UpdatePreview();
    void AddWatchItem(const std::string& secid, const std::string& alias);
    void SetScrollBarColor(const std::string& hex);
    void UpdateScrollColorButtons();

    PluginConfig config_;
    StockService* service_for_update_ = nullptr;
    std::unordered_map<std::string, StockQuote> live_quotes_;
    std::vector<SearchCandidate> search_candidates_;
    bool syncing_ui_ = false;
    bool preview_dark_ = true;
    bool preview_mock_alert_ = false;
    bool preview_flash_phase_ = false;
    uint64_t search_seq_ = 0;

    // 顶部可折叠预览区
    QFrame* preview_box_ = nullptr;
    QWidget* preview_body_ = nullptr;
    QFrame* taskbar_mock_frame_ = nullptr;
    StockTickerWidget* preview_ticker_ = nullptr;
    QPushButton* btn_preview_toggle_ = nullptr;
    QPushButton* btn_preview_dark_ = nullptr;
    QPushButton* btn_preview_light_ = nullptr;
    QPushButton* btn_preview_alert_ = nullptr;
    QTimer preview_timer_;

    // 左侧：搜索与自选列表
    QLineEdit* edit_search_ = nullptr;
    QPushButton* btn_search_ = nullptr;
    QLabel* lbl_search_status_ = nullptr;
    QListWidget* list_search_results_ = nullptr;
    QPushButton* btn_add_cn_total_ = nullptr;
    QListWidget* list_watchlist_ = nullptr;
    QLabel* lbl_watch_count_ = nullptr;
    QPushButton* btn_move_up_ = nullptr;
    QPushButton* btn_move_down_ = nullptr;
    QPushButton* btn_delete_ = nullptr;

    // 右侧上：单股详情与预警
    QLabel* lbl_selected_title_ = nullptr;
    QLineEdit* edit_alias_ = nullptr;
    QCheckBox* chk_show_vol_row_ = nullptr;
    QCheckBox* chk_alert_enabled_ = nullptr;
    QLineEdit* edit_price_high_ = nullptr;
    QLineEdit* edit_price_low_ = nullptr;
    QLineEdit* edit_pct_high_ = nullptr;
    QLineEdit* edit_pct_low_ = nullptr;

    // 右侧下：全局显示与刷新
    QComboBox* combo_display_mode_ = nullptr;
    QComboBox* combo_color_scheme_ = nullptr;
    QComboBox* combo_volume_metric_ = nullptr;
    QComboBox* combo_refresh_schedule_ = nullptr;
    QSpinBox* spin_refresh_sec_ = nullptr;
    QSpinBox* spin_rotate_sec_ = nullptr;
    QCheckBox* chk_alert_flash_ = nullptr;
    QCheckBox* chk_compact_pct_ = nullptr;
    QCheckBox* chk_show_scrollbar_ = nullptr;
    QCheckBox* chk_auto_check_update_ = nullptr;
    QPushButton* btn_scroll_auto_ = nullptr;
    QPushButton* btn_scroll_custom_ = nullptr;
    std::vector<std::pair<QPushButton*, std::string>> scroll_preset_btns_;
};

} // namespace stockdeepin
