# Cableado ESP32 + LoRa DX-LR30 + Relé HL-52S + LCD 16×2 I2C

Hardware de los dos equipos: el **gateway** (ESP32 + LoRa, con Wi-Fi) y el **nodo** del motor (ESP32 + LoRa + relé), cada uno con una **pantalla LCD 16×2 por I2C** opcional: modelo de cada placa, pines usados, colores de cable por conexión, alimentación, configuración de software y verificaciones.

> **Resumen**
> - **MCU:** ESP32 DevKit de 30 pines (módulo ESP32-WROOM-32) sobre un shield de expansión con jack DC.
> - **Radio:** DX-LR30-900M22S (Semtech SX1262) en adaptador **DX-PJ27-V1.2**, por **SPI**.
> - **Relés:** módulo **HL-52S V1.0** de 2 canales, activo en bajo, con optoacopladores.
> - **Pantalla (opcional):** LCD **16×2** con módulo I2C **PCF8574**: 4 cables, datos por **D21 (SDA)** y **D22 (SCL)**, alimentada a **5 V**. Sin ella el equipo funciona igual.
> - **Alimentación del LoRa:** 3.3 V (medido: **3.27 V** en el pin VCC del shield, jumper JUMP en 3.3V).
> - **Cables:** dupont hembra–hembra en tiras; colores definidos abajo. **Rojo = 3.3 V, negro = GND, naranja con etiqueta "5V" = 5 V (JD-VCC del relé y VCC de la LCD), café = GND de la LCD.**

---

## 1. Hardware

### 1.1 ESP32 DevKit (30 pines)

| Característica | Detalle |
|---|---|
| Módulo | ESP32-WROOM-32 (marcado "ESP-32" en el blindaje metálico) |
| CPU | Xtensa LX6 doble núcleo, 240 MHz |
| Flash | 4 MB (típico en esta placa) |
| Conectividad | Wi-Fi 2.4 GHz + Bluetooth |
| USB | USB-C con conversor USB-serial (CH340) |
| Botones | **EN** (reset) y **BOOT** |
| Lógica | **3.3 V** (los GPIO no toleran 5 V) |
| Pines | 2 tiras de 15 |

Orden físico de las tiras (como en la serigrafía de la placa):

```
Tira superior:  VIN  GND  D13  D12  D14  D27  D26  D25  D33  D32  D35  D34  VN   VP   EN
Tira inferior:  3V3  GND  D15  D2   D4   D16  D17  D5   D18  D19  D21  RX0  TX0  D22  D23
```

Notas de los GPIO relevantes:
- **GPIO 34, 35, 36 (VP) y 39 (VN):** solo entrada, sin pull-up/pull-down internos.
- **GPIO 0, 2, 5, 12, 15:** pines de arranque (strapping). **GPIO 5** se usa como NSS del LoRa; funciona sin problema porque en reposo queda en alto, igual que su estado de arranque.
- **GPIO 1 (TX0) y 3 (RX0):** serial USB (monitor y programación); no usar.

### 1.2 Shield de expansión ESP32 (30 pines)

| Elemento | Detalle |
|---|---|
| Entrada DC | Jack **DC 6.5–16 V** |
| USB de alimentación | USB-C y micro-USB (USB5V) |
| Jumper **JUMP** | Selecciona el voltaje de los pines **V/VCC** del shield: **5V** o **3.3V**. **Debe estar en 3.3V.** |
| Filas por GPIO | Cada GPIO tiene **3 pines: S (señal), V (voltaje) y G (tierra)**. Las señales van **solo en S**. |
| Bloque de alimentación | 4× GND, 2× 3.3V, 2× 5V |
| Bloque auxiliar | GND, VCC, D21, D22 (2 filas) |
| LED | PWR-LED |

### 1.3 Módulo LoRa

