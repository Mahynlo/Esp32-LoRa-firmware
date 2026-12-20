#pragma once

#include "commands.h"
#include "config_store.h"

// Pantalla LCD del gateway en funcionamiento normal (la pantalla en sí: src/display/lcd.h).
// Páginas que se alternan cada LCD_PAGE_INTERVAL_MS:
//   1. Motor    último estado confirmado por el nodo, versión y tiempo encendido
//   2. Nodo     enlace LoRa con el nodo y su señal (RSSI y SNR)
//   3. Wi-Fi    señal de la red e IP del gateway
//   4. Servidor conexión MQTT y dirección del servidor
// Encima de las páginas avisa de los eventos: comando recibido y su resultado, cambio del
// motor y conexión o pérdida del nodo. El portal de configuración tiene sus propias
// pantallas (provisioning.cpp).
namespace screen {

void begin(const DeviceConfig& config, bool loraReady);

// Llamar en cada vuelta del loop (después de remote_motor::loop)
void loop();

// Llegó un comando del motor y se está enviando al nodo (la espera bloquea hasta ~8 s)
void motorCommand(bool on);

// Resultado del comando, el mismo que va en el ack al servidor
void commandDone(const CommandResult& result);

}  // namespace screen
