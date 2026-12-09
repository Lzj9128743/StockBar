#pragma once

#include <cstdint>
#include <windows.h>

namespace stockdeepin {

class WinThemeHelper {
public:
    // 检测 Windows 任务栏是否为深色模式（读取 SystemUsesLightTheme）
    static bool IsTaskbarDark();

    // 检测 Windows 应用是否为深色模式（读取 AppsUseLightTheme）
    static bool IsAppsDark();

    // 获取 Windows 系统强调色 (0x00RRGGBB)
    static bool GetAccentColorRgb(uint32_t& out_rgb);

    // 检测当前是否 Windows 11 (Build >= 22000)
    static bool IsWindows11OrGreater();

    // 检测任务栏所在显示器是否有全屏应用（游戏/全屏视频）正在运行
    static bool IsFullscreenAppActive(HWND taskbar_hwnd);

    // 读写当前用户的 Windows 开机自动启动注册表项
    static bool IsAutoStartEnabled();
    static bool SetAutoStartEnabled(bool enabled);
};

} // namespace stockdeepin
