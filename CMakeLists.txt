cmake_minimum_required(VERSION 3.16)
project(OlDrive CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Nucleo portable (compila y se prueba en Linux y Windows)
add_library(oldrive-core STATIC
    src/core/config.cpp
    src/core/http.cpp
    src/core/provider_curl.cpp
    src/core/cloud.cpp
    src/core/vfs.cpp
)
target_include_directories(oldrive-core PUBLIC src)

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
target_link_libraries(oldrive-core PUBLIC CURL::libcurl OpenSSL::SSL OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(oldrive-core PUBLIC crypt32 advapi32)
endif()

add_executable(oldrive_selftest tests/selftest.cpp)
target_link_libraries(oldrive_selftest PRIVATE oldrive-core)

# Partes de Windows (servicio, panel, compartir) se agregan con add_subdirectory en Windows.
if(WIN32)
    add_subdirectory(src/win)
endif()
