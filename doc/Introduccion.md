# FreeRTOS en ESP32 para Robot Autónomo

## Contexto del proyecto

Como parte de mi desarrollo, quiero conectar el robot a mi teléfono mediante una aplicación móvil nativa en SwiftUI, con dos objetivos principales:

- Controlar **dirección y velocidad** del robot de forma remota.
- Recibir **telemetría** sobre el estado del robot (sensores, batería, etc.).

### ¿Por qué ESP32?

Decidí usar el ESP32 para aprovechar su **antena de WiFi integrada**, que me permite establecer comunicación directa con el iPhone sin hardware adicional. Investigando descubrí dos características clave:

1. **Dos núcleos** (Core 0 y Core 1) que pueden ejecutar tareas en paralelo real, no solo concurrente.
2. El framework está basado en **C/C++** con el modelo clásico de `setup()` y `loop()` infinito.

### ¿Por qué FreeRTOS?

El modelo de un solo `loop()` infinito presenta un problema crítico para un robot autónomo: **si una sola parte del código se bloquea o falla, todo el robot deja de responder**. Por ejemplo, si la lectura de un sensor I2C se cuelga, los motores siguen con el último comando recibido y el robot puede chocar.

Por eso elegí **FreeRTOS**, un sistema operativo en tiempo real (RTOS) que ya viene integrado en el ESP32. Me permite:

- Dividir el código en **tareas independientes** que se ejecutan en paralelo.
- Asignar **prioridades** para garantizar que lo crítico (control de motores, parada de emergencia) siempre tenga preferencia.
- **Aislar fallos**: si una tarea de telemetría se cuelga, las tareas de control siguen funcionando.
- Aprovechar los **dos núcleos** del ESP32 distribuyendo tareas entre ellos.

---

## 1. ¿Qué es FreeRTOS?

FreeRTOS es un sistema operativo en tiempo real de código abierto, diseñado específicamente para microcontroladores. En lugar de escribir un programa monolítico, se divide el código en **tareas** que un **scheduler** (planificador) ejecuta repartiendo el tiempo del CPU.

En el ESP32 está integrado a nivel de framework:
- **ESP-IDF** es FreeRTOS directamente.
- **Arduino-ESP32** corre sobre FreeRTOS (el `loop()` clásico es en realidad una tarea más).

---

## 2. Conceptos fundamentales

### 2.1 Tareas (Tasks)

Una tarea es una función que corre indefinidamente en su propio contexto de ejecución. Cada tarea tiene:

- Su propio **stack** (memoria para variables locales).
- Una **prioridad** (0 = idle, valores más altos = más prioritarios).
- Opcionalmente, un **core asignado** (`xTaskCreatePinnedToCore`).

```cpp
void TaskMotores(void *pvParameters) {
    for (;;) {
        // lógica de control de motores
        vTaskDelay(pdMS_TO_TICKS(20)); // cede el CPU durante 20ms
    }
}

xTaskCreatePinnedToCore(
    TaskMotores,   // función
    "Motores",     // nombre (debug)
    4096,          // tamaño de stack en bytes
    NULL,          // parámetros
    2,             // prioridad
    NULL,          // handle
    1              // core (0 o 1)
);
```

**Regla crítica:** nunca usar `delay()` ni bucles ocupados (`while` sin ceder). Siempre usar `vTaskDelay` o `vTaskDelayUntil` para liberar el CPU.

### 2.2 Comunicación entre tareas

Las tareas no deben compartir variables directamente. Se comunican mediante mecanismos seguros:

- **Queues (colas):** una tarea publica datos, otra los consume. Ideal para pasar lecturas de sensores → controlador, o comandos del WiFi → motores.
- **Semáforos:** señalización del tipo "algo ocurrió, despierta".
- **Mutexes:** protegen recursos compartidos (ej. el bus I2C si dos tareas lo usan).
- **Event Groups y Task Notifications:** sincronización más liviana y rápida.
  

### 2.3 Prioridades y scheduling
FreeRTOS es *preemptive*: una tarea de mayor prioridad puede interrumpir a una de menor prioridad en cualquier momento. Esto obliga a diseñar una jerarquía estricta. 

Para nuestro robot autónomo, la asignación de prioridades se estructurará de la siguiente manera:

