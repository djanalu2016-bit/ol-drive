// Ol Producciones Drive - actualizacion automatica: baja el instalador nuevo, lo verifica y lo lanza.
#include "updater.h"
#include "version.h"
#include "../core/http.h"

#include <windows.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <cstdio>
#include <string>
#include <nlohmann/json.hpp>

namespace oldrive {

static const char* kUrlVersion =
    "https://raw.githubusercontent.com/djanalu2016-bit/ol-drive/main/version-windows.json";

static std::string sha256Hex(const std::string& data) {
    std::string out;
    HCRYPTPROV prov = 0;
    if (!CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return out;
    HCRYPTHASH hash = 0;
    if (CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        if (CryptHashData(hash, reinterpret_cast<const BYTE*>(data.data()),
                          static_cast<DWORD>(data.size()), 0)) {
            BYTE buf[32];
            DWORD len = sizeof buf;
            if (CryptGetHashParam(hash, HP_HASHVAL, buf, &len, 0) && len == 32) {
                char hex[3];
                for (DWORD i = 0; i < len; ++i) {
                    sprintf_s(hex, sizeof hex, "%02x", buf[i]);
                    out += hex;
                }
            }
        }
        CryptDestroyHash(hash);
    }
    CryptReleaseContext(prov, 0);
    return out;
}

static bool parseVer(const std::string& s, int v[3]) {
    v[0] = v[1] = v[2] = 0;
    return sscanf_s(s.c_str(), "%d.%d.%d", &v[0], &v[1], &v[2]) >= 2;
}

Resultado BuscarActualizacion(UpdateInfo& info, std::string* detalle) {
    Http http;
    http.setTimeout(30);
    std::string url = std::string(kUrlVersion) + "?t=" + std::to_string(GetTickCount64());
    HttpResponse r = http.get(url);
    if (r.code != 200 || r.body.empty()) {
        if (detalle) *detalle = r.error.empty() ? ("codigo " + std::to_string(r.code)) : r.error;
        return Resultado::Error;
    }
    try {
        auto j = nlohmann::json::parse(r.body);
        info.name = j.value("versionName", std::string());
        info.url = j.value("installer_url", std::string());
        info.sha = j.value("sha256", std::string());
        info.notes = j.value("notas", std::string());
    } catch (...) {
        if (detalle) *detalle = "respuesta ilegible";
        return Resultado::Error;
    }
    if (info.name.empty() || info.url.empty() || info.sha.size() != 64) {
        if (detalle) *detalle = "el archivo de version esta incompleto";
        return Resultado::Error;
    }
    int nuevo[3] = {0, 0, 0};
    int actual[3] = {OLDRIVE_VERSION_MAJOR, OLDRIVE_VERSION_MINOR, OLDRIVE_VERSION_PATCH};
    if (!parseVer(info.name, nuevo)) return Resultado::Error;
    for (int i = 0; i < 3; ++i) {
        if (nuevo[i] > actual[i]) return Resultado::HayNueva;
        if (nuevo[i] < actual[i]) return Resultado::SinNovedad;
    }
    return Resultado::SinNovedad;
}

std::wstring DescargarVerificado(const UpdateInfo& info) {
    Http http;
    http.setTimeout(300);
    HttpResponse r = http.get(info.url);
    if (r.code != 200 || r.body.empty()) return std::wstring();
    if (sha256Hex(r.body) != info.sha) return std::wstring();  // no coincide: no se instala nada

    wchar_t tmp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, tmp)) return std::wstring();
    std::wstring path = std::wstring(tmp) + L"Instalar-Ol-Producciones-Drive-" +
                        std::wstring(info.name.begin(), info.name.end()) + L".exe";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return std::wstring();
    DWORD wrote = 0;
    BOOL ok = WriteFile(f, r.body.data(), static_cast<DWORD>(r.body.size()), &wrote, nullptr);
    CloseHandle(f);
    if (!ok || wrote != r.body.size()) {
        DeleteFileW(path.c_str());
        return std::wstring();
    }
    return path;
}

bool LanzarInstalador(const std::wstring& ruta) {
    HINSTANCE h = ShellExecuteW(nullptr, L"open", ruta.c_str(),
                                L"/SILENT /CLOSEAPPLICATIONS /NORESTART", nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(h) > 32;
}

}  // namespace oldrive
