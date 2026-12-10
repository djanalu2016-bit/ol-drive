// Ol Drive - proveedores con OAuth: Google Drive y Dropbox (codigo propio).
#include "cloud.h"
#include "http.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <random>
#include <cstring>
#include <ctime>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <openssl/sha.h>

namespace oldrive {

using nlohmann::json;

// ---------- claves OAuth (fuera del repo) ----------
OAuthKeys loadKeys(std::string& error) {
    OAuthKeys k;
    std::string inConfig = configDir();
#ifdef _WIN32
    inConfig += "\\oldrive-keys.json";
#else
    inConfig += "/oldrive-keys.json";
#endif
    const char* candidates[] = {
        "oldrive-keys.json",
        inConfig.c_str(),
#ifdef _WIN32
        "..\\oldrive-keys.json",
#else
        "../oldrive-keys.json",
#endif
    };
    for (auto* path : candidates) {
        std::ifstream f(path, std::ios::binary);
        if (!f) continue;
        try {
            auto j = json::parse(f);
            k.googleClientId = j.value("google_client_id", std::string());
            k.googleClientSecret = j.value("google_client_secret", std::string());
            k.dropboxClientId = j.value("dropbox_client_id", std::string());
            k.loaded = true;
            return k;
        } catch (const std::exception& e) {
            error = std::string("oldrive-keys.json invalido: ") + e.what();
            return k;
        }
    }
    error = "Falta oldrive-keys.json (IDs de cliente OAuth de Ol Producciones).";
    return k;
}

// ---------- PKCE ----------
std::string pkceVerifier() {
    std::random_device rd;
    std::mt19937_64 g(rd());
    std::string raw(64, '\0');
    for (size_t i = 0; i < raw.size(); i += 8) {
        uint64_t v = g();
        memcpy(&raw[i], &v, 8);
    }
    return base64UrlEncode(raw);
}
std::string pkceChallenge(const std::string& verifier) {
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256((const unsigned char*)verifier.data(), verifier.size(), digest);
    return base64UrlEncode(std::string((char*)digest, SHA256_DIGEST_LENGTH));
}

static std::string formEncode(const std::vector<std::pair<std::string, std::string>>& fields) {
    auto esc = [](const std::string& s) {
        static const char* hex = "0123456789ABCDEF";
        std::string o;
        for (unsigned char c : s) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                c == '-' || c == '.' || c == '_' || c == '~') o += (char)c;
            else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
        }
        return o;
    };
    std::string out;
    for (auto& kv : fields) {
        if (!out.empty()) out += '&';
        out += esc(kv.first) + "=" + esc(kv.second);
    }
    return out;
}

std::string authUrlGoogle(const OAuthKeys& k, const std::string& redirectUri, const std::string& challenge, const std::string& state) {
    return "https://accounts.google.com/o/oauth2/v2/auth?" + formEncode({
        {"client_id", k.googleClientId},
        {"redirect_uri", redirectUri},
        {"response_type", "code"},
        {"scope", "https://www.googleapis.com/auth/drive"},
        {"access_type", "offline"},
        {"prompt", "consent"},
        {"code_challenge", challenge},
        {"code_challenge_method", "S256"},
        {"state", state},
    });
}
std::string authUrlDropbox(const OAuthKeys& k, const std::string& redirectUri, const std::string& challenge, const std::string& state) {
    return "https://www.dropbox.com/oauth2/authorize?" + formEncode({
        {"client_id", k.dropboxClientId},
        {"redirect_uri", redirectUri},
        {"response_type", "code"},
        {"token_access_type", "offline"},
        {"code_challenge", challenge},
        {"code_challenge_method", "S256"},
        {"state", state},
    });
}

static bool tokenPost(const std::string& url,
                      const std::vector<std::pair<std::string, std::string>>& fields,
                      std::string& refreshOut, std::string& accessOut, std::string& error) {
    Http h;
    auto r = h.post(url, formEncode(fields), "application/x-www-form-urlencoded");
    if (!r.error.empty()) { error = r.error; return false; }
    try {
        auto j = json::parse(r.body);
        if (r.code != 200) {
            error = j.value("error_description", j.value("error", std::string("OAuth fallo (") + std::to_string(r.code) + ")"));
            if (error.empty()) error = "OAuth fallo (" + std::to_string(r.code) + ")";
            return false;
        }
        accessOut = j.value("access_token", std::string());
        refreshOut = j.value("refresh_token", std::string());
        return !accessOut.empty();
    } catch (...) { error = "Respuesta OAuth invalida."; return false; }
}

