#include "ConfigManager.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <iconv.h>
#endif

#include "nlohmann/json.hpp"

namespace stockdeepin {

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

fs::path Utf8ToPath(const std::string& utf8) {
#if defined(_WIN32)
    return fs::u8path(utf8);
#else
    return fs::path(utf8);
#endif
}

} // namespace

std::string GbkToUtf8(const std::string& gbk) {
    if (gbk.empty()) return {};
#ifdef _WIN32
    int wlen = MultiByteToWideChar(936, 0, gbk.data(), static_cast<int>(gbk.size()), nullptr, 0);
    if (wlen <= 0) return gbk;
    std::wstring wide(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(936, 0, gbk.data(), static_cast<int>(gbk.size()), wide.data(), wlen);
    int ulen = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return gbk;
    std::string out(static_cast<size_t>(ulen), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, out.data(), ulen, nullptr, nullptr);
    return out;
#else
    iconv_t cd = iconv_open("UTF-8//IGNORE", "GB18030");
    if (cd == reinterpret_cast<iconv_t>(-1)) {
        cd = iconv_open("UTF-8//IGNORE", "GBK");
    }
    if (cd == reinterpret_cast<iconv_t>(-1)) {
        return gbk;
    }
    size_t in_left = gbk.size();
    char* in_buf = const_cast<char*>(gbk.data());
    std::string out(gbk.size() * 3 + 16, '\0');
    size_t out_left = out.size();
    char* out_buf = out.data();

    while (in_left > 0) {
        size_t res = iconv(cd, &in_buf, &in_left, &out_buf, &out_left);
        if (res == static_cast<size_t>(-1)) {
            if (errno == E2BIG) {
                size_t used = static_cast<size_t>(out_buf - out.data());
                out.resize(out.size() * 2);
                out_buf = out.data() + used;
                out_left = out.size() - used;
            } else {
                // 跳过非法字节防止死循环
                ++in_buf;
                --in_left;
            }
        }
    }
    size_t final_len = static_cast<size_t>(out_buf - out.data());
    iconv_close(cd);
    out.resize(final_len);
    return out;
#endif
}

std::string FormatNumberClean(double value) {
    return json(value).dump();
}

std::string FormatPriceText(const StockQuote& q) {
    if (!q.price_text.empty()) return q.price_text;
    return FormatNumberClean(q.price);
}

std::string FormatCompactPrice(double price) {
    return FormatNumberClean(price);
}

std::string FormatCompactPct(double pct, bool omit_percent_sign) {
    char buf[64]{};
    const char* suffix = omit_percent_sign ? "" : "%";
    if (pct > 0.0001) {
        std::snprintf(buf, sizeof(buf), "+%.2f%s", pct, suffix);
    } else if (pct < -0.0001) {
        std::snprintf(buf, sizeof(buf), "%.2f%s", pct, suffix);
    } else {
        std::snprintf(buf, sizeof(buf), "0.00%s", suffix);
    }
    return buf;
}

std::string FormatCompactTurnover(double amount) {
    char buf[64]{};
    double a = std::fabs(amount);
    if (a >= 1e12) {
        std::snprintf(buf, sizeof(buf), "%.2f万亿", amount / 1e12);
    } else if (a >= 1e11) {
        std::snprintf(buf, sizeof(buf), "%.0f亿", amount / 1e8);
    } else if (a >= 1e10) {
        std::snprintf(buf, sizeof(buf), "%.1f亿", amount / 1e8);
    } else if (a >= 1e8) {
        std::snprintf(buf, sizeof(buf), "%.2f亿", amount / 1e8);
    } else if (a >= 1e7) {
        std::snprintf(buf, sizeof(buf), "%.0f万", amount / 1e4);
    } else if (a >= 1e4) {
        std::snprintf(buf, sizeof(buf), "%.1f万", amount / 1e4);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f", amount);
    }
    return buf;
}

std::string FormatCompactVolume(double volume) {
    char buf[64]{};
    double v = std::fabs(volume);
    if (v >= 1e8) {
        std::snprintf(buf, sizeof(buf), "%.2f亿", volume / 1e8);
    } else if (v >= 1e7) {
        std::snprintf(buf, sizeof(buf), "%.0f万", volume / 1e4);
    } else if (v >= 1e6) {
        std::snprintf(buf, sizeof(buf), "%.1f万", volume / 1e4);
    } else if (v >= 1e4) {
        std::snprintf(buf, sizeof(buf), "%.2f万", volume / 1e4);
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f", volume);
    }
    return buf;
}

std::string MakeCompactName(const std::string& utf8_name, size_t max_chars) {
    if (utf8_name.empty() || max_chars == 0) return {};
    size_t i = 0;
    size_t chars = 0;
    const size_t n = utf8_name.size();
    while (i < n && chars < max_chars) {
        unsigned char c = static_cast<unsigned char>(utf8_name[i]);
        size_t step = 1;
        if ((c & 0x80) == 0) step = 1;
        else if ((c & 0xE0) == 0xC0) step = 2;
        else if ((c & 0xF0) == 0xE0) step = 3;
        else if ((c & 0xF8) == 0xF0) step = 4;
        if (i + step > n) break;
        i += step;
        ++chars;
    }
    return utf8_name.substr(0, i);
}

uint64_t NowSteadyMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void GetCurrentBeijingTime(int& year, int& month, int& day, int& weekday, int& hour, int& minute, int& second) {
    std::time_t now_utc = std::time(nullptr);
    std::time_t bj_time = now_utc + 8 * 3600;
    std::tm tm_bj{};
#ifdef _WIN32
    if (gmtime_s(&tm_bj, &bj_time) == 0) {
#else
    if (gmtime_r(&bj_time, &tm_bj) != nullptr) {
#endif
        year = tm_bj.tm_year + 1900;
        month = tm_bj.tm_mon + 1;
        day = tm_bj.tm_mday;
        weekday = tm_bj.tm_wday;
        hour = tm_bj.tm_hour;
        minute = tm_bj.tm_min;
        second = tm_bj.tm_sec;
    } else {
        year = 2026; month = 1; day = 1; weekday = 1; hour = 10; minute = 0; second = 0;
    }
}

bool InterpolateBaselineAtBeijingTime(
    const IntradayVolumeBaseline& baseline,
    int bj_hour, int bj_minute, int bj_second,
    double& out_yest_vol, double& out_yest_amt) {
    if (!baseline.Valid()) return false;
    const auto& mins = baseline.session_mins;
    int cur_m = bj_hour * 60 + bj_minute;
    if (baseline.is_overnight) {
        cur_m = (cur_m >= 18 * 60) ? (cur_m - 18 * 60) : (cur_m + 6 * 60);
    }

    if (cur_m < mins.front()) {
        out_yest_vol = baseline.cum_vol.back();
        out_yest_amt = baseline.cum_amt.back();
        return true;
    }
    if (cur_m >= mins.back()) {
        out_yest_vol = baseline.cum_vol.back();
        out_yest_amt = baseline.cum_amt.back();
        return true;
    }

    auto it = std::upper_bound(mins.begin(), mins.end(), cur_m);
    size_t idx = (it == mins.begin()) ? 0 : static_cast<size_t>(it - mins.begin() - 1);

    out_yest_vol = baseline.cum_vol[idx];
    out_yest_amt = baseline.cum_amt[idx];

    if (idx + 1 < mins.size() && mins[idx] == cur_m && mins[idx + 1] == cur_m + 1) {
        double frac = std::clamp(static_cast<double>(bj_second) / 60.0, 0.0, 1.0);
        out_yest_vol += frac * (baseline.cum_vol[idx + 1] - baseline.cum_vol[idx]);
        out_yest_amt += frac * (baseline.cum_amt[idx + 1] - baseline.cum_amt[idx]);
    }
    return true;
}

bool IsAShareTradingTimeBeijing(int weekday, int hour, int minute) {
    if (weekday < 1 || weekday > 5) return false;
    int mins = hour * 60 + minute;
    return (mins >= 9 * 60 + 15 && mins <= 11 * 60 + 32) ||
           (mins >= 12 * 60 + 58 && mins <= 15 * 60 + 5);
}

bool IsNowAShareTradingTime() {
    int y, mo, d, wd, h, mi, s;
    GetCurrentBeijingTime(y, mo, d, wd, h, mi, s);
    return IsAShareTradingTimeBeijing(wd, h, mi);
}

bool ShouldDisplayAlerts(RefreshSchedule schedule, bool is_ashare_trading_time) {
    if (schedule == RefreshSchedule::AShareMarketOnly && !is_ashare_trading_time) {
        return false;
    }
    return true;
}

bool ParseHexColor(const std::string& hex, uint32_t& out_rgb) {
    if (hex.size() != 7 || hex[0] != '#') return false;
    auto hex_val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    int v[6]{};
    for (int i = 0; i < 6; ++i) {
        v[i] = hex_val(hex[i + 1]);
        if (v[i] < 0) return false;
    }
    uint8_t r = static_cast<uint8_t>((v[0] << 4) | v[1]);
    uint8_t g = static_cast<uint8_t>((v[2] << 4) | v[3]);
    uint8_t b = static_cast<uint8_t>((v[4] << 4) | v[5]);
    out_rgb = MakeRgb(r, g, b);
    return true;
}

std::string FormatHexColor(uint32_t rgb) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
                  static_cast<unsigned int>(RgbRed(rgb)),
                  static_cast<unsigned int>(RgbGreen(rgb)),
                  static_cast<unsigned int>(RgbBlue(rgb)));
    return buf;
}

