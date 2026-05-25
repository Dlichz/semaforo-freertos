# Semáforo Inteligente con FreeRTOS en ESP32

Este proyecto es un ejemplo educativo de **FreeRTOS** que simula un semáforo de tráfico utilizando 4 LEDs. Su objetivo es demostrar los conceptos clave de la programación concurrente y el diseño de sistemas en tiempo real (RTOS).

---

## 🛠️ Hardware y Asignación de Pines

A continuación se detalla la distribución de los LEDs y sus respectivos pines GPIO en el ESP32:

| LED          | GPIO  | Función                                               |
| :----------- | :---: | :---------------------------------------------------- |
| **Rojo**     |  25   | Estado de alto total (Semáforo Rojo).                 |
| **Amarillo** |  26   | Estado de transición/precaución (Semáforo Amarillo).  |
| **Verde**    |  27   | Estado de vía libre (Semáforo Verde).                 |
| **Interno**  |   2   | *Heartbeat* (Indicador visual de latido del sistema). |

---

## 🏗️ Objetos FreeRTOS Globales

Para lograr la sincronización y comunicación segura entre hilos de ejecución, el sistema define los siguientes objetos primitivos:

* **`colaTelemetria` (Queue):** Canal de comunicación seguro (*thread-safe*) entre tareas. Actúa bajo el modelo Productor-Consumidor, donde `TaskSemaforo` produce los datos de estado y `TaskTelemetria` los consume.
* **`mutexSerial` (Mutex):** Exclusión mutua dedicada a proteger el puerto `Serial`. Evita condiciones de carrera (*race conditions*) e impide que dos tareas escriban de forma simultánea, lo que corrompería la salida de datos.

---

## 🚦 Descripción de las 4 Tareas

El sistema distribuye la carga de trabajo de manera concurrente a través de cuatro tareas con prioridades y afinidades de núcleo (*cores*) específicas:

### Tarea 1 — `TaskSemaforo`
* **Núcleo:** Core 1
* **Prioridad:** 3 (La más alta)
* **Descripción:** Controla el ciclo principal del semáforo siguiendo la secuencia estándar: **ROJO (5s) → VERDE (4s) → AMARILLO (1.5s)** de forma cíclica.
* **Flujo en cada cambio de estado:**
  1. Apaga todos los LEDs del semáforo.
  2. Enciende el LED correspondiente al nuevo estado.
  3. Empaqueta una estructura `PaqueteTelemetria` que incluye el estado actual, un *timestamp* y la lectura de un sensor simulado de forma aleatoria.
  4. Envía el paquete a la cola mediante `xQueueSend`.
  5. Bloquea la tarea durante el tiempo asignado al estado usando `vTaskDelay`.

### Tarea 2 — `TaskHeartbeat`
* **Núcleo:** Core 1
* **Prioridad:** 1 (Baja)
* **Descripción:** Genera un parpadeo constante en el LED interno del ESP32 cada 500 ms.
* **Particularidad:** Utiliza `vTaskDelayUntil` en lugar de `vTaskDelay` para garantizar un **timing determinista**. Esto asegura que el período de oscilación sea exacto e independiente del tiempo que tome la ejecución interna de la tarea.

### Tarea 3 — `TaskTelemetria`
* **Núcleo:** Core 0
* **Prioridad:** 2 (Media)
* **Descripción:** Permanece en estado bloqueado esperando datos en la cola (`portMAX_DELAY`). En cuanto un paquete es recibido:
  1. Solicita y toma el `mutexSerial`.
  2. Imprime los datos formateados a través del puerto serie.
  3. Libera el `mutexSerial`.
* **Ventaja:** Al ejecutarse de forma aislada en el Core 0, los procesos de entrada/salida no interfieren con las tareas críticas de tiempo real del semáforo en el Core 1.

### Tarea 4 — `TaskMonitor`
* **Núcleo:** Core 0
* **Prioridad:** 1 (Baja)
* **Descripción:** Cada 5 segundos realiza un diagnóstico preventivo del sistema. Imprime métricas operativas clave como el *heap* libre (memoria disponible), el core activo y el conteo de *ticks* del sistema. Protege la salida compartida utilizando el mismo `mutexSerial`.

---

## ⚙️ Inicialización y Flujo del Programa

### `Setup()`
1. Inicializa la comunicación `Serial` a la velocidad configurada y define los pines de los LEDs como salidas (`OUTPUT`).
2. Instancia la cola `colaTelemetria` con una capacidad máxima de 10 paquetes.
3. Instancia el semáforo tipo Mutex `mutexSerial`.
4. Lanza las 4 tareas de forma concurrente y las ancla a sus respectivos núcleos utilizando `xTaskCreatePinnedToCore`.

