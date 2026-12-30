# Control local (sin servidor)

La app controla el motor hablando directamente con el gateway, con el teléfono en **la misma red Wi-Fi**. Sirve cuando no hay internet o broker_api no responde. Desde fuera de esa red sigue haciendo falta el servidor.

```mermaid
flowchart LR
    APP["App Android"] -- "desde cualquier parte" --> API["broker_api"] --> GW["Gateway"]
    APP -- "misma red Wi-Fi<br/>(control local)" --> GW
    GW -- LoRa --> NODO["Nodo + relé"]
```

Código: `src/gateway/local_api.cpp` (gateway) y, en la app, `src/lib/localProtocol.ts` (firma), `src/lib/localGateways.ts` (claves y estado), `src/lib/motorRoute.ts` (elige el camino) y `src/pages/LocalControl.tsx` (prepararlo).

## Usarlo

1. El gateway debe estar vinculado y conectado al Wi-Fi (sin vincular solo abre el portal).
2. En la app: **Que funcione también sin internet** en la tarjeta del dispositivo, o **Usar el modo local** en la pantalla de inicio de sesión. La app busca el gateway; si no aparece, escribe la IP que muestra la pantalla LCD.
3. Pulsa **BOOT** un momento (menos de 1 s) y suéltalo: la clave aparece 45 s en la LCD y en el monitor serie. Escríbela en la app.

Solo se hace una vez por teléfono. **Conviene hacerlo antes de que falle el servidor.**

## Cómo elige la app el camino

El botón del motor es uno solo:

| Servidor responde | Gateway conectado al servidor | Camino |
|---|---|---|
| Sí | Sí | Servidor |
| Sí | No | Red local |
| No | — | Red local |

- La app comprueba el servidor cada 10 s (cada 4 s si no responde) y antes de una orden si la última respuesta es más vieja. Al volver, regresa sola al servidor.
- Una orden pasa sola al otro camino **solo si es seguro que no se envió**. Si pudo ejecutarse, la app lee el estado real por la red local: si el motor ya cumplió, la da por buena; si no, avisa y no la repite.
- Lo hecho en modo local no queda en el historial ni en las estadísticas del servidor: al reconectar, el gateway solo envía el estado actual.
- Con sesión, solo el dueño usa este camino.

## El botón BOOT

BOOT según cuánto se presione con el equipo funcionando: menos de 1 s muestra la clave; 5 s abre el portal de configuración.

## Seguridad

- **Estar en el Wi-Fi no basta**: hace falta la clave local del equipo, de 16 caracteres al azar (~79 bits). Solo la ve quien puede tocar el gateway.
- **La clave no viaja por la red.** Cada petición y cada respuesta llevan una firma HMAC-SHA256 con un reto de un solo uso que vence a los 15 s: una petición capturada no se puede repetir y otro equipo no puede fingir el estado.
- **No va cifrado**: quien esté en la misma red podría ver si el motor está encendido, pero no cambiarlo. Por aquí no se envían claves de Wi-Fi ni tokens.
- **Quitar el acceso**: la clave cambia al borrar todo (BOOT 3 s al encender) o al vincular el equipo de nuevo, y todos los teléfonos la pierden. No se puede quitar a un solo teléfono: no se la des a quien solo tenga el dispositivo compartido.
- En el teléfono se guarda cifrada (Android Keystore) y se borra al cerrar sesión.
- Alguien en la misma red puede saturar el gateway con peticiones y dificultar el control local; no puede mover el motor así.

Las reglas del motor no cambian: el estado que se muestra es el que confirmó el nodo, y el nodo se apaga solo si pasa 3 min sin oír al gateway.

## Protocolo

HTTP, puerto 80, solo POST con JSON. Se anuncia por mDNS como `_esp32lora._tcp`, con el nombre `ESP32-LORA-XXXX`. Los ajustes están en `include/gateway_config.h` (`LOCAL_API_*`).

**`POST /v1/hello`** — sin firma. Devuelve `{"app":"esp32-lora","v":1,"name":"ESP32-LORA-A1B2","nonce":"…"}`.

**`POST /v1/call`** — firmada:

```json
{ "nonce": "<reto>", "body": "{\"action\":\"motor\",\"id\":\"<uuid>\",\"value\":true}", "mac": "<hex>" }
```

- `mac` = HMAC-SHA256(clave sin guiones, `"req\n" + nonce + "\n" + body`).
- `body` es texto, para firmar exactamente los mismos bytes. Acciones: `{"action":"state"}` o el mismo comando `motor` que llega por MQTT.

Respuesta: `{"body":"…","mac":"…"}`, con `mac` = HMAC-SHA256(clave, `"res\n" + nonce de la petición + "\n" + body`). El `body` trae:

| Campo | Qué es |
|---|---|
| `ok`, `error` | Si se ejecutó o por qué no |
| `state` | Lo mismo que se publica en `devices/{id}/state` |
| `deviceId`, `name` | Qué equipo es |
| `nonce` | Reto para la siguiente petición |
| `stale` | `true`: el reto había vencido. **No se ejecutó nada**; repetir con el nuevo |

Una clave incorrecta recibe `401 {"error":"key"}`.

El servidor HTTP corre en su propia tarea y pasa la orden al loop por una cola, igual que MQTT. Una orden que esperó más de 5 s se descarta en lugar de mover el motor tarde.

## Probar sin el ESP32

En la carpeta de la app, `pnpm gateway:sim` levanta un gateway simulado. Desde el emulador de Android se usa escribiendo la IP `10.0.2.2:8080`.

## Pendiente

- Configurar Wi-Fi y servidor desde la app (hoy, portal web).
- Red propia del gateway cuando no hay router.
- App de escritorio.
