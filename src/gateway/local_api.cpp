#include "local_api.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <mbedtls/md.h>

#include "config_store.h"
#include "gateway_config.h"
#include "report.h"

namespace {

constexpr size_t MAC_HEX = 65;       // HMAC-SHA256 en hexadecimal + '\0'
constexpr size_t NONCE_HEX = 33;     // 16 bytes en hexadecimal + '\0'
constexpr size_t STATE_SIZE = 256;

String key;
String deviceId;
String deviceName;
local_api::CommandHandler handler = nullptr;
httpd_handle_t server = nullptr;
bool announced = false;

// ── Entre la tarea HTTP y el loop ──────────────────────────────────────────

struct Command {
  uint32_t seq;
  unsigned long queuedAt;
  uint16_t length;
  char data[LOCAL_API_MAX_BODY];
};

struct Outcome {
  uint32_t seq;
  bool ok;
  char error[96];
};

QueueHandle_t commandQueue = nullptr;
QueueHandle_t outcomeQueue = nullptr;

// Último estado (JSON), lo escribe el loop y lo lee la tarea HTTP
SemaphoreHandle_t stateMutex = nullptr;
char stateJson[STATE_SIZE] = "{}";
unsigned long lastSnapshot = 0;

void takeSnapshot() {
  char fresh[STATE_SIZE];
  report::stateJson(fresh, sizeof(fresh));
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  memcpy(stateJson, fresh, sizeof(fresh));
  xSemaphoreGive(stateMutex);
  lastSnapshot = millis();
}

// ── Firma y retos (solo los usa la tarea HTTP) ─────────────────────────────

struct Nonce {
  char value[NONCE_HEX];
  unsigned long issuedAt;
};

// Varios a la vez: puede haber más de un teléfono. Al llenarse se pisa el más antiguo.
constexpr int MAX_NONCES = 8;
Nonce nonces[MAX_NONCES] = {};
int nonceIndex = 0;

void toHex(const uint8_t* data, size_t length, char* out) {
  for (size_t i = 0; i < length; i++) snprintf(out + i * 2, 3, "%02x", data[i]);
}

const char* issueNonce() {
  uint8_t raw[(NONCE_HEX - 1) / 2];
  esp_fill_random(raw, sizeof(raw));
  Nonce& slot = nonces[nonceIndex];
  nonceIndex = (nonceIndex + 1) % MAX_NONCES;
  toHex(raw, sizeof(raw), slot.value);
  slot.issuedAt = millis();
  return slot.value;
}

// ¿Es un reto vigente? Lo gasta: la misma petición no vale dos veces
bool consumeNonce(const char* value) {
  if (strlen(value) != NONCE_HEX - 1) return false;
  for (Nonce& slot : nonces) {
    if (slot.value[0] == '\0' || strcmp(slot.value, value) != 0) continue;
    slot.value[0] = '\0';
    return millis() - slot.issuedAt <= LOCAL_API_NONCE_TTL_MS;
  }
  return false;
}

// HMAC(clave, tipo \n reto \n cuerpo). El tipo ("req"/"res") impide usar una respuesta como petición
bool sign(const char* kind, const char* nonce, const char* body, char* out) {
  String text;
  text.reserve(strlen(kind) + strlen(nonce) + strlen(body) + 2);
  text += kind;
  text += '\n';
  text += nonce;
  text += '\n';
  text += body;
  uint8_t mac[32];
  if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), reinterpret_cast<const uint8_t*>(key.c_str()),
                      key.length(), reinterpret_cast<const uint8_t*>(text.c_str()), text.length(), mac) != 0) {
    return false;
  }
  toHex(mac, sizeof(mac), out);
  return true;
}

// Comparación en tiempo constante: no revela cuántos caracteres coinciden
bool sameMac(const char* a, const char* b) {
  if (strlen(a) != MAC_HEX - 1 || strlen(b) != MAC_HEX - 1) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < MAC_HEX - 1; i++) diff |= a[i] ^ b[i];
  return diff == 0;
}

// ── Peticiones ─────────────────────────────────────────────────────────────

esp_err_t reply(httpd_req_t* req, const char* status, const JsonDocument& doc) {
  String text;
  serializeJson(doc, text);
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, text.c_str(), text.length());
}

// Rechazo sin firmar: quien llama no demostró conocer la clave (o su reto venció)
esp_err_t reject(httpd_req_t* req, const char* status, const char* code) {
  JsonDocument doc;
  doc["error"] = code;
  return reply(req, status, doc);
}

// POST /v1/hello: qué equipo es y un reto para firmar. No dice nada del motor ni de la cuenta.
esp_err_t onHello(httpd_req_t* req) {
  JsonDocument doc;
  doc["app"] = "esp32-lora";
  doc["v"] = LOCAL_API_VERSION;
  doc["name"] = deviceName;
  doc["nonce"] = issueNonce();
  return reply(req, "200 OK", doc);
}

// Pasa el comando al loop y espera el resultado. false: el loop no llegó a responder
bool runCommand(const char* body, Outcome& outcome) {
  static uint32_t seq = 0;
  static Command command;  // la tarea HTTP atiende una petición a la vez
  command.seq = ++seq;
  command.queuedAt = millis();
  command.length = strlen(body);
  memcpy(command.data, body, command.length);
  if (xQueueSend(commandQueue, &command, 0) != pdTRUE) return false;

  unsigned long start = millis();
  while (millis() - start < LOCAL_API_COMMAND_WAIT_MS) {
    // Un resultado con otro número es de una petición anterior que ya se dio por perdida
    if (xQueueReceive(outcomeQueue, &outcome, pdMS_TO_TICKS(500)) == pdTRUE && outcome.seq == command.seq) return true;
  }
  return false;
}