### `Loop()`
En arquitecturas orientadas a RTOS sobre Arduino/ESP32, la función `loop()` se ejecuta como una tarea nativa más del *scheduler*. Para evitar el desperdicio de ciclos de CPU y la inanición de tareas de menor prioridad, se mantiene libre llamando únicamente a `vTaskDelay`.

---

## 🎓 Conceptos Clave de RTOS Demostrados

| Concepto                              | Implementación Práctica                                                                                     |
| :------------------------------------ | :---------------------------------------------------------------------------------------------------------- |
| **Tareas Paralelas**                  | Las 4 tareas se ejecutan de forma concurrente gestionadas por el planificador.                              |
| **Dual-Core (Asignación Asimétrica)** | **Core 1:** Exclusivo para control en tiempo real.<br>**Core 0:** Dedicado a comunicaciones y diagnóstico.  |
| **Colas (Queue)**                     | Implementación del patrón Productor-Consumidor entre `TaskSemaforo` y `TaskTelemetria`.                     |
| **Exclusión Mutua (Mutex)**           | Protección de recursos compartidos no reentrantes mediante `Serial.printf`.                                 |
| **Timing Determinista**               | Uso de `vTaskDelayUntil` para evitar la deriva temporal (*jitter*) en el Heartbeat.                         |
| **Gestión de Prioridades**            | Jerarquía estricta para garantizar recursos: `Semáforo (3)` > `Telemetría (2)` > `Heartbeat / Monitor (1)`. |

# 📨 Arquitectura de Comunicación: Queues en FreeRTOS

La comunicación entre hilos de ejecución en este sistema se basa en el uso de **Queues (Colas)** de FreeRTOS. Este mecanismo funciona conceptualmente como una tubería con almacenamiento intermedio (*buffer*): una tarea deposita datos en ella y otra los recoge de forma asíncrona, eliminando la dependencia temporal entre tareas.

---

## 🔄 Diagrama de Flujo de Datos

El siguiente esquema representa el ciclo de vida de un paquete de datos desde que se genera en el bloque de tiempo real hasta que se procesa en el bloque de comunicaciones:

```text
  [ Core 1: Tiempo Real ]                        [ Buffer FIFO ]                        [ Core 0: Comunicaciones ]
   +-------------------+                         +-------------+                         +----------------------+
   |   TaskSemaforo    | --( xQueueSend )------> | [P2][P1][P0] | --( xQueueReceive )---> |    TaskTelemetria    |
   +-------------------+                         +-------------+                         +----------------------+
            |                                           |                                           |
     Cambia estado y                               Almacena hasta                             Bloqueado hasta
   empaqueta telemetría.                        10 estructuras en                          que entra un paquete.
   Continúa sin esperar.                       memoria de forma                           Despierta, toma Mutex
                                                 segura.                                    e imprime por Serial.

Aquí tienes el bloque completo y limpio, listo para copiar y pegar directamente en tu archivo `.md`. He integrado tanto el problema, el patrón de diseño, el diagrama de secuencia y la tabla técnica con un formato homogéneo de documentación de software.

```markdown
# 🔒 Sincronización de Recursos: Mutex para la Protección del Puerto Serial

En sistemas basados en RTOS, la concurrencia puede corromper los flujos de datos si dos tareas acceden simultáneamente a un periférico no reentrante. En este proyecto, utilizamos un **Mutex (Exclusión Mutua)** de FreeRTOS para asegurar la integridad de la salida por el puerto `Serial`.

---

## ⚡ El Problema: Concurrencia sin Mutex

Las tareas `TaskTelemetria` y `TaskMonitor` se ejecutan de manera paralela en el **Core 0**. Si ambas invocan a `Serial.printf()` exactamente al mismo tiempo, los bytes individuales se entrelazan directamente en el buffer del hardware UART, destruyendo el formato de la telemetría y el diagnóstico:

```text
[TELEMETRIA] t=5000 --- MONITOR--- | Estado=VERDE | Heap...

```

*(Resultado corrupto e ilegible)*

El Mutex actúa como un **token o llave única**: la tarea que posee la llave tiene el derecho exclusivo de escribir en el puerto serie; cualquier otra tarea deberá esperar en estado bloqueado a que la llave sea devuelta.

---

## 🏗️ El Patrón de Diseño: Tomar → Usar → Liberar

Para evitar condiciones de carrera, ambas tareas implementan estrictamente la misma estructura de control alrededor de la **Zona Crítica**:

### 📑 Implementación en `TaskTelemetria` (`main.cpp:152-175`)

