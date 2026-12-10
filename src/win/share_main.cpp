// Ol Drive - "Compartir enlace": menu contextual del Explorador sobre archivos de una unidad Ol Drive.
// Uso: OlDriveShare.exe "Z:\carpeta\archivo.mp3"  ->  copia el enlace publico al portapapeles.
#include "ipc_client.h"
#ifdef _WIN32
#include <windows.h>
#include <string>
#include <vector>

namespace oldrive {

static void copyToClipboard(const std::wstring& text) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        memcpy(GlobalLock(h), text.c_str(), bytes);
        GlobalUnlock(h);
        SetClipboardData(CF_UNICODETEXT, h);
    }
    CloseClipboard();
}

static std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

}  // namespace oldrive

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmd, int) {
    using namespace oldrive;
    // quitar comillas
    std::wstring path = cmd;
    while (!path.empty() && (path.front() == L'"' || path.front() == L' ')) path.erase(path.begin());
    while (!path.empty() && (path.back() == L'"' || path.back() == L' ')) path.pop_back();
    if (path.size() < 3 || path[1] != L':') return 0;

    // letra -> unidad configurada
    wchar_t letter = (wchar_t)towupper(path[0]);
    nlohmann::json resp;
    std::string err;
    if (!ipcRequest({{"op", "list"}}, resp, err)) {
        MessageBoxW(nullptr, L"El servicio Ol Producciones Drive no esta corriendo.", L"Ol Producciones Drive", MB_ICONERROR);
        return 1;
    }
    std::string driveId, driveName;
    for (auto& d : resp.value("drives", nlohmann::json::array())) {
        std::string l = d.value("letter", std::string());
        if (!l.empty() && (wchar_t)towupper((wchar_t)l[0]) == letter) {
            driveId = d.value("id", std::string());
            driveName = d.value("name", std::string());
            break;
        }
    }
    if (driveId.empty()) return 0;  // no es una unidad Ol Producciones Drive

    // ruta relativa dentro de la nube
    std::wstring rel = path.substr(2);  // "\carpeta\archivo"
    for (auto& c : rel) if (c == L'\\') c = L'/';
    if (rel.empty() || rel == L"/") rel = L"/";

    nlohmann::json req = {{"op", "sharelink"}, {"id", driveId}, {"path", narrow(rel)}};
    if (!ipcRequest(req, resp, err) || !resp.value("ok", false)) {
        std::string e = resp.value("error", err);
        MessageBoxW(nullptr, std::wstring(e.begin(), e.end()).c_str(), L"Ol Producciones Drive", MB_ICONERROR);
        return 1;
    }
    std::string url = resp.value("url", std::string());
    copyToClipboard(std::wstring(url.begin(), url.end()));
    std::wstring msg = L"Enlace copiado al portapapeles:\n" + std::wstring(url.begin(), url.end());
    MessageBoxW(nullptr, msg.c_str(), L"Ol Producciones Drive", MB_ICONINFORMATION);
    return 0;
}
#endif  // _WIN32
