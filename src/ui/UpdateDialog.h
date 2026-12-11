#pragma once

#include "core/StockService.h"
#include "core/UpdateManager.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <atomic>
#include <memory>
#include <optional>

namespace stockdeepin {

class UpdateDialog : public QDialog {
    Q_OBJECT

public:
    explicit UpdateDialog(
        StockService* service,
        const std::optional<ReleaseInfo>& preloaded_release = std::nullopt,
        QWidget* parent = nullptr);
    ~UpdateDialog() override;

    // 静默后台检查（遵守 24 小时限频、ETag 防限流与跳过版本；仅发现新版本时自动弹窗）
    static void CheckSilentlyAsync(StockService* service, QWidget* parent = nullptr);

private slots:
    void OnCheckNowClicked();
    void OnDownloadAndInstallClicked();
    void OnCancelDownloadClicked();
    void OnOpenBrowserClicked();
    void OnSkipVersionClicked();

private:
    void BuildUi();
    void ApplyThemeStyle();
    void ShowRelease(const ReleaseInfo& rel, bool has_update);
    bool LaunchPlatformInstaller(const std::string& downloaded_path, std::string& out_msg);

    StockService* service_ = nullptr;
    std::optional<ReleaseInfo> latest_release_;
    std::shared_ptr<std::atomic<bool>> cancel_flag_;
    bool downloading_ = false;

    QLabel* lbl_status_ = nullptr;
    QLabel* lbl_version_ = nullptr;
    QPlainTextEdit* txt_notes_ = nullptr;
    QLineEdit* edit_mirror_ = nullptr;
    QProgressBar* progress_bar_ = nullptr;
    QPushButton* btn_check_ = nullptr;
    QPushButton* btn_update_ = nullptr;
    QPushButton* btn_cancel_dl_ = nullptr;
    QPushButton* btn_browser_ = nullptr;
    QPushButton* btn_skip_ = nullptr;
};

} // namespace stockdeepin
