// Ol Producciones Drive - actualizacion automatica (codigo propio, sin dependencias externas).
#pragma once
#include <string>

namespace oldrive {

struct UpdateInfo {
    std::string name;   // "0.4.0"
    std::string url;    // instalador publicado
    std::string sha;    // sha256 en minusculas
    std::string notes;
};

// Consulta version-windows.json. Devuelve true solo si hay una version mas nueva que esta.
bool BuscarActualizacion(UpdateInfo& info);

// Descarga el instalador y comprueba el sha256. Devuelve la ruta en TEMP, o vacio si algo falla.
std::wstring DescargarVerificado(const UpdateInfo& info);

// Lanza el instalador en modo silencioso y cerrando esta app.
bool LanzarInstalador(const std::wstring& ruta);

}  // namespace oldrive