bool exchangeCodeGoogle(const OAuthKeys& k, const std::string& code, const std::string& redirectUri,
                        const std::string& verifier, std::string& refreshOut, std::string& labelOut, std::string& error) {
    std::string access;
    std::vector<std::pair<std::string, std::string>> f = {
        {"client_id", k.googleClientId},
        {"code", code},
        {"redirect_uri", redirectUri},
        {"grant_type", "authorization_code"},
        {"code_verifier", verifier},
    };
    if (!k.googleClientSecret.empty()) f.push_back({"client_secret", k.googleClientSecret});
    if (!tokenPost("https://oauth2.googleapis.com/token", f, refreshOut, access, error)) return false;
    if (refreshOut.empty()) { error = "Google no devolvio token de actualizacion (repite el permiso)."; return false; }
    // etiqueta: email del usuario
    Http h; h.setBearer(access);
    auto r = h.get("https://www.googleapis.com/drive/v3/about?fields=user");
    try { labelOut = json::parse(r.body)["user"].value("emailAddress", std::string("Google Drive")); }
    catch (...) { labelOut = "Google Drive"; }
    return true;
}

bool exchangeCodeDropbox(const OAuthKeys& k, const std::string& code, const std::string& redirectUri,
                         const std::string& verifier, std::string& refreshOut, std::string& labelOut, std::string& error) {
    std::string access;
    if (!tokenPost("https://api.dropboxapi.com/oauth2/token", {
            {"client_id", k.dropboxClientId},
            {"code", code},
            {"redirect_uri", redirectUri},
            {"grant_type", "authorization_code"},
            {"code_verifier", verifier},
        }, refreshOut, access, error)) return false;
    Http h; h.setBearer(access);
    auto r = h.post("https://api.dropboxapi.com/2/users/get_current_account", "", "");
    try { labelOut = json::parse(r.body).value("email", std::string("Dropbox")); }
    catch (...) { labelOut = "Dropbox"; }
    return true;
}

// ---------- base con refresco de token ----------
class OAuthProvider : public Provider {
public:
    OAuthProvider(DriveConfig cfg, OAuthKeys keys) : cfg_(std::move(cfg)), keys_(std::move(keys)) {}
    std::string accountLabel() override { return cfg_.accountLabel.empty() ? "cuenta" : cfg_.accountLabel; }

protected:
    DriveConfig cfg_;
    OAuthKeys keys_;
    std::string access_;
    time_t accessExp_ = 0;

    virtual bool refreshTokens(std::string& error) = 0;

    // Ejecuta fn con token vigente; si el servidor dice 401, refresca y reintenta una vez.
    template <typename F> auto withToken(F&& fn) -> decltype(fn(std::string())) {
        std::string err;
        if (access_.empty() || time(nullptr) >= accessExp_) {
            if (!refreshTokens(err)) { decltype(fn(std::string())) r{}; r.error = err; return r; }
        }
        auto r = fn(access_);
        if (r.code == 401) {
            if (!refreshTokens(err)) { r.error = err; return r; }
            r = fn(access_);
        }
        return r;
    }
};

// ---------- Google Drive ----------
class GDriveProvider : public OAuthProvider {
public:
    using OAuthProvider::OAuthProvider;

    bool test(std::string& error) override {
        std::vector<Entry> e;
        return list(cfg_.remotePath.empty() ? "/" : cfg_.remotePath, e, error);
    }

