// Ol Drive - cliente de la tuberia del servicio (para el panel y la herramienta de compartir).
#pragma once
#include "../core/config.h"
#include <string>

namespace oldrive {

// Envia una peticion JSON al servicio y devuelve la respuesta JSON.
// Devuelve false si el servicio no esta corriendo o la respuesta es invalida.
bool ipcRequest(const nlohmann::json& request, nlohmann::json& response, std::string& error);

// Atajo: el servicio esta corriendo?
bool serviceRunning();

}  // namespace oldrive