| Característica | Detalle |
|---|---|
| Módulo | **DX-LR30-900M22S** (DX-SMART) |
| Chip | **Semtech SX1262** |
| Banda | 850–930 MHz (usamos **915 MHz**, banda ISM 902–928 MHz de México) |
| Potencia TX | hasta +22 dBm |
| Interfaz | **SPI** + BUSY, NRST, DIO1 y switch de RF (TXEN/RXEN) |
| Oscilador | **Cristal, no TCXO** → en RadioLib `tcxoVoltage = 0.0` |
| Alimentación | **3.3 V** (máx. 3.7 V; nunca 5 V) |
| Adaptador | **DX-PJ27-V1.2**: conector macho 2×6 y conector SMA para antena |

Conector del DX-PJ27, visto con la serigrafía de frente y el conector a la derecha (▶ = fila de alimentación):

```
            Columna izq.   Columna der.
   Fila 1 ▶   VCC            GND
   Fila 2     NSS            NRST
   Fila 3     MOSI           SCK
   Fila 4     DIO1           MISO
   Fila 5     DIO2           BUSY
   Fila 6     RXEN           TXEN
```

### 1.4 Módulo de relés

| Característica | Detalle |
|---|---|
| Módulo | **HL-52S V1.0**, 2 canales |
| Relés | Songle **SRD-05VDC-SL-C** (bobina 5 V; contactos 10 A @ 250 VCA / 30 VCD) |
| Disparo | **Activo en bajo** (LOW = relé encendido) |
| Aislamiento | Optoacopladores; jumper **JD-VCC ↔ VCC** |
| Header de control | `Gnd  In1  In2  Vcc` |
| Bloque de alimentación | `JD-VCC  VCC  GND` (con jumper amarillo de fábrica) |
| Bornes de potencia | NO / COM / NC por relé |

### 1.5 Pantalla LCD 16×2 con módulo I2C

La pantalla trae soldado atrás un módulo **PCF8574**: un expansor que recibe los datos por **I2C** (2 cables: SDA y SCL) y maneja los 16 pines de la LCD. Por eso se conecta con solo 4 cables.

| Característica | Detalle |
|---|---|
| Pantalla | LCD de caracteres **16×2** (controlador HD44780 o compatible), luz de fondo |
| Módulo I2C | **PCF8574T** (dirección **0x27**) o **PCF8574AT** (dirección **0x3F**). El firmware la detecta sola |
| Conector | 4 pines: `GND  VCC  SDA  SCL` |
| Alimentación | **5 V**. A 3.3 V la mayoría casi no muestra texto |
| Consumo | ~20–30 mA con la luz de fondo encendida |
| Velocidad I2C | 100 kHz (máximo del PCF8574) |
| Contraste | Perilla azul (potenciómetro) del módulo I2C |
| Luz de fondo | Jumper de 2 pines del módulo I2C: quitado = siempre apagada |
| Pull-ups | El módulo trae resistencias (4.7 kΩ o 10 kΩ) que suben SDA y SCL a su VCC, o sea a **5 V** (ver la nota de la sección 3.4) |
| Caracteres | Sin acentos ni ñ: el firmware los escribe sin acento ("Senal", "conexion") |

---

## 2. Asignación de pines (ESP32)

| Señal | GPIO | Pin en placa | Dirección | Notas |
|---|---|---|---|---|
| LoRa SCK | 18 | D18 | Salida | SPI (VSPI) |
| LoRa MISO | 19 | D19 | Entrada | SPI (VSPI) |
| LoRa MOSI | 23 | D23 | Salida | SPI (VSPI) |
| LoRa NSS | 5 | D5 | Salida | Chip select |
| LoRa NRST | 27 | D27 | Salida | Reset del SX1262 |
| LoRa BUSY | 26 | D26 | Entrada | Estado del SX1262 |
| LoRa DIO1 | 33 | D33 | Entrada | Interrupción (TX listo / RX listo / timeout) |
| LoRa TXEN | 25 | D25 | Salida | Switch de RF (manejado por RadioLib) |
| LoRa RXEN | 32 | D32 | Salida | Switch de RF (manejado por RadioLib) |
| Relé In1 | 16 | D16 | Salida | Activo en bajo |
| Relé In2 | 17 | D17 | Salida | Cableado, pero el firmware aún no lo usa (solo In1) |
| LCD SDA | 21 | D21 | Bidireccional | Datos I2C (pin SDA por defecto del ESP32) |
| LCD SCL | 22 | D22 | Salida | Reloj I2C (pin SCL por defecto del ESP32) |
| LED de estado | 2 | (en la placa) | Salida | LED azul de la placa: estado del motor. Sin cable |
| Botón BOOT | 0 | (en la placa) | Entrada | Solo lo usa el gateway: clave local, portal y borrado. Sin cable |
| LoRa DIO2 | — | — | — | No se conecta |

