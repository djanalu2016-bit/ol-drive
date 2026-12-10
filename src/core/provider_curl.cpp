// Ol Drive - proveedor por libcurl: FTP/FTPS, SFTP y WebDAV (codigo propio).
#include "provider_curl.h"
#include <curl/curl.h>
#include <algorithm>
#include <cstring>
#include <ctime>

namespace oldrive {

// ---------- utilidades ----------
static std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.' || c == '_' || c == '~' || c == '/')
            out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

static std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
    size_t i = 0; while (i < s.size() && s[i] == ' ') i++;
    return s.substr(i);
}

// "a/b/c" -> "c"; quita barras finales
static std::string baseName(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    auto pos = p.find_last_of('/');
    return pos == std::string::npos ? p : p.substr(pos + 1);
}
static std::string parentPath(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    auto pos = p.find_last_of('/');
    if (pos == std::string::npos || pos == 0) return "/";
    return p.substr(0, pos);
}
static std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty() || a == "/") return "/" + b;
    return a.back() == '/' ? a + b : a + "/" + b;
}

static int64_t parseMtime(const std::string& ymdhms) {  // YYYYMMDDHHMMSS (MLSD)
    if (ymdhms.size() < 14) return 0;
    std::tm t{};
    t.tm_year = std::stoi(ymdhms.substr(0, 4)) - 1900;
    t.tm_mon = std::stoi(ymdhms.substr(4, 2)) - 1;
    t.tm_mday = std::stoi(ymdhms.substr(6, 2));
    t.tm_hour = std::stoi(ymdhms.substr(8, 2));
    t.tm_min = std::stoi(ymdhms.substr(10, 2));
    t.tm_sec = std::stoi(ymdhms.substr(12, 2));
#ifdef _WIN32
    return _mkgmtime(&t);
#else
    return timegm(&t);
#endif
}

static int64_t parseHttpDate(const std::string& s) {  // "Wed, 21 Oct 2015 07:28:00 GMT"
    static const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
    if (s.size() < 29) return 0;
    std::tm t{};
    t.tm_mday = std::stoi(s.substr(5, 2));
    auto mp = std::strstr(months, s.substr(8, 3).c_str());
    if (!mp) return 0;
    t.tm_mon = int((mp - months) / 3);
    t.tm_year = std::stoi(s.substr(12, 4)) - 1900;
    t.tm_hour = std::stoi(s.substr(17, 2));
    t.tm_min = std::stoi(s.substr(20, 2));
    t.tm_sec = std::stoi(s.substr(23, 2));
#ifdef _WIN32
    return _mkgmtime(&t);
#else
    return timegm(&t);
#endif
}

struct Sink { std::string data; };
static size_t sinkWrite(char* p, size_t sz, size_t nm, void* ud) {
    auto* s = static_cast<Sink*>(ud);
    s->data.append(p, sz * nm);
    return sz * nm;
}
struct Src { const std::string* data; size_t pos = 0; };
static size_t srcRead(char* p, size_t sz, size_t nm, void* ud) {
    auto* s = static_cast<Src*>(ud);
    size_t want = sz * nm, left = s->data->size() - s->pos;
    size_t n = want < left ? want : left;
    if (n) { memcpy(p, s->data->data() + s->pos, n); s->pos += n; }
    return n;
}

// ---------- proveedor ----------
class CurlProvider : public Provider {
public:
    explicit CurlProvider(const DriveConfig& cfg) : cfg_(cfg) {
        curl_ = curl_easy_init();
    }
    ~CurlProvider() override { if (curl_) curl_easy_cleanup(curl_); }

    std::string accountLabel() override { return cfg_.user + "@" + cfg_.host; }

    bool test(std::string& error) override {
        std::vector<Entry> e;
        return list(cfg_.remotePath.empty() ? "/" : cfg_.remotePath, e, error);
    }

    bool list(const std::string& path, std::vector<Entry>& out, std::string& error) override {
        out.clear();
        if (cfg_.type == "webdav") return listDav(path, out, error);
        std::string body;
        // MLSD primero (FTP moderno); si falla, LIST; SFTP usa listado largo
        if (cfg_.type == "ftp") {
            if (!runList(path, "MLSD", body, error)) {
                error.clear();
                if (!runList(path, "LIST", body, error)) return false;
                return parseUnixList(body, out);
            }
            return parseMlsd(body, out);
        }
        // sftp: libcurl devuelve listado estilo "ls -l"
        if (!runList(path, nullptr, body, error)) return false;
        return parseUnixList(body, out);
    }

