// Firmware del GATEWAY: se conecta a broker_api por MQTT (Wi-Fi) y controla el motor del
// nodo por LoRa. El firmware del nodo está en src/nodo/. Compilar: pio run -e gateway
// Protocolo con el servidor: broker_api/docs/MQTT.md. Con el nodo: docs/LORA.md
// Cómo encajan los módulos (con diagramas): docs/ARQUITECTURA.md
//
// Comando "motor" de la app → servidor → gateway (MQTT) → nodo (LoRa) → relé.
// El ack al servidor se envía cuando el nodo confirma (o con el error si no responde).
// El LED azul del gateway muestra el último estado confirmado del motor.
//
// Este archivo une los módulos; cada uno hace una sola cosa:
//   config_store   configuración guardada (NVS)
//   provisioning   portal de configuración y vinculación
//   mqtt_link      conexión con el servidor (solo transporte)
//   local_api      control desde la app en la misma red Wi-Fi, sin servidor
//   commands       valida y ejecuta los comandos que llegan
//   remote_motor   motor del nodo por LoRa
//   report         estado y ack que se publican al servidor
//   led            LED de estado
//   screen         pantalla LCD (opcional): páginas de estado y avisos (src/display/)
//
// Arranque:
//   - Sin configurar: portal de configuración "ESP32-LORA-XXXX" para elegir Wi-Fi,
//     servidor y código de vinculación.
//   - Configurado: se conecta al Wi-Fi guardado y al broker MQTT.
//   - BOOT un momento con el equipo funcionando: muestra la clave del control local.
//   - BOOT 5 s con el equipo funcionando: portal para cambiar Wi-Fi o servidor,
//     conservando la vinculación.
//   - BOOT presionado justo al encender, 3 s: borra todo y abre el portal.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <time.h>

#include "commands.h"
#include "config_store.h"
#include "display/lcd.h"
#include "gateway_config.h"
#include "led.h"
#include "local_api.h"
#include "mqtt_link.h"
#include "provisioning.h"
#include "remote_motor.h"
#include "report.h"
#include "screen.h"

namespace {
DeviceConfig config;
bool configuring = false;
unsigned long lastHeartbeat = 0;
wl_status_t lastWifiStatus = WL_IDLE_STATUS;

void logWifiChanges() {
  wl_status_t status = WiFi.status();
  if (status == lastWifiStatus) return;
  lastWifiStatus = status;
  if (status == WL_CONNECTED) {
    Serial.printf("[wifi] Conectado, IP %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("[wifi] Sin conexión, reintentando...");
  }
}

// ¿BOOT presionado durante CONFIG_BUTTON_HOLD_MS al encender?
bool configButtonHeld() {
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  if (digitalRead(BOOT_BUTTON_PIN) != LOW) return false;
  Serial.println("[boot] BOOT presionado: mantenlo para borrar la configuración...");
  lcd::message("Borrar config?", "mantén BOOT 3 s", LCD_ERROR_MS);
  unsigned long start = millis();
  while (digitalRead(BOOT_BUTTON_PIN) == LOW) {
    if (millis() - start >= CONFIG_BUTTON_HOLD_MS) return true;
    delay(20);
  }
  return false;
}

// Clave del control local, para escribirla en la app: solo la ve quien tiene el equipo delante
void showLocalKey() {
  String key = config_store::localKey();
  String first = key.substring(0, 4) + "-" + key.substring(4, 8);
  String second = key.substring(8, 12) + "-" + key.substring(12);
  Serial.printf("[local] Clave local de %s: %s-%s\n", config_store::deviceName().c_str(), first.c_str(), second.c_str());
  lcd::message(("Clave: " + first).c_str(), ("       " + second).c_str(), LOCAL_KEY_SHOW_MS);
}

// BOOT mantenido CONFIG_PORTAL_HOLD_MS con el equipo funcionando: reiniciar en el portal
// de configuración, conservando Wi-Fi y vinculación (se cambia solo lo que se escriba).
// Pulsado un momento: mostrar la clave local
void checkPortalButton() {
  static unsigned long pressedSince = 0;
  static bool pressed = false;
  if (digitalRead(BOOT_BUTTON_PIN) != LOW) {
    if (pressed && millis() - pressedSince < CONFIG_SHORT_PRESS_MS) {
      showLocalKey();
    } else if (pressed) {
      Serial.println("[boot] BOOT soltado antes de tiempo: no se abre el portal");
      lcd::message("BOOT soltado", "no se abre el portal", LCD_MESSAGE_MS);
    }
    pressed = false;
    return;
  }
  if (!pressed) {
    pressed = true;
    pressedSince = millis();
    Serial.printf("[boot] BOOT presionado: mantenlo %d s para abrir el portal de configuración\n",
                  CONFIG_PORTAL_HOLD_MS / 1000);
    return;
  }
  unsigned long held = millis() - pressedSince;
  if (held < CONFIG_SHORT_PRESS_MS) return;  // todavía puede ser una pulsación corta
  if (held < CONFIG_PORTAL_HOLD_MS) {
    char line[24];
    snprintf(line, sizeof(line), "en %lu s (BOOT)", (CONFIG_PORTAL_HOLD_MS - held + 999) / 1000);
    lcd::message("Abrir portal", line, LCD_MESSAGE_MS);
    return;
  }

  Serial.println("[boot] Abriendo el portal de configuración...");
  lcd::message("Abriendo portal", "reiniciando...", LCD_MESSAGE_MS);
  config_store::requestPortal();
  led::set(false);
  delay(200);
  ESP.restart();
}

// Llegó un comando del servidor: validarlo, ejecutarlo y responder con el ack
void onCommand(const uint8_t* payload, size_t length) {
  CommandResult result = commands::handle(payload, length);
  if (!result.reply) return;
  screen::commandDone(result);
  report::publishAck(result);
  if (result.ok) report::publishState();
}

// Lo mismo desde la app en la red local: el resultado vuelve en la respuesta HTTP. El estado
// se publica igual al servidor (si está conectado) para que las demás sesiones lo vean.
CommandResult onLocalCommand(const uint8_t* payload, size_t length) {
  CommandResult result = commands::handle(payload, length);
  if (!result.reply) return result;
  screen::commandDone(result);
  if (result.ok) report::publishState();
  return result;
}

// El broker rechazó las credenciales varias veces: el dispositivo ya no existe en la app
void onUnauthorized() {
  Serial.println("[mqtt] Credenciales rechazadas: se borran y se vuelve al portal de configuración");
  lcd::message("Servidor rechazó", "credenciales", LCD_MESSAGE_MS);
  delay(1500);
  config_store::clearCredentials();
  ESP.restart();
}
}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("\n[boot] Firmware %s\n", FIRMWARE_VERSION);