// POST /v1/call {"nonce","body","mac"}: petición firmada. "body" es un JSON en texto, para
// firmar exactamente los mismos bytes: {"action":"state"} o el mismo comando que llega por MQTT
esp_err_t onCall(httpd_req_t* req) {
  char raw[LOCAL_API_MAX_BODY];
  if (req->content_len == 0 || req->content_len >= sizeof(raw)) return reject(req, "413 Payload Too Large", "size");
  size_t received = 0;
  while (received < req->content_len) {
    int n = httpd_req_recv(req, raw + received, req->content_len - received);
    if (n <= 0) return ESP_FAIL;  // se cortó o tardó demasiado: cerrar
    received += n;
  }

  JsonDocument envelope;
  if (deserializeJson(envelope, raw, received)) return reject(req, "400 Bad Request", "json");
  const char* nonce = envelope["nonce"] | "";
  const char* body = envelope["body"] | "";
  const char* mac = envelope["mac"] | "";

  char expected[MAC_HEX];
  if (!sign("req", nonce, body, expected)) return reject(req, "500 Internal Server Error", "internal");
  if (!sameMac(mac, expected)) return reject(req, "401 Unauthorized", "key");

  JsonDocument out;
  JsonDocument call;
  if (!consumeNonce(nonce)) {
    // Clave correcta pero reto vencido: no se ejecuta nada; la app repite con el nuevo
    out["stale"] = true;
  } else if (deserializeJson(call, body)) {
    out["ok"] = false;
    out["error"] = "Petición inválida";
  } else if (strcmp(call["action"] | "", "state") == 0) {
    out["ok"] = true;
  } else {
    Outcome outcome;
    if (runCommand(body, outcome)) {
      out["ok"] = outcome.ok;
      if (!outcome.ok) out["error"] = outcome.error;
    } else {
      out["ok"] = false;
      out["error"] = "El gateway está ocupado; revisa el estado antes de repetir";
    }
  }

  char state[STATE_SIZE];
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  memcpy(state, stateJson, sizeof(state));
  xSemaphoreGive(stateMutex);
  out["state"] = serialized(state);
  out["deviceId"] = deviceId;
  out["name"] = deviceName;
  out["nonce"] = issueNonce();  // para la siguiente petición, sin otro /v1/hello

  // La respuesta se firma con el reto de esta petición: otro equipo no puede fingir el estado
  String text;
  serializeJson(out, text);
  char responseMac[MAC_HEX];
  if (!sign("res", nonce, text.c_str(), responseMac)) return reject(req, "500 Internal Server Error", "internal");
  JsonDocument signedReply;
  signedReply["body"] = text;
  signedReply["mac"] = responseMac;
  return reply(req, "200 OK", signedReply);
}

void announce() {
  if (announced || WiFi.status() != WL_CONNECTED) return;
  announced = true;
  String host = deviceName;
  host.toLowerCase();
  // La app busca el servicio _esp32lora._tcp; así no hay que escribir la IP
  if (!MDNS.begin(host.c_str())) {
    Serial.println("[local] mDNS no disponible: en la app habrá que escribir la IP");
    return;
  }
  MDNS.setInstanceName(deviceName);
  MDNS.addService("esp32lora", "tcp", LOCAL_API_PORT);
  Serial.printf("[local] Control local en http://%s.local (%s)\n", host.c_str(), WiFi.localIP().toString().c_str());
}

}  // namespace

namespace local_api {

void begin(const String& id, CommandHandler onCommand) {
  key = config_store::localKey();
  deviceId = id;
  deviceName = config_store::deviceName();
  handler = onCommand;
  commandQueue = xQueueCreate(1, sizeof(Command));
  outcomeQueue = xQueueCreate(1, sizeof(Outcome));
  stateMutex = xSemaphoreCreateMutex();
  if (!commandQueue || !outcomeQueue || !stateMutex) {
    Serial.println("[local] Sin memoria: control local desactivado");
    return;
  }
  takeSnapshot();

  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = LOCAL_API_PORT;
  config.stack_size = 8192;
  config.max_open_sockets = 4;
  config.lru_purge_enable = true;  // con todas las conexiones ocupadas, cierra la más antigua
  config.recv_wait_timeout = 3;
  config.send_wait_timeout = 3;
  if (httpd_start(&server, &config) != ESP_OK) {
    server = nullptr;
    Serial.println("[local] No se pudo iniciar el control local");
    return;
  }
  httpd_uri_t hello = {"/v1/hello", HTTP_POST, onHello, nullptr};
  httpd_uri_t call = {"/v1/call", HTTP_POST, onCall, nullptr};
  httpd_register_uri_handler(server, &hello);
  httpd_register_uri_handler(server, &call);
}

void loop() {
  if (!server) return;
  announce();

  static Command command;
  if (xQueueReceive(commandQueue, &command, 0) == pdTRUE) {
    Outcome outcome = {command.seq, false, ""};
    if (millis() - command.queuedAt > LOCAL_API_COMMAND_MAX_AGE_MS) {
      // El loop estuvo ocupado con otra orden: mover el motor tarde sería una sorpresa
      strlcpy(outcome.error, "El gateway estaba ocupado; la orden no se ejecutó", sizeof(outcome.error));
    } else {
      CommandResult result = handler(reinterpret_cast<const uint8_t*>(command.data), command.length);
      outcome.ok = result.reply && result.ok;
      if (!outcome.ok) {
        strlcpy(outcome.error, result.reply ? result.error.c_str() : "Orden repetida o inválida", sizeof(outcome.error));
      }
    }
    takeSnapshot();
    xQueueOverwrite(outcomeQueue, &outcome);
  }

  if (millis() - lastSnapshot >= LOCAL_API_SNAPSHOT_MS) takeSnapshot();
}

}  // namespace local_api