    bool list(const std::string& path, std::vector<Entry>& out, std::string& error) override {
        out.clear();
        std::string id;
        if (!resolve(path, id, error)) return false;
        std::string page;
        while (true) {
            std::string url = "https://www.googleapis.com/drive/v3/files?supportsAllDrives=true&includeItemsFromAllDrives=true&pageSize=1000"
                "&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)"
                "&q=" + esc("'" + id + "' in parents and trashed = false") + (page.empty() ? "" : "&pageToken=" + page);
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok); return h.get(url);
            });
            if (!apiOk(r, error)) return false;
            try {
                auto j = json::parse(r.body);
                for (auto& f : j["files"]) out.push_back(fromApi(f));
                page = j.value("nextPageToken", std::string());
                if (page.empty()) return true;
            } catch (...) { error = "Respuesta de Google Drive invalida."; return false; }
        }
    }

    bool stat(const std::string& path, Entry& out, std::string& error) override {
        std::string id;
        if (!resolve(path, id, error)) return false;
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.get("https://www.googleapis.com/drive/v3/files/" + id +
                         "?fields=id,name,mimeType,size,modifiedTime&supportsAllDrives=true");
        });
        if (!apiOk(r, error)) return false;
        try { out = fromApi(json::parse(r.body)); return true; }
        catch (...) { error = "Respuesta de Google Drive invalida."; return false; }
    }

    bool read(const std::string& path, uint64_t offset, size_t size,
              std::string& out, std::string& error) override {
        std::string id;
        if (!resolve(path, id, error)) return false;
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.getRange("https://www.googleapis.com/drive/v3/files/" + id + "?alt=media", offset, size);
        });
        if (!apiOk(r, error)) return false;
        out = std::move(r.body);
        return true;
    }

    bool write(const std::string& path, const std::string& data, std::string& error) override {
        std::string id;
        bool exists = resolve(path, id, error);
        error.clear();
        if (exists) {
            // actualizar contenido
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok);
                return h.request("PATCH", "https://www.googleapis.com/upload/drive/v3/files/" + id +
                                 "?uploadType=media&supportsAllDrives=true", data, "application/octet-stream");
            });
            if (!apiOk(r, error)) return false;
        } else {
            // crear: multipart (metadatos + contenido)
            std::string parent;
            if (!resolve(parentPathOf(path), parent, error)) return false;
            std::string boundary = "oldrive7f3a9c1e";
            std::string meta = json({{"name", baseNameOf(path)}, {"parents", {parent}}}).dump();
            std::string body =
                "--" + boundary + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + meta +
                "\r\n--" + boundary + "\r\nContent-Type: application/octet-stream\r\n\r\n";
            std::string tail = "\r\n--" + boundary + "--";
            body.reserve(body.size() + data.size() + tail.size());
            body.append(data).append(tail);
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok); h.setTimeout(600);
                return h.post("https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&supportsAllDrives=true",
                              body, "multipart/related; boundary=" + boundary);
            });
            if (!apiOk(r, error)) return false;
        }
        idCache_.erase(norm(path));
        return true;
    }

    bool mkdir(const std::string& path, std::string& error) override {
        std::string parent;
        if (!resolve(parentPathOf(path), parent, error)) return false;
        json meta = {{"name", baseNameOf(path)},
                     {"mimeType", "application/vnd.google-apps.folder"},
                     {"parents", {parent}}};
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://www.googleapis.com/drive/v3/files?supportsAllDrives=true&fields=id",
                          meta.dump(), "application/json");
        });
        return apiOk(r, error);
    }

    bool remove(const std::string& path, std::string& error) override { return del(path, error); }
    bool rmdir(const std::string& path, std::string& error) override { return del(path, error); }

    bool move(const std::string& from, const std::string& to, std::string& error) override {
        std::string id, newParent;
        if (!resolve(from, id, error)) return false;
        if (!resolve(parentPathOf(to), newParent, error)) return false;
        std::string oldParent;
        if (!resolve(parentPathOf(from), oldParent, error)) return false;
        json patch = {{"name", baseNameOf(to)}};
        std::string url = "https://www.googleapis.com/drive/v3/files/" + id +
            "?addParents=" + newParent + "&removeParents=" + oldParent + "&supportsAllDrives=true&fields=id";
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.request("PATCH", url, patch.dump(), "application/json");
        });
        if (!apiOk(r, error)) return false;
        idCache_.clear();
        return true;
    }

protected:
    bool refreshTokens(std::string& error) override {
        std::string access, refresh = cfg_.refreshToken;
        std::vector<std::pair<std::string, std::string>> f = {
            {"client_id", keys_.googleClientId},
            {"refresh_token", refresh},
            {"grant_type", "refresh_token"},
        };
        if (!keys_.googleClientSecret.empty()) f.push_back({"client_secret", keys_.googleClientSecret});
        std::string newRefresh;
        if (!tokenPost("https://oauth2.googleapis.com/token", f, newRefresh, access, error)) return false;
        access_ = access; accessExp_ = time(nullptr) + 3300;
        return true;
    }