  // LED de estado apagado al arrancar (el motor lo controla el nodo)
  led::begin();

  // Pantalla LCD (opcional): si no está conectada, el equipo sigue igual
  lcd::begin();
  lcd::print("Gateway fw " FIRMWARE_VERSION, "iniciando...");

  // Watchdog: reinicia el ESP32 si el loop deja de ejecutarse
  esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
  esp_task_wdt_add(nullptr);

  if (configButtonHeld()) {
    Serial.println("[boot] Configuración borrada");
    lcd::message("Config. borrada", "abriendo portal", LCD_MESSAGE_MS);
    config_store::clearAll();
  }

  config = config_store::load();
  WiFi.mode(WIFI_STA);

  // Con el Wi-Fi iniciado, esp_random() usa el ruido de la radio: la clave es realmente al azar
  Serial.printf("[boot] Clave del portal de este equipo: %s (anótala en una etiqueta)\n",
                config_store::portalPassword().c_str());

  // Sin vincular, o se pidió con BOOT 5 s: portal de configuración
  if (!config.paired() || config_store::takePortalRequest()) {
    configuring = true;
    provisioning::start(config);
    return;
  }

  // Wi-Fi guardado con reconexión automática (no bloquea el arranque)
  WiFi.setAutoReconnect(true);
  WiFi.begin();

  // Hora por NTP para descartar comandos vencidos (si no hay internet, se omite esa revisión)
  configTime(0, 0, "pool.ntp.org", "time.google.com");

  Serial.printf("[boot] Dispositivo %s, servidor %s (%s)\n", config.deviceId.c_str(), config.host.c_str(),
                config.useWebSocket() ? "WebSocket" : "TCP");
  mqtt_link::begin({config.mqttUri(), config.deviceId, config.token, report::publishState, onCommand, onUnauthorized});

  // Sin radio el gateway sigue conectado al servidor (para ver el error), pero los comandos fallan
  bool loraReady = remote_motor::begin();
  screen::begin(config, loraReady);

  // Control desde la app en la misma red Wi-Fi, aunque no haya servidor ni internet
  local_api::begin(config.deviceId, onLocalCommand);
}

void loop() {
  esp_task_wdt_reset();
  lcd::loop();

  if (configuring) {
    provisioning::loop();
    delay(10);
    return;
  }

  checkPortalButton();
  logWifiChanges();
  mqtt_link::loop();
  local_api::loop();
  remote_motor::loop();

  // El motor o la conexión con el nodo cambiaron: avisar al servidor
  if (remote_motor::takeChanged()) {
    led::set(remote_motor::isOn());
    report::publishState();
  }
  screen::loop();

  // Latido: estado cada HEARTBEAT_INTERVAL_MS aunque no cambie
  if (mqtt_link::connected() && millis() - lastHeartbeat >= HEARTBEAT_INTERVAL_MS) {
    lastHeartbeat = millis();
    report::publishState();
  }

  delay(10);
}
