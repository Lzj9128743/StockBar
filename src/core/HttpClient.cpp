#include "HttpClient.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#endif

namespace stockdeepin {

namespace fs = std::filesystem;

namespace {

constexpr const char* kDefaultUserAgent =
    "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

fs::path Utf8Path(const std::string& p) {
#ifdef _WIN32
    return fs::u8path(p);
#else
    return fs::path(p);
#endif
}

std::string TrimStr(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

#ifdef _WIN32

std::wstring Utf8ToWideLocal(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string WideToUtf8Local(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

class WinHttpHandle {
public:
    explicit WinHttpHandle(HINTERNET h = nullptr) : h_(h) {}
    ~WinHttpHandle() {
        if (h_) WinHttpCloseHandle(h_);
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    operator HINTERNET() const { return h_; }
    bool valid() const { return h_ != nullptr; }

private:
    HINTERNET h_;
};

#else

void EnsureCurlGlobalInit() {
    static std::once_flag flag;
    std::call_once(flag, []() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    });
}

size_t CurlWriteCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    const size_t total = size * nmemb;
    auto* body = static_cast<std::string*>(userdata);
    if (body && total > 0) {
        body->append(ptr, total);
    }
    return total;
}

size_t CurlHeaderCallback(char* buffer, size_t size, size_t nitems, void* userdata) {
    const size_t total = size * nitems;
    auto* etag_out = static_cast<std::string*>(userdata);
    if (etag_out && total > 5) {
        std::string line(buffer, total);
        std::string low = line.substr(0, 5);
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (low == "etag:") {
            *etag_out = TrimStr(line.substr(5));
        }
    }
    return total;
}

struct CurlDownloadCtx {
    std::ofstream* ofs = nullptr;
    int64_t written = 0;
    const std::function<void(int64_t, int64_t)>* progress_cb = nullptr;
    const std::atomic<bool>* cancel_flag = nullptr;
    bool cancelled = false;
};

size_t CurlFileWriteCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    const size_t total = size * nmemb;
    auto* ctx = static_cast<CurlDownloadCtx*>(userdata);
    if (!ctx || !ctx->ofs) return 0;
    if (ctx->cancel_flag && ctx->cancel_flag->load()) {
        ctx->cancelled = true;
        return 0;
    }
    if (total > 0) {
        ctx->ofs->write(ptr, static_cast<std::streamsize>(total));
        if (!ctx->ofs->good()) return 0;
        ctx->written += static_cast<int64_t>(total);
    }
    return total;
}

int CurlProgressCallback(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
    auto* ctx = static_cast<CurlDownloadCtx*>(clientp);
    if (!ctx) return 0;
    if (ctx->cancel_flag && ctx->cancel_flag->load()) {
        ctx->cancelled = true;
        return 1;
    }
    if (ctx->progress_cb && *ctx->progress_cb) {
        (*ctx->progress_cb)(static_cast<int64_t>(dlnow), static_cast<int64_t>(dltotal));
    }
    return 0;
}

#endif

} // namespace

std::string HttpClient::UrlEncode(const std::string& value) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0x0F]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

HttpResponse HttpClient::Get(
    const std::string& url,
    const std::vector<std::pair<std::string, std::string>>& headers,
    int timeout_ms) {
    HttpResponse res;

#ifdef _WIN32
    std::wstring wurl = Utf8ToWideLocal(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = _countof(path);

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        res.error = "Invalid URL";
        return res;
    }

    WinHttpHandle session(WinHttpOpen(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session.valid()) {
        res.error = "WinHttpOpen failed";
        return res;
    }

    WinHttpSetTimeouts(session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    WinHttpHandle connect(WinHttpConnect(session, uc.lpszHostName, uc.nPort, 0));
    if (!connect.valid()) {
        res.error = "WinHttpConnect failed";
        return res;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(WinHttpOpenRequest(
        connect, L"GET", uc.lpszUrlPath, nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.valid()) {
        res.error = "WinHttpOpenRequest failed";
        return res;
    }

    DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));

    std::wstring header_block = L"Accept: */*\r\nConnection: close\r\n";
    for (const auto& kv : headers) {
        header_block += Utf8ToWideLocal(kv.first + ": " + kv.second + "\r\n");
    }

    BOOL sent = WinHttpSendRequest(
        request,
        header_block.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : header_block.c_str(),
        static_cast<DWORD>(header_block.size()),
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent || !WinHttpReceiveResponse(request, nullptr)) {
        res.error = "WinHttp send/receive failed";
        return res;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    WinHttpQueryHeaders(
        request,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);
    res.status_code = static_cast<int>(status_code);

    wchar_t etag_buf[256]{};
    DWORD etag_bytes = sizeof(etag_buf);
    if (WinHttpQueryHeaders(
            request,
            WINHTTP_QUERY_ETAG,
            WINHTTP_HEADER_NAME_BY_INDEX,
            etag_buf, &etag_bytes, WINHTTP_NO_HEADER_INDEX)) {
        res.etag = TrimStr(WideToUtf8Local(std::wstring(etag_buf, etag_bytes / sizeof(wchar_t))));
    }

    std::string body;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(request, &avail) && avail > 0) {
        size_t old_size = body.size();
        body.resize(old_size + avail);
        DWORD read = 0;
        if (!WinHttpReadData(request, body.data() + old_size, avail, &read)) {
            res.error = "WinHttpReadData failed";
            return res;
        }
        body.resize(old_size + read);
        if (read == 0) break;
    }

    res.body = std::move(body);
    res.ok = (res.status_code >= 200 && res.status_code < 300);
    if (!res.ok && res.status_code != 304) {
        res.error = "HTTP status " + std::to_string(res.status_code);
    }
    return res;
#else
    EnsureCurlGlobalInit();
    CURL* curl = curl_easy_init();
    if (!curl) {
        res.error = "curl_easy_init failed";
        return res;
    }

    struct curl_slist* header_list = nullptr;
    header_list = curl_slist_append(header_list, "Accept: */*");
    header_list = curl_slist_append(header_list, "Connection: close");
    for (const auto& kv : headers) {
        std::string line = kv.first + ": " + kv.second;
        header_list = curl_slist_append(header_list, line.c_str());
    }

    std::string body;
    std::string etag;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kDefaultUserAgent);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, CurlHeaderCallback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &etag);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(timeout_ms));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeout_ms));

    CURLcode code = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_slist_free_all(header_list);
    curl_easy_cleanup(curl);

    if (code != CURLE_OK) {
        res.error = curl_easy_strerror(code);
        return res;
    }

    res.status_code = static_cast<int>(http_code);
    res.etag = std::move(etag);
    res.body = std::move(body);
    res.ok = (res.status_code >= 200 && res.status_code < 300);
    if (!res.ok && res.status_code != 304) {
        res.error = "HTTP status " + std::to_string(res.status_code);
    }
    return res;