std::string DefaultConfigPath() {
#ifdef _WIN32
    const char* appdata = std::getenv("APPDATA");
    if (appdata && *appdata) {
        std::string target = std::string(appdata) + "\\StockBar\\config.json";
        std::error_code ec;
        if (!fs::exists(Utf8ToPath(target), ec)) {
            std::string legacy = std::string(appdata) + "\\stock-deb\\config.json";
            if (fs::exists(Utf8ToPath(legacy), ec)) {
                fs::create_directories(Utf8ToPath(target).parent_path(), ec);
                fs::copy_file(Utf8ToPath(legacy), Utf8ToPath(target), ec);
            }
        }
        return target;
    }
    return "StockBar.json";
#else
    std::string base_dir;
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        base_dir = xdg;
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        base_dir = std::string(home) + "/.config";
    } else {
        return "/tmp/stockbar-config.json";
    }
    std::string target = base_dir + "/stockbar/config.json";
    std::error_code ec;
    if (!fs::exists(Utf8ToPath(target), ec)) {
        for (const char* legacy_dir : {"stock-deb", "stock-deepin"}) {
            std::string legacy = base_dir + "/" + legacy_dir + "/config.json";
            if (fs::exists(Utf8ToPath(legacy), ec)) {
                fs::create_directories(Utf8ToPath(target).parent_path(), ec);
                fs::copy_file(Utf8ToPath(legacy), Utf8ToPath(target), ec);
                break;
            }
        }
    }
    return target;
