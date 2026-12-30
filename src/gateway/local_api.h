#pragma once

#include "commands.h"

// API del gateway en la red local (HTTP, LOCAL_API_PORT): la app ve el estado y controla el
// motor conectada directamente al gateway, sin broker_api ni internet. Protocolo: docs/LOCAL.md
//
// Solo mueve el motor quien conoce la clave local del equipo (config_store::localKey()):
// cada petición y cada respuesta van firmadas (HMAC-SHA256) con un reto de un solo uso, así
// que la clave no viaja por la red y una petición capturada no se puede repetir.
//
// El servidor HTTP corre en su propia tarea; los comandos pasan a loop() por una cola, igual
// que los de MQTT: el motor y la radio se manejan siempre en un solo hilo.
namespace local_api {

using CommandHandler = CommandResult (*)(const uint8_t* payload, size_t length);

// Llamar una vez, con el Wi-Fi ya iniciado (no hace falta que esté conectado)
void begin(const String& deviceId, CommandHandler onCommand);

// Llamar en cada vuelta del loop: ejecuta el comando pendiente y actualiza el estado que se sirve
void loop();

}  // namespace local_api
