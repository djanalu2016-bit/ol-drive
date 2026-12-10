// Ol Producciones Drive - trae las nubes que Ana ya tenia en Ol Producciones Nube.
// La app anterior guardaba sus cuentas en %APPDATA%\Ol Producciones Nube\cuentas.dat,
// cifradas con DPAPI del usuario. Aqui se leen y se pasan al formato de Ol Producciones Drive.
#include "config.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#endif

namespace oldrive {

#ifdef _WIN32

static bool leerCifrado(const std::wstring& ruta, std::string& salida) {
    HANDLE f = CreateFileW(ruta.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER tam;
    if (!GetFileSizeEx(f, &tam) || tam.QuadPart <= 0 || tam.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(f);
        return false;
    }
    std::vector<BYTE> datos(static_cast<size_t>(tam.QuadPart));
    DWORD leidos = 0;
    BOOL ok = ReadFile(f, datos.data(), static_cast<DWORD>(datos.size()), &leidos, nullptr);
    CloseHandle(f);
    if (!ok || leidos != datos.size()) return false;

    DATA_BLOB in{leidos, datos.data()};
    DATA_BLOB out{0, nullptr};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)) return false;
    salida.assign(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return true;
}

static std::wstring carpetaNube() {
    wchar_t* appdata = nullptr;
    size_t n = 0;
    std::wstring ruta;
    if (_wdupenv_s(&appdata, &n, L"APPDATA") == 0 && appdata) {
        ruta = appdata;
        free(appdata);
    }
    return ruta;
}

static void partirUrl(const std::string& url, std::string& host, int& puerto, bool& tls) {
    host = url;
    puerto = 0;
    tls = false;
    size_t pos = host.find("://");
    std::string esquema;
    if (pos != std::string::npos) {
        esquema = host.substr(0, pos);
        host = host.substr(pos + 3);
    }
    for (auto& c : esquema) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (esquema == "ftps" || esquema == "https") tls = true;
    size_t barra = host.find('/');
    if (barra != std::string::npos) host = host.substr(0, barra);
    size_t dos = host.find(':');
    if (dos != std::string::npos) {
        try { puerto = std::stoi(host.substr(dos + 1)); } catch (...) { puerto = 0; }
        host = host.substr(0, dos);
    }
}

ImportResult importarDeNube(std::vector<DriveConfig>& drives) {
    ImportResult r;
    std::wstring base = carpetaNube();
    if (base.empty()) { r.detalle = "no se encontro la carpeta de la app anterior"; return r; }
    std::wstring ruta = base + L"\\Ol Producciones Nube\\cuentas.dat";
    if (GetFileAttributesW(ruta.c_str()) == INVALID_FILE_ATTRIBUTES) {
        r.detalle = "la app anterior no dejo cuentas guardadas";
        return r;
    }
    std::string texto;
    if (!leerCifrado(ruta, texto)) {
        r.detalle = "no se pudieron leer las cuentas de la app anterior";
        return r;
    }

    nlohmann::json lista;
    try {
        lista = nlohmann::json::parse(texto);
    } catch (...) {
        r.detalle = "el archivo de la app anterior no se entiende";
        return r;
    }
    if (!lista.is_array()) { r.detalle = "el archivo de la app anterior no tiene la forma esperada"; return r; }

    for (auto& a : lista) {
        r.total++;
        std::string proveedor = a.value("Provider", std::string());
        std::string etiqueta = a.value("Label", std::string());
        std::string tipo;
        if (proveedor == "Dropbox") tipo = "dropbox";
        else if (proveedor == "Google Drive") tipo = "gdrive";
        else if (proveedor == "FTP") tipo = "ftp";
        else if (proveedor == "SFTP") tipo = "sftp";
        else if (proveedor == "WebDAV") tipo = "webdav";
        else { r.omitidas++; continue; }  // OneDrive y otros que esta version no maneja

        DriveConfig d;
        d.id = newId();
        d.type = tipo;
        d.name = proveedor + (etiqueta.empty() ? "" : " - " + etiqueta) + " (importada)";
        d.accountLabel = etiqueta;

        if (tipo == "dropbox" || tipo == "gdrive") {
            d.refreshToken = a.value("Refresh", std::string());
            if (d.refreshToken.empty()) { r.omitidas++; continue; }  // hay que volver a entrar con la cuenta
        } else {
            std::string url = a.value("Url", std::string());
            if (url.empty()) { r.omitidas++; continue; }
            bool tls = false;
            int puerto = 0;
            partirUrl(url, d.host, puerto, tls);
            d.port = puerto;
            d.user = a.value("User", std::string());
            d.password = a.value("Pass", std::string());
            if (tipo == "ftp" && tls) { d.type = "ftps"; d.tls = true; }
            if (tipo == "webdav" && d.host.find("://") == std::string::npos)
                d.host = std::string(tls ? "https://" : "http://") + d.host;
        }
        d.remotePath = "/";
        d.enabled = false;  // importada: no se monta sola hasta que Ana la pruebe

        bool repetida = false;
        for (auto& x : drives)
            if (x.type == d.type && x.host == d.host && x.user == d.user &&
                x.accountLabel == d.accountLabel) repetida = true;
        if (repetida) { r.omitidas++; continue; }

        drives.push_back(d);
        r.importadas++;
    }

    // Letras de unidad libres, de la Z hacia abajo, sin pisar las que ya hay.
    char letra = 'Z';
    for (auto& d : drives) {
        if (!d.letter.empty()) continue;
        while (true) {
            bool usada = false;
            for (auto& x : drives)
                if (!x.letter.empty() && x.id != d.id && x.letter[0] == letra) usada = true;
            if (!usada && letra >= 'D') { d.letter = std::string(1, letra--); break; }
            if (letra <= 'D') { d.letter = "Z"; break; }
            letra--;
        }
    }
    return r;
}

#else

ImportResult importarDeNube(std::vector<DriveConfig>&) {
    ImportResult r;
    r.detalle = "solo en Windows";
    return r;
}

#endif

}  // namespace oldrive