#endif
}

PluginConfig ConfigManager::CreateDefaultConfig() {
    PluginConfig cfg;
    cfg.display_mode = DisplayMode::DoubleLineDual;
    cfg.color_scheme = ColorScheme::ChinaRedUp;
    cfg.refresh_interval_sec = 5;
    cfg.rotate_interval_sec = 4;
    cfg.alert_flash_enabled = true;
    cfg.pause_rotation = false;

    // 预置覆盖 A股、港股、美股及全球主流指数的精简清单
    cfg.watchlist = {
        {"1.000001",  "上证",  false, AlertRule{}},
        {"100.HSI",   "恒指",  false, AlertRule{}},
        {"100.NDX",   "纳指",  false, AlertRule{}},
        {"100.N225",  "日经",  false, AlertRule{}},
        {"100.KS11",  "韩国",  false, AlertRule{}},
        {"100.TWII",  "台指",  false, AlertRule{}},
        {"116.00700", "腾讯",  false, AlertRule{}},
        {"105.AAPL",  "苹果",  false, AlertRule{}},
    };
    return cfg;
}

void ConfigManager::ClampConfig(PluginConfig& config) {
    config.refresh_interval_sec = std::clamp(config.refresh_interval_sec, 3, 60);
    config.rotate_interval_sec = std::clamp(config.rotate_interval_sec, 2, 60);
    int dm = static_cast<int>(config.display_mode);
    if (dm < 0 || dm > 2) config.display_mode = DisplayMode::DoubleLineDual;
    int cs = static_cast<int>(config.color_scheme);
    if (cs < 0 || cs > 1) config.color_scheme = ColorScheme::ChinaRedUp;
    int rs = static_cast<int>(config.refresh_schedule);
    if (rs < 0 || rs > 1) config.refresh_schedule = RefreshSchedule::AllDay;
    int vm = static_cast<int>(config.volume_metric);
    if (vm < 0 || vm > 1) config.volume_metric = VolumeMetric::Amount;
    if (!config.scroll_bar_color.empty()) {
        uint32_t dummy = 0;
        if (!ParseHexColor(config.scroll_bar_color, dummy)) {
            config.scroll_bar_color.clear();
        }
    }
    config.win_offset_x = std::clamp(config.win_offset_x, -400, 400);
}

