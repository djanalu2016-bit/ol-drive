// Ol Drive - capa de sistema de archivos virtual sobre un proveedor (codigo propio).
#include "vfs.h"
#include <ctime>

namespace oldrive {

VirtualDrive::VirtualDrive(DriveConfig cfg, std::unique_ptr<Provider> prov)
    : cfg_(std::move(cfg)), prov_(std::move(prov)) {}

bool VirtualDrive::test(std::string& error) { return prov_->test(error); }
std::string VirtualDrive::accountLabel() { return prov_->accountLabel(); }

std::string VirtualDrive::parentOf(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    auto pos = p.find_last_of('/');
    return (pos == std::string::npos || pos == 0) ? "/" : p.substr(0, pos);
}

void VirtualDrive::invalidateDir(const std::string& path) {
    dirCache_.erase(parentOf(path));
    dirCache_.erase(path);
}

bool VirtualDrive::stat(const std::string& path, Entry& out, std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    auto w = writes_.find(path);
    if (w != writes_.end()) {
        // archivo abierto para escritura: reportar su estado en memoria
        Entry e; e.name = path.substr(path.find_last_of('/') + 1);
        e.isDir = false; e.size = (int64_t)w->second.data.size(); e.mtime = time(nullptr);
        out = e; return true;
    }
    return prov_->stat(path, out, error);
}

bool VirtualDrive::list(const std::string& path, std::vector<Entry>& out, std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = dirCache_.find(path);
    int64_t now = time(nullptr);
    if (it != dirCache_.end() && now - it->second.when < kDirTtlSec) {
        out = it->second.items;
        return true;
    }
    if (!prov_->list(path, out, error)) return false;
    // archivos abiertos para escritura aun no subidos aparecen tambien
    for (auto& kv : writes_) {
        if (parentOf(kv.first) == path) {
            Entry e; e.name = kv.first.substr(kv.first.find_last_of('/') + 1);
            e.size = (int64_t)kv.second.data.size(); e.mtime = now;
            bool found = false;
            for (auto& x : out) if (x.name == e.name) { x.size = e.size; x.mtime = e.mtime; found = true; }
            if (!found) out.push_back(e);
        }
    }
    dirCache_[path] = {out, now};
    return true;
}

bool VirtualDrive::read(const std::string& path, uint64_t offset, size_t size,
                        std::string& out, std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    auto w = writes_.find(path);
    if (w != writes_.end()) {  // leer de lo escrito en memoria
        if (offset >= w->second.data.size()) { out.clear(); return true; }
        size_t n = (std::min)(size, (size_t)(w->second.data.size() - offset));
        out = w->second.data.substr((size_t)offset, n);
        return true;
    }
    // ventana de lectura anticipada
    size_t window = (size_t)cfg_.readCacheMB * 1024 * 1024;
    auto& rw = readCache_[path];
    if (window > 0 && !rw.data.empty() && offset >= rw.offset &&
        offset + size <= rw.offset + rw.data.size()) {
        out = rw.data.substr((size_t)(offset - rw.offset), size);
        return true;
    }
    size_t want = (std::max)(size, (size_t)window);
    if (want == 0) want = size;
    if (!prov_->read(path, offset, want, out, error)) return false;
    if (window > 0 && out.size() <= window) rw = {offset, out};
    else rw = {0, std::string()};
    if (out.size() > size) out.resize(size);
    return true;
}

bool VirtualDrive::openWrite(const std::string& path, bool truncate, std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    auto& w = writes_[path];
    if (truncate) { w.data.clear(); }
    else if (w.data.empty() && !w.dirty) {
        // cargar contenido actual si existe (edicion sobre archivo existente)
        Entry e;
        std::string e2;
        if (prov_->stat(path, e, e2) && !e.isDir && e.size > 0) {
            uint64_t cap = (uint64_t)cfg_.writeBufferMB * 1024 * 1024;
            if ((uint64_t)e.size > cap) {
                error = "El archivo pasa del maximo de escritura (" +
                        std::to_string(cfg_.writeBufferMB) + " MB por unidad).";
                writes_.erase(path);
                return false;
            }
            if (!prov_->read(path, 0, (size_t)e.size, w.data, error)) {
                writes_.erase(path);
                return false;
            }
        }
    }
    w.dirty = true;
    return true;
}

bool VirtualDrive::writeAt(const std::string& path, uint64_t offset, const std::string& data, std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = writes_.find(path);
    if (it == writes_.end()) { error = "El archivo no esta abierto."; return false; }
    uint64_t cap = (uint64_t)cfg_.writeBufferMB * 1024 * 1024;
    if (offset + data.size() > cap) {
        error = "El archivo pasa del maximo de escritura (" +
                std::to_string(cfg_.writeBufferMB) + " MB por unidad).";
        return false;
    }
    auto& d = it->second.data;
    if (offset > d.size()) d.resize((size_t)offset, '\0');
    if (offset + data.size() > d.size()) d.resize((size_t)(offset + data.size()));
    memcpy(&d[(size_t)offset], data.data(), data.size());
    it->second.dirty = true;
    return true;
}

bool VirtualDrive::setSize(const std::string& path, uint64_t size, std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = writes_.find(path);
    if (it == writes_.end()) { error = "El archivo no esta abierto."; return false; }
    it->second.data.resize((size_t)size, '\0');
    it->second.dirty = true;
    return true;
}

bool VirtualDrive::closeWrite(const std::string& path, std::string& error) {
    std::string data;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = writes_.find(path);
        if (it == writes_.end()) return true;  // nada que subir
        if (!it->second.dirty) { writes_.erase(it); return true; }
        data = std::move(it->second.data);
        writes_.erase(it);
        invalidateDir(path);
    }
    return prov_->write(path, data, error);  // subir fuera del candado
}

void VirtualDrive::abortWrite(const std::string& path) {
    std::lock_guard<std::mutex> lk(mu_);
    writes_.erase(path);
}

bool VirtualDrive::mkdir(const std::string& path, std::string& error) {
    if (!prov_->mkdir(path, error)) return false;
    std::lock_guard<std::mutex> lk(mu_);
    invalidateDir(path);
    return true;
}
bool VirtualDrive::remove(const std::string& path, std::string& error) {
    if (!prov_->remove(path, error)) return false;
    std::lock_guard<std::mutex> lk(mu_);
    invalidateDir(path);
    readCache_.erase(path);
    return true;
}
bool VirtualDrive::rmdir(const std::string& path, std::string& error) {
    if (!prov_->rmdir(path, error)) return false;
    std::lock_guard<std::mutex> lk(mu_);
    invalidateDir(path);
    return true;
}
bool VirtualDrive::move(const std::string& from, const std::string& to, std::string& error) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        writes_.erase(from);  // si estaba abierto para escritura, se descarta
    }
    if (!prov_->move(from, to, error)) return false;
    std::lock_guard<std::mutex> lk(mu_);
    invalidateDir(from);
    invalidateDir(to);
    readCache_.erase(from);
    return true;
}

}  // namespace oldrive
