// Ol Drive - interfaz de proveedores de nube (codigo propio, Ol Producciones).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace oldrive {

struct Entry {
    std::string name;   // nombre visible del archivo o carpeta
    bool isDir = false;
    int64_t size = 0;
    int64_t mtime = 0;  // epoch segundos, 0 si el servidor no lo da
};

// Un proveedor maneja UNA cuenta conectada (ilimitadas por tipo).
class Provider {
public:
    virtual ~Provider() = default;
    // Valida credenciales y resuelve la carpeta remota inicial.
    virtual bool test(std::string& error) = 0;
    // Nombre de la cuenta para mostrar (email, usuario@host, etc.).
    virtual std::string accountLabel() = 0;
    virtual bool list(const std::string& path, std::vector<Entry>& out, std::string& error) = 0;
    virtual bool stat(const std::string& path, Entry& out, std::string& error) = 0;
    // Lee un bloque; devuelve menos de `size` al final del archivo.
    virtual bool read(const std::string& path, uint64_t offset, size_t size,
                      std::string& out, std::string& error) = 0;
    // Sube el archivo completo (los archivos se arman en memoria y se suben al cerrar).
    virtual bool write(const std::string& path, const std::string& data, std::string& error) = 0;
    virtual bool mkdir(const std::string& path, std::string& error) = 0;
    virtual bool remove(const std::string& path, std::string& error) = 0;
    virtual bool rmdir(const std::string& path, std::string& error) = 0;
    virtual bool move(const std::string& from, const std::string& to, std::string& error) = 0;
    // Enlace publico de solo lectura (Google Drive / Dropbox). Por defecto: no soportado.
    virtual bool shareLink(const std::string& /*path*/, std::string& /*url*/, std::string& error) {
        error = "Esta nube no permite crear enlaces.";
        return false;
    }
};

}  // namespace oldrive
