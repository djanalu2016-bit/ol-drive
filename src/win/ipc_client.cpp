// Ol Drive - cliente de la tuberia del servicio.
#include "ipc_client.h"
#include "ipc.h"
#ifdef _WIN32
#include <windows.h>

namespace oldrive {

bool ipcRequest(const nlohmann::json& request, nlohmann::json& response, std::string& error) {
    HANDLE h = CreateFileW(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        error = "El servicio Ol Drive no esta corriendo.";
        return false;
    }
    std::string s = request.dump();
    uint32_t len = (uint32_t)s.size();
    DWORD w = 0;
    if (!WriteFile(h, &len, 4, &w, nullptr) || !WriteFile(h, s.data(), len, &w, nullptr)) {
        error = "No se pudo escribir al servicio.";
        CloseHandle(h);
        return false;
    }
    FlushFileBuffers(h);
    uint32_t rlen = 0; DWORD got = 0;
    if (!ReadFile(h, &rlen, 4, &got, nullptr) || got != 4 || rlen > 16 * 1024 * 1024) {
        error = "Respuesta invalida del servicio.";
        CloseHandle(h);
        return false;
    }
    std::string buf(rlen, '\0');
    size_t off = 0;
    while (off < rlen) {
        if (!ReadFile(h, &buf[off], rlen - (DWORD)off, &got, nullptr)) {
            error = "No se pudo leer la respuesta del servicio.";
            CloseHandle(h);
            return false;
        }
        off += got;
    }
    CloseHandle(h);
    try { response = nlohmann::json::parse(buf); return true; }
    catch (...) { error = "Respuesta invalida del servicio."; return false; }
}

bool serviceRunning() {
    nlohmann::json resp;
    std::string err;
    return ipcRequest({{"op", "ping"}}, resp, err) && resp.value("ok", false);
}

}  // namespace oldrive
#endif  // _WIN32
