// Ol Drive - receptor local para OAuth (loopback, RFC 8252).
#include "oauth_loopback.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>

namespace oldrive {

static const char* kOkPage =
    "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
    "<!DOCTYPE html><html lang=\"es\"><head><meta charset=\"utf-8\">"
    "<title>Ol Producciones Drive</title></head><body>"
    "<h1>Cuenta conectada</h1>"
    "<p>Ya puedes cerrar esta ventana y volver a Ol Producciones Drive.</p>"
    "</body></html>";

LoopbackReceiver::~LoopbackReceiver() {
    if (listenSocket_) { closesocket((SOCKET)listenSocket_); listenSocket_ = nullptr; }
}

bool LoopbackReceiver::start(std::string& error) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { error = "No se pudo abrir el receptor local."; return false; }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;  // puerto libre
    if (bind(s, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(s, 1) != 0) {
        closesocket(s);
        error = "No se pudo abrir el receptor local.";
        return false;
    }
    sockaddr_in bound{};
    int len = sizeof(bound);
    getsockname(s, (sockaddr*)&bound, &len);
    int port = ntohs(bound.sin_port);
    redirectUri_ = "http://127.0.0.1:" + std::to_string(port) + "/";
    listenSocket_ = (void*)s;
    return true;
}

bool LoopbackReceiver::waitForCode(const std::string& expectedState, int timeoutSeconds,
                                   std::string& codeOut, std::string& error) {
    SOCKET s = (SOCKET)listenSocket_;
    if (!s) { error = "Receptor no iniciado."; return false; }
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(s, &fds);
    timeval tv{timeoutSeconds, 0};
    if (select(0, &fds, nullptr, nullptr, &tv) <= 0) {
        error = "Se agoto el tiempo de espera. Vuelve a intentarlo.";
        return false;
    }
    SOCKET c = accept(s, nullptr, nullptr);
    if (c == INVALID_SOCKET) { error = "No llego la respuesta del navegador."; return false; }
    char buf[4096];
    int n = recv(c, buf, sizeof(buf) - 1, 0);
    if (n <= 0) { closesocket(c); error = "Respuesta vacia del navegador."; return false; }
    buf[n] = 0;
    send(c, kOkPage, (int)strlen(kOkPage), 0);
    closesocket(c);
    std::string req(buf, (size_t)n);
    // primera linea: GET /?code=...&state=... HTTP/1.1
    auto getParam = [&](const std::string& key) -> std::string {
        size_t p = req.find(key + "=");
        if (p == std::string::npos) return "";
        p += key.size() + 1;
        size_t e = req.find_first_of("& \r\n", p);
        std::string v = req.substr(p, e == std::string::npos ? std::string::npos : e - p);
        // decodificar %XX minimo
        std::string out;
        for (size_t i = 0; i < v.size(); i++) {
            if (v[i] == '%' && i + 2 < v.size()) {
                out += (char)strtol(v.substr(i + 1, 2).c_str(), nullptr, 16);
                i += 2;
            } else out += v[i];
        }
        return out;
    };
    std::string state = getParam("state");
    if (!expectedState.empty() && state != expectedState) {
        error = "La respuesta no corresponde a esta solicitud (state distinto).";
        return false;
    }
    std::string errParam = getParam("error");
    if (!errParam.empty()) { error = "El proveedor respondio: " + errParam; return false; }
    codeOut = getParam("code");
    if (codeOut.empty()) { error = "La respuesta no trajo codigo de autorizacion."; return false; }
    return true;
}

}  // namespace oldrive
#endif  // _WIN32