std::string ConfigManager::Serialize(const PluginConfig& config) {
    json j;
    j["version"] = 1;
    j["display_mode"] = static_cast<int>(config.display_mode);
    j["color_scheme"] = static_cast<int>(config.color_scheme);
    j["refresh_schedule"] = static_cast<int>(config.refresh_schedule);
    j["volume_metric"] = static_cast<int>(config.volume_metric);
    j["refresh_interval_sec"] = config.refresh_interval_sec;
    j["rotate_interval_sec"] = config.rotate_interval_sec;
    j["alert_flash_enabled"] = config.alert_flash_enabled;
    j["pause_rotation"] = config.pause_rotation;
    j["compact_percent"] = config.compact_percent;
    j["show_scroll_bar"] = config.show_scroll_bar;
    j["scroll_bar_color"] = config.scroll_bar_color;
    j["hide_preview"] = config.hide_preview;
    j["win_floating_mode"] = config.win_floating_mode;
    j["win_dock_left"] = config.win_dock_left;
    j["win_offset_x"] = config.win_offset_x;
    j["auto_check_update"] = config.auto_check_update;
    j["skipped_version"] = config.skipped_version;
    j["update_mirror_prefix"] = config.update_mirror_prefix;
    j["update_etag"] = config.update_etag;
    j["last_update_check_sec"] = config.last_update_check_sec;

    json arr = json::array();
    for (const auto& item : config.watchlist) {
        json ji;
        ji["secid"] = item.secid;
        ji["alias"] = item.alias;
        ji["show_volume_row"] = item.show_volume_row;

        json ja;
        ja["enabled"] = item.alert.enabled;
        if (item.alert.price_high.has_value()) ja["price_high"] = *item.alert.price_high;
        if (item.alert.price_low.has_value()) ja["price_low"] = *item.alert.price_low;
        if (item.alert.change_pct_high.has_value()) ja["change_pct_high"] = *item.alert.change_pct_high;
        if (item.alert.change_pct_low.has_value()) ja["change_pct_low"] = *item.alert.change_pct_low;
        ji["alert"] = ja;

        arr.push_back(std::move(ji));
    }
    j["watchlist"] = std::move(arr);
    return j.dump(2);
}

