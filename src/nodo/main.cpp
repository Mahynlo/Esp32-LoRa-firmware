// Firmware del NODO: ESP32 junto al motor, con el módulo LoRa y el relé (HL-52S).
// No usa Wi-Fi: recibe las órdenes del gateway por LoRa y le confirma cada una.
// Compilar y subir: pio run -e nodo -t upload. Protocolo: docs/LORA.md
//
// Seguridad:
//   - Solo acepta mensajes cifrados con la clave compartida (include/lora_key.h).
//   - Un comando debe traer el reto de la última respuesta (vence en 15 s, un solo uso):
//     un comando grabado por radio y reenviado después se rechaza.
//   - Estado seguro: el relé arranca apagado y se apaga solo si el gateway deja de
//     comunicarse NODE_FAILSAFE_TIMEOUT_MS.
//
// Pantalla LCD (opcional, src/display/): páginas con el motor, el enlace con el gateway
// y su señal, y avisos cuando cambia el motor o se apaga por seguridad.
#include <Arduino.h>
#include <bootloader_random.h>
#include <esp_task_wdt.h>

#include "common_config.h"
#include "display/lcd.h"
#include "lora/protocol.h"
#include "lora/secure_link.h"
#include "lora_config.h"
#include "pins.h"

namespace {

bool motorOn = false;

uint32_t challenge = 0;
unsigned long challengeIssuedAt = 0;

uint32_t lastRequestId = 0;
bool hasLastRequest = false;
unsigned long lastHeardAt = 0;

// Para la pantalla: si ya habló el gateway y con qué señal llegó su último mensaje
bool heardGateway = false;
float lastRssi = 0;
float lastSnr = 0;
unsigned long lastScreen = 0;

// ── Relé ────────────────────────────────────────────────────────────────
// Encender: LOW. Apagar: alta impedancia (INPUT). Así el relé se suelta por completo
// tanto con su Vcc a 3,3 V como a 5 V. Al arrancar el pin ya es entrada: sin "clic".
void setMotor(bool on) {
  if (on) {
    pinMode(RELAY_PIN, OUTPUT);
    digitalWrite(RELAY_PIN, LOW);
  } else {
    pinMode(RELAY_PIN, INPUT);
  }
  motorOn = on;
  digitalWrite(STATUS_LED_PIN, on ? HIGH : LOW);
}

void newChallenge() {
  challenge = lora::random32();
  challengeIssuedAt = millis();
}

bool challengeValid(uint32_t received) {
  return challenge != 0 && received == challenge && millis() - challengeIssuedAt < LORA_CHALLENGE_TTL_MS;
}

void reply(uint32_t requestId, protocol::Result result, const lora::Packet& heard) {
  newChallenge();  // cada respuesta entrega un reto nuevo; el anterior ya no sirve
  uint8_t msg[protocol::REPLY_LENGTH];
  msg[0] = protocol::REPLY;
  protocol::putU32(msg + 1, requestId);
  msg[5] = result;
  msg[6] = motorOn ? 1 : 0;
  protocol::putU32(msg + 7, challenge);
  msg[11] = static_cast<uint8_t>(protocol::clampI8(heard.rssi));
  msg[12] = static_cast<uint8_t>(protocol::clampI8(heard.snr));
  delay(NODE_REPLY_DELAY_MS);
  lora::send(msg, sizeof(msg));
}

void handle(const lora::Packet& packet) {
  if (packet.length < protocol::PING_LENGTH) return;
  uint8_t type = packet.data[0];
  uint32_t requestId = protocol::getU32(packet.data + 1);
  lastHeardAt = millis();
  heardGateway = true;
  lastRssi = packet.rssi;
  lastSnr = packet.snr;

  // Reintento del gateway (no le llegó la respuesta): repetirla sin ejecutar otra vez
  if (hasLastRequest && requestId == lastRequestId) {
    lora::resend();
    return;
  }
  lastRequestId = requestId;
  hasLastRequest = true;

  if (type == protocol::PING) {
    reply(requestId, protocol::OK, packet);
    return;
  }

  if (type == protocol::SET_MOTOR && packet.length == protocol::SET_MOTOR_LENGTH) {
    if (!challengeValid(protocol::getU32(packet.data + 5))) {
      Serial.println("[motor] Comando con reto vencido: se pide repetirlo");
      reply(requestId, protocol::STALE_CHALLENGE, packet);
      return;
    }
    bool on = packet.data[9] == 1;
    setMotor(on);
    Serial.printf("[motor] %s | RSSI %.0f dBm | SNR %.1f dB\n", on ? "ENCENDIDO" : "apagado", packet.rssi, packet.snr);
    reply(requestId, protocol::OK, packet);
    // Después de responder: escribir la pantalla toma unos milisegundos
    lcd::message(on ? "Motor ENCENDIDO" : "Motor APAGADO", "orden del gateway", LCD_MESSAGE_MS);
    return;
  }

  reply(requestId, protocol::UNSUPPORTED, packet);
}

void checkFailsafe() {
#if NODE_FAILSAFE_TIMEOUT_MS > 0
  if (motorOn && millis() - lastHeardAt >= NODE_FAILSAFE_TIMEOUT_MS) {
    setMotor(false);
    Serial.printf("[motor] Sin noticias del gateway en %d s: motor APAGADO por seguridad\n",
                  NODE_FAILSAFE_TIMEOUT_MS / 1000);
    lcd::message("Motor APAGADO", "por seguridad: sin gateway", LCD_ERROR_MS);
  }
#endif
}

// ── Pantalla ────────────────────────────────────────────────────────────
// Páginas que se alternan cada LCD_PAGE_INTERVAL_MS:
//   1. Motor y hace cuánto habló el gateway
//   2. Señal del último mensaje del gateway (RSSI y SNR)
//   3. Con el motor encendido: cuánto falta para el apagado de seguridad.
//      Apagado: versión y tiempo encendido del nodo
constexpr size_t LINE = 48;

void pageMotor(char* a, char* b) {
  snprintf(a, LINE, "Motor: %s", motorOn ? "ENCENDIDO" : "APAGADO");
  if (!heardGateway) {
    snprintf(b, LINE, "esperando gw...");
    return;
  }
  char ago[16];
  lcd::formatDuration((millis() - lastHeardAt) / 1000, ago, sizeof(ago));
  // El gateway consulta cada LORA_POLL_INTERVAL_MS: más del doble sin oírlo es mala señal
  bool ok = millis() - lastHeardAt < 2 * LORA_POLL_INTERVAL_MS + LORA_REPLY_TIMEOUT_MS;
  snprintf(b, LINE, "%s %s", ok ? "Gateway OK" : "Sin gw hace", ago);
}

void pageSignal(char* a, char* b) {
  snprintf(a, LINE, "Señal gateway");
  if (!heardGateway) {
    snprintf(b, LINE, "sin mensajes aún");
  } else {
    snprintf(b, LINE, "%.0fdBm SNR %.1f", lastRssi, lastSnr);
  }
}

void pageNode(char* a, char* b) {
#if NODE_FAILSAFE_TIMEOUT_MS > 0
  if (motorOn) {
    unsigned long elapsed = millis() - lastHeardAt;
    unsigned long left = elapsed < NODE_FAILSAFE_TIMEOUT_MS ? (NODE_FAILSAFE_TIMEOUT_MS - elapsed) / 1000 : 0;
    char remaining[16];
    lcd::formatDuration(left, remaining, sizeof(remaining));
    snprintf(a, LINE, "Sin gw se apaga");
    snprintf(b, LINE, "en %s", remaining);
    return;
  }
#endif
  char uptime[16];
  lcd::formatDuration(millis() / 1000, uptime, sizeof(uptime));
  snprintf(a, LINE, "Nodo fw %s", FIRMWARE_VERSION);
  snprintf(b, LINE, "activo %s", uptime);
}

void updateScreen() {
  lcd::loop();
  if (!lcd::present() || millis() - lastScreen < LCD_REFRESH_MS) return;
  lastScreen = millis();
  char a[LINE];
  char b[LINE];
  switch (lcd::page(3)) {
    case 0: pageMotor(a, b); break;
    case 1: pageSignal(a, b); break;
    default: pageNode(a, b); break;
  }
  lcd::print(a, b);
}

}  // namespace