private:
    std::map<std::string, std::string> idCache_;  // path normalizado -> id

    static std::string esc(const std::string& s) {
        static const char* hex = "0123456789ABCDEF";
        std::string o;
        for (unsigned char c : s) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                c == '-' || c == '.' || c == '_' || c == '~') o += (char)c;
            else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
        }
        return o;
    }
    static std::string baseNameOf(const std::string& p) {
        std::string s = p; while (s.size() > 1 && s.back() == '/') s.pop_back();
        auto pos = s.find_last_of('/'); return pos == std::string::npos ? s : s.substr(pos + 1);
    }
    static std::string parentPathOf(const std::string& p) {
        std::string s = p; while (s.size() > 1 && s.back() == '/') s.pop_back();
        auto pos = s.find_last_of('/'); return (pos == std::string::npos || pos == 0) ? "/" : s.substr(0, pos);
    }
    static std::string norm(std::string p) { while (p.size() > 1 && p.back() == '/') p.pop_back(); return p; }

    static Entry fromApi(const json& f) {
        Entry e;
        e.name = f.value("name", std::string());
        e.isDir = f.value("mimeType", std::string()) == "application/vnd.google-apps.folder";
        std::string sz = f.value("size", std::string("0"));
        try { e.size = std::stoll(sz); } catch (...) { e.size = 0; }
        std::string mt = f.value("modifiedTime", std::string());  // RFC3339
        if (mt.size() >= 19) {
            std::tm t{};
            t.tm_year = std::stoi(mt.substr(0, 4)) - 1900;
            t.tm_mon = std::stoi(mt.substr(5, 2)) - 1;
            t.tm_mday = std::stoi(mt.substr(8, 2));
            t.tm_hour = std::stoi(mt.substr(11, 2));
            t.tm_min = std::stoi(mt.substr(14, 2));
            t.tm_sec = std::stoi(mt.substr(17, 2));
#ifdef _WIN32
            e.mtime = _mkgmtime(&t);
#else
            e.mtime = timegm(&t);
#endif
        }
        return e;
    }

    bool apiOk(const HttpResponse& r, std::string& error) {
        if (!r.error.empty()) { error = r.error; return false; }
        if (r.code >= 200 && r.code < 300) return true;
        try {
            auto j = json::parse(r.body);
            error = j["error"].value("message", std::string());
        } catch (...) {}
        if (error.empty()) error = "Google Drive respondio " + std::to_string(r.code);
        return false;
    }

    bool del(const std::string& path, std::string& error) {
        std::string id;
        if (!resolve(path, id, error)) return false;
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.request("DELETE", "https://www.googleapis.com/drive/v3/files/" + id + "?supportsAllDrives=true");
        });
        if (!apiOk(r, error)) return false;
        idCache_.erase(norm(path));
        return true;
    }

    // resuelve path -> id de archivo (raiz = "root"). cachea por segmento.
    bool resolve(const std::string& path, std::string& idOut, std::string& error) {
        std::string p = norm(path.empty() ? "/" : path);
        if (p == "/") { idOut = "root"; return true; }
        auto it = idCache_.find(p);
        if (it != idCache_.end()) { idOut = it->second; return true; }
        std::string cur = "root", curPath;
        size_t i = 1;
        while (i <= p.size()) {
            size_t slash = p.find('/', i);
            std::string seg = p.substr(i, slash == std::string::npos ? std::string::npos : slash - i);
            curPath += "/" + seg;
            std::string url = "https://www.googleapis.com/drive/v3/files?supportsAllDrives=true&includeItemsFromAllDrives=true&pageSize=10"
                "&fields=files(id,name,mimeType)&q=" +
                esc("'" + cur + "' in parents and name = '" + seg + "' and trashed = false");
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok); return h.get(url);
            });
            if (!apiOk(r, error)) return false;
            try {
                auto files = json::parse(r.body)["files"];
                if (files.empty()) { error = "No existe: " + p; return false; }
                cur = files[0].value("id", std::string());
                idCache_[curPath] = cur;
            } catch (...) { error = "Respuesta de Google Drive invalida."; return false; }
            if (slash == std::string::npos) break;
            i = slash + 1;
        }
        idOut = cur;
        return true;
    }

    bool shareLink(const std::string& path, std::string& url, std::string& error) override {
        std::string id;
        if (!resolve(path, id, error)) return false;
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://www.googleapis.com/drive/v3/files/" + id +
                              "/permissions?supportsAllDrives=true",
                          json({{"role", "reader"}, {"type", "anyone"}}).dump(),
                          "application/json");
        });
        if (!apiOk(r, error)) return false;
        auto r2 = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.get("https://www.googleapis.com/drive/v3/files/" + id +
                         "?fields=webViewLink&supportsAllDrives=true");
        });
        if (!apiOk(r2, error)) return false;
        try {
            url = json::parse(r2.body).value("webViewLink", std::string());
            if (url.empty()) { error = "Google Drive no devolvio enlace."; return false; }
            return true;
        } catch (...) { error = "Respuesta de Google Drive invalida."; return false; }
    }
};

