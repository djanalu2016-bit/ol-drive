// Ol Drive - configuracion de unidades (codigo propio).
#include "config.h"
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#include <sddl.h>
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace oldrive {

// ---------- base64 ----------
static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::string base64Encode(const std::string& in) {
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        size_t rem = in.size() - i;
        unsigned a = (unsigned char)in[i];
        unsigned b = rem > 1 ? (unsigned char)in[i + 1] : 0;
        unsigned c = rem > 2 ? (unsigned char)in[i + 2] : 0;
        unsigned t = (a << 16) | (b << 8) | c;
        out += B64[(t >> 18) & 63];
        out += B64[(t >> 12) & 63];
        out += rem > 1 ? B64[(t >> 6) & 63] : '=';
        out += rem > 2 ? B64[t & 63] : '=';
    }
    return out;
}

std::string base64Decode(const std::string& in) {
    auto val = [](char ch) -> int {
        const char* p = B64;
        for (int i = 0; i < 64; i++) if (p[i] == ch) return i;
        return -1;
    };
    std::string out;
    int acc = 0, bits = 0;
    for (char ch : in) {
        if (ch == '=' || ch == '\r' || ch == '\n' || ch == ' ') continue;
        int v = val(ch);
        if (v < 0) continue;
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out += (char)((acc >> bits) & 0xFF); }
    }
    return out;
}

std::string base64UrlEncode(const std::string& in) {
    std::string s = base64Encode(in);
    for (auto& ch : s) { if (ch == '+') ch = '-'; else if (ch == '/') ch = '_'; }
    while (!s.empty() && s.back() == '=') s.pop_back();
    return s;
}

// ---------- cifrado de secretos ----------
#ifdef _WIN32
std::string protectSecret(const std::string& plain) {
    DATA_BLOB in{ (DWORD)plain.size(), (BYTE*)plain.data() }, out{};
    if (!CryptProtectData(&in, L"OlDrive", nullptr, nullptr, nullptr, CRYPTPROTECT_LOCAL_MACHINE, &out))
        return std::string();
    std::string blob((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return "dpapi:" + base64Encode(blob);
}
bool unprotectSecret(const std::string& blob, std::string& plain) {
    if (blob.rfind("dpapi:", 0) != 0) { plain = blob; return true; }  // valor viejo en claro
    std::string raw = base64Decode(blob.substr(6));
    DATA_BLOB in{ (DWORD)raw.size(), (BYTE*)raw.data() }, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)) return false;
    plain.assign((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}
#else
// Solo para pruebas en Linux: ofuscacion, NO seguridad.
std::string protectSecret(const std::string& plain) { return "obf:" + base64Encode(plain); }
bool unprotectSecret(const std::string& blob, std::string& plain) {
    if (blob.rfind("obf:", 0) == 0) { plain = base64Decode(blob.substr(4)); return true; }
    if (blob.rfind("dpapi:", 0) == 0) return false;
    plain = blob; return true;
}
#endif

// ---------- rutas ----------
std::string configDir() {
#ifdef _WIN32
    char* pd = nullptr; size_t n = 0;
    _dupenv_s(&pd, &n, "ProgramData");
    std::string base = pd ? pd : "C:\\ProgramData";
    if (pd) free(pd);
    std::string dir = base + "\\OlDrive";
    DWORD attr = GetFileAttributesA(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        CreateDirectoryA(dir.c_str(), nullptr);
        // restringir a SYSTEM y Administradores: DACL explicita
        // (el servicio corre como SYSTEM; el panel como administrador)
        // SDDL: solo SYSTEM y BA con control total, sin herencia
        PSECURITY_DESCRIPTOR psd = nullptr;
        ConvertStringSecurityDescriptorToSecurityDescriptorA(
            "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)", SDDL_REVISION_1, &psd, nullptr);
        if (psd) { SetFileSecurityA(dir.c_str(), DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, psd); LocalFree(psd); }
    }
    return dir;
#else
    std::string dir = "/tmp/oldrive-testdata";
    mkdir(dir.c_str(), 0700);
    return dir;
#endif
}

std::string configFile() {
#ifdef _WIN32
    return configDir() + "\\drives.json";
#else
    return configDir() + "/drives.json";
#endif
}

std::string newId() {
    std::random_device rd;
    std::mt19937_64 g(rd());
    std::ostringstream os;
    os << std::hex << g() << g();
    return os.str();
}

// ---------- JSON ----------
nlohmann::json toJson(const DriveConfig& d, bool withSecrets) {
    nlohmann::json j;
    j["id"] = d.id; j["name"] = d.name; j["type"] = d.type;
    j["host"] = d.host; j["port"] = d.port; j["user"] = d.user;
    if (withSecrets) {
        j["password"] = protectSecret(d.password);
        j["refreshToken"] = protectSecret(d.refreshToken);
    }
    j["remotePath"] = d.remotePath; j["letter"] = d.letter;
    j["tls"] = d.tls; j["verifyCert"] = d.verifyCert;
    j["sshKeyFile"] = d.sshKeyFile; j["sshFingerprint"] = d.sshFingerprint;
    j["accountLabel"] = d.accountLabel;
    j["readCacheMB"] = d.readCacheMB; j["writeBufferMB"] = d.writeBufferMB;
    j["enabled"] = d.enabled;
    return j;
}

DriveConfig fromJson(const nlohmann::json& j) {
    DriveConfig d;
    auto s = [&](const char* k) { return j.value(k, std::string()); };
    d.id = s("id"); d.name = s("name"); d.type = s("type");
    d.host = s("host"); d.port = j.value("port", 0); d.user = s("user");
    unprotectSecret(s("password"), d.password);
    unprotectSecret(s("refreshToken"), d.refreshToken);
    d.remotePath = j.value("remotePath", std::string("/"));
    d.letter = s("letter");
    d.tls = j.value("tls", false); d.verifyCert = j.value("verifyCert", true);
    d.sshKeyFile = s("sshKeyFile"); d.sshFingerprint = s("sshFingerprint");
    d.accountLabel = s("accountLabel");
    d.readCacheMB = j.value("readCacheMB", 32);
    d.writeBufferMB = j.value("writeBufferMB", 256);
    d.enabled = j.value("enabled", true);
    return d;
}

bool loadConfig(std::vector<DriveConfig>& out, std::string& error) {
    out.clear();
    std::ifstream f(configFile(), std::ios::binary);
    if (!f) { return true; }  // sin archivo = sin unidades
    try {
        auto j = nlohmann::json::parse(f);
        for (auto& e : j.at("drives")) out.push_back(fromJson(e));
        return true;
    } catch (const std::exception& ex) {
        error = std::string("No se pudo leer la configuracion: ") + ex.what();
        return false;
    }
}

bool saveConfig(const std::vector<DriveConfig>& drives, std::string& error) {
    try {
        nlohmann::json j;
        j["drives"] = nlohmann::json::array();
        for (auto& d : drives) j["drives"].push_back(toJson(d, true));
        std::string tmp = configFile() + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) { error = "No se pudo escribir la configuracion."; return false; }
            f << j.dump(2);
        }
#ifdef _WIN32
        MoveFileExA(tmp.c_str(), configFile().c_str(), MOVEFILE_REPLACE_EXISTING);
#else
        std::rename(tmp.c_str(), configFile().c_str());
#endif
        return true;
    } catch (const std::exception& ex) {
        error = std::string("No se pudo guardar la configuracion: ") + ex.what();
        return false;
    }
}

}  // namespace oldrive
