#include "UpdateManager.h"
#include "AppVersion.h"
#include "HttpClient.h"
#include "Sha256.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>
#include <vector>

#include "nlohmann/json.hpp"

namespace stockdeepin {

using json = nlohmann::json;

namespace {

std::string ToLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string StripLeadingV(const std::string& v) {
    size_t i = 0;
    while (i < v.size() && (v[i] == ' ' || v[i] == 'v' || v[i] == 'V')) ++i;
    return v.substr(i);
}

std::vector<int> ParseVersionParts(const std::string& v) {
    std::string s = StripLeadingV(v);
    std::vector<int> nums;
    int cur = 0;
    bool in_num = false;
    for (char ch : s) {
        if (ch >= '0' && ch <= '9') {
            cur = cur * 10 + (ch - '0');
            in_num = true;
        } else if (ch == '.') {
            nums.push_back(in_num ? cur : 0);
            cur = 0;
            in_num = false;
        } else {
            break; // 遇到 -beta / +meta 等后缀停止主版本号解析
        }
    }
    if (in_num || nums.empty()) nums.push_back(cur);
    while (nums.size() < 3) nums.push_back(0);
    return nums;
}

bool EndsWithNoCase(const std::string& str, const std::string& suffix) {
    if (suffix.empty() || str.size() < suffix.size()) return false;
    return ToLowerStr(str.substr(str.size() - suffix.size())) == ToLowerStr(suffix);
}

std::string TrimLocal(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

} // namespace

int UpdateManager::CompareSemVer(const std::string& a, const std::string& b) {
    auto va = ParseVersionParts(a);
    auto vb = ParseVersionParts(b);
    const size_t n = std::max(va.size(), vb.size());
    for (size_t i = 0; i < n; ++i) {
        int na = (i < va.size()) ? va[i] : 0;
        int nb = (i < vb.size()) ? vb[i] : 0;
        if (na < nb) return -1;
        if (na > nb) return 1;
    }
    return 0;
}

std::string UpdateManager::CurrentPlatformAssetSuffix() {
#ifdef _WIN32
    return "_win64_portable.zip";
#else
#if defined(__aarch64__) || defined(_M_ARM64)
    return "_arm64.deb";
#else
    return "_amd64.deb";
#endif
#endif
}

std::string UpdateManager::ApplyDownloadMirror(const std::string& raw_url, const std::string& mirror_prefix) {
    std::string m = TrimLocal(mirror_prefix);
    if (m.empty() || raw_url.empty()) return raw_url;
    if (m.back() != '/') m.push_back('/');
    return m + raw_url;
}

bool UpdateManager::ParseGitHubReleaseJson(
    const std::string& json_body,
    const std::string& asset_suffix,
    ReleaseInfo& out_release) {
    out_release = ReleaseInfo{};
    try {
        json j = json::parse(json_body);
        if (!j.is_object()) return false;

        out_release.tag_name = j.value("tag_name", "");
        if (out_release.tag_name.empty()) return false;
        out_release.version = StripLeadingV(out_release.tag_name);
        out_release.release_notes = j.value("body", "");
        out_release.html_url = j.value("html_url", kGitHubReleasesPage);

        if (j.contains("assets") && j["assets"].is_array()) {
            for (const auto& a : j["assets"]) {
                if (!a.is_object()) continue;
                std::string name = a.value("name", "");
                std::string dl_url = a.value("browser_download_url", "");
                int64_t sz = a.value("size", static_cast<int64_t>(0));
                if (name.empty() || dl_url.empty()) continue;

                if (ToLowerStr(name) == "sha256sums.txt") {
                    out_release.sha256_url = dl_url;
                } else if (EndsWithNoCase(name, asset_suffix)) {
                    out_release.asset_name = name;
                    out_release.asset_url = dl_url;
                    out_release.asset_size = sz;
                }
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::string UpdateManager::ParseSha256Sums(const std::string& sums_text, const std::string& target_filename) {
    if (sums_text.empty() || target_filename.empty()) return {};
    std::istringstream iss(sums_text);
    std::string line;
    const std::string low_target = ToLowerStr(target_filename);

    while (std::getline(iss, line)) {
        std::string t = TrimLocal(line);
        if (t.size() < 66) continue;
        std::string hash = ToLowerStr(t.substr(0, 64));
        bool valid_hex = std::all_of(hash.begin(), hash.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
        if (!valid_hex) continue;

        std::string rest = TrimLocal(t.substr(64));
        if (!rest.empty() && rest[0] == '*') rest = TrimLocal(rest.substr(1));
        // 去掉可能的路径前缀 (如 ./ 或 dist/)
        auto slash = rest.find_last_of("/\\");
        if (slash != std::string::npos) rest = rest.substr(slash + 1);

        if (ToLowerStr(rest) == low_target) {
            return hash;
        }
    }
    return {};
}

UpdateCheckResult UpdateManager::CheckForUpdate(
    const std::string& current_version,
    const std::string& cached_etag,
    int timeout_ms) {
    UpdateCheckResult res;
    std::string api_url = std::string("https://api.github.com/repos/") + kGitHubRepo + "/releases/latest";

    std::vector<std::pair<std::string, std::string>> headers = {
        {"Accept", "application/vnd.github+json"},
        {"User-Agent", std::string("StockBar/") + current_version}
    };
    if (!cached_etag.empty()) {
        headers.emplace_back("If-None-Match", cached_etag);
    }

    auto resp = HttpClient::Get(api_url, headers, timeout_ms);
    if (resp.status_code == 304) {
        res.ok = true;
        res.not_modified = true;
        res.has_update = false;
        res.latest_etag = cached_etag;
        return res;
    }

    if (!resp.ok) {
        if (resp.status_code == 403 || resp.status_code == 429) {
            res.error = "GitHub API 请求频率受限，请稍后重试或直接在浏览器查看 Releases";
        } else {
            res.error = resp.error.empty() ? "无法连接 GitHub Releases" : resp.error;
        }
        return res;
    }

    ReleaseInfo rel;
    if (!ParseGitHubReleaseJson(resp.body, CurrentPlatformAssetSuffix(), rel)) {
        res.error = "解析 GitHub Release 元数据失败";
        return res;
    }

    res.ok = true;
    res.latest_etag = resp.etag;
    res.has_update = (CompareSemVer(rel.version, current_version) > 0);
    res.release = std::move(rel);
    return res;
}

bool UpdateManager::DownloadAndVerifyRelease(
    const ReleaseInfo& release,
    const std::string& dest_path,
    const std::string& mirror_prefix,
    const std::function<void(int64_t downloaded, int64_t total)>& progress_cb,
    const std::atomic<bool>* cancel_flag,
    std::string& out_error,
    bool& out_verified_sha256) {
    out_error.clear();
    out_verified_sha256 = false;

    if (release.asset_url.empty()) {
        out_error = "当前 Release 未包含匹配本平台的安装包，请点击手动下载";
        return false;
    }

    std::string dl_url = ApplyDownloadMirror(release.asset_url, mirror_prefix);
    auto dl = HttpClient::DownloadFile(dl_url, dest_path, {}, progress_cb, cancel_flag, 30000);
    if (!dl.ok) {
        out_error = dl.cancelled ? "已取消下载" : ("下载失败: " + dl.error);
        return false;
    }

    // 若 Release 附带 SHA256SUMS.txt，则强制拉取并校验文件完整性
    if (!release.sha256_url.empty()) {
        std::string sums_url = ApplyDownloadMirror(release.sha256_url, mirror_prefix);
        auto sums_resp = HttpClient::Get(sums_url, {}, 10000);
        if (sums_resp.ok) {
            std::string expected = ParseSha256Sums(sums_resp.body, release.asset_name);
            if (!expected.empty()) {
                std::string actual;
                if (!Sha256::FileHex(dest_path, actual)) {
                    out_error = "无法读取已下载文件进行 SHA-256 校验";
                    return false;
                }
                if (actual != expected) {
                    std::error_code ec;
#ifdef _WIN32
                    std::filesystem::remove(std::filesystem::u8path(dest_path), ec);
#else
                    std::filesystem::remove(std::filesystem::path(dest_path), ec);
#endif
                    out_error = "安装包 SHA-256 完整性校验失败（文件可能损坏），已自动删除，请重试";
                    return false;
                }
                out_verified_sha256 = true;
            }
        }
    }

    return true;
}

} // namespace stockdeepin
