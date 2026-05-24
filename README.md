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