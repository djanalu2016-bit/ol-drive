// Ol Drive - configuracion de unidades (ProgramData, claves cifradas con DPAPI en Windows).
#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace oldrive {

struct DriveConfig {
    std::string id;            // identificador interno estable
    std::string name;          // nombre visible de la unidad
    std::string type;          // "ftp", "sftp", "webdav", "dropbox", "gdrive"
    std::string host;          // servidor (ftp/sftp) o URL completa (webdav)
    int port = 0;              // 0 = puerto por defecto
    std::string user;
    std::string password;      // en claro solo en memoria
    std::string remotePath = "/";
    std::string letter;        // "Z" (sin dos puntos)
    bool tls = false;          // FTP: TLS explicito (FTPS)
    bool verifyCert = true;    // FTPS/WebDAV/SFTP: validar certificado del servidor
    std::string sshKeyFile;    // SFTP: clave privada opcional
    std::string sshFingerprint;// SFTP: huella SHA256 base64 opcional
    // OAuth (dropbox/gdrive): cada unidad guarda SU cuenta (ilimitadas por proveedor)
    std::string refreshToken;
    std::string accountLabel;  // email o nombre de la cuenta conectada
    int readCacheMB = 32;      // RAM para lectura anticipada (0 = ninguna)
    int writeBufferMB = 256;   // maximo de un archivo que se escribe (RAM)
    bool enabled = true;
};

std::string configDir();    // C:\ProgramData\OlDrive (Windows) o ./testdata (pruebas)
std::string configFile();   // configDir() + "\\drives.json"

std::string newId();

// Trae las cuentas que quedaron en Ol Producciones Nube (%APPDATA%\Ol Producciones Nube\cuentas.dat).
struct ImportResult {
    int total = 0;
    int importadas = 0;
    int omitidas = 0;
    std::string detalle;
};
ImportResult importarDeNube(std::vector<DriveConfig>& drives);
bool loadConfig(std::vector<DriveConfig>& out, std::string& error);
bool saveConfig(const std::vector<DriveConfig>& drives, std::string& error);

nlohmann::json toJson(const DriveConfig& d, bool withSecrets);
DriveConfig fromJson(const nlohmann::json& j);

// Cifrado de secretos: DPAPI ambito equipo en Windows; ofuscacion solo para pruebas.
std::string protectSecret(const std::string& plain);
bool unprotectSecret(const std::string& blob, std::string& plain);

std::string base64Encode(const std::string& in);
std::string base64Decode(const std::string& in);
std::string base64UrlEncode(const std::string& in);

}  // namespace oldrive