// ---------- Dropbox ----------
class DropboxProvider : public OAuthProvider {
public:
    using OAuthProvider::OAuthProvider;

    bool test(std::string& error) override {
        std::vector<Entry> e;
        return list(cfg_.remotePath.empty() ? "/" : cfg_.remotePath, e, error);
    }

    static std::string dp(const std::string& p) {  // Dropbox: "" = raiz, "/a/b" resto
        return (p == "/" || p.empty()) ? std::string() : p;
    }

    bool list(const std::string& path, std::vector<Entry>& out, std::string& error) override {
        out.clear();
        json req = {{"path", dp(path)}, {"recursive", false}, {"limit", 2000}};
        std::string url = "https://api.dropboxapi.com/2/files/list_folder";
        while (true) {
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok);
                return h.post(url, req.dump(), "application/json");
            });
            if (!apiOk(r, error)) return false;
            try {
                auto j = json::parse(r.body);
                for (auto& e : j["entries"]) out.push_back(fromApi(e));
                if (!j.value("has_more", false)) return true;
                req = json{{"cursor", j["cursor"]}};
                url = "https://api.dropboxapi.com/2/files/list_folder/continue";
            } catch (...) { error = "Respuesta de Dropbox invalida."; return false; }
        }
    }

    bool stat(const std::string& path, Entry& out, std::string& error) override {
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://api.dropboxapi.com/2/files/get_metadata",
                          json({{"path", dp(path)}}).dump(), "application/json");
        });
        if (!apiOk(r, error)) return false;
        try { out = fromApi(json::parse(r.body)); return true; }
        catch (...) { error = "Respuesta de Dropbox invalida."; return false; }
    }

    bool read(const std::string& path, uint64_t offset, size_t size,
              std::string& out, std::string& error) override {
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            h.setHeader("Dropbox-API-Arg", json({{"path", dp(path)}}).dump());
            h.setHeader("Range", "bytes=" + std::to_string(offset) + "-" + std::to_string(offset + size - 1));
            return h.post("https://content.dropboxapi.com/2/files/download", "", "");
        });
        if (!apiOk(r, error)) return false;
        out = std::move(r.body);
        return true;
    }

    bool write(const std::string& path, const std::string& data, std::string& error) override {
        // sesion de subida por bloques de 8 MB (vale para cualquier tamano)
        const size_t CHUNK = 8 * 1024 * 1024;
        if (data.size() <= CHUNK) {
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok);
                h.setHeader("Dropbox-API-Arg", json({{"path", dp(path)}, {"mode", "overwrite"}, {"mute", true}}).dump());
                return h.post("https://content.dropboxapi.com/2/files/upload", data, "application/octet-stream");
            });
            return apiOk(r, error);
        }
        std::string session;
        {
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok);
                return h.post("https://content.dropboxapi.com/2/files/upload_session/start",
                              data.substr(0, CHUNK), "application/octet-stream");
            });
            if (!apiOk(r, error)) return false;
            try { session = json::parse(r.body)["session_id"]; } catch (...) { error = "Respuesta de Dropbox invalida."; return false; }
        }
        size_t off = CHUNK;
        while (data.size() - off > CHUNK) {
            auto r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok);
                h.setHeader("Dropbox-API-Arg", json({{"cursor", {{"session_id", session}, {"offset", off}}}}).dump());
                return h.post("https://content.dropboxapi.com/2/files/upload_session/append_v2",
                              data.substr(off, CHUNK), "application/octet-stream");
            });
            if (!apiOk(r, error)) return false;
            off += CHUNK;
        }
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok); h.setTimeout(600);
            h.setHeader("Dropbox-API-Arg", json({
                {"cursor", {{"session_id", session}, {"offset", off}}},
                {"commit", {{"path", dp(path)}, {"mode", "overwrite"}, {"mute", true}}}
            }).dump());
            return h.post("https://content.dropboxapi.com/2/files/upload_session/finish",
                          data.substr(off), "application/octet-stream");
        });
        return apiOk(r, error);
    }

    bool mkdir(const std::string& path, std::string& error) override {
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://api.dropboxapi.com/2/files/create_folder_v2",
                          json({{"path", dp(path)}, {"autorename", false}}).dump(), "application/json");
        });
        return apiOk(r, error);
    }
    bool remove(const std::string& path, std::string& error) override { return del(path, error); }
    bool rmdir(const std::string& path, std::string& error) override { return del(path, error); }
    bool move(const std::string& from, const std::string& to, std::string& error) override {
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://api.dropboxapi.com/2/files/move_v2",
                          json({{"from_path", dp(from)}, {"to_path", dp(to)}, {"autorename", false}}).dump(), "application/json");
        });
        return apiOk(r, error);
    }

