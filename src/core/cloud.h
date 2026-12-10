// Ol Drive - proveedores con OAuth: Google Drive y Dropbox (codigo propio).
#pragma once
#include "provider.h"
#include "config.h"
#include <memory>
#include <string>

namespace oldrive {

// IDs de cliente OAuth de Ol Producciones. NO van en el repositorio:
// se leen de oldrive-keys.json junto al ejecutable (como clientids.json en la Nube).
struct OAuthKeys {
    std::string googleClientId;
    std::string googleClientSecret;  // app de escritorio: puede ir vacia si Google lo permite
    std::string dropboxClientId;
    bool loaded = false;
};
OAuthKeys loadKeys(std::string& error);

// PKCE + URLs de autorizacion (el panel abre el navegador y escucha en 127.0.0.1)
std::string pkceVerifier();
std::string pkceChallenge(const std::string& verifier);
std::string authUrlGoogle(const OAuthKeys& k, const std::string& redirectUri, const std::string& challenge, const std::string& state);
std::string authUrlDropbox(const OAuthKeys& k, const std::string& redirectUri, const std::string& challenge, const std::string& state);
// Intercambia el codigo por tokens. Devuelve refresh token (y etiqueta de cuenta).
bool exchangeCodeGoogle(const OAuthKeys& k, const std::string& code, const std::string& redirectUri,
                        const std::string& verifier, std::string& refreshOut, std::string& labelOut, std::string& error);
bool exchangeCodeDropbox(const OAuthKeys& k, const std::string& code, const std::string& redirectUri,
                         const std::string& verifier, std::string& refreshOut, std::string& labelOut, std::string& error);

std::unique_ptr<Provider> makeCloudProvider(const DriveConfig& cfg);  // "gdrive", "dropbox"

}  // namespace oldrive
