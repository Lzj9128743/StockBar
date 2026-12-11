#include "UpdateDialog.h"
#include "core/AppVersion.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMetaObject>
#include <QPalette>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <ctime>
#include <fstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace stockdeepin {

namespace {

QString FormatBytes(int64_t bytes) {
    if (bytes <= 0) return QStringLiteral("0 B");
    if (bytes >= 1024 * 1024) {
        return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 2) + " MB";
    }
    if (bytes >= 1024) {
        return QString::number(static_cast<double>(bytes) / 1024.0, 'f', 1) + " KB";
    }
    return QString::number(bytes) + " B";
}

} // namespace

UpdateDialog::UpdateDialog(
    StockService* service,
    const std::optional<ReleaseInfo>& preloaded_release,
    QWidget* parent)
    : QDialog(parent),
      service_(service),
      latest_release_(preloaded_release),
      cancel_flag_(std::make_shared<std::atomic<bool>>(false)) {
    setWindowTitle(QStringLiteral("StockBar - 检查更新"));
    resize(540, 420);
    setMinimumSize(460, 360);

    BuildUi();
    ApplyThemeStyle();

    if (service_) {
        edit_mirror_->setText(QString::fromStdString(service_->GetConfig().update_mirror_prefix));
    }

    if (latest_release_.has_value()) {
        bool has_upd = UpdateManager::CompareSemVer(latest_release_->version, kAppVersion) > 0;
        ShowRelease(*latest_release_, has_upd);
    } else {
        OnCheckNowClicked();
    }
}

UpdateDialog::~UpdateDialog() {
    if (cancel_flag_) {
        cancel_flag_->store(true);
    }
}

void UpdateDialog::BuildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    lbl_version_ = new QLabel(QStringLiteral("当前版本：v%1").arg(QString::fromLatin1(kAppVersion)), this);
    lbl_version_->setObjectName("SectionTitle");
    root->addWidget(lbl_version_);

    lbl_status_ = new QLabel(QStringLiteral("正在连接 GitHub Releases 检查最新版本..."), this);
    lbl_status_->setWordWrap(true);
    root->addWidget(lbl_status_);

    txt_notes_ = new QPlainTextEdit(this);
    txt_notes_->setReadOnly(true);
    txt_notes_->setPlaceholderText(QStringLiteral("版本更新日志将显示在这里..."));
    root->addWidget(txt_notes_, 1);

    auto* mirror_row = new QHBoxLayout();
    mirror_row->setSpacing(6);
    auto* lbl_m = new QLabel(QStringLiteral("可选镜像前缀:"), this);
    edit_mirror_ = new QLineEdit(this);
    edit_mirror_->setPlaceholderText(QStringLiteral("留空直连 GitHub；如网络较慢可填写加速前缀如 https://gh-proxy.com/"));
    mirror_row->addWidget(lbl_m);
    mirror_row->addWidget(edit_mirror_, 1);
    root->addLayout(mirror_row);

    progress_bar_ = new QProgressBar(this);
    progress_bar_->setRange(0, 100);
    progress_bar_->setValue(0);
    progress_bar_->setVisible(false);
    root->addWidget(progress_bar_);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(8);

    btn_check_ = new QPushButton(QStringLiteral("重新检查"), this);
    connect(btn_check_, &QPushButton::clicked, this, &UpdateDialog::OnCheckNowClicked);

    btn_skip_ = new QPushButton(QStringLiteral("跳过此版本"), this);
    btn_skip_->setVisible(false);
    connect(btn_skip_, &QPushButton::clicked, this, &UpdateDialog::OnSkipVersionClicked);

    btn_browser_ = new QPushButton(QStringLiteral("浏览器手动下载"), this);
    connect(btn_browser_, &QPushButton::clicked, this, &UpdateDialog::OnOpenBrowserClicked);

    btn_cancel_dl_ = new QPushButton(QStringLiteral("取消下载"), this);
    btn_cancel_dl_->setVisible(false);
    connect(btn_cancel_dl_, &QPushButton::clicked, this, &UpdateDialog::OnCancelDownloadClicked);

    btn_update_ = new QPushButton(QStringLiteral("立即下载并更新"), this);
    btn_update_->setObjectName("PrimaryBtn");
    btn_update_->setEnabled(false);
    connect(btn_update_, &QPushButton::clicked, this, &UpdateDialog::OnDownloadAndInstallClicked);

    btn_row->addWidget(btn_check_);
    btn_row->addWidget(btn_skip_);
    btn_row->addStretch();
    btn_row->addWidget(btn_browser_);
    btn_row->addWidget(btn_cancel_dl_);
    btn_row->addWidget(btn_update_);
    root->addLayout(btn_row);
}