protected:
    bool refreshTokens(std::string& error) override {
        std::string newRefresh, access;
        if (!tokenPost("https://api.dropboxapi.com/oauth2/token", {
                {"client_id", keys_.dropboxClientId},
                {"refresh_token", cfg_.refreshToken},
                {"grant_type", "refresh_token"},
            }, newRefresh, access, error)) return false;
        access_ = access; accessExp_ = time(nullptr) + 3300;
        return true;
    }

private:
    static Entry fromApi(const json& e) {
        Entry out;
        out.name = e.value("name", std::string());
        out.isDir = e.value(".tag", std::string()) == "folder";
        out.size = e.value("size", 0LL);
        std::string mt = e.value("client_modified", std::string());
        if (mt.size() >= 19) {
            std::tm t{};
            t.tm_year = std::stoi(mt.substr(0, 4)) - 1900;
            t.tm_mon = std::stoi(mt.substr(5, 2)) - 1;
            t.tm_mday = std::stoi(mt.substr(8, 2));
            t.tm_hour = std::stoi(mt.substr(11, 2));
            t.tm_min = std::stoi(mt.substr(14, 2));
            t.tm_sec = std::stoi(mt.substr(17, 2));
#ifdef _WIN32
            out.mtime = _mkgmtime(&t);
#else
            out.mtime = timegm(&t);
#endif
        }
        return out;
    }
    bool apiOk(const HttpResponse& r, std::string& error) {
        if (!r.error.empty()) { error = r.error; return false; }
        if (r.code >= 200 && r.code < 300) return true;
        try {
            auto j = json::parse(r.body);
            error = j.value("error_summary", std::string());
        } catch (...) {}
        if (error.empty()) error = "Dropbox respondio " + std::to_string(r.code);
        return false;
    }
    bool del(const std::string& path, std::string& error) {
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://api.dropboxapi.com/2/files/delete_v2",
                          json({{"path", dp(path)}}).dump(), "application/json");
        });
        return apiOk(r, error);
    }

    bool shareLink(const std::string& path, std::string& url, std::string& error) override {
        auto r = withToken([&](const std::string& tok) {
            Http h; h.setBearer(tok);
            return h.post("https://api.dropboxapi.com/2/sharing/create_shared_link_with_settings",
                          json({{"path", dp(path)},
                                {"settings", {{"requested_visibility", "public"}}}}).dump(),
                          "application/json");
        });
        if (r.code == 409) {  // ya existe un enlace: pedirlo
            r = withToken([&](const std::string& tok) {
                Http h; h.setBearer(tok);
                return h.post("https://api.dropboxapi.com/2/sharing/list_shared_links",
                              json({{"path", dp(path)}, {"direct_only", true}}).dump(),
                              "application/json");
            });
            if (!apiOk(r, error)) return false;
            try {
                auto links = json::parse(r.body)["links"];
                if (links.empty()) { error = "Dropbox no devolvio enlace."; return false; }
                url = links[0].value("url", std::string());
            } catch (...) { error = "Respuesta de Dropbox invalida."; return false; }
        } else {
            if (!apiOk(r, error)) return false;
            try { url = json::parse(r.body).value("url", std::string()); }
            catch (...) { error = "Respuesta de Dropbox invalida."; return false; }
        }
        if (url.empty()) { error = "Dropbox no devolvio enlace."; return false; }
        return true;
    }
};

std::unique_ptr<Provider> makeCloudProvider(const DriveConfig& cfg) {
    std::string err;
    OAuthKeys keys = loadKeys(err);
    if (!keys.loaded) return nullptr;
    if (cfg.type == "gdrive") return std::make_unique<GDriveProvider>(cfg, keys);
    if (cfg.type == "dropbox") return std::make_unique<DropboxProvider>(cfg, keys);
    return nullptr;
}

}  // namespace oldrive
