// Ol Drive - envoltorio minimo de libcurl para HTTPS/REST (codigo propio).
#include "http.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include <curl/curl.h>
#include <algorithm>
#include <cctype>

namespace oldrive {

static size_t writeBody(char* p, size_t sz, size_t nm, void* ud) {
    auto* s = static_cast<std::string*>(ud);
    s->append(p, sz * nm);
    return sz * nm;
}

struct HeaderCtx { HttpResponse* resp; };
static size_t writeHeader(char* p, size_t sz, size_t nm, void* ud) {
    auto* ctx = static_cast<HeaderCtx*>(ud);
    std::string line(p, sz * nm);
    auto pos = line.find(':');
    if (pos != std::string::npos) {
        std::string k = line.substr(0, pos);
        std::string v = line.substr(pos + 1);
        auto trim = [](std::string& s) {
            while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(s.begin());
            while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
        };
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return std::tolower(c); });
        trim(v);
        ctx->resp->headers[k] = v;
    }
    return sz * nm;
}

Http::Http() { curl_ = curl_easy_init(); }
Http::~Http() { if (curl_) curl_easy_cleanup(static_cast<CURL*>(curl_)); }

void Http::setBearer(const std::string& token) { bearer_ = token; }
void Http::setHeader(const std::string& name, const std::string& value) { extraHeaders_[name] = value; }
void Http::setVerifyPeer(bool v) { verifyPeer_ = v; }
void Http::setTimeout(long seconds) { timeout_ = seconds; }

HttpResponse Http::request(const std::string& method, const std::string& url,
                           const std::string& body, const std::string& contentType) {
    HttpResponse r;
    CURL* c = static_cast<CURL*>(curl_);
    if (!c) { r.error = "libcurl no disponible"; return r; }
    curl_easy_reset(c);
    struct curl_slist* hdrs = nullptr;
    if (!bearer_.empty()) hdrs = curl_slist_append(hdrs, ("Authorization: Bearer " + bearer_).c_str());
    for (auto& kv : extraHeaders_) hdrs = curl_slist_append(hdrs, (kv.first + ": " + kv.second).c_str());
    if (!contentType.empty()) hdrs = curl_slist_append(hdrs, ("Content-Type: " + contentType).c_str());

    HeaderCtx hctx{&r};
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, writeBody);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &r.body);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, writeHeader);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, &hctx);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, timeout_);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L);
#ifdef _WIN32
    // Sin esto, curl no encuentra los certificados en Windows y todo HTTPS falla.
    {
        wchar_t exe[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (n > 0) {
            std::wstring dir(exe, n);
            size_t barra = dir.find_last_of(L"\\/");
            if (barra != std::wstring::npos) {
                std::wstring ca = dir.substr(0, barra + 1) + L"cacert.pem";
                if (GetFileAttributesW(ca.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    static std::string caUtf8;
                    caUtf8.assign(ca.begin(), ca.end());
                    curl_easy_setopt(c, CURLOPT_CAINFO, caUtf8.c_str());
                }
            }
        }
    }
#endif
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, verifyPeer_ ? 1L : 0L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, verifyPeer_ ? 2L : 0L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "OlDrive/1.0");
    if (method == "POST" || method == "PUT" || method == "PATCH" || !body.empty()) {
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.data());
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body.size());
    }
    CURLcode rc = curl_easy_perform(c);
    if (hdrs) curl_slist_free_all(hdrs);
    if (rc != CURLE_OK) { r.error = curl_easy_strerror(rc); return r; }
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &r.code);
    return r;
}

HttpResponse Http::getRange(const std::string& url, uint64_t offset, uint64_t size) {
    std::string range = std::to_string(offset) + "-" + std::to_string(offset + size - 1);
    setHeader("Range", "bytes=" + range);
    HttpResponse r = request("GET", url);
    extraHeaders_.erase("Range");
    return r;
}

}  // namespace oldrive