```cpp
// Intenta tomar el Mutex esperando un máximo de 100 ms
if (xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(100)) == pdTRUE) 
{
    /* -------- INICIO DE LA ZONA CRÍTICA -------- */
    Serial.printf("[TELEMETRIA] t:%lu ms | Estado: %d\n", timestamp, estado);
    /* --------- FIN DE LA ZONA CRÍTICA --------- */

    xSemaphoreGive(mutexSerial); // Libera el recurso de forma obligatoria
}

```

### 📑 Implementación en `TaskMonitor` (`main.cpp:190-198`)

```cpp
// Intenta tomar el mismo Mutex con el mismo timeout
if (xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(100)) == pdTRUE) 
{
    /* -------- INICIO DE LA ZONA CRÍTICA -------- */
    Serial.println("--- MONITOR SYSTEM DIAGNOSTIC ---");
    /* --------- FIN DE LA ZONA CRÍTICA --------- */

    xSemaphoreGive(mutexSerial); // Libera el recurso de forma obligatoria
}

```

---

## 🔄 Diagrama de Colisión Temporal (Paso a Paso)

Cuando ambas tareas compiten por el puerto serie en el mismo instante, el Kernel de FreeRTOS arbitra el acceso de la siguiente manera:

```text
TaskTelemetria           Mutex (Disponible = 1)          TaskMonitor
      │                           │                           │
      ├── xSemaphoreTake() ──────►│ 1 → 0                     │
      │   (Mutex obtenido)        │                           │
      │                           │◄───── xSemaphoreTake() ───┤
      │                           │       (Mutex bloqueado)   │ (Estado: Blocked)
      │                           │                           │ (Espera máx 100ms)
      ├── Ejecuta Zona Crítica    │                           │
      │   Serial.printf()         │                           │
      │                           │                           │
      ├── xSemaphoreGive() ──────►│ 0 → 1                     │
      │   (Recurso liberado)      │                           │
      │                           │─────── (Desbloquea) ─────►│
      │                           │ 1 → 0                     ├── Ejecuta Zona Crítica
      │                           │                           │   Serial.println()
      │                           │                           │
      │                           │◄────── xSemaphoreGive() ──┤
      │                           │ 0 → 1                     │ (Recurso liberado)

```

---

## ⏱️ El Mecanismo de Seguridad: Timeout de 100 ms

La instrucción de bloqueo no es absoluta gracias al segundo parámetro de la función:

```cpp
xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(100))

```

* **Prevención de Inanición (*Starvation*):** Si una tarea retiene el recurso por un problema imprevisto, la tarea competidora no se colgará indefinidamente; tras **100 ms**, la función retornará `pdFALSE`.
* **Tratamiento:** En lugar de bloquear el core, la tarea simplemente omite esa línea de impresión en particular y continúa con su ciclo de ejecución. Este enfoque es crucial para mitigar riesgos de **Deadlock (Interbloqueo)** en sistemas embebidos de tiempo real.

---

## ⚖️ Análisis Comparativo: Mutex vs. Deshabilitar Interrupciones

En sistemas mononúcleo antiguos era común desactivar las interrupciones globales (`noInterrupts()`) para proteger la zona crítica. En microcontroladores modernos y multi-core como el ESP32, el Mutex es la única solución correcta:

| Criterio Técnico          | Deshabilitar Interrupciones ❌                                                                                          | Uso de FreeRTOS Mutex                                                                                                 |
| ------------------------- | ---------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------- |
| **Impacto en el Sistema** | Detiene por completo el *scheduler* y los periféricos, degradando el tiempo real de todo el sistema.                   | **Bloqueo Selectivo:** Solo suspende a las tareas específicas que compiten por el recurso `mutexSerial`.              |
| **Soporte Multinúcleo**   | **Inoperante:** Deshabilitar interrupciones en el Core 0 no impide que el Core 1 acceda al hardware simultáneamente.   | **Soporte Dual-Core:** Funciona de manera nativa cruzando operaciones entre ambos núcleos del ESP32.                  |
| **Eficiencia de CPU**     | Rompe el determinismo y la tarea no puede ceder el control (*yield*) voluntariamente mientras está en la zona crítica. | Las tareas en espera pasan a estado *Blocked*, liberando el pipeline del procesador para procesos de menor prioridad. |

> 📌 **Conclusión de Arquitectura:** El Mutex ofrece la abstracción ideal para proteger estructuras de hardware compartidas (como puertos `Serial`, buses `I2C` o `SPI`) en entornos embebidos multi-tarea y multi-core, garantizando atomicidad sin castigar el rendimiento global del dispositivo.

```

```