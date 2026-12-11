#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace stockdeepin {

struct HttpResponse {
    bool ok = false;
    int status_code = 0;
    std::string body;
    std::string etag;
    std::string error;
};

struct DownloadResult {
    bool ok = false;
    bool cancelled = false;
    int status_code = 0;
    int64_t bytes_written = 0;
    std::string error;
};

class HttpClient {
public:
    static HttpResponse Get(
        const std::string& url,
        const std::vector<std::pair<std::string, std::string>>& headers = {},
        int timeout_ms = 5000);

    // 流式下载文件至磁盘，支持实时进度回调 (downloaded, total; total<=0 表示未知) 与取消标记
    static DownloadResult DownloadFile(
        const std::string& url,
        const std::string& save_path,
        const std::vector<std::pair<std::string, std::string>>& headers = {},
        const std::function<void(int64_t downloaded, int64_t total)>& progress_cb = nullptr,
        const std::atomic<bool>* cancel_flag = nullptr,
        int timeout_ms = 30000);

    static std::string UrlEncode(const std::string& value);
};

} // namespace stockdeepin
