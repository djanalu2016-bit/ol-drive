// Ol Drive - proveedor por libcurl: FTP/FTPS, SFTP y WebDAV (codigo propio).
#pragma once
#include "provider.h"
#include "config.h"
#include <memory>

namespace oldrive {

// Crea el proveedor de una unidad segun su tipo ("ftp", "sftp", "webdav").
// Devuelve nullptr si el tipo no lo maneja este modulo.
std::unique_ptr<Provider> makeCurlProvider(const DriveConfig& cfg);

}  // namespace oldrive