    bool stat(const std::string& path, Entry& out, std::string& error) override {
        std::vector<Entry> items;
        if (!list(parentPath(path), items, error)) return false;
        std::string want = baseName(path);
        for (auto& e : items) if (e.name == want) { out = e; return true; }
        error = "No existe: " + path;
        return false;
    }

    bool read(const std::string& path, uint64_t offset, size_t size,
              std::string& out, std::string& error) override {
        Sink sink;
        curl_easy_reset(curl_);
        commonOpts(urlFor(path, false));
        std::string range = std::to_string(offset) + "-" +
            (size ? std::to_string(offset + size - 1) : std::string());
        curl_easy_setopt(curl_, CURLOPT_RANGE, range.c_str());
        curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, sinkWrite);
        curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &sink);
        if (!perform(error)) return false;
        out = std::move(sink.data);
        return true;
    }

    bool write(const std::string& path, const std::string& data, std::string& error) override {
        Src src{&data, 0};
        Sink sink;  // consumir la respuesta (p. ej. la pagina 201 de WebDAV)
        curl_easy_reset(curl_);
        commonOpts(urlFor(path, false));
        curl_easy_setopt(curl_, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(curl_, CURLOPT_READFUNCTION, srcRead);
        curl_easy_setopt(curl_, CURLOPT_READDATA, &src);
        curl_easy_setopt(curl_, CURLOPT_INFILESIZE_LARGE, (curl_off_t)data.size());
        curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, sinkWrite);
        curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &sink);
        return perform(error);
    }

    bool mkdir(const std::string& path, std::string& error) override {
        if (cfg_.type == "webdav") return davMethod("MKCOL", path, nullptr, error);
        return quote(std::string("MKD ") + rawPath(path), error);
    }
    bool remove(const std::string& path, std::string& error) override {
        if (cfg_.type == "webdav") return davMethod("DELETE", path, nullptr, error);
        return quote(std::string(cfg_.type == "sftp" ? "rm " : "DELE ") + rawPath(path), error);
    }
    bool rmdir(const std::string& path, std::string& error) override {
        if (cfg_.type == "webdav") return davMethod("DELETE", path, nullptr, error);
        return quote(std::string(cfg_.type == "sftp" ? "rmdir " : "RMD ") + rawPath(path), error);
    }
    bool move(const std::string& from, const std::string& to, std::string& error) override {
        if (cfg_.type == "webdav") {
            std::string dest = base_ + urlEncode(to);
            return davMethod("MOVE", from, dest.c_str(), error);
        }
        if (cfg_.type == "sftp")
            return quote(std::string("rename \"") + rawPath(from) + "\" \"" + rawPath(to) + "\"", error);
        // FTP: RNFR + RNTO (la URL apunta a la raiz: el archivo ya no existe tras RNTO)
        curl_easy_reset(curl_);
        commonOpts(urlFor("/", true));
        curl_easy_setopt(curl_, CURLOPT_NOBODY, 1L);
        struct curl_slist* q = nullptr;
        q = curl_slist_append(q, (std::string("RNFR ") + rawPath(from)).c_str());
        q = curl_slist_append(q, (std::string("RNTO ") + rawPath(to)).c_str());
        curl_easy_setopt(curl_, CURLOPT_QUOTE, q);
        bool ok = perform(error);
        curl_slist_free_all(q);
        return ok;
    }

