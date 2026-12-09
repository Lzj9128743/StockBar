#include "WinThemeHelper.h"
#include "core/StockModels.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <string>

namespace stockdeepin {

namespace {

constexpr const wchar_t* kPersonalizeKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr const wchar_t* kRunKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kAutoStartValue = L"StockBar";

bool ReadRegistryDword(HKEY root, const wchar_t* subkey, const wchar_t* value_name, DWORD& out_val) {
    DWORD size = sizeof(DWORD);
    DWORD type = 0;
    LSTATUS st = RegGetValueW(root, subkey, value_name, RRF_RT_REG_DWORD, &type, &out_val, &size);
    return (st == ERROR_SUCCESS);
}

} // namespace

bool WinThemeHelper::IsTaskbarDark() {
    DWORD light = 0;
    if (ReadRegistryDword(HKEY_CURRENT_USER, kPersonalizeKey, L"SystemUsesLightTheme", light)) {
        return (light == 0);
    }
    return true;
}

bool WinThemeHelper::IsAppsDark() {
    DWORD light = 1;
    if (ReadRegistryDword(HKEY_CURRENT_USER, kPersonalizeKey, L"AppsUseLightTheme", light)) {
        return (light == 0);
    }
    return false;
}

bool WinThemeHelper::GetAccentColorRgb(uint32_t& out_rgb) {
    DWORD color = 0;
    BOOL opaque = FALSE;
    if (SUCCEEDED(DwmGetColorizationColor(&color, &opaque))) {
        uint8_t r = static_cast<uint8_t>((color >> 16) & 0xFF);
        uint8_t g = static_cast<uint8_t>((color >> 8) & 0xFF);
        uint8_t b = static_cast<uint8_t>(color & 0xFF);
        out_rgb = MakeRgb(r, g, b);
        return true;
    }
    DWORD abgr = 0;
    if (ReadRegistryDword(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", abgr)) {
        uint8_t r = static_cast<uint8_t>(abgr & 0xFF);
        uint8_t g = static_cast<uint8_t>((abgr >> 8) & 0xFF);
        uint8_t b = static_cast<uint8_t>((abgr >> 16) & 0xFF);
        out_rgb = MakeRgb(r, g, b);
        return true;
    }
    return false;
}

bool WinThemeHelper::IsWindows11OrGreater() {
    wchar_t buf[64]{};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,
                     L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                     L"CurrentBuildNumber",
                     RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) {
        try {
            return std::stoi(buf) >= 22000;
        } catch (...) {
        }
    }
    return false;
}

bool WinThemeHelper::IsFullscreenAppActive(HWND taskbar_hwnd) {
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        if (state == QUNS_BUSY ||
            state == QUNS_RUNNING_D3D_FULL_SCREEN ||
            state == QUNS_PRESENTATION_MODE) {
            return true;
        }
    }

    HWND fg = GetForegroundWindow();
    if (!fg || fg == taskbar_hwnd || fg == GetDesktopWindow() || fg == GetShellWindow()) {
        return false;
    }

    wchar_t cls[64]{};
    if (GetClassNameW(fg, cls, 64) > 0) {
        if (wcscmp(cls, L"Progman") == 0 ||
            wcscmp(cls, L"WorkerW") == 0 ||
            wcscmp(cls, L"Shell_TrayWnd") == 0) {
            return false;
        }
    }

    HMONITOR mon_tray = MonitorFromWindow(taskbar_hwnd, MONITOR_DEFAULTTOPRIMARY);
    HMONITOR mon_fg = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (mon_tray != mon_fg) return false;

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon_tray, &mi)) return false;

    RECT fg_rc{};
    if (!GetWindowRect(fg, &fg_rc)) return false;

    return fg_rc.left <= mi.rcMonitor.left &&
           fg_rc.top <= mi.rcMonitor.top &&
           fg_rc.right >= mi.rcMonitor.right &&
           fg_rc.bottom >= mi.rcMonitor.bottom;
}

bool WinThemeHelper::IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    bool exists = (RegQueryValueExW(hKey, kAutoStartValue, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
                   type == REG_SZ && size > sizeof(wchar_t));
    RegCloseKey(hKey);
    return exists;
}

bool WinThemeHelper::SetAutoStartEnabled(bool enabled) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    LSTATUS st = ERROR_SUCCESS;
    if (enabled) {
        wchar_t exe_path[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            RegCloseKey(hKey);
            return false;
        }
        std::wstring cmd = std::wstring(L"\"") + exe_path + L"\"";
        st = RegSetValueExW(
            hKey, kAutoStartValue, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        st = RegDeleteValueW(hKey, kAutoStartValue);
        if (st == ERROR_FILE_NOT_FOUND) st = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return (st == ERROR_SUCCESS);
}

} // namespace stockdeepin