| Nivel de Prioridad | Tarea Típica                                                                    | Frecuencia / Timing              | Notas                                                                       |
| :----------------- | :------------------------------------------------------------------------------ | :------------------------------- | :-------------------------------------------------------------------------- |
| **Crítica (Alta)** | Parada de emergencia, lectura de IMU, control PID de motores.                   | En el orden de 100Hz - 500Hz     | No pueden esperar. Si se bloquean, el robot pierde el control físico.       |
| **Media**          | Sensores de distancia (ToF/Ultrasonido), fusión sensorial, navegación autónoma. | En el orden de 20Hz - 50Hz       | Procesan el entorno para tomar decisiones de ruta.                          |
| **Baja**           | Telemetría, comunicación Wi-Fi, Logging por puerto serie.                       | Asíncrona / Según disponibilidad | Si el Wi-Fi experimenta lag, el robot debe seguir operando de forma segura. |

### 2.4 Memoria y stack

Cada tarea consume RAM por su stack. Dimensionar mal puede causar **stack overflow**. Para medir el uso real:

```cpp
UBaseType_t highWater = uxTaskGetStackHighWaterMark(NULL);
```

---

## 3. Arquitectura propuesta para el robot

Distribución sugerida entre los dos cores del ESP32:

### Core 0 — Comunicación
- WiFi y conexión con la app SwiftUI
- Envío de telemetría
- Recepción de comandos de control

### Core 1 — Control en tiempo real
- Lectura de sensores (IMU, encoders, ultrasonido) — 100–500 Hz
- Fusión sensorial y odometría
- Máquina de estados / planificación
- Control de actuadores (PID de motores, servos)

**Flujo típico:**
```
[Sensores] → queue → [Fusión] → queue → [Planificador] → queue → [Motores]
                                              ↑
                                              queue ← [Comandos WiFi]
[Estado del robot] → queue → [Telemetría WiFi] → App SwiftUI
```

---

## 4. Buenas prácticas

1. **Empezar simple:** 2–3 tareas (sensor, lógica, motores) antes de armar la arquitectura completa.
2. **Ciclos fijos con `vTaskDelayUntil`:** garantiza frecuencia exacta sin deriva acumulada, esencial para el PID.
3. **Evitar bloqueos largos:** cualquier I/O o red debe tener timeout.
4. **ISRs:** desde una interrupción solo se pueden llamar funciones con sufijo `...FromISR`.
5. **Watchdog:** el ESP32 mata tareas que monopolizan el CPU. Siempre ceder con `vTaskDelay` o `taskYIELD()`.
6. **Depuración:** `vTaskList()` y `uxTaskGetSystemState()` permiten ver el estado de las tareas en runtime.

---

## 5. Recursos para profundizar

- Documentación oficial de Espressif sobre FreeRTOS en ESP-IDF (tiene particularidades multi-core).
- *Mastering the FreeRTOS Real Time Kernel* — Richard Barry (libro gratuito).
- Proyecto inicial sugerido: parpadear varios LEDs en tareas separadas con queues entre ellas para internalizar el modelo mental.

---

## 6. Definiciones de Arquitectura para los Puntos Pendientes

### 6.1. Protocolo de Comunicación (ESP32 <-> SwiftUI)
Se opta por **WebSockets (TCP)** sobre Wi-Fi como protocolo principal, manteniendo **BLE (Bluetooth Low Energy)** como fallback de configuración.

* **¿Por qué WebSockets?:** A diferencia de HTTP (request-response), WebSocket permite un canal dúplex completo abierto. La app de SwiftUI puede enviar ráfagas de comandos de movimiento (joystick) y el ESP32 puede escupir la telemetría en el mismo canal sin la sobrecarga de cabeceras HTTP en cada paquete.
* **Formato de Datos:** Los mensajes se estructurarán en **JSON binario (MessagePack)** o **JSON plano** (si el parsing no satura el Core 0), asegurando una conversión nativa limpia en Swift usando el protocolo `Codable`.

### 6.2. Estructura de Mensajes (Esquema preliminar)

**Comando de Control (App -> Robot):**
```json
{
  "cmd": "drive",
  "v_x": 0.5,    // Velocidad lineal en m/s
  "w_z": 0.1,    // Velocidad angular en rad/s
  "ts": 1716570000
}