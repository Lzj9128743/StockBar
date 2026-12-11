#include "core/AlertEngine.h"
#include "core/ConfigManager.h"
#include "core/QuoteProvider.h"
#include "core/Sha256.h"
#include "core/StockService.h"
#include "core/UpdateManager.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <thread>

using namespace stockdeepin;

namespace {

int g_failed = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << "[FAIL] " << __FUNCTION__ << ": " << (msg) << "\n";  \
            ++g_failed;                                                       \
        }                                                                     \
    } while (0)

void TestCompactFormatting() {
    CHECK(FormatCompactPrice(59320.34) == "59320.34", "Preserve raw price decimals >= 10000");
    CHECK(FormatCompactPrice(3610.65) == "3610.65", "Preserve raw price decimals >= 1000");
    CHECK(FormatCompactPrice(349.2) == "349.2", "Preserve raw price decimals");
    CHECK(FormatCompactPrice(4.079) == "4.079", "Preserve 3-decimal ETF price");
    CHECK(FormatCompactPct(2.95) == "+2.95%", "Positive pct should have + sign");
    CHECK(FormatCompactPct(2.95, true) == "+2.95", "Compact pct omits % sign");
    CHECK(FormatCompactPct(-0.51) == "-0.51%", "Negative pct should have - sign");
    CHECK(FormatCompactPct(0.0) == "0.00%", "Zero pct should be 0.00%");
    CHECK(MakeCompactName("韩国KOSPI", 4) == "韩国KO", "Compact name should truncate by UTF-8 codepoints");
    CHECK(MakeCompactName("上证指数", 2) == "上证", "Compact CJK name truncation");
}

void TestNormalizeInput() {
    CHECK(QuoteProvider::NormalizeInputToSecid("sh600519") == "1.600519", "sh prefix");
    CHECK(QuoteProvider::NormalizeInputToSecid("sz000001") == "0.000001", "sz prefix");
    CHECK(QuoteProvider::NormalizeInputToSecid("hk00700") == "116.00700", "hk prefix");
    CHECK(QuoteProvider::NormalizeInputToSecid("usAAPL") == "105.AAPL", "us prefix");
    CHECK(QuoteProvider::NormalizeInputToSecid("100.n225") == "100.N225", "secid normalization");
    CHECK(QuoteProvider::NormalizeInputToSecid("600036") == "1.600036", "6-digit sh stock");
    CHECK(QuoteProvider::NormalizeInputToSecid("00700") == "116.00700", "5-digit hk stock");
}

void TestEastMoneyParsing() {
    const std::string sample = R"({
        "rc":0,
        "data":{
            "total":3,
            "diff":[
                {"f2":3610.65,"f3":0.28,"f4":10.03,"f5":1234567,"f6":298300000000,"f12":"000001","f13":1,"f14":"上证指数","f18":3600.62},
                {"f2":59320.34,"f3":-0.51,"f4":-303.02,"f12":"N225","f13":100,"f14":"日经225","f18":59623.36},
                {"f2":"-","f3":"-","f4":"-","f12":"AAPL","f13":105,"f14":"苹果","f18":345.87}
            ]
        }
    })";

    std::unordered_map<std::string, StockQuote> out;
    CHECK(QuoteProvider::ParseEastMoneyBatchJson(sample, 1000, out), "ParseEastMoneyBatchJson should succeed");
    CHECK(out.size() == 3, "Should parse 3 items");
    CHECK(out["1.000001"].valid && std::fabs(out["1.000001"].price - 3610.65) < 1e-4, "SH index price");
    CHECK(out["1.000001"].price_text == "3610.65", "SH raw price text preserved");
    CHECK(out["1.000001"].has_amount && std::fabs(out["1.000001"].amount - 2.983e11) < 1.0, "SH turnover parsed");
    CHECK(out["100.N225"].valid && std::fabs(out["100.N225"].change_pct - (-0.51)) < 1e-4, "Nikkei pct");
    CHECK(out["105.AAPL"].valid && std::fabs(out["105.AAPL"].price - 345.87) < 1e-4, "Closed market fallback to f18");
}

void TestAlertEngine() {
    AlertEngine engine;
    WatchItem item;
    item.secid = "116.00700";
    item.alias = "腾讯";
    item.alert.enabled = true;
    item.alert.price_high = 350.0;
    item.alert.price_low = 320.0;
    item.alert.change_pct_high = 3.0;
    item.alert.change_pct_low = -3.0;

    StockQuote q;
    q.secid = "116.00700";
    q.valid = true;
    q.price = 340.0;
    q.change_pct = 1.2;

    auto st = engine.EvaluateOne(item, q);
    CHECK(!st.triggered, "Normal quote should not trigger alert");

    q.price = 352.5;
    st = engine.EvaluateOne(item, q);
    CHECK(st.triggered && !st.acknowledged && st.direction == AlertDirection::Up, "Price high triggers Up alert");

    engine.AcknowledgeAll();
    st = engine.EvaluateOne(item, q);
    CHECK(st.triggered && st.acknowledged, "Should stay acknowledged while still above threshold");

    q.price = 345.0;
    st = engine.EvaluateOne(item, q);
    CHECK(!st.triggered && !st.acknowledged, "Clears when back to normal range");

    q.change_pct = -3.5;
    st = engine.EvaluateOne(item, q);
    CHECK(st.triggered && !st.acknowledged && st.direction == AlertDirection::Down, "Change pct low triggers Down alert");

    item.alert.enabled = false;
    st = engine.EvaluateOne(item, q);
    CHECK(!st.triggered, "Disabled item alert does not trigger");
}

void TestConfigRoundTrip() {
    PluginConfig cfg = ConfigManager::CreateDefaultConfig();
    cfg.display_mode = DisplayMode::SingleLine;
    cfg.color_scheme = ColorScheme::IntlGreenUp;
    cfg.refresh_schedule = RefreshSchedule::AShareMarketOnly;
    cfg.volume_metric = VolumeMetric::Volume;
    cfg.refresh_interval_sec = 8;
    cfg.rotate_interval_sec = 6;
    cfg.alert_flash_enabled = false;
    cfg.compact_percent = true;
    cfg.show_scroll_bar = false;
    cfg.scroll_bar_color = "#F59E0B";
    cfg.hide_preview = true;
    cfg.win_floating_mode = true;
    cfg.win_dock_left = true;
    cfg.win_offset_x = -40;
    cfg.auto_check_update = false;
    cfg.skipped_version = "1.3.5";
    cfg.update_mirror_prefix = "https://gh-proxy.com/";
    cfg.update_etag = "W/\"abc123\"";
    cfg.last_update_check_sec = 1796000000;
    cfg.watchlist[0].show_volume_row = true;
    cfg.watchlist[0].alert.price_high = 4000.0;
    cfg.watchlist[0].alert.change_pct_low = -2.5;

    std::string serialized = ConfigManager::Serialize(cfg);
    PluginConfig loaded;
    CHECK(ConfigManager::Deserialize(serialized, loaded), "Deserialize succeeds");
    CHECK(loaded.display_mode == DisplayMode::SingleLine, "DisplayMode preserved");
    CHECK(loaded.color_scheme == ColorScheme::IntlGreenUp, "ColorScheme preserved");
    CHECK(loaded.refresh_schedule == RefreshSchedule::AShareMarketOnly, "RefreshSchedule preserved");
    CHECK(loaded.volume_metric == VolumeMetric::Volume, "VolumeMetric preserved");
    CHECK(loaded.watchlist[0].show_volume_row == true, "show_volume_row preserved");
    CHECK(loaded.scroll_bar_color == "#F59E0B", "scroll_bar_color preserved");
    CHECK(loaded.hide_preview == true, "hide_preview preserved");
    CHECK(loaded.win_floating_mode == true, "win_floating_mode preserved");
    CHECK(loaded.win_dock_left == true, "win_dock_left preserved");
    CHECK(loaded.win_offset_x == -40, "win_offset_x preserved");
    CHECK(loaded.auto_check_update == false, "auto_check_update preserved");
    CHECK(loaded.skipped_version == "1.3.5", "skipped_version preserved");
    CHECK(loaded.update_mirror_prefix == "https://gh-proxy.com/", "update_mirror_prefix preserved");
    CHECK(loaded.update_etag == "W/\"abc123\"", "update_etag preserved");
    CHECK(loaded.last_update_check_sec == 1796000000, "last_update_check_sec preserved");

    uint32_t rgb = 0;
    CHECK(ParseHexColor("#60B8FF", rgb) && FormatHexColor(rgb) == "#60B8FF", "Hex RGB roundtrip");
    CHECK(RgbRed(rgb) == 0x60 && RgbGreen(rgb) == 0xB8 && RgbBlue(rgb) == 0xFF, "RGB channels exact");
    CHECK(!ParseHexColor("invalid", rgb), "Invalid hex rejected");
}

