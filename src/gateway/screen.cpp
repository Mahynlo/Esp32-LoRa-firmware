#include "screen.h"

#include <WiFi.h>

#include "display/lcd.h"
#include "gateway_config.h"
#include "mqtt_link.h"
#include "remote_motor.h"

namespace {

constexpr size_t LINE = 48;  // texto de un renglón (si pasa de 16 se desplaza)
constexpr int PAGES = 4;

String serverHost;
bool radioReady = false;
unsigned long lastRefresh = 0;

// Lo último que se vio, para avisar cuando cambia
bool seenKnown = false;
bool seenMotor = false;
bool seenOnline = false;

void signal(char* out) {
  snprintf(out, LINE, "%ddBm SNR %.1f", remote_motor::linkRssi(), remote_motor::linkSnr());
}

void pageMotor(char* a, char* b) {
  if (!remote_motor::known()) {
    snprintf(a, LINE, "Motor: sin dato");
  } else {
    snprintf(a, LINE, "Motor: %s", remote_motor::isOn() ? "ENCENDIDO" : "APAGADO");
  }
  char uptime[16];
  lcd::formatDuration(millis() / 1000, uptime, sizeof(uptime));
  snprintf(b, LINE, "fw %s  %s", FIRMWARE_VERSION, uptime);
}

void pageNode(char* a, char* b) {
  if (!radioReady) {
    snprintf(a, LINE, "LoRa: ERROR");
    snprintf(b, LINE, "revisa cableado");
  } else if (remote_motor::nodeOnline()) {
    snprintf(a, LINE, "Nodo LoRa: OK");
    signal(b);
  } else if (!remote_motor::known()) {
    snprintf(a, LINE, "Nodo: buscando");
    snprintf(b, LINE, "sin respuesta aún");
  } else {
    snprintf(a, LINE, "Nodo: sin resp.");
    snprintf(b, LINE, "revisa el nodo");
  }
}

void pageWifi(char* a, char* b) {
  if (WiFi.status() == WL_CONNECTED) {
    snprintf(a, LINE, "WiFi OK %d dBm", WiFi.RSSI());
    snprintf(b, LINE, "IP %s", WiFi.localIP().toString().c_str());
  } else {
    snprintf(a, LINE, "WiFi: sin conex.");
    String ssid = WiFi.SSID();
    snprintf(b, LINE, "%s", ssid.length() > 0 ? ssid.c_str() : "reintentando...");
  }
}

void pageServer(char* a, char* b) {
  snprintf(a, LINE, "%s", mqtt_link::connected() ? "Servidor: OK" : "Sin servidor");
  snprintf(b, LINE, "%s", serverHost.c_str());
}

// Avisos de cambios: el motor (por un comando o porque el nodo lo informó) y el nodo
void announceChanges() {
  bool online = remote_motor::nodeOnline();
  if (online != seenOnline) {
    seenOnline = online;
    char b[LINE];
    if (online) {
      signal(b);
    } else {
      snprintf(b, LINE, "revisa el nodo");
    }
    lcd::message(online ? "Nodo conectado" : "Nodo sin resp.", b, online ? LCD_MESSAGE_MS : LCD_ERROR_MS);
  }

  if (!remote_motor::known()) return;
  bool on = remote_motor::isOn();
  if (!seenKnown) {
    // Primera respuesta del nodo: ya se avisó "Nodo conectado"; el motor se ve en su página
    seenKnown = true;
    seenMotor = on;
    return;
  }
  if (on == seenMotor) return;
  seenMotor = on;
  lcd::message(on ? "Motor ENCENDIDO" : "Motor APAGADO", "confirmado nodo", LCD_MESSAGE_MS);
}

}  // namespace

namespace screen {

void begin(const DeviceConfig& config, bool loraReady) {
  serverHost = config.host;
  radioReady = loraReady;
  if (!loraReady) lcd::message("LoRa: ERROR", "el módulo no responde: revisa cableado", LCD_ERROR_MS);
}

void loop() {
  if (!lcd::present()) return;
  announceChanges();

  if (millis() - lastRefresh < LCD_REFRESH_MS) return;
  lastRefresh = millis();

  char a[LINE];
  char b[LINE];
  switch (lcd::page(PAGES)) {
    case 0: pageMotor(a, b); break;
    case 1: pageNode(a, b); break;
    case 2: pageWifi(a, b); break;
    default: pageServer(a, b); break;
  }
  lcd::print(a, b);
}

void motorCommand(bool on) {
  lcd::message(on ? "Orden: ENCENDER" : "Orden: APAGAR", "enviando al nodo...", LCD_ERROR_MS);
}

void commandDone(const CommandResult& result) {
  if (result.ok) {
    lcd::message("Comando OK", "confirmado nodo", LCD_MESSAGE_MS);
  } else {
    lcd::message("Comando: ERROR", result.error.c_str(), LCD_ERROR_MS);
  }
}

}  // namespace screen
