#pragma once

// Ajustes comunes al gateway y al nodo.
// Los del gateway están en gateway_config.h; los del enlace LoRa, en lora_config.h.

// Versión del firmware (gateway y nodo). El gateway la informa en devices/{id}/state como "fw"
#define FIRMWARE_VERSION "0.4.0"

// Watchdog: si el loop se congela este tiempo, el ESP32 se reinicia
#define WATCHDOG_TIMEOUT_S 30

// ── Pantalla LCD 16×2 I2C (opcional; sin ella el equipo funciona igual) ──
#define LCD_COLUMNS 16
#define LCD_ROWS 2
#define LCD_I2C_CLOCK_HZ 100000      // el PCF8574 trabaja hasta 100 kHz
#define LCD_PAGE_INTERVAL_MS 3000    // cada cuánto cambia la página de información
#define LCD_REFRESH_MS 500           // cada cuánto se recalcula la página
#define LCD_MESSAGE_MS 4000          // duración de un aviso (motor encendido, nodo conectado...)
#define LCD_ERROR_MS 8000            // duración de un error (alcanza para leerlo desplazado)
#define LCD_SCROLL_STEP_MS 350       // velocidad del desplazamiento de un renglón largo
#define LCD_SCROLL_PAUSE_MS 1500     // pausa al inicio y al final del desplazamiento