void TestRotationDoubleAndSingleLine() {
    StockService svc;
    PluginConfig cfg;
    cfg.display_mode = DisplayMode::DoubleLineDual;
    cfg.rotate_interval_sec = 4;
    cfg.watchlist = {
        {"1.000001", "上证", false, {}},
        {"0.159500", "通信", false, {}},
        {"0.159995", "芯片", false, {}},
    };
    svc.UpdateConfig(cfg, false);

    auto snap = svc.GetRenderSnapshot();
    CHECK(snap.visible_items.size() == 2, "DoubleLineDual shows 2 items");
    CHECK(snap.visible_items[0].quote.secid == "1.000001" && snap.visible_items[1].quote.secid == "0.159500", "Step 0");

    svc.StepRotation(+1);
    snap = svc.GetRenderSnapshot();
    CHECK(snap.visible_items[0].quote.secid == "0.159500" && snap.visible_items[1].quote.secid == "0.159995", "Step 1");

    svc.StepRotation(+1);
    snap = svc.GetRenderSnapshot();
    CHECK(snap.visible_items[0].quote.secid == "0.159995" && snap.visible_items[1].quote.secid == "1.000001", "Step 2");

    svc.StepRotation(+1);
    snap = svc.GetRenderSnapshot();
    CHECK(snap.visible_items[0].quote.secid == "1.000001" && snap.visible_items[1].quote.secid == "0.159500", "Step 3 wrap");

    svc.StepRotation(-1);
    snap = svc.GetRenderSnapshot();
    CHECK(snap.visible_items[0].quote.secid == "0.159995" && snap.visible_items[1].quote.secid == "1.000001", "Step -1");

    cfg.display_mode = DisplayMode::SingleLine;
    svc.UpdateConfig(cfg, false);
    snap = svc.GetRenderSnapshot();
    CHECK(snap.visible_items.size() == 1 && snap.visible_items[0].quote.secid == "1.000001", "SingleLine step 0");
}

void TestAShareTradingSchedule() {
    CHECK(!IsAShareTradingTimeBeijing(1, 9, 14), "Monday 09:14 before open");
    CHECK(IsAShareTradingTimeBeijing(1, 9, 15), "Monday 09:15 call auction");
    CHECK(IsAShareTradingTimeBeijing(3, 10, 30), "Wednesday 10:30 morning session");
    CHECK(IsAShareTradingTimeBeijing(5, 11, 32), "Friday 11:32 morning close buffer");
    CHECK(!IsAShareTradingTimeBeijing(2, 12, 0), "Tuesday 12:00 lunch break");
    CHECK(IsAShareTradingTimeBeijing(4, 13, 0), "Thursday 13:00 afternoon open");
    CHECK(IsAShareTradingTimeBeijing(5, 15, 5), "Friday 15:05 afternoon close buffer");
    CHECK(!IsAShareTradingTimeBeijing(5, 15, 6), "Friday 15:06 after close");
    CHECK(!IsAShareTradingTimeBeijing(6, 10, 0), "Saturday closed");
    CHECK(!IsAShareTradingTimeBeijing(0, 14, 0), "Sunday closed");

    CHECK(ShouldDisplayAlerts(RefreshSchedule::AllDay, false), "AllDay displays alerts");
    CHECK(!ShouldDisplayAlerts(RefreshSchedule::AShareMarketOnly, false), "AShareMarketOnly suppresses alerts after close");
}

