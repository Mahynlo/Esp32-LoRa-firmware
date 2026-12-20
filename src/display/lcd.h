#pragma once

#include <Arduino.h>

// Pantalla LCD 16×2 con módulo I2C PCF8574 (opcional en el gateway y en el nodo).
// Cableado: docs/CABLEADO.md. Pines y ajustes: pins.h y common_config.h.
//
// Si no hay pantalla conectada, begin() lo avisa por el monitor y todas las demás
// funciones no hacen nada: el equipo funciona igual sin ella.
//
// Los textos pueden llevar acentos y ñ (se escriben sin ellos: la pantalla no los tiene).
// Un renglón de más de 16 caracteres se desplaza solo, de ida y vuelta.
namespace lcd {

// Busca la pantalla en el bus I2C (direcciones 0x20–0x27 y 0x38–0x3F) y la inicia
bool begin();
bool present();

// Texto normal del equipo (las "páginas"). Se ve cuando no hay un mensaje activo.
void print(const char* line1, const char* line2);

// Mensaje temporal: tapa las páginas durante durationMs (aviso de un evento o error)
void message(const char* line1, const char* line2, unsigned long durationMs);

// Llamar en cada vuelta del loop: desplaza los renglones largos, quita el mensaje vencido
// y escribe solo los caracteres que cambiaron (no parpadea)
void loop();

// Página que toca mostrar: cambia cada LCD_PAGE_INTERVAL_MS, entre 0 y count - 1
int page(int count);

// Duración corta para la pantalla: "45s", "12m05s", "3h12m", "2d04h"
void formatDuration(unsigned long seconds, char* out, size_t size);

}  // namespace lcd
