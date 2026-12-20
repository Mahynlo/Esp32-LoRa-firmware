#include "lcd.h"

#include <LiquidCrystal_I2C.h>
#include <Wire.h>

#include "common_config.h"
#include "pins.h"

namespace {

// Un renglón más largo que la pantalla se desplaza; de este largo en adelante se corta
constexpr size_t TEXT_MAX = 64;

struct Screen {
  char line[LCD_ROWS][TEXT_MAX + 1];
};

LiquidCrystal_I2C* display = nullptr;

Screen pageText{};
Screen messageText{};
bool messageActive = false;
unsigned long messageUntil = 0;

// Renglón que se está mostrando (completo) y su desplazamiento
char current[LCD_ROWS][TEXT_MAX + 1];
size_t offset[LCD_ROWS];
unsigned long nextScrollAt[LCD_ROWS];

// Lo que hay ahora en la pantalla: solo se reescriben los caracteres que cambian
char shown[LCD_ROWS][LCD_COLUMNS];

// UTF-8 → caracteres de la pantalla (HD44780, ROM A00: sin acentos ni ñ).
// Letras latinas U+00C0–U+00FF (UTF-8 0xC3 0x80–0xBF) a su letra sin acento.
const char LATIN[] =
    "AAAAAAACEEEEIIII"
    "DNOOOOOxOUUUUYTs"
    "aaaaaaaceeeeiiii"
    "dnooooo/ouuuuyty";
constexpr char DEGREE = static_cast<char>(0xDF);  // ° en la ROM de la pantalla

void toLcd(const char* in, char* out) {
  size_t n = 0;
  const auto* s = reinterpret_cast<const uint8_t*>(in ? in : "");
  while (*s && n < TEXT_MAX) {
    uint8_t c = *s++;
    if (c < 0x80) {
      out[n++] = c >= 0x20 ? static_cast<char>(c) : ' ';
      continue;
    }
    uint8_t next = *s;
    if (c == 0xC3 && next >= 0x80 && next <= 0xBF) {
      out[n++] = LATIN[next - 0x80];
      s++;
    } else if (c == 0xC2 && next == 0xB0) {
      out[n++] = DEGREE;
      s++;
    } else if (c == 0xC2 && (next == 0xA1 || next == 0xBF)) {
      s++;  // ¡ ¿: se omiten
    } else {
      while ((*s & 0xC0) == 0x80) s++;  // otro carácter: se salta entero
      out[n++] = '?';
    }
  }
  out[n] = '\0';
}

void render() {
  if (!display) return;
  const Screen& text = messageActive ? messageText : pageText;
  unsigned long now = millis();

  for (int row = 0; row < LCD_ROWS; row++) {
    if (strcmp(text.line[row], current[row]) != 0) {
      strcpy(current[row], text.line[row]);
      offset[row] = 0;
      nextScrollAt[row] = now + LCD_SCROLL_PAUSE_MS;
    }

    // Renglón largo: avanza de a un carácter; al llegar al final, pausa y vuelve al inicio
    size_t length = strlen(current[row]);
    if (length > LCD_COLUMNS && static_cast<long>(now - nextScrollAt[row]) >= 0) {
      size_t last = length - LCD_COLUMNS;
      if (offset[row] >= last) {
        offset[row] = 0;
        nextScrollAt[row] = now + LCD_SCROLL_PAUSE_MS;
      } else {
        offset[row]++;
        nextScrollAt[row] = now + (offset[row] == last ? LCD_SCROLL_PAUSE_MS : LCD_SCROLL_STEP_MS);
      }
    }

    char window[LCD_COLUMNS];
    const char* from = current[row] + min(offset[row], length);
    for (int col = 0; col < LCD_COLUMNS; col++) {
      window[col] = *from ? *from++ : ' ';
    }

    int first = -1;
    int lastChanged = -1;
    for (int col = 0; col < LCD_COLUMNS; col++) {
      if (window[col] == shown[row][col]) continue;
      if (first < 0) first = col;
      lastChanged = col;
    }
    if (first < 0) continue;

    display->setCursor(first, row);
    for (int col = first; col <= lastChanged; col++) {
      display->write(static_cast<uint8_t>(window[col]));
      shown[row][col] = window[col];
    }
  }
}

bool probe(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

// El PCF8574 responde en 0x20–0x27 y el PCF8574A en 0x38–0x3F (según los puentes A0–A2).
// De fábrica casi siempre es 0x27 o 0x3F. No debe haber otro dispositivo en esos rangos.
uint8_t findAddress() {
  if (probe(0x27)) return 0x27;
  if (probe(0x3F)) return 0x3F;
  for (uint8_t address = 0x20; address <= 0x26; address++) {
    if (probe(address)) return address;
  }
  for (uint8_t address = 0x38; address <= 0x3E; address++) {
    if (probe(address)) return address;
  }
  return 0;
}

}  // namespace

namespace lcd {

bool begin() {
  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  Wire.setClock(LCD_I2C_CLOCK_HZ);

  uint8_t address = findAddress();
  if (address == 0) {
    Serial.println("[lcd] Sin pantalla en el bus I2C (SDA D21, SCL D22): se sigue sin ella");
    return false;
  }

  display = new LiquidCrystal_I2C(address, LCD_COLUMNS, LCD_ROWS);
  display->init();
  display->backlight();
  display->clear();
  memset(shown, ' ', sizeof(shown));
  Serial.printf("[lcd] Pantalla %dx%d en la dirección 0x%02X\n", LCD_COLUMNS, LCD_ROWS, address);
  return true;
}

bool present() { return display != nullptr; }

void print(const char* line1, const char* line2) {
  toLcd(line1, pageText.line[0]);
  toLcd(line2, pageText.line[1]);
  if (!messageActive) render();
}

void message(const char* line1, const char* line2, unsigned long durationMs) {
  toLcd(line1, messageText.line[0]);
  toLcd(line2, messageText.line[1]);
  messageActive = true;
  messageUntil = millis() + durationMs;
  render();
}

void loop() {
  if (!display) return;
  if (messageActive && static_cast<long>(millis() - messageUntil) >= 0) messageActive = false;
  render();
}

int page(int count) {
  if (count <= 1) return 0;
  return static_cast<int>((millis() / LCD_PAGE_INTERVAL_MS) % count);
}

void formatDuration(unsigned long seconds, char* out, size_t size) {
  if (seconds < 60) {
    snprintf(out, size, "%lus", seconds);
  } else if (seconds < 3600) {
    snprintf(out, size, "%lum%02lus", seconds / 60, seconds % 60);
  } else if (seconds < 86400) {
    snprintf(out, size, "%luh%02lum", seconds / 3600, (seconds / 60) % 60);
  } else {
    snprintf(out, size, "%lud%02luh", seconds / 86400, (seconds / 3600) % 24);
  }
}

}  // namespace lcd
