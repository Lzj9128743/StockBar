#include "WinTaskbarHost.h"
#include "WinThemeHelper.h"
#include "core/AppVersion.h"
#include "core/ConfigManager.h"
#include "core/StockService.h"

#include <QApplication>
#include <QPalette>
#include <QStyleFactory>
#include <string>
#include <windows.h>

using namespace stockdeepin;

namespace {

void ApplyWindowsAppPalette(QApplication& app) {
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    if (WinThemeHelper::IsAppsDark()) {
        QPalette dark;
        dark.setColor(QPalette::Window, QColor(20, 22, 27));
        dark.setColor(QPalette::WindowText, QColor(241, 245, 249));
        dark.setColor(QPalette::Base, QColor(30, 33, 40));
        dark.setColor(QPalette::AlternateBase, QColor(37, 41, 50));
        dark.setColor(QPalette::Text, QColor(241, 245, 249));
        dark.setColor(QPalette::Button, QColor(37, 41, 50));
        dark.setColor(QPalette::ButtonText, QColor(241, 245, 249));
        dark.setColor(QPalette::Highlight, QColor(59, 130, 246));
        dark.setColor(QPalette::HighlightedText, Qt::white);
        app.setPalette(dark);
    }
}

} // namespace

int main(int argc, char* argv[]) {
    const UINT open_settings_msg = RegisterWindowMessageW(L"StockBar_OpenSettings_Msg");

    // 单实例互斥保护：重复启动时自动唤起已运行实例的设置窗口
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\StockBar_SingleInstance_Mutex");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        PostMessageW(HWND_BROADCAST, open_settings_msg, 0, 0);
        CloseHandle(mutex);
        return 0;
    }

    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("StockBar"));
    app.setApplicationVersion(QString::fromLatin1(kAppVersion));
    app.setQuitOnLastWindowClosed(false);
    ApplyWindowsAppPalette(app);

    bool open_settings_now = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--settings" || arg == "-s") {
            open_settings_now = true;
        }
    }

    StockService service;
    service.Start(DefaultConfigPath());

    WinTaskbarHost host(&service, open_settings_msg);
    if (open_settings_now) {
        host.OpenSettingsDialog();
    }

    int ret = app.exec();
    service.Stop();
    if (mutex) CloseHandle(mutex);
    return ret;
}
