// Ol Drive - capa de sistema de archivos virtual sobre un proveedor (codigo propio).
// Sin cache en disco: lectura anticipada en RAM y escritura armada en RAM (se sube al cerrar).
#pragma once
#include "provider.h"
#include "config.h"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace oldrive {

class VirtualDrive {
public:
    VirtualDrive(DriveConfig cfg, std::unique_ptr<Provider> prov);

    const DriveConfig& config() const { return cfg_; }

    bool test(std::string& error);
    std::string accountLabel();

    bool stat(const std::string& path, Entry& out, std::string& error);
    bool list(const std::string& path, std::vector<Entry>& out, std::string& error);
    bool read(const std::string& path, uint64_t offset, size_t size,
              std::string& out, std::string& error);

    // Escritura: se acumula en memoria; closeWrite sube el archivo completo.
    bool openWrite(const std::string& path, bool truncate, std::string& error);
    bool writeAt(const std::string& path, uint64_t offset, const std::string& data, std::string& error);
    bool setSize(const std::string& path, uint64_t size, std::string& error);
    bool closeWrite(const std::string& path, std::string& error);
    void abortWrite(const std::string& path);

    bool mkdir(const std::string& path, std::string& error);
    bool remove(const std::string& path, std::string& error);
    bool rmdir(const std::string& path, std::string& error);
    bool move(const std::string& from, const std::string& to, std::string& error);

private:
    DriveConfig cfg_;
    std::unique_ptr<Provider> prov_;
    std::mutex mu_;

    // lectura anticipada: una ventana por archivo (tope readCacheMB por archivo)
    struct ReadWindow { uint64_t offset = 0; std::string data; };
    std::map<std::string, ReadWindow> readCache_;

    // archivos abiertos para escritura (en RAM)
    struct WriteBuf { std::string data; bool dirty = false; };
    std::map<std::string, WriteBuf> writes_;

    // listados con vida corta (unos segundos)
    struct DirCache { std::vector<Entry> items; int64_t when = 0; };
    std::map<std::string, DirCache> dirCache_;
    static constexpr int64_t kDirTtlSec = 4;

    void invalidateDir(const std::string& path);
    static std::string parentOf(const std::string& path);
};

}  // namespace oldrive