void UpdateDialog::ApplyThemeStyle() {
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    setStyleSheet(dark ? QStringLiteral(R"(
        QDialog { background: #14161B; color: #F1F5F9; }
        QLabel#SectionTitle { font-size: 14px; font-weight: 600; color: #F8FAFC; }
        QPlainTextEdit, QLineEdit {
            background: #1E2128; color: #E2E8F0; border: 1px solid rgba(255,255,255,0.12);
            border-radius: 6px; padding: 6px;
        }
        QPushButton {
            background: #252932; color: #E2E8F0; border: 1px solid rgba(255,255,255,0.14);
            border-radius: 6px; padding: 5px 12px;
        }
        QPushButton:hover { border-color: #60A5FA; }
        QPushButton#PrimaryBtn { background: #2563EB; color: #FFFFFF; border: none; font-weight: 600; }
        QPushButton#PrimaryBtn:hover { background: #3B82F6; }
        QPushButton:disabled { opacity: 0.5; }
    )") : QStringLiteral(R"(
        QDialog { background: #F3F5F9; color: #0F172A; }
        QLabel#SectionTitle { font-size: 14px; font-weight: 600; color: #0F172A; }
        QPlainTextEdit, QLineEdit {
            background: #FFFFFF; color: #1E293B; border: 1px solid rgba(15,23,42,0.15);
            border-radius: 6px; padding: 6px;
        }
        QPushButton {
            background: #FFFFFF; color: #1E293B; border: 1px solid rgba(15,23,42,0.16);
            border-radius: 6px; padding: 5px 12px;
        }
        QPushButton:hover { border-color: #2563EB; }
        QPushButton#PrimaryBtn { background: #2563EB; color: #FFFFFF; border: none; font-weight: 600; }
        QPushButton#PrimaryBtn:hover { background: #1D4ED8; }
    )"));
}

void UpdateDialog::ShowRelease(const ReleaseInfo& rel, bool has_update) {
    latest_release_ = rel;
    lbl_version_->setText(QStringLiteral("当前版本：v%1   →   最新版本：%2")
                              .arg(QString::fromLatin1(kAppVersion))
                              .arg(QString::fromStdString(rel.tag_name)));

    QString notes = QString::fromStdString(rel.release_notes).trimmed();
    if (notes.isEmpty()) notes = QStringLiteral("（该版本未填写更新说明）");
    txt_notes_->setPlainText(notes);

    if (has_update) {
        if (!rel.asset_url.empty()) {
            lbl_status_->setText(QStringLiteral("发现新版本 %1！安装包：%2（%3）%4")
                                     .arg(QString::fromStdString(rel.tag_name))
                                     .arg(QString::fromStdString(rel.asset_name))
                                     .arg(FormatBytes(rel.asset_size))
                                     .arg(rel.sha256_url.empty() ? QString() : QStringLiteral(" · 支持 SHA-256 校验")));
            btn_update_->setEnabled(true);
        } else {
            lbl_status_->setText(QStringLiteral("发现新版本 %1，但未找到匹配本平台的自动安装包，请点击「浏览器手动下载」。")
                                     .arg(QString::fromStdString(rel.tag_name)));
            btn_update_->setEnabled(false);
        }
        btn_skip_->setVisible(true);
    } else {
        lbl_status_->setText(QStringLiteral("当前已是最新版本（v%1），无需更新。").arg(QString::fromLatin1(kAppVersion)));
        btn_update_->setEnabled(false);
        btn_skip_->setVisible(false);
    }
}

void UpdateDialog::OnCheckNowClicked() {
    if (downloading_) return;
    btn_check_->setEnabled(false);
    btn_update_->setEnabled(false);
    lbl_status_->setText(QStringLiteral("正在向 GitHub Releases 检查最新版本..."));

    QPointer<UpdateDialog> self(this);
    std::thread([self]() {
        // 手动检查不传 ETag，确保立即拿到最新 Release 详情与更新日志
        auto result = UpdateManager::CheckForUpdate(kAppVersion, "", 10000);
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, result]() {
            if (!self) return;
            self->btn_check_->setEnabled(true);
            if (!result.ok) {
                self->lbl_status_->setText(QStringLiteral("检查更新失败：%1").arg(QString::fromStdString(result.error)));
                return;
            }
            if (self->service_) {
                auto cfg = self->service_->GetConfig();
                cfg.last_update_check_sec = static_cast<int64_t>(std::time(nullptr));
                if (!result.latest_etag.empty()) cfg.update_etag = result.latest_etag;
                self->service_->UpdateConfig(cfg, true);
            }
            self->ShowRelease(result.release, result.has_update);
        }, Qt::QueuedConnection);
    }).detach();
}

void UpdateDialog::OnDownloadAndInstallClicked() {
    if (downloading_ || !latest_release_.has_value() || latest_release_->asset_url.empty()) return;

    const std::string mirror = edit_mirror_->text().trimmed().toStdString();
    if (service_) {
        auto cfg = service_->GetConfig();
        if (cfg.update_mirror_prefix != mirror) {
            cfg.update_mirror_prefix = mirror;
            service_->UpdateConfig(cfg, true);
        }
    }

    const ReleaseInfo rel = *latest_release_;
    QString temp_dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/StockBarUpdate";
    QDir().mkpath(temp_dir);
    QString dest_qpath = temp_dir + "/" + QString::fromStdString(rel.asset_name);
    const std::string dest_path = dest_qpath.toStdString();

    downloading_ = true;
    cancel_flag_->store(false);
    btn_check_->setEnabled(false);
    btn_update_->setEnabled(false);
    btn_skip_->setEnabled(false);
    btn_cancel_dl_->setVisible(true);
    progress_bar_->setVisible(true);
    progress_bar_->setValue(0);
    lbl_status_->setText(QStringLiteral("正在下载 %1 ...").arg(QString::fromStdString(rel.asset_name)));

    QPointer<UpdateDialog> self(this);
    auto cancel_ptr = cancel_flag_;
    std::thread([self, rel, dest_path, mirror, cancel_ptr]() {
        std::string err;
        bool verified = false;
        auto on_progress = [self](int64_t dl, int64_t total) {
            if (!self) return;
            QMetaObject::invokeMethod(self.data(), [self, dl, total]() {
                if (!self) return;
                if (total > 0) {
                    int pct = static_cast<int>((dl * 100) / total);
                    self->progress_bar_->setRange(0, 100);
                    self->progress_bar_->setValue(std::clamp(pct, 0, 100));
                    self->lbl_status_->setText(QStringLiteral("正在下载：%1 / %2 (%3%)")
                                                   .arg(FormatBytes(dl))
                                                   .arg(FormatBytes(total))
                                                   .arg(pct));
                } else {
                    self->progress_bar_->setRange(0, 0);
                    self->lbl_status_->setText(QStringLiteral("正在下载：%1").arg(FormatBytes(dl)));
                }
            }, Qt::QueuedConnection);
        };

        bool ok = UpdateManager::DownloadAndVerifyRelease(
            rel, dest_path, mirror, on_progress, cancel_ptr.get(), err, verified);

        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, ok, err, verified, dest_path]() {
            if (!self) return;
            self->downloading_ = false;
            self->btn_check_->setEnabled(true);
            self->btn_skip_->setEnabled(true);
            self->btn_cancel_dl_->setVisible(false);

            if (!ok) {
                self->progress_bar_->setVisible(false);
                self->btn_update_->setEnabled(true);
                self->lbl_status_->setText(QString::fromStdString(err));
                return;
            }

            self->progress_bar_->setRange(0, 100);
            self->progress_bar_->setValue(100);
            self->lbl_status_->setText(verified
                ? QStringLiteral("下载完成且 SHA-256 校验通过，正在启动安装程序...")
                : QStringLiteral("下载完成，正在启动安装程序..."));

            std::string launch_msg;
            if (!self->LaunchPlatformInstaller(dest_path, launch_msg)) {
                self->btn_update_->setEnabled(true);
                QMessageBox::warning(self, QStringLiteral("更新失败"), QString::fromStdString(launch_msg));
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void UpdateDialog::OnCancelDownloadClicked() {
    if (cancel_flag_) {
        cancel_flag_->store(true);
    }
}

void UpdateDialog::OnOpenBrowserClicked() {
    QString url = latest_release_.has_value() && !latest_release_->html_url.empty()
        ? QString::fromStdString(latest_release_->html_url)
        : QString::fromLatin1(kGitHubReleasesPage);
    QDesktopServices::openUrl(QUrl(url));
}

void UpdateDialog::OnSkipVersionClicked() {
    if (service_ && latest_release_.has_value()) {
        auto cfg = service_->GetConfig();
        cfg.skipped_version = latest_release_->version;
        service_->UpdateConfig(cfg, true);
    }
    accept();
}

bool UpdateDialog::LaunchPlatformInstaller(const std::string& downloaded_path, std::string& out_msg) {
#ifdef _WIN32
    wchar_t exe_buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        out_msg = "无法获取当前 StockBar.exe 所在路径";
        return false;
    }

    QFileInfo exe_fi(QString::fromWCharArray(exe_buf));
    QString install_dir = QDir::toNativeSeparators(exe_fi.absolutePath());
    QString exe_path = QDir::toNativeSeparators(exe_fi.absoluteFilePath());
    QString zip_path = QDir::toNativeSeparators(QString::fromStdString(downloaded_path));
    QString script_dir = QFileInfo(zip_path).absolutePath();
    QString script_path = QDir::toNativeSeparators(script_dir + "/apply_update.ps1");
    DWORD pid = GetCurrentProcessId();

    auto escape_ps = [](QString s) { return s.replace("'", "''"); };

    QString ps;
    ps += "$ErrorActionPreference = 'Stop'\n";
    ps += QString("$pidToWait = %1\n").arg(pid);
    ps += QString("$zipPath = '%1'\n").arg(escape_ps(zip_path));
    ps += QString("$installDir = '%1'\n").arg(escape_ps(install_dir));
    ps += QString("$exePath = '%1'\n").arg(escape_ps(exe_path));
    ps += "$stageDir = Join-Path (Split-Path $zipPath) 'extracted'\n";
    ps += "for ($i = 0; $i -lt 40; $i++) {\n";
    ps += "    if (-not (Get-Process -Id $pidToWait -ErrorAction SilentlyContinue)) { break }\n";
    ps += "    Start-Sleep -Milliseconds 300\n";
    ps += "}\n";
    ps += "if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }\n";
    ps += "Expand-Archive -Path $zipPath -DestinationPath $stageDir -Force\n";
    ps += "Copy-Item -Path (Join-Path $stageDir '*') -Destination $installDir -Recurse -Force\n";
    ps += "Start-Process -FilePath $exePath\n";
    ps += "Remove-Item -Recurse -Force $stageDir -ErrorAction SilentlyContinue\n";
    ps += "Remove-Item -Force $zipPath -ErrorAction SilentlyContinue\n";

    {
        QByteArray utf8 = ps.toUtf8();
        std::ofstream ofs(script_path.toStdWString(), std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_msg = "无法写入临时更新脚本";
            return false;
        }
        // UTF-8 BOM 确保 Windows PowerShell 5.1 正确识别含中文路径
        const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
        ofs.write(reinterpret_cast<const char*>(bom), 3);
        ofs.write(utf8.constData(), utf8.size());
    }

    QStringList args = {
        QStringLiteral("-NoProfile"),
        QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
        QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
        QStringLiteral("-File"), script_path
    };
    if (!QProcess::startDetached(QStringLiteral("powershell.exe"), args)) {
        out_msg = "无法启动 PowerShell 热更新助手，请手动解压安装：" + downloaded_path;
        return false;
    }

    // 优雅退出当前进程，释放 StockBar.exe 与 DLL 文件锁，由更新脚本覆盖后自动拉起新版
    accept();
    QApplication::quit();
    return true;
#else
    const QString deb_qpath = QString::fromStdString(downloaded_path);
    // 优先使用 Deepin 原生图形软件包安装器；其次使用 pkexec 图形提权 apt 安装；最后兜底 xdg-open
    if (!QStandardPaths::findExecutable(QStringLiteral("deepin-deb-installer")).isEmpty()) {
        if (QProcess::startDetached(QStringLiteral("deepin-deb-installer"), {deb_qpath})) {
            QMessageBox::information(this, QStringLiteral("已打开安装器"),
                                     QStringLiteral("已为您唤起 Deepin 软件包安装器，点击「安装」完成升级后任务栏会自动刷新。"));
            accept();
            return true;
        }
    }
    if (!QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
        QStringList args = {
            QStringLiteral("apt-get"), QStringLiteral("install"),
            QStringLiteral("-y"), QStringLiteral("--reinstall"), deb_qpath
        };
        if (QProcess::startDetached(QStringLiteral("pkexec"), args)) {
            QMessageBox::information(this, QStringLiteral("正在授权安装"),
                                     QStringLiteral("请在弹出的系统授权框中输入密码，安装完成后任务栏将自动刷新生效。"));
            accept();
            return true;
        }
    }
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(deb_qpath))) {
        accept();
        return true;
    }
    out_msg = "已下载至 " + downloaded_path + "，请在终端执行 sudo apt install " + downloaded_path;
    return false;
#endif
}

void UpdateDialog::CheckSilentlyAsync(StockService* service, QWidget* parent) {
    if (!service) return;
    const PluginConfig cfg = service->GetConfig();
    if (!cfg.auto_check_update) return;

    const int64_t now_sec = static_cast<int64_t>(std::time(nullptr));
    // 每 24 小时最多静默检查一次，避免消耗 GitHub API 匿名配额
    if (cfg.last_update_check_sec > 0 && (now_sec - cfg.last_update_check_sec) < 86400) {
        return;
    }

    const std::string etag = cfg.update_etag;
    const std::string skipped = cfg.skipped_version;
    QPointer<QWidget> parent_guard(parent);

    std::thread([service, etag, skipped, now_sec, parent_guard]() {
        auto result = UpdateManager::CheckForUpdate(kAppVersion, etag, 8000);
        if (!result.ok || !parent_guard) return;

        QObject* receiver = static_cast<QObject*>(parent_guard.data());
        ReleaseInfo rel = result.release;
        std::string new_etag = result.latest_etag;
        bool has_upd = result.has_update && !result.not_modified;

        QMetaObject::invokeMethod(receiver, [service, rel, new_etag, has_upd, skipped, now_sec, parent_guard]() {
            if (!parent_guard || !service) return;
            auto latest_cfg = service->GetConfig();
            latest_cfg.last_update_check_sec = now_sec;
            if (!new_etag.empty()) latest_cfg.update_etag = new_etag;
            service->UpdateConfig(latest_cfg, true);

            if (!has_upd) return;
            if (!skipped.empty() && UpdateManager::CompareSemVer(rel.version, skipped) <= 0) {
                return;
            }
            auto* dlg = new UpdateDialog(service, rel, parent_guard.data());
            dlg->setAttribute(Qt::WA_DeleteOnClose, true);
            dlg->show();
            dlg->raise();
            dlg->activateWindow();
        }, Qt::QueuedConnection);
    }).detach();
}

} // namespace stockdeepin