Libres para uso futuro: D13, D12, D14, D15, D4 y las entradas D34, D35, VP, VN. El bus I2C (D21/D22) admite más dispositivos con otra dirección (un sensor, un reloj RTC), conectados en paralelo a los mismos cables.

---

## 3. Cableado con colores

Regla general: **rojo = 3.3 V**, **negro = GND**, **naranja suelto con etiqueta "5V" = 5 V** (JD-VCC del relé y VCC de la LCD), **café = GND de la LCD**. El naranja de la tira del LoRa es la señal NSS, **no** 5 V.

### 3.1 Módulo LoRa → ESP32 (11 cables + DIO2 libre)

**Tira izquierda** (rojo · naranja · amarillo · verde · azul · morado, sin separar):

| Fila | Pin DX-PJ27 | Color | Pin ESP32 | Fila del shield |
|---|---|---|---|---|
| 1 ▶ | VCC | 🔴 Rojo | VCC (3.3 V) | Bloque GND/VCC/D21/D22 |
| 2 | NSS | 🟠 Naranja | D5 | S |
| 3 | MOSI | 🟡 Amarillo | D23 | S |
| 4 | DIO1 | 🟢 Verde | D33 | S |
| 5 | DIO2 | 🔵 Azul | **sin conectar** (punta con cinta) | — |
| 6 | RXEN | 🟣 Morado | D32 | S |

**Tira derecha** (negro · blanco · gris · morado · azul · verde, sin separar):

| Fila | Pin DX-PJ27 | Color | Pin ESP32 | Fila del shield |
|---|---|---|---|---|
| 1 ▶ | GND | ⚫ Negro | GND | Bloque GND/VCC/D21/D22 |
| 2 | NRST | ⚪ Blanco | D27 | S |
| 3 | SCK | 🩶 Gris | D18 | S |
| 4 | MISO | 🟣 Morado | D19 | S |
| 5 | BUSY | 🔵 Azul | D26 | S |
| 6 | TXEN | 🟢 Verde | D25 | S |

### 3.2 Cómo quedan las tiras del ESP32

```
Tira superior:  VIN  GND  D13  D12  D14  D27     D26   D25    D33    D32     D35  D34  VN  VP  EN
                 -    -    -    -    -   BLANCO  AZUL  VERDE  VERDE  MORADO   -    -   -   -   -
                                         NRST    BUSY  TXEN   DIO1   RXEN

Tira inferior:  3V3  GND  D15  D2   D4   D16     D17     D5       D18   D19     D21       RX0  TX0  D22     D23
                 -    -    -    -    -   (relé)  (relé)  NARANJA  GRIS  MORADO  AMARILLO   -    -   BLANCO  AMARILLO
                                         In1     In2     NSS      SCK   MISO    LCD SDA             LCD SCL MOSI
```

En la tira superior quedan **seguidos morado, verde, verde, azul y blanco** (D32 → D27). En la inferior, **naranja, gris y morado seguidos** (D5, D18, D19), luego el **amarillo de la LCD** (D21), dos pines libres (RX0, TX0), el **blanco de la LCD** (D22) y el **amarillo del LoRa en el último** (D23).

Hay **dos amarillos** en la tira inferior: el de D21 es suelto (LCD) y el de D23 viene en la tira del LoRa. No intercambiarlos: la LCD no aparece y el LoRa falla la prueba de SPI.

### 3.3 Relé HL-52S → ESP32 (6 cables) — solo en el nodo

**Quitar el jumper amarillo JD-VCC ↔ VCC** antes de conectar.

