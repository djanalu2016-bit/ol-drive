# Ol Drive - compilacion Windows (Visual Studio 2022, vcpkg)
# Uso: cmake -S src -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows-static
#      cmake --build build --config Release
cmake_minimum_required(VERSION 3.20)
project(OlDrive CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
# Dokan 2: cabeceras del "Dokan Library 2 SDK" (https://github.com/dokan-dev/dokany/releases)
set(DOKAN_INCLUDE "" CACHE PATH "Carpeta de cabeceras Dokan 2 (dokan2)")
set(DOKAN_LIB "" CACHE FILEPATH "Ruta a dokan2.lib")

include_directories(${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR})
add_compile_definitions(_UNICODE UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

set(CORE_SOURCES
    ${CMAKE_SOURCE_DIR}/src/core/http.cpp ${CMAKE_SOURCE_DIR}/src/core/config.cpp ${CMAKE_SOURCE_DIR}/src/core/import_nube.cpp
    ${CMAKE_SOURCE_DIR}/src/core/provider_curl.cpp ${CMAKE_SOURCE_DIR}/src/core/cloud.cpp
    ${CMAKE_SOURCE_DIR}/src/core/vfs.cpp)

# Servicio (consola/servicio) - solo si hay SDK de Dokan
if(DOKAN_INCLUDE AND DOKAN_LIB)
    add_executable(OlDriveService
        ${CORE_SOURCES}
        ${CMAKE_CURRENT_SOURCE_DIR}/service_main.cpp ${CMAKE_CURRENT_SOURCE_DIR}/dokan_fs.cpp)
    target_include_directories(OlDriveService PRIVATE ${DOKAN_INCLUDE})
    target_link_libraries(OlDriveService PRIVATE CURL::libcurl nlohmann_json::nlohmann_json ${DOKAN_LIB} shlwapi)
endif()

# Panel de administracion (wxWidgets, accesible con NVDA)
find_package(wxWidgets COMPONENTS core base)
if(wxWidgets_FOUND)
    include(${wxWidgets_USE_FILE})
    add_executable(OlDrivePanel WIN32
        ${CORE_SOURCES}
        ${CMAKE_CURRENT_SOURCE_DIR}/panel_main.cpp ${CMAKE_CURRENT_SOURCE_DIR}/files_dialog.cpp ${CMAKE_CURRENT_SOURCE_DIR}/ipc_client.cpp ${CMAKE_CURRENT_SOURCE_DIR}/oauth_loopback.cpp ${CMAKE_CURRENT_SOURCE_DIR}/updater.cpp)
    target_link_libraries(OlDrivePanel PRIVATE ${wxWidgets_LIBRARIES} CURL::libcurl OpenSSL::SSL OpenSSL::Crypto nlohmann_json::nlohmann_json advapi32)
endif()

# Compartir (menu contextual del Explorador)
add_executable(OlDriveShare WIN32 ${CMAKE_CURRENT_SOURCE_DIR}/share_main.cpp ${CMAKE_CURRENT_SOURCE_DIR}/ipc_client.cpp)
target_link_libraries(OlDriveShare PRIVATE nlohmann_json::nlohmann_json shell32)

# Instalador (empaqueta todo en recursos). DOKAN_SETUP = ruta al DokanSetup.exe oficial.
set(DOKAN_SETUP "" CACHE FILEPATH "Ruta al DokanSetup.exe para empaquetar")
set(OLDRIVE_KEYS "" CACHE FILEPATH "Ruta a oldrive-keys.json (opcional, nunca en el repo)")
if(DOKAN_SETUP AND TARGET OlDriveService)
    set(SERVICE_EXE "${CMAKE_BINARY_DIR}/Release/OlDriveService.exe")
    set(PANEL_EXE "${CMAKE_BINARY_DIR}/Release/OlDrivePanel.exe")
    set(SHARE_EXE "${CMAKE_BINARY_DIR}/Release/OlDriveShare.exe")
    set(MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/installer.manifest")
    if(OLDRIVE_KEYS)
        set(KEYS_RCDATA "IDR_KEYS RCDATA \"${OLDRIVE_KEYS}\"")
    else()
        set(KEYS_RCDATA "")
    endif()
    configure_file(installer.rc.in ${CMAKE_BINARY_DIR}/installer.rc @ONLY)
    add_executable(OlDriveInstaller WIN32 ${CMAKE_CURRENT_SOURCE_DIR}/installer_main.cpp ${CMAKE_BINARY_DIR}/installer.rc)
    add_dependencies(OlDriveInstaller OlDriveService OlDrivePanel OlDriveShare)
    target_link_libraries(OlDriveInstaller PRIVATE ole32 shell32 uuid)
endif()
