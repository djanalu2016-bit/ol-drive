// Ol Drive - receptor local para OAuth: escucha en 127.0.0.1 y captura el codigo.
#pragma once
#include <string>

namespace oldrive {

// Abre un socket en 127.0.0.1:puerto-libre, devuelve la URI de redireccion
// (http://127.0.0.1:PUERTO/) y deja el socket listo para waitForCode().
class LoopbackReceiver {
public:
    LoopbackReceiver() = default;
    ~LoopbackReceiver();
    bool start(std::string& error);                 // elige puerto libre
    std::string redirectUri() const { return redirectUri_; }
    // Espera la redireccion del navegador y extrae code/state. timeout en segundos.
    bool waitForCode(const std::string& expectedState, int timeoutSeconds,
                     std::string& codeOut, std::string& error);
private:
    void* listenSocket_ = nullptr;  // SOCKET
    std::string redirectUri_;
};

}  // namespace oldrive
