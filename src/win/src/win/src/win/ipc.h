// Ol Drive - comunicacion panel <-> servicio por tuberia con nombre (Windows).
// Solo administradores y SYSTEM pueden hablar con la tuberia.
#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace oldrive {

constexpr const wchar_t* kPipeName = L"\\\\.\\pipe\\OlDrive";
constexpr const wchar_t* kServiceName = L"OlDrive";              // nombre interno del servicio
constexpr const wchar_t* kServiceDisplay = L"Ol Drive";          // nombre visible

// Envia una peticion JSON y espera la respuesta. false = servicio ausente o error de comunicacion.
bool ipcCall(const nlohmann::json& req, nlohmann::json& resp, std::string& error,
             unsigned timeoutMs = 90000, const wchar_t* pipeName = kPipeName);

// Protocolo (campo "op"):
//  "ping"            -> {ok:true, version}
//  "status"          -> {ok, drives:[{id,name,letter,type,accountLabel,mounted,enabled,error}]}
//  "list"            -> {ok, drives:[DriveConfig sin secretos]}
//  "save"   {drives:[DriveConfig con secretos]}  -> guarda drives.json y {ok}
//  "test"   {drive:DriveConfig} -> {ok, label} o {ok:false, error}  (probar conexion sin guardar)
//  "mount"  {id}     -> {ok} / {ok:false, error}
//  "unmount"{id}     -> {ok}
//  "reload"          -> relee drives.json y sincroniza montajes {ok}
//  "stop"            -> el servicio se detiene (solo instalador/desinstalador)
//  "sharelink" {id, path} -> {ok, url} (Dropbox/Google; solo lectura)

}  // namespace oldrive