void TestVolumeBaselineAndInterpolation() {
    CHECK(FormatCompactTurnover(1.42e12) == "1.42万亿", "Trillion turnover format");
    CHECK(FormatCompactTurnover(2983e8) == "2983亿", "1000+ yi turnover format");
    CHECK(FormatCompactTurnover(8.42e8) == "8.42亿", "Small yi turnover format");
    CHECK(FormatCompactVolume(1.87e8) == "1.87亿", "Yi volume format");
    CHECK(FormatCompactVolume(12.45e4) == "12.45万", "Wan volume format");

    const std::string trends_json = R"({
        "data":{
            "code":"000001","name":"上证指数",
            "trends":[
                "2026-12-08 09:30,0,3600,3600,3600,1000,100000000,3600",
                "2026-12-08 09:31,3600,3602,3603,3600,2000,200000000,3601",
                "2026-12-08 11:30,3610,3611,3612,3610,3000,300000000,3611",
                "2026-12-08 13:00,3611,3612,3612,3611,4000,400000000,3612",
                "2026-12-09 09:30,0,3620,3620,3620,1500,150000000,3620"
            ]
        }
    })";
    IntradayVolumeBaseline bl;
    CHECK(QuoteProvider::ParseEastMoneyTrends2Json(trends_json, "1.000001", 1000, bl), "Parse trends2 ok");
    CHECK(bl.yest_date == "2026-12-08" && bl.session_mins.size() == 4, "Yesterday 4 bars extracted");

    double yv = 0, ya = 0;
    CHECK(InterpolateBaselineAtBeijingTime(bl, 9, 30, 30, yv, ya), "Interpolate at 09:30:30");
    CHECK(std::fabs(yv - 2000.0) < 1e-3 && std::fabs(ya - 200000000.0) < 1.0, "Mid-minute interpolation exact");
    CHECK(InterpolateBaselineAtBeijingTime(bl, 12, 0, 0, yv, ya), "Lunch break baseline");
    CHECK(std::fabs(yv - 6000.0) < 1e-3, "Lunch break stays at morning close cumulative");
    CHECK(InterpolateBaselineAtBeijingTime(bl, 15, 30, 0, yv, ya), "After close baseline");
    CHECK(std::fabs(yv - 10000.0) < 1e-3, "After close uses full day total");

    auto merged = QuoteProvider::MergeBaselines(bl, bl);
    CHECK(merged.Valid() && std::fabs(merged.cum_vol.back() - 20000.0) < 1e-3, "MergeBaselines sums volumes");

    StockService svc;
    PluginConfig cfg;
    cfg.display_mode = DisplayMode::DoubleLineDual;
    WatchItem cn; cn.secid = kSecidCnTotalTurnover; cn.alias = "两市额";
    WatchItem sh; sh.secid = "1.000001"; sh.alias = "上证"; sh.show_volume_row = true;
    cfg.watchlist = {cn, sh};
    svc.UpdateConfig(cfg, false);
    auto snap = svc.GetRenderSnapshot();
    CHECK(snap.total_count == 3, "Expanded scroll count should be 3");
    CHECK(snap.visible_items[0].is_volume_row && !snap.visible_items[1].is_volume_row, "Row 0 volume, Row 1 price");
    svc.StepRotation(+1);
    snap = svc.GetRenderSnapshot();
    CHECK(!snap.visible_items[0].is_volume_row && snap.visible_items[1].is_volume_row, "Step 1: 上证(价), 上证额(量)");
}