void setup() {
  pinMode(RELAY_PIN, INPUT);  // relé apagado desde el primer instante
  pinMode(STATUS_LED_PIN, OUTPUT);
  setMotor(false);

  Serial.begin(115200);
  Serial.printf("\n[boot] Nodo del motor, firmware %s\n", FIRMWARE_VERSION);

  // Pantalla LCD (opcional): si no está conectada, el nodo sigue igual
  lcd::begin();
  lcd::print("Nodo fw " FIRMWARE_VERSION, "iniciando...");

  esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
  esp_task_wdt_add(nullptr);

  // Sin Wi-Fi, el generador de azar necesita esta fuente de ruido para ser realmente al azar
  bootloader_random_enable();

  if (!lora::begin(lora::Role::Node)) {
    // Sin radio el nodo no sirve: parpadeo rápido 10 s y reinicio para reintentar
    lcd::print("LoRa: ERROR", "reinicio en 10 s");
    for (int i = 0; i < 100; i++) {
      digitalWrite(STATUS_LED_PIN, !digitalRead(STATUS_LED_PIN));
      delay(100);
    }
    ESP.restart();
  }
  newChallenge();
  lastHeardAt = millis();
  Serial.println("[boot] Esperando al gateway...");
}

void loop() {
  esp_task_wdt_reset();
  lora::Packet packet;
  if (lora::receive(packet)) handle(packet);
  checkFailsafe();
  updateScreen();
  delay(2);
}