| Pin del relé | Color | Conectar a | Notas |
|---|---|---|---|
| Gnd (header) | ⚫ Negro (suelto) | GND | |
| In1 | 🩶 Gris | D16 | Par gris–blanco unido |
| In2 | ⚪ Blanco | D17 | Par gris–blanco unido |
| Vcc (header) | 🔴 Rojo (suelto) | 3.3 V | Alimenta los optoacopladores a 3.3 V |
| JD-VCC | 🟠 Naranja (suelto, etiqueta **"5V"**) | 5 V (pin 5V del bloque de alimentación o VIN) | Alimenta las bobinas |
| VCC (bloque) | — | sin conectar | |
| GND (bloque) | ⚫ Negro (suelto) | GND | |

Por qué así: con el jumper puesto y todo a 5 V, el HIGH de 3.3 V del ESP32 no apaga del todo el optoacoplador y el relé puede quedarse pegado. Separando las alimentaciones, la lógica queda a 3.3 V y las bobinas a 5 V.

### 3.4 LCD 16×2 I2C → ESP32 (4 cables) — opcional, en el gateway y en el nodo

Todos los cables sueltos. El orden del conector del módulo I2C es `GND  VCC  SDA  SCL`.

| Pin del módulo I2C | Color | Conectar a | Notas |
|---|---|---|---|
| GND | 🟤 Café (suelto) | GND del bloque de alimentación | |
| VCC | 🟠 Naranja (suelto, etiqueta **"5V"**) | **5V** del bloque de alimentación | En el nodo, el otro pin 5V (el primero es el JD-VCC del relé) |
| SDA | 🟡 Amarillo (suelto) | **D21** (fila S) | Datos |
| SCL | ⚪ Blanco (suelto) | **D22** (fila S) | Reloj |

```
   Módulo I2C (atrás de la LCD)           ESP32 / shield
   ┌─────┐
   │ GND ├──── café ─────────────────▶  GND   (bloque de alimentación)
   │ VCC ├──── naranja "5V" ─────────▶  5V    (bloque de alimentación)
   │ SDA ├──── amarillo ─────────────▶  D21   (fila S)
   │ SCL ├──── blanco ───────────────▶  D22   (fila S)
   └─────┘
```

> El shield también tiene un **bloque auxiliar GND / VCC / D21 / D22** (2 filas): sirve como conector I2C. Se pueden usar sus pines **D21, D22 y GND** para la LCD (son los mismos que los de las filas S), pero **no su VCC**: sale al voltaje del jumper JUMP (3.3 V) y ahí ya está el rojo del LoRa. El VCC de la LCD siempre va a un pin **5V**.

**Nota sobre los 5 V en SDA y SCL.** Las resistencias de pull-up del módulo I2C suben SDA y SCL a 5 V, y los GPIO del ESP32 son de 3.3 V. Conectado directo casi siempre funciona (la corriente que entra al ESP32 por esas resistencias es de décimas de miliamperio), pero queda **fuera de especificación**. Opciones:

1. **Convertidor de nivel I2C bidireccional** (módulo de 4 canales con BSS138) entre el ESP32 y la LCD: lado **LV** a 3.3 V, D21 y D22; lado **HV** a 5 V, SDA y SCL de la LCD; los dos GND unidos. Es la opción correcta para la instalación final.
2. **Directo**, como en la tabla de arriba: válido para pruebas en la mesa.

Quitar las resistencias del módulo y poner pull-ups a 3.3 V no se recomienda: el PCF8574 a 5 V pide al menos 0.7 × 5 V = 3.5 V para leer un "1", y 3.3 V queda justo por debajo.

---

## 4. Alimentación

| Punto | Valor | Estado |
|---|---|---|
| VCC del shield (jumper JUMP en 3.3V) | **3.27 V medidos** | ✅ correcto para el LoRa |
| Pines 3.3V del bloque de alimentación | 3.3 V | alternativa para los rojos |
| Pines 5V del bloque de alimentación (2) | 5 V | uno para JD-VCC del relé y otro para VCC de la LCD |
| VIN | 5 V | alternativa para JD-VCC del relé |
| VCC del bloque auxiliar GND/VCC/D21/D22 | igual que JUMP (3.3 V) | rojo del LoRa; **no** para la LCD |