private:
    DriveConfig cfg_;
    CURL* curl_ = nullptr;
    std::string base_;  // esquema://host[:puerto]

    std::string rawPath(const std::string& path) const { return path; }

    std::string urlFor(const std::string& path, bool dir) {
        ensureBase();
        std::string u = base_ + urlEncode(path);
        if (dir && u.back() != '/') u += '/';
        return u;
    }

    void commonOpts(const std::string& url) {
        curl_easy_setopt(curl_, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 30L);
        curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 300L);
        curl_easy_setopt(curl_, CURLOPT_USERAGENT, "OlDrive/1.0");
        curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYPEER, cfg_.verifyCert ? 1L : 0L);
        curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYHOST, cfg_.verifyCert ? 2L : 0L);
        if (!cfg_.user.empty()) {
            curl_easy_setopt(curl_, CURLOPT_USERNAME, cfg_.user.c_str());
            curl_easy_setopt(curl_, CURLOPT_PASSWORD, cfg_.password.c_str());
        }
        if (cfg_.type == "ftp" && cfg_.tls)
            curl_easy_setopt(curl_, CURLOPT_USE_SSL, (long)CURLUSESSL_ALL);
        if (cfg_.type == "sftp") {
            if (!cfg_.sshKeyFile.empty()) {
                curl_easy_setopt(curl_, CURLOPT_SSH_AUTH_TYPES, (long)(CURLSSH_AUTH_PUBLICKEY | CURLSSH_AUTH_PASSWORD));
                curl_easy_setopt(curl_, CURLOPT_SSH_PRIVATE_KEYFILE, cfg_.sshKeyFile.c_str());
            }
            if (!cfg_.sshFingerprint.empty())
                curl_easy_setopt(curl_, CURLOPT_SSH_HOST_PUBLIC_KEY_SHA256, cfg_.sshFingerprint.c_str());
        }
    }

    bool perform(std::string& error) {
        CURLcode rc = curl_easy_perform(curl_);
        if (rc != CURLE_OK) { error = curl_easy_strerror(rc); return false; }
        return true;
    }

    void ensureBase() {
        if (!base_.empty()) return;
        std::string scheme =
            cfg_.type == "sftp" ? "sftp://" :
            cfg_.type == "ftp" ? "ftp://" :
            (cfg_.type == "webdav" && cfg_.host.rfind("http", 0) == 0) ? "" : "https://";
        if (scheme.empty()) {
            base_ = cfg_.host;
            if (cfg_.port > 0) {
                // URL completa: agregar el puerto a la autoridad si no tiene
                auto schemeEnd = base_.find("://");
                if (schemeEnd != std::string::npos) {
                    auto authEnd = base_.find('/', schemeEnd + 3);
                    std::string auth = base_.substr(schemeEnd + 3, authEnd == std::string::npos ? std::string::npos : authEnd - schemeEnd - 3);
                    if (auth.find(':') == std::string::npos && auth.find('@') == std::string::npos)
                        base_.insert(authEnd == std::string::npos ? base_.size() : authEnd, ":" + std::to_string(cfg_.port));
                }
            }
        } else {
            base_ = scheme + cfg_.host;
            if (cfg_.port > 0) base_ += ":" + std::to_string(cfg_.port);
        }
        while (base_.size() > 1 && base_.back() == '/') base_.pop_back();
    }

    bool runList(const std::string& path, const char* method, std::string& body, std::string& error) {
        ensureBase();
        Sink sink;
        curl_easy_reset(curl_);
        commonOpts(urlFor(path, true));
        curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, sinkWrite);
        curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &sink);
        struct curl_slist* q = nullptr;
        if (method) {
            q = curl_slist_append(q, method);
            curl_easy_setopt(curl_, CURLOPT_CUSTOMREQUEST, method);
            (void)q;
        }
        bool ok = perform(error);
        body = std::move(sink.data);
        return ok;
    }

    bool quote(const std::string& cmd, std::string& error) {
        ensureBase();
        curl_easy_reset(curl_);
        commonOpts(urlFor("/", true));
        curl_easy_setopt(curl_, CURLOPT_NOBODY, 1L);
        struct curl_slist* q = nullptr;
        q = curl_slist_append(q, cmd.c_str());
        curl_easy_setopt(curl_, CURLOPT_QUOTE, q);
        bool ok = perform(error);
        curl_slist_free_all(q);
        return ok;
    }

    // ---------- parseo MLSD ----------
    bool parseMlsd(const std::string& body, std::vector<Entry>& out) {
        size_t i = 0;
        while (i < body.size()) {
            auto eol = body.find('\n', i);
            std::string line = body.substr(i, eol == std::string::npos ? std::string::npos : eol - i);
            i = eol == std::string::npos ? body.size() : eol + 1;
            line = trim(line);
            if (line.empty()) continue;
            auto sp = line.find(' ');
            if (sp == std::string::npos) continue;
            std::string facts = line.substr(0, sp), name = line.substr(sp + 1);
            Entry e; e.name = name;
            for (auto& fact : split(facts, ';')) {
                auto eq = fact.find('=');
                if (eq == std::string::npos) continue;
                auto k = fact.substr(0, eq), v = fact.substr(eq + 1);
                std::transform(k.begin(), k.end(), k.begin(), ::tolower);
                if (k == "type") e.isDir = (v == "dir" || v == "cdir" || v == "pdir");
                else if (k == "size") e.size = std::stoll(v);
                else if (k == "modify") e.mtime = parseMtime(v);
            }
            if (e.name != "." && e.name != "..") out.push_back(e);
        }
        return true;
    }

    // ---------- parseo "ls -l" (LIST / SFTP) ----------
    bool parseUnixList(const std::string& body, std::vector<Entry>& out) {
        size_t i = 0;
        while (i < body.size()) {
            auto eol = body.find('\n', i);
            std::string line = body.substr(i, eol == std::string::npos ? std::string::npos : eol - i);
            i = eol == std::string::npos ? body.size() : eol + 1;
            line = trim(line);
            if (line.empty()) continue;
            if (line[0] != 'd' && line[0] != '-') continue;  // enlaces y ruidos fuera
            // campos: permisos n user group size mes dia hora|año nombre
            std::vector<std::string> f = split(line, ' ', true);
            if (f.size() < 9) continue;
            Entry e;
            e.isDir = line[0] == 'd';
            try { e.size = std::stoll(f[4]); } catch (...) { e.size = 0; }
            e.name = f[8];
            for (size_t k = 9; k < f.size(); k++) e.name += " " + f[k];
            if (e.name != "." && e.name != "..") out.push_back(e);
        }
        return true;
    }

    static std::vector<std::string> split(const std::string& s, char sep, bool squash = false) {
        std::vector<std::string> out;
        std::string cur;
        for (char c : s) {
            if (c == sep) {
                if (!cur.empty() || !squash) out.push_back(cur);
                cur.clear();
            } else cur += c;
        }
        if (!cur.empty() || !squash) out.push_back(cur);
        return out;
    }

    // ---------- WebDAV ----------
    bool davMethod(const char* method, const std::string& path, const char* dest, std::string& error) {
        ensureBase();
        Sink sink;  // consumir el cuerpo: si queda sin leer envenena la conexion reutilizada
        curl_easy_reset(curl_);
        commonOpts(urlFor(path, false));
        curl_easy_setopt(curl_, CURLOPT_CUSTOMREQUEST, method);
        curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, sinkWrite);
        curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &sink);
        struct curl_slist* h = nullptr;
        if (dest) {
            h = curl_slist_append(h, (std::string("Destination: ") + dest).c_str());
            curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, h);
        }
        bool ok = perform(error);
        if (h) curl_slist_free_all(h);
        if (ok) {
            long code = 0; curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &code);
            if (code >= 400) { error = "El servidor respondio " + std::to_string(code); return false; }
        }
        return ok;
    }

    bool listDav(const std::string& path, std::vector<Entry>& out, std::string& error) {
        ensureBase();
        static const char* BODY =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<propfind xmlns=\"DAV:\"><prop>"
            "<displayname/><resourcetype/><getcontentlength/><getlastmodified/>"
            "</prop></propfind>";
        Sink sink;
        Src src{nullptr, 0};
        std::string body = BODY;
        src.data = &body;
        curl_easy_reset(curl_);
        commonOpts(urlFor(path, true));
        curl_easy_setopt(curl_, CURLOPT_CUSTOMREQUEST, "PROPFIND");
        curl_easy_setopt(curl_, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(curl_, CURLOPT_READFUNCTION, srcRead);
        curl_easy_setopt(curl_, CURLOPT_READDATA, &src);
        curl_easy_setopt(curl_, CURLOPT_INFILESIZE_LARGE, (curl_off_t)body.size());
        struct curl_slist* h = nullptr;
        h = curl_slist_append(h, "Depth: 1");
        h = curl_slist_append(h, "Content-Type: application/xml; charset=utf-8");
        curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, h);
        curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, sinkWrite);
        curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &sink);
        bool ok = perform(error);
        curl_slist_free_all(h);
        if (!ok) return false;
        long code = 0; curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &code);
        if (code >= 400) { error = "El servidor respondio " + std::to_string(code); return false; }
        return parseMultistatus(sink.data, path, out);
    }

    // Mini-lector de multistatus (sin biblioteca XML: etiquetas con/sin prefijo)
    static std::string tagValue(const std::string& xml, const std::string& tag) {
        // busca <xx:tag> o <tag> ... </xx:tag>
        for (int variant = 0; variant < 2; variant++) {
            size_t p = 0;
            while (true) {
                p = xml.find("<", p);
                if (p == std::string::npos) break;
                size_t nameStart = p + 1;
                size_t nameEnd = xml.find_first_of("> \t\r\n", nameStart);
                if (nameEnd == std::string::npos) break;
                std::string full = xml.substr(nameStart, nameEnd - nameStart);
                std::string local = full;
                auto colon = full.find(':');
                if (colon != std::string::npos) local = full.substr(colon + 1);
                if (local == tag) {
                    size_t gt = xml.find('>', nameStart);
                    if (gt == std::string::npos) break;
                    if (xml[gt - 1] == '/') { p = gt + 1; continue; }  // <tag/>
                    size_t close = xml.find("</", gt);
                    if (close == std::string::npos) break;
                    return xml.substr(gt + 1, close - gt - 1);
                }
                p = nameEnd;
            }
        }
        return std::string();
    }

    bool parseMultistatus(const std::string& xml, const std::string& reqPath, std::vector<Entry>& out) {
        size_t p = 0;
        std::string normReq = reqPath;
        if (!normReq.empty() && normReq.back() != '/') normReq += '/';
        while (true) {
            size_t rs = xml.find("<D:response", p);
            size_t off = 11;
            if (rs == std::string::npos) { rs = xml.find("<response", p); off = 9; }
            if (rs == std::string::npos) break;
            size_t re = xml.find("</D:response>", rs);
            size_t offEnd = 13;
            if (re == std::string::npos) { re = xml.find("</response>", rs); offEnd = 11; }
            if (re == std::string::npos) break;
            std::string block = xml.substr(rs, re + offEnd - rs);
            p = re + offEnd;
            (void)off;
            Entry e;
            std::string href = tagValue(block, "href");
            std::string rt = tagValue(block, "resourcetype");
            e.isDir = rt.find("collection") != std::string::npos;
            std::string name = tagValue(block, "displayname");
            if (name.empty()) {  // sin displayname: usar la cola del href
                std::string h = href;
                while (h.size() > 1 && h.back() == '/') h.pop_back();
                name = baseName(h);
            }
            // decodificar %XX del nombre
            e.name = pctDecode(name);
            std::string len = tagValue(block, "getcontentlength");
            if (!len.empty()) { try { e.size = std::stoll(len); } catch (...) {} }
            std::string lm = tagValue(block, "getlastmodified");
            if (!lm.empty()) e.mtime = parseHttpDate(lm);
            // saltar el recurso pedido mismo (el href del padre)
            std::string dec = pctDecode(href);
            if (!dec.empty()) {
                std::string d = dec;
                if (d.back() != '/' && e.isDir) d += '/';
                if (d.size() >= normReq.size() &&
                    d.compare(d.size() - normReq.size(), normReq.size(), normReq) == 0)
                    continue;
            }
            if (!e.name.empty() && e.name != "." && e.name != "..") out.push_back(e);
        }
        return true;
    }

    static std::string pctDecode(const std::string& s) {
        std::string out;
        for (size_t i = 0; i < s.size(); i++) {
            if (s[i] == '%' && i + 2 < s.size()) {
                auto hv = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    return -1;
                };
                int a = hv(s[i + 1]), b = hv(s[i + 2]);
                if (a >= 0 && b >= 0) { out += (char)((a << 4) | b); i += 2; continue; }
            }
            out += s[i];
        }
        return out;
    }
};

std::unique_ptr<Provider> makeCurlProvider(const DriveConfig& cfg) {
    if (cfg.type != "ftp" && cfg.type != "sftp" && cfg.type != "webdav") return nullptr;
    auto p = std::make_unique<CurlProvider>(cfg);
    // construir base_ de inmediato para que los errores de config salgan pronto
    return p;
}

}  // namespace oldrive