void TestSha256AndUpdateManager() {
    // FIPS 180-4 标准 SHA-256 测试向量
    CHECK(Sha256::Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA256 empty string");
    CHECK(Sha256::Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA256 abc");

    // 语义化版本对比
    CHECK(UpdateManager::CompareSemVer("v1.3.0", "1.2.9") > 0, "1.3.0 > 1.2.9");
    CHECK(UpdateManager::CompareSemVer("1.2.10", "1.2.2") > 0, "1.2.10 > 1.2.2 numeric compare");
    CHECK(UpdateManager::CompareSemVer("v1.3.0", "1.3.0") == 0, "v1.3.0 == 1.3.0");
    CHECK(UpdateManager::CompareSemVer("1.2.0", "v1.3.0") < 0, "1.2.0 < v1.3.0");

    // 镜像前缀拼接
    CHECK(UpdateManager::ApplyDownloadMirror("https://github.com/a/b.zip", "") == "https://github.com/a/b.zip", "No mirror");
    CHECK(UpdateManager::ApplyDownloadMirror("https://github.com/a/b.zip", "https://gh-proxy.com") ==
          "https://gh-proxy.com/https://github.com/a/b.zip", "Mirror adds trailing slash");

    // GitHub Release JSON 解析与平台资产匹配
    const std::string rel_json = R"({
        "tag_name": "v1.4.0",
        "html_url": "https://github.com/Lzj9128743/StockBar/releases/tag/v1.4.0",
        "body": "## What's New\n- Vertical taskbar\n- Auto update",
        "assets": [
            {"name": "stockbar_1.4.0_amd64.deb", "size": 320000, "browser_download_url": "https://example.com/stockbar_1.4.0_amd64.deb"},
            {"name": "StockBar_1.4.0_win64_portable.zip", "size": 13500000, "browser_download_url": "https://example.com/StockBar_1.4.0_win64_portable.zip"},
            {"name": "SHA256SUMS.txt", "size": 200, "browser_download_url": "https://example.com/SHA256SUMS.txt"}
        ]
    })";
    ReleaseInfo win_rel;
    CHECK(UpdateManager::ParseGitHubReleaseJson(rel_json, "_win64_portable.zip", win_rel), "Parse Windows release");
    CHECK(win_rel.version == "1.4.0" && win_rel.asset_name == "StockBar_1.4.0_win64_portable.zip", "Win asset matched");
    CHECK(win_rel.sha256_url == "https://example.com/SHA256SUMS.txt", "SHA256SUMS url extracted");

    ReleaseInfo deb_rel;
    CHECK(UpdateManager::ParseGitHubReleaseJson(rel_json, "_amd64.deb", deb_rel), "Parse Linux deb release");
    CHECK(deb_rel.asset_name == "stockbar_1.4.0_amd64.deb", "Linux deb asset matched");

    // SHA256SUMS.txt 解析
    const std::string sums =
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  StockBar_1.4.0_win64_portable.zip\n"
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855 *./stockbar_1.4.0_amd64.deb\n";
    CHECK(UpdateManager::ParseSha256Sums(sums, "StockBar_1.4.0_win64_portable.zip") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "Parse win sha256");
    CHECK(UpdateManager::ParseSha256Sums(sums, "stockbar_1.4.0_amd64.deb") ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "Parse deb sha256 with *./ prefix");
}

void RunLiveSmokeTest() {
    std::cout << "=== Running Live Market Smoke Test ===\n";
    std::vector<WatchItem> wl = {
        {"1.000001", "上证", true, {}},
        {kSecidCnTotalTurnover, "总成交额", false, {}},
        {"100.HSI", "恒指", false, {}},
        {"100.N225", "日经", false, {}},
        {"105.AAPL", "苹果", false, {}}
    };
    auto quotes = QuoteProvider::FetchQuotes(wl, 6000);
    CHECK(!quotes.empty(), "Live FetchQuotes returned data");
    CHECK(quotes.count("1.000001") && quotes["1.000001"].valid, "Live SH index valid");
    CHECK(quotes.count(kSecidCnTotalTurnover) && quotes[kSecidCnTotalTurnover].valid, "Live CN total turnover valid");
    for (const auto& w : wl) {
        auto it = quotes.find(w.secid);
        if (it != quotes.end() && it->second.valid) {
            std::cout << "  [LIVE] " << it->second.name << " (" << w.secid << "): "
                      << FormatPriceText(it->second) << " " << FormatCompactPct(it->second.change_pct);
            if (it->second.has_amount) {
                std::cout << " | 额 " << FormatCompactTurnover(it->second.amount);
            }
            std::cout << "\n";
        }
    }
    IntradayVolumeBaseline bl;
    CHECK(QuoteProvider::FetchYesterdayBaseline("1.000001", bl, 6000) && bl.Valid(), "Live yesterday baseline valid");
    std::cout << "  [LIVE] SH yesterday baseline date=" << bl.yest_date << " bars=" << bl.session_mins.size() << "\n";
}

} // namespace

int main(int argc, char* argv[]) {
    bool live = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--live") live = true;
    }

    TestCompactFormatting();
    TestNormalizeInput();
    TestEastMoneyParsing();
    TestAlertEngine();
    TestConfigRoundTrip();
    TestRotationDoubleAndSingleLine();
    TestAShareTradingSchedule();
    TestVolumeBaselineAndInterpolation();
    TestSha256AndUpdateManager();

    if (live) {
        RunLiveSmokeTest();
    }

    if (g_failed == 0) {
        std::cout << "[PASS] All core unit tests passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failed << " assertion(s) failed.\n";
    return 1;
}