#endif
}

DownloadResult HttpClient::DownloadFile(
    const std::string& url,
    const std::string& save_path,
    const std::vector<std::pair<std::string, std::string>>& headers,
    const std::function<void(int64_t downloaded, int64_t total)>& progress_cb,
    const std::atomic<bool>* cancel_flag,
    int timeout_ms) {
    DownloadResult res;

    fs::path target = Utf8Path(save_path);
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
    }

    std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        res.error = "Cannot open destination file for writing";
        return res;
    }

#ifdef _WIN32
    std::wstring wurl = Utf8ToWideLocal(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[4096]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = _countof(path);

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        res.error = "Invalid download URL";
        return res;
    }

    WinHttpHandle session(WinHttpOpen(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) StockBar/1.3",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session.valid()) {
        res.error = "WinHttpOpen failed";
        return res;
    }

    WinHttpSetTimeouts(session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    WinHttpHandle connect(WinHttpConnect(session, uc.lpszHostName, uc.nPort, 0));
    if (!connect.valid()) {
        res.error = "WinHttpConnect failed";
        return res;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(WinHttpOpenRequest(
        connect, L"GET", uc.lpszUrlPath, nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.valid()) {
        res.error = "WinHttpOpenRequest failed";
        return res;
    }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    std::wstring header_block = L"Accept: */*\r\n";
    for (const auto& kv : headers) {
        header_block += Utf8ToWideLocal(kv.first + ": " + kv.second + "\r\n");
    }

    if (!WinHttpSendRequest(request, header_block.c_str(), static_cast<DWORD>(header_block.size()),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        res.error = "Download connection failed";
        return res;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);
    res.status_code = static_cast<int>(status_code);
    if (res.status_code < 200 || res.status_code >= 300) {
        res.error = "HTTP status " + std::to_string(res.status_code);
        return res;
    }

    int64_t total_len = -1;
    wchar_t cl_buf[64]{};
    DWORD cl_bytes = sizeof(cl_buf);
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, cl_buf, &cl_bytes, WINHTTP_NO_HEADER_INDEX)) {
        try {
            total_len = std::stoll(std::wstring(cl_buf, cl_bytes / sizeof(wchar_t)));
        } catch (...) {
            total_len = -1;
        }
    }

    char chunk[16384];
    int64_t downloaded = 0;
    while (true) {
        if (cancel_flag && cancel_flag->load()) {
            res.cancelled = true;
            res.error = "Download cancelled";
            ofs.close();
            fs::remove(target, ec);
            return res;
        }
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk, sizeof(chunk), &read)) {
            res.error = "WinHttpReadData failed";
            ofs.close();
            fs::remove(target, ec);
            return res;
        }
        if (read == 0) break;
        ofs.write(chunk, static_cast<std::streamsize>(read));
        if (!ofs.good()) {
            res.error = "Disk write failed";
            ofs.close();
            fs::remove(target, ec);
            return res;
        }
        downloaded += static_cast<int64_t>(read);
        if (progress_cb) progress_cb(downloaded, total_len);
    }

    ofs.flush();
    ofs.close();
    res.bytes_written = downloaded;
    res.ok = true;
    return res;