Recomendaciones:
- Para uso final, alimentar por el **jack DC (6.5–16 V)**: ESP32 + 2 relés + LoRa transmitiendo a 22 dBm superan lo cómodo para el USB de una PC (la LCD suma ~30 mA más).
- Opcional: capacitor de **100–470 µF** entre VCC y GND junto al módulo LoRa, para los picos de corriente al transmitir.

---

## 5. Plan de corte de la tira dupont

La tira de 40 cables repite: **café, rojo, naranja, amarillo, verde, azul, morado, gris, blanco, negro**.

| Tramo | Colores | Uso |
|---|---|---|
| 6 | negro, blanco, gris, morado, azul, verde | LoRa 1 · tira derecha |
| 1 | café | repuesto |
| 6 | rojo, naranja, amarillo, verde, azul, morado | LoRa 1 · tira izquierda |
| 7 | gris, blanco, negro, café, rojo, naranja, amarillo | relé (gris–blanco unidos; negro, rojo, naranja sueltos) |
| 6 | verde, azul, morado, gris, blanco, negro | LoRa 2 · tira derecha |
| 1 | café | repuesto |
| 6 | rojo, naranja, amarillo, verde, azul, morado | LoRa 2 · tira izquierda |
| 7 | gris, blanco, negro, café, rojo, naranja, amarillo | segundo negro para GND del bloque del relé; **LCD del nodo**: café, naranja, amarillo y blanco |

Los dos equipos LoRa usan **exactamente los mismos colores en los mismos pines**, y las dos LCD también.

Para la **LCD del gateway** quedan sueltos el café y el amarillo que sobran del tramo del relé; el **naranja y el blanco** hay que tomarlos de otra tira, para conservar los mismos colores que en el nodo. No usar el rojo sobrante para los 5 V: rojo es 3.3 V.

---

## 6. Software

Los pines están en `include/pins.h` y los parámetros de radio en `include/lora_config.h` (iguales en los dos firmwares). El protocolo y la seguridad del enlace: [LORA.md](LORA.md).

Detalles del hardware que el firmware ya respeta:

