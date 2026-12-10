// Ol Drive - envoltorio minimo de libcurl para HTTPS/REST (codigo propio).
#pragma once
#include <map>
#include <string>

namespace oldrive {

struct HttpResponse {
    long code = 0;
    std::map<std::string, std::string> headers;  // claves en minuscula
    std::string body;
    std::string error;  // vacio si la transferencia funciono (aunque el codigo sea 4xx)
};

class Http {
public:
    Http();
    ~Http();
    Http(const Http&) = delete;
    Http& operator=(const Http&) = delete;

    void setBearer(const std::string& token);
    void setHeader(const std::string& name, const std::string& value);
    void setVerifyPeer(bool v);
    void setTimeout(long seconds);

    HttpResponse request(const std::string& method, const std::string& url,
                         const std::string& body = std::string(),
                         const std::string& contentType = std::string());
    HttpResponse get(const std::string& url) { return request("GET", url); }
    HttpResponse post(const std::string& url, const std::string& body,
                      const std::string& contentType) { return request("POST", url, body, contentType); }
    // GET con rango de bytes (para lectura por bloques).
    HttpResponse getRange(const std::string& url, uint64_t offset, uint64_t size);

private:
    void* curl_ = nullptr;               // CURL*
    std::string bearer_;
    std::map<std::string, std::string> extraHeaders_;
    bool verifyPeer_ = true;
    long timeout_ = 120;
};

}  // namespace oldrive
