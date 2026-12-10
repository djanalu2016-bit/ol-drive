// Ol Drive - pruebas del nucleo contra servidores locales (FTP y WebDAV).
// Uso: oldrive_selftest ftp|sftp|webdav
#include "../src/core/provider.h"
#include "../src/core/provider_curl.h"
#include "../src/core/config.h"
#include "../src/core/vfs.h"
#include <ctime>
#include <cstdio>
#include <cstring>
#include <string>

using namespace oldrive;

static int failures = 0;
static void check(bool ok, const char* what, const std::string& detail = "") {
    std::printf("%s %s%s%s\n", ok ? "PASS" : "FALLO", what, detail.empty() ? "" : " - ", detail.c_str());
    if (!ok) failures++;
}

static bool has(const std::vector<Entry>& v, const std::string& name, bool dir) {
    for (auto& e : v) if (e.name == name && e.isDir == dir) return true;
    return false;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "uso: %s ftp|webdav [host puerto usuario clave]\n", argv[0]); return 2; }
    DriveConfig cfg;
    cfg.type = argv[1];
    cfg.host = argc > 2 ? argv[2] : "127.0.0.1";
    cfg.port = argc > 3 ? std::stoi(argv[3]) : 0;
    cfg.user = argc > 4 ? argv[4] : "";
    cfg.password = argc > 5 ? argv[5] : "";
    cfg.remotePath = "/";
    cfg.verifyCert = false;  // servidores locales de prueba
    cfg.letter = "T";
    cfg.name = "Pruebas";
    cfg.id = "t1";

    auto prov = makeCurlProvider(cfg);
    if (!prov) { std::fprintf(stderr, "tipo no soportado\n"); return 2; }

    std::string err;
    err.clear(); check(prov->test(err), "conexion inicial", err);

    std::string dir = "/oldrive-pruebas";
    prov->rmdir(dir, err); err.clear();  // limpieza por si quedo de antes
    err.clear(); check(prov->mkdir(dir, err), "crear carpeta", err);
    err.clear(); check(prov->mkdir(dir + "/sub carpeta", err), "crear subcarpeta con espacio", err);

    // archivo pequeno con nombre UTF-8
    std::string f1 = dir + "/canción número 1.txt";
    std::string contenido = "Ol Producciones: prueba de escritura y lectura.\nSegunda línea.\n";
    err.clear(); check(prov->write(f1, contenido, err), "escribir archivo pequeno", err);

    std::vector<Entry> items;
    err.clear(); check(prov->list(dir, items, err), "listar carpeta", err);
    check(has(items, "canción número 1.txt", false), "nombre UTF-8 aparece al listar");
    check(has(items, "sub carpeta", true), "subcarpeta aparece como carpeta");

    Entry st;
    err.clear(); check(prov->stat(f1, st, err), "stat del archivo", err);
    check(st.size == (int64_t)contenido.size(), "tamano correcto", std::to_string(st.size));

    std::string out;
    err.clear(); check(prov->read(f1, 0, 1 << 20, out, err), "leer completo", err);
    check(out == contenido, "contenido identico");
    err.clear(); check(prov->read(f1, 4, 12, out, err), "leer bloque (rango)", err);
    check(out == contenido.substr(4, 12), "bloque correcto", out);

    // archivo de 3 MB (camino de memoria grande)
    std::string big(3 * 1024 * 1024, '\0');
    for (size_t i = 0; i < big.size(); i++) big[i] = (char)(i * 31 % 251);
    std::string f2 = dir + "/grande.bin";
    err.clear(); check(prov->write(f2, big, err), "escribir 3 MB", err);
    err.clear(); check(prov->read(f2, 1500000, 100000, out, err), "leer bloque de 3 MB", err);
    check(out == big.substr(1500000, 100000), "bloque de 3 MB correcto");

    std::string f1b = dir + "/sub carpeta/movido.txt";
    err.clear(); check(prov->move(f1, f1b, err), "mover/renombrar", err);
    err.clear(); check(prov->read(f1b, 0, 1 << 20, out, err), "leer el archivo movido", err);
    check(out == contenido, "contenido tras mover");

    err.clear(); check(prov->remove(f1b, err), "borrar archivo", err);
    err.clear(); check(prov->remove(f2, err), "borrar grande", err);
    err.clear(); check(prov->rmdir(dir + "/sub carpeta", err), "borrar subcarpeta", err);
    err.clear(); check(prov->rmdir(dir, err), "borrar carpeta", err);
    err.clear(); check(prov->list(dir, items, err) == false, "la carpeta ya no existe");

    // ---------- VFS: cache de lectura + escritura en memoria ----------
    {
        auto prov2 = makeCurlProvider(cfg);
        VirtualDrive vfs(cfg, std::move(prov2));
        std::string vd = "/oldrv-vfs-" + std::to_string(::time(nullptr));
        err.clear(); check(vfs.mkdir(vd, err), "vfs mkdir", err);

        std::string vf = vd + "/armado.txt";
        err.clear(); check(vfs.openWrite(vf, true, err), "vfs abrir escritura", err);
        std::string parte1 = "primera parte ", parte2 = "y segunda";
        err.clear(); check(vfs.writeAt(vf, 0, parte1, err), "vfs escribir al inicio", err);
        err.clear(); check(vfs.writeAt(vf, parte1.size(), parte2, err), "vfs escribir al final", err);
        err.clear(); check(vfs.closeWrite(vf, err), "vfs cerrar y subir", err);
        err.clear(); check(vfs.read(vf, 0, 1 << 20, out, err), "vfs leer lo subido", err);
        check(out == parte1 + parte2, "vfs contenido correcto", out);
        err.clear(); check(vfs.read(vf, 0, 1 << 20, out, err), "vfs leer de nuevo (cache)", err);
        check(out == parte1 + parte2, "vfs cache da lo mismo");

        std::vector<Entry> vitems;
        err.clear(); check(vfs.list(vd, vitems, err), "vfs listar", err);
        check(has(vitems, "armado.txt", false), "vfs lista contiene el archivo");

        // escritura abortada: no debe existir el archivo
        std::string vab = vd + "/abortado.txt";
        err.clear(); check(vfs.openWrite(vab, true, err), "vfs abrir para abortar", err);
        err.clear(); check(vfs.writeAt(vab, 0, "basura", err), "vfs escribir para abortar", err);
        vfs.abortWrite(vab);
        Entry tmp;
        err.clear(); check(!vfs.stat(vab, tmp, err), "vfs archivo abortado no existe");

        // setSize: recortar y cerrar
        std::string vr = vd + "/recorte.txt";
        err.clear(); check(vfs.openWrite(vr, true, err), "vfs abrir recorte", err);
        err.clear(); check(vfs.writeAt(vr, 0, "0123456789", err), "vfs escribir 10", err);
        err.clear(); check(vfs.setSize(vr, 5, err), "vfs recortar a 5", err);
        err.clear(); check(vfs.closeWrite(vr, err), "vfs cerrar recorte", err);
        err.clear(); check(vfs.read(vr, 0, 1 << 20, out, err), "vfs leer recortado", err);
        check(out == "01234", "vfs recorte correcto", out);

        err.clear(); check(vfs.remove(vf, err), "vfs borrar armado", err);
        err.clear(); check(vfs.remove(vr, err), "vfs borrar recorte", err);
        err.clear(); check(vfs.rmdir(vd, err), "vfs borrar carpeta", err);
    }

    // config: ida y vuelta JSON
    std::vector<DriveConfig> cfgs{cfg};
    std::string e2;
    check(saveConfig(cfgs, e2), "guardar config", e2);
    std::vector<DriveConfig> back;
    check(loadConfig(back, e2) && back.size() == 1, "cargar config", e2);
    if (back.size() == 1) {
        check(back[0].host == cfg.host && back[0].user == cfg.user &&
              back[0].password == cfg.password && back[0].type == cfg.type, "config conserva campos");
    }

    std::printf(failures ? "\nRESULTADO: %d FALLOS\n" : "\nRESULTADO: TODO BIEN\n", failures);
    return failures ? 1 : 0;
}