- **Radio:** 915 MHz, BW 125 kHz, SF9, CR 4/7, sync word privado, preámbulo 8 y `tcxoVoltage = 0.0` (cristal). Para comunicarse, los dos equipos deben compartir frecuencia, BW, SF, CR y sync word.
- **Relé sin "clic" al arrancar:** el pin del relé arranca como entrada (alta impedancia = apagado). Para encender se pone en LOW; para apagar se vuelve a entrada, así el relé se suelta por completo tanto con su Vcc a 3,3 V (cableado de la sección 3.3) como a 5 V.
- **LCD:** el código está en `src/display/` (compartido por los dos firmwares) y usa la librería `marcoschwartz/LiquidCrystal_I2C` (en `lib_deps`). Al arrancar inicia el bus I2C en D21/D22 a 100 kHz (`LCD_SDA_PIN` y `LCD_SCL_PIN` en `include/pins.h`) y **busca la pantalla sola**: primero 0x27 y 0x3F, después el resto de las direcciones del PCF8574. En el monitor serie aparece:
  - `[lcd] Pantalla 16x2 en la dirección 0x27` → encontrada;
  - `[lcd] Sin pantalla en el bus I2C (SDA D21, SCL D22): se sigue sin ella` → no está o está mal conectada. El equipo funciona igual.

  Para que no parpadee, solo reescribe los caracteres que cambian. Los tiempos (cambio de página, avisos, desplazamiento) están en `include/common_config.h`; lo que muestra cada equipo, en la [sección 10](#10-qué-muestra-la-pantalla).

## 7. Verificación

### 7.1 Antes de encender

- [ ] Jumper **JUMP en 3.3V**; VCC medido ≈ 3.3 V (**3.27 V** ✅).
- [ ] Rojo en **VCC** y negro en **GND** (no invertidos).
- [ ] Todas las señales en la **fila S** del shield (continuidad entre el pin usado y la patita del ESP32 con el mismo nombre).
- [ ] Tiras del módulo con **rojo/negro en la fila ▶**, sin pines libres a los lados.
- [ ] Azul de **DIO2** sin conectar, con cinta en la punta.
- [ ] **Antena conectada** antes de cualquier programa que transmita.
- [ ] (Relé) Jumper amarillo quitado; naranja "5V" en JD-VCC.
- [ ] (LCD) Café en GND, naranja "5V" en un pin **5V** (no en el VCC del bloque auxiliar), amarillo en **D21** y blanco en **D22**.
- [ ] El amarillo suelto de la LCD en D21 y el amarillo de la tira del LoRa en D23 (no intercambiados).

### 7.2 Al encender

Si algo se calienta, huele a quemado, el puerto USB se conecta y desconecta solo, o el PWR-LED se comporta raro: **desconectar de inmediato** y revisar la alimentación.

### 7.3 Prueba de diagnóstico (no transmite)

Con el programa de diagnóstico del proyecto de pruebas (`esp32_lora_prueba`). Resultado esperado en el monitor (115200, presionar EN):

```
[OK] BUSY (D26) y NRST (D27)
Sync word: 0x14 0x24
[OK] SPI: naranja D5, gris D18, morado D19, amarillo D23
[OK] DIO1 (verde) esta en GPIO 33
```

| Resultado | Qué revisar |
|---|---|
| BUSY no baja | Azul en D26, blanco en D27, alimentación |
| Sync word `0x00 0x00` | MISO (morado D19), SCK (gris D18), VCC |
| Sync word `0xFF 0xFF` | NSS (naranja D5), MOSI (amarillo D23) |
| DIO1 en otro GPIO | Mover el verde de la tira izquierda a D33 |

TXEN y RXEN se confirman con el enlace: si están mal, la radio inicia pero el alcance es casi nulo. Con los dos firmwares cargados, el monitor del gateway muestra `[lora] Nodo del motor conectado` y la app la señal LoRa.

### 7.4 Prueba de la LCD

No hace falta un programa aparte: el firmware normal busca la pantalla al arrancar. Con el monitor serie abierto (115200), presionar EN:

| Resultado | Qué revisar |
|---|---|
| `[lcd] Pantalla 16x2 en la dirección 0x27` (o `0x3F`) y en la pantalla `Gateway fw …` / `Nodo fw …` | ✅ Listo |
| `[lcd] Sin pantalla en el bus I2C…` | SDA y SCL invertidos (amarillo D21, blanco D22), GND (café), VCC (naranja a 5 V) |
| Se encuentra, pero no se ve texto | Girar la **perilla azul** de contraste; revisar que VCC sea **5 V** |
| Solo una fila de cuadros llenos | Tiene alimentación pero no recibe datos: revisar SDA y SCL |
| Texto correcto pero sin luz de fondo | Jumper de luz de fondo del módulo I2C puesto |
| Caracteres raros o se reinicia el texto | Cables I2C demasiado largos (más de ~50 cm) o falso contacto en un dupont |

---

## 8. Seguridad del lado de potencia (relés)

- Cada relé: **COM + NO** para encender la carga cuando el relé se activa.
- Para motores medianos o de 127/220 VCA, usar el relé para activar un **contactor**; la corriente de arranque de un motor supera fácilmente los 10 A del relé.
- Trabajar la parte de CA **siempre desconectada** y mantener esos cables separados de la parte de bajo voltaje dentro de la caja.
- Primeras pruebas: **sin carga** en los bornes, solo verificar el LED y el clic de cada relé.

---

## 9. Equipos

| Equipo | Contenido | Firmware |
|---|---|---|
| **Nodo** (en la caja, junto al motor) | ESP32 + shield + LR30 + relé HL-52S (+ LCD 16×2 I2C) | `pio run -e nodo -t upload` |
| **Gateway** (donde hay Wi-Fi) | ESP32 + shield + LR30 (+ LCD 16×2 I2C) | `pio run -e gateway -t upload` |
| Nodo STM32 | DX-PJ26 V1.2 + LR30 | Proyecto `stm32_lora` (pruebas de radio; no habla el protocolo cifrado) |

---

## 10. Qué muestra la pantalla

La pantalla alterna **páginas** cada 3 s. Cuando pasa algo (llega una orden, cambia el motor, se pierde el nodo) aparece un **aviso** encima de las páginas durante 4 s (8 s si es un error). Un renglón que no cabe en 16 caracteres se desplaza solo.

### 10.1 Gateway

| Página | Renglón 1 | Renglón 2 |
|---|---|---|
| Motor | `Motor: ENCENDIDO` / `Motor: APAGADO` / `Motor: sin dato` | `fw 0.5.0  3h12m` (versión y tiempo encendido) |
| Nodo | `Nodo LoRa: OK` | `-82dBm SNR 7.5` (cómo oye el gateway al nodo) |
| | `Nodo: buscando` / `Nodo: sin resp.` | `sin respuesta aun` / `revisa el nodo` |
| | `LoRa: ERROR` | `revisa cableado` (el módulo LoRa del gateway no respondió al arrancar) |
| Wi-Fi | `WiFi OK -61 dBm` | `IP 192.168.1.50` |
| | `WiFi: sin conex.` | nombre de la red guardada |
| Servidor | `Servidor: OK` / `Sin servidor` | dirección del servidor |

Avisos:

| Cuándo | Aviso |
|---|---|
| Llega una orden de la app (por el servidor o la red local) | `Orden: ENCENDER` / `enviando al nodo...` |
| El nodo la confirma | `Motor ENCENDIDO` / `confirmado nodo` (o `Comando OK` si el motor ya estaba así) |
| Falla | `Comando: ERROR` y el motivo desplazándose (el mismo que ve la app) |
| El nodo se conecta o deja de responder | `Nodo conectado` con su señal / `Nodo sin resp.` |
| BOOT pulsado menos de 1 s | `Clave: ABCD-EFGH` / `JKMN-PQRS` durante 45 s: clave del [control local](LOCAL.md) |
| BOOT mantenido más de 1 s | `Abrir portal` / `en 3 s (BOOT)` (cuenta regresiva; a los 5 s abre el portal) |
| BOOT soltado antes de los 5 s | `BOOT soltado` / `no se abre el portal` |

**Portal de configuración** (equipo nuevo o BOOT 5 s): alterna `Red de config:` / `ESP32-LORA-XXXX`, `Clave de la red:` / la clave del equipo y `Luego abre:` / `192.168.4.1`. Al guardar muestra `Conectando WiFi`, `Vinculando...` y el resultado (`Vinculado OK` o el error). Para no mostrar la clave en la pantalla: `LCD_SHOW_PORTAL_PASSWORD 0` en `include/gateway_config.h`.

### 10.2 Nodo

| Página | Renglón 1 | Renglón 2 |
|---|---|---|
| Motor | `Motor: ENCENDIDO` / `Motor: APAGADO` | `Gateway OK 12s` (hace cuánto habló) / `Sin gw hace 1m05s` / `esperando gw...` |
| Señal | `Senal gateway` | `-80dBm SNR 6.8` (cómo oye el nodo al gateway) |
| Seguridad (motor encendido) | `Sin gw se apaga` | `en 2m48s` (cuenta regresiva del apagado por seguridad; vuelve a 3 min con cada mensaje del gateway) |
| Equipo (motor apagado) | `Nodo fw 0.5.0` | `activo 3h12m` |

Avisos: `Motor ENCENDIDO` / `orden del gateway` al recibir una orden, y `Motor APAGADO` / `por seguridad: sin gateway` si se apagó solo. Si el módulo LoRa no responde al arrancar: `LoRa: ERROR` / `reinicio en 10 s`.

El gateway consulta al nodo cada 20 s, así que en el nodo `Gateway OK` cuenta de 0 a ~20 s y vuelve a empezar. Si pasa de ~41 s cambia a `Sin gw hace …`.
