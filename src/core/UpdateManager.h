#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace stockdeepin {

struct ReleaseInfo {
    std::string tag_name;       // 如 "v1.3.0"
    std::string version;        // 如 "1.3.0"
    std::string release_notes;  // 更新日志正文
    std::string html_url;       // Release 网页链接
    std::string asset_name;     // 匹配当前平台的安装包文件名
    std::string asset_url;      // 匹配当前平台的安装包直链
    int64_t asset_size = 0;     // 安装包大小（字节）
    std::string sha256_url;     // SHA256SUMS.txt 附件直链（可选）
};

struct UpdateCheckResult {
    bool ok = false;
    bool not_modified = false; // HTTP 304，不消耗 GitHub API 配额
    bool has_update = false;
    std::string latest_etag;
    std::string error;
    ReleaseInfo release;
};

class UpdateManager {
public:
    // 语义化版本比较：返回 -1 (a<b), 0 (a==b), +1 (a>b)，自动忽略前缀 'v'/'V'
    static int CompareSemVer(const std::string& a, const std::string& b);

    // 获取当前平台应匹配的安装包后缀（Windows: "_win64_portable.zip", Linux: "_amd64.deb"）
    static std::string CurrentPlatformAssetSuffix();

    // 拼接可选下载加速/镜像前缀（留空则原样返回）
    static std::string ApplyDownloadMirror(const std::string& raw_url, const std::string& mirror_prefix);

    // 纯解析函数（便于单元测试覆盖）
    static bool ParseGitHubReleaseJson(
        const std::string& json_body,
        const std::string& asset_suffix,
        ReleaseInfo& out_release);

    static std::string ParseSha256Sums(
        const std::string& sums_text,
        const std::string& target_filename);

    // 联网向 GitHub Releases 检查最新版本（支持 ETag 防限流）
    static UpdateCheckResult CheckForUpdate(
        const std::string& current_version,
        const std::string& cached_etag = "",
        int timeout_ms = 8000);

    // 流式下载新版安装包，若 Release 附带 SHA256SUMS.txt 则自动执行 SHA-256 完整性校验
    static bool DownloadAndVerifyRelease(
        const ReleaseInfo& release,
        const std::string& dest_path,
        const std::string& mirror_prefix,
        const std::function<void(int64_t downloaded, int64_t total)>& progress_cb,
        const std::atomic<bool>* cancel_flag,
        std::string& out_error,
        bool& out_verified_sha256);
};

} // namespace stockdeepin