bool ConfigManager::Deserialize(const std::string& json_str, PluginConfig& out_config) {
    try {
        json j = json::parse(json_str);
        PluginConfig cfg;
        cfg.display_mode = static_cast<DisplayMode>(j.value("display_mode", 0));
        cfg.color_scheme = static_cast<ColorScheme>(j.value("color_scheme", 0));
        cfg.refresh_schedule = static_cast<RefreshSchedule>(j.value("refresh_schedule", 0));
        cfg.volume_metric = static_cast<VolumeMetric>(j.value("volume_metric", 0));
        cfg.refresh_interval_sec = j.value("refresh_interval_sec", 5);
        cfg.rotate_interval_sec = j.value("rotate_interval_sec", 4);
        cfg.alert_flash_enabled = j.value("alert_flash_enabled", true);
        cfg.pause_rotation = j.value("pause_rotation", false);
        cfg.compact_percent = j.value("compact_percent", false);
        cfg.show_scroll_bar = j.value("show_scroll_bar", true);
        cfg.scroll_bar_color = j.value("scroll_bar_color", "");
        cfg.hide_preview = j.value("hide_preview", false);
        cfg.win_floating_mode = j.value("win_floating_mode", false);
        cfg.win_dock_left = j.value("win_dock_left", false);
        cfg.win_offset_x = j.value("win_offset_x", 0);
        cfg.auto_check_update = j.value("auto_check_update", true);
        cfg.skipped_version = j.value("skipped_version", "");
        cfg.update_mirror_prefix = j.value("update_mirror_prefix", "");
        cfg.update_etag = j.value("update_etag", "");
        cfg.last_update_check_sec = j.value("last_update_check_sec", static_cast<int64_t>(0));

        if (j.contains("watchlist") && j["watchlist"].is_array()) {
            for (const auto& ji : j["watchlist"]) {
                WatchItem item;
                item.secid = ji.value("secid", "");
                if (item.secid.empty()) continue;
                item.alias = ji.value("alias", "");
                item.show_volume_row = ji.value("show_volume_row", false);
                if (ji.contains("alert") && ji["alert"].is_object()) {
                    const auto& ja = ji["alert"];
                    item.alert.enabled = ja.value("enabled", true);
                    if (ja.contains("price_high") && ja["price_high"].is_number())
                        item.alert.price_high = ja["price_high"].get<double>();
                    if (ja.contains("price_low") && ja["price_low"].is_number())
                        item.alert.price_low = ja["price_low"].get<double>();
                    if (ja.contains("change_pct_high") && ja["change_pct_high"].is_number())
                        item.alert.change_pct_high = ja["change_pct_high"].get<double>();
                    if (ja.contains("change_pct_low") && ja["change_pct_low"].is_number())
                        item.alert.change_pct_low = ja["change_pct_low"].get<double>();
                }
                cfg.watchlist.push_back(std::move(item));
            }
        }
        ClampConfig(cfg);
        out_config = std::move(cfg);
        return true;
    } catch (...) {
        return false;
    }
}

PluginConfig ConfigManager::Load(const std::string& config_path) {
    std::ifstream ifs(Utf8ToPath(config_path), std::ios::binary);
    if (!ifs.is_open()) {
        return CreateDefaultConfig();
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    PluginConfig cfg;
    if (!Deserialize(oss.str(), cfg)) {
        return CreateDefaultConfig();
    }
    if (cfg.watchlist.empty()) {
        cfg.watchlist = CreateDefaultConfig().watchlist;
    }
    return cfg;
}

bool ConfigManager::Save(const std::string& config_path, const PluginConfig& config) {
    PluginConfig clean = config;
    ClampConfig(clean);
    std::string content = Serialize(clean);

    fs::path target = Utf8ToPath(config_path);
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
    }

    fs::path tmp_path = target;
    tmp_path += ".tmp";
    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }

    fs::rename(tmp_path, target, ec);
    if (ec) {
        // 某些文件系统下 rename 不覆盖目标文件，退化为直接覆盖写入
        std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        fs::remove(tmp_path, ec);
        return ofs.good();
    }
    return true;
}

} // namespace stockdeepin