#else
    EnsureCurlGlobalInit();
    CURL* curl = curl_easy_init();
    if (!curl) {
        res.error = "curl_easy_init failed";
        return res;
    }

    struct curl_slist* header_list = nullptr;
    header_list = curl_slist_append(header_list, "Accept: */*");
    for (const auto& kv : headers) {
        std::string line = kv.first + ": " + kv.second;
        header_list = curl_slist_append(header_list, line.c_str());
    }

    CurlDownloadCtx ctx;
    ctx.ofs = &ofs;
    ctx.progress_cb = progress_cb ? &progress_cb : nullptr;
    ctx.cancel_flag = cancel_flag;

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kDefaultUserAgent);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlFileWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, CurlProgressCallback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(timeout_ms));
    // 低速超时保护（连续 25 秒低于 1KB/s 视为断网超时，大文件慢网不会误杀）
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 25L);

    CURLcode code = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_slist_free_all(header_list);
    curl_easy_cleanup(curl);
    ofs.flush();
    ofs.close();

    res.status_code = static_cast<int>(http_code);
    res.bytes_written = ctx.written;
    if (ctx.cancelled) {
        res.cancelled = true;
        res.error = "Download cancelled";
        fs::remove(target, ec);
        return res;
    }
    if (code != CURLE_OK) {
        res.error = curl_easy_strerror(code);
        fs::remove(target, ec);
        return res;
    }
    if (res.status_code < 200 || res.status_code >= 300) {
        res.error = "HTTP status " + std::to_string(res.status_code);
        fs::remove(target, ec);
        return res;
    }
    res.ok = true;
    return res;
#endif
}

} // namespace stockdeepin
