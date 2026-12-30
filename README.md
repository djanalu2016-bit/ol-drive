# Ol Drive

Ol Drive junta tus nubes en unidades del Explorador de Windows: FTP, FTPS, SFTP, WebDAV, Google Drive y Dropbox. Puedes tener varias cuentas del mismo proveedor, sin limite, cada una con su propia letra de unidad.

Hecho por Ol Producciones. Codigo propio en C++ (nucleo multiplataforma en `src/core`, capa de Windows en `src/win`).

## Como funciona

- **OlDriveService**: servicio de Windows que monta las unidades con Dokan 2 y atiende a las demas partes por una tuberia local (`\\.\pipe\OlDrive`, solo administradores).
- **OlDrivePanel**: panel accesible (pensado para NVDA) para agregar, editar, quitar y probar tus nubes, y conectar cuentas de Google Drive y Dropbox con el navegador.
- **OlDriveShare**: "compartir enlace" desde el menu contextual del Explorador.

## Compilar

En Windows con Visual Studio 2022 y vcpkg:

```
vcpkg install curl[ssl,ssh,sspi]:x64-windows-static wxwidgets:x64-windows-static nlohmann-json:x64-windows-static
cmake -S src -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows-static -DDOKAN_INCLUDE=<cabeceras dokan2> -DDOKAN_LIB=<dokan2.lib>
cmake --build build --config Release
```

El flujo de GitHub Actions en `.github/workflows/build.yml` hace todo esto solo.

## Claves de OAuth

Los IDs de cliente de Google Drive y Dropbox NO van en el repositorio. Van en `oldrive-keys.json`, junto al programa instalado:

```json
{
  "google_client_id": "...",
  "google_client_secret": "...",
  "dropbox_client_id": "..."
}
```

## Pruebas del nucleo

`tests/selftest.cpp` prueba el nucleo contra servidores FTP y WebDAV reales locales: conectar, crear y borrar carpetas, subir y bajar archivos, leer por bloques, mover y renombrar, nombres con espacios y acentos, y la configuracion cifrada.

```
cmake -S . -B build-core && cmake --build build-core
./build-core/oldrive_selftest ftp 127.0.0.1 2121 usuario clave
./build-core/oldrive_selftest webdav http://127.0.0.1:8090 0 usuario clave
```

## Licencia

Este proyecto es propiedad de OL Producciones. OL Producciones y Ol Producciones son la misma empresa; a los efectos de esta licencia, las dos grafías se refieren al mismo titular. Todos los derechos reservados.

No se permite publicar, copiar, distribuir, modificar ni usar con fines comerciales sin permiso previo y por escrito de OL Producciones. El texto completo, en español y en inglés, está en [LICENSE](LICENSE).
