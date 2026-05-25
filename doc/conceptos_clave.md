# Conceptos clave del código del semáforo

> Anatomía del código de FreeRTOS pieza por pieza, conectando cada concepto a su línea exacta en `main.cpp`. Al final, ideas concretas de cómo escalar este patrón a sensores reales del robot.

---

## Resumen ejecutivo

El código del semáforo es deliberadamente simple en su lógica (tres LEDs y un loop interno), pero contiene **todos los patrones que vas a usar en el robot real**. Si entiendes este código, ya tienes el 80% del modelo mental de FreeRTOS.

Lo que demuestra, en una línea:

> Cuatro tareas independientes, distribuidas entre los dos cores del ESP32, comunicándose por queues y protegiendo recursos compartidos con mutex, todas con prioridades y frecuencias distintas, sin compartir variables globales.

| Concepto                          | Dónde está en el código                                              |
| --------------------------------- | -------------------------------------------------------------------- |
| Crear tareas                      | `xTaskCreatePinnedToCore` en `setup()`                               |
| Distribuir entre cores            | Último parámetro (0 o 1) de cada `xTaskCreatePinnedToCore`           |
| Comunicación productor-consumidor | `xQueueSend` en `TaskSemaforo` → `xQueueReceive` en `TaskTelemetria` |
| Protección de recurso compartido  | `xSemaphoreTake` y `xSemaphoreGive` alrededor de `Serial.printf`     |
| Timing determinista               | `vTaskDelayUntil` en `TaskHeartbeat`                                 |
| Timing relativo                   | `vTaskDelay` en `TaskSemaforo`                                       |
| Máquina de estados                | `enum EstadoSemaforo` + `switch` en `TaskSemaforo`                   |

---

## Concepto 1: La tarea como unidad de ejecución

En FreeRTOS, una tarea es una función con tres características:

1. Recibe un puntero a parámetros (`void *pvParameters`), aunque no lo uses.
2. Tiene un `for(;;)` infinito interno — nunca retorna.
3. Siempre cede el CPU en algún punto del ciclo (`vTaskDelay`, queue bloqueante, etc.).

Mira `TaskHeartbeat`, la más corta del código:

```cpp
void TaskHeartbeat(void *pvParameters) {
    TickType_t ultimaEjecucion = xTaskGetTickCount();
    const TickType_t periodo = pdMS_TO_TICKS(500);

    bool estado = false;
    for (;;) {
        estado = !estado;
        digitalWrite(PIN_LED_INTERNO, estado ? HIGH : LOW);
        vTaskDelayUntil(&ultimaEjecucion, periodo);
    }
}
```

Las primeras dos líneas son **inicialización** — corren una sola vez cuando la tarea arranca. El `for(;;)` es el **ciclo de trabajo** — corre indefinidamente. La llamada a `vTaskDelayUntil` es donde la tarea **cede el control al scheduler** para que otras tareas puedan correr.

Esto es directamente análogo a cómo funciona el `run loop` de iOS: tienes un loop infinito atendiendo eventos, pero cedes el control entre eventos para que el sistema pueda hacer otras cosas. La diferencia es que aquí tú controlas cuándo ceder.

## Concepto 2: Crear la tarea y asignarla a un core

Una función-tarea por sí sola no hace nada. Hay que **registrarla con el scheduler** en `setup()`:

```cpp
xTaskCreatePinnedToCore(
    TaskSemaforo,   // función a ejecutar
    "Semaforo",     // nombre para debugging
    4096,           // tamaño del stack en bytes
    NULL,           // parámetros (puntero, NULL si no hay)
    3,              // prioridad: mayor número = más importante
    NULL,           // handle (NULL si no necesitas referenciarla luego)
    1               // core: 0 o 1
);
```

El último parámetro es lo que hace especial al ESP32 frente a otros microcontroladores con FreeRTOS: **puedes elegir en qué de los dos cores corre la tarea**.

En el código del semáforo:

```cpp
xTaskCreatePinnedToCore(TaskSemaforo,   "Semaforo",   4096, NULL, 3, NULL, 1);
xTaskCreatePinnedToCore(TaskHeartbeat,  "Heartbeat",  2048, NULL, 1, NULL, 1);
xTaskCreatePinnedToCore(TaskTelemetria, "Telemetria", 4096, NULL, 2, NULL, 0);
xTaskCreatePinnedToCore(TaskMonitor,    "Monitor",    3072, NULL, 1, NULL, 0);
```

Lectura: las tareas de control van al Core 1, las de comunicación al Core 0. Cuando agregues WiFi, va a Core 0 también, porque el stack de WiFi ya corre ahí.

## Concepto 3: Prioridades y preemptive scheduling

FreeRTOS es un scheduler **preemptive**: en cualquier momento, una tarea de mayor prioridad puede interrumpir a una de menor prioridad.

En el código:

| Tarea            | Prioridad | Implicación                                              |
| ---------------- | --------- | -------------------------------------------------------- |
| `TaskSemaforo`   | 3         | Cuando le toca cambiar de estado, interrumpe a las demás |
| `TaskTelemetria` | 2         | Corre cuando el semáforo está durmiendo                  |
| `TaskHeartbeat`  | 1         | Corre en los huecos que dejan las demás                  |
| `TaskMonitor`    | 1         | Igual: prioridad baja                                    |

Esto es **crítico** para el robot. Lectura de IMU y control de motores deben tener prioridad alta — si el sistema está saturado, prefieres que se atrase la telemetría antes que el control. Una telemetría retrasada llega tarde a la app, pero un control retrasado choca el robot contra una pared.

## Concepto 4: `vTaskDelay` vs `vTaskDelayUntil`

Esta es la distinción más sutil pero la que más impacto tiene en el control real.

**`vTaskDelay(N)`** — duerme N ticks **a partir de ahora**:

```cpp
for (;;) {
    hacerAlgo();           // toma 7ms (variable)
    vTaskDelay(pdMS_TO_TICKS(100));
}
// Ciclo real: 107ms, 105ms, 108ms... (deriva acumulada)
```

**`vTaskDelayUntil(&ultima, N)`** — duerme hasta que N ticks hayan pasado **desde la última ejecución**:

```cpp
TickType_t ultima = xTaskGetTickCount();
for (;;) {
    hacerAlgo();           // toma 7ms (variable)
    vTaskDelayUntil(&ultima, pdMS_TO_TICKS(100));
}
// Ciclo real: 100ms, 100ms, 100ms... (exacto)
```

En el código, `TaskHeartbeat` usa `vTaskDelayUntil` porque queremos parpadeo a frecuencia exacta. `TaskSemaforo` usa `vTaskDelay` porque la duración de cada estado es lo que importa, no la frecuencia global.

**Para el PID de motores siempre se usa `vTaskDelayUntil`**, porque el término derivativo del PID depende del intervalo entre muestras. Si el intervalo varía, el cálculo del PID está mal.

## Concepto 5: Queues como mecanismo de comunicación

Una queue es un **canal FIFO** entre tareas. Es la forma segura de pasar datos sin compartir variables.

En el código:

```cpp
colaTelemetria = xQueueCreate(10, sizeof(PaqueteTelemetria));
```

Esto crea una queue con capacidad para 10 paquetes, cada uno del tamaño de la estructura `PaqueteTelemetria`.

**Productor** (`TaskSemaforo`):
```cpp
PaqueteTelemetria paquete = {
    .estado          = estadoActual,
    .timestamp_ms    = millis(),
    .sensor_simulado = (int)random(0, 100)
};
xQueueSend(colaTelemetria, &paquete, pdMS_TO_TICKS(10));
```

**Consumidor** (`TaskTelemetria`):
```cpp
PaqueteTelemetria paqueteRecibido;
if (xQueueReceive(colaTelemetria, &paqueteRecibido, portMAX_DELAY) == pdPASS) {
    // procesar paquete
}
```

Tres cosas importantes pasan aquí:

1. **`xQueueSend` hace una COPIA** del struct dentro de la queue. El productor puede modificar su variable local sin afectar al consumidor.
2. **`xQueueReceive` con `portMAX_DELAY`** bloquea la tarea hasta que haya datos. **No consume CPU mientras espera**. El scheduler la "despierta" cuando llega un paquete.
3. **Las tareas nunca tocan la misma variable**. Esto elimina toda una categoría de bugs.

Si vienes de Combine en Swift, una queue de FreeRTOS es conceptualmente como un `PassthroughSubject` con buffer — productor publica, consumidor está suscrito, y se entrega de forma asíncrona.

## Concepto 6: Mutex para proteger recursos compartidos

Algunas cosas en el ESP32 son **únicas** y no pueden ser usadas por dos tareas al mismo tiempo. Por ejemplo: el puerto Serial. Si `TaskTelemetria` y `TaskMonitor` intentan imprimir a la vez, los mensajes salen entremezclados.

La solución es un **mutex** (mutual exclusion):

```cpp
mutexSerial = xSemaphoreCreateMutex();

if (xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(100)) == pdTRUE) {
    Serial.printf("...");  // sección crítica
    xSemaphoreGive(mutexSerial);
}
```

El patrón es siempre el mismo: **Take → usar → Give**. Solo una tarea puede tener el mutex a la vez; las demás esperan.

Olvidar el `Give` causa **deadlock**: todas las tareas que necesitan el mutex quedan bloqueadas para siempre.

En el robot, el bus I2C es el caso clásico: si tienes IMU y barómetro en el mismo bus, una tarea no puede empezar a leer la IMU mientras otra tarea está leyendo el barómetro. Un mutex sobre el bus I2C resuelve esto.

## Concepto 7: Máquina de estados explícita

El semáforo es una máquina de estados con tres estados y transiciones determinísticas. En el código se ve clarísimo:

```cpp
enum EstadoSemaforo {
    ROJO,
    AMARILLO,
    VERDE
};

void TaskSemaforo(void *pvParameters) {
    EstadoSemaforo estadoActual = ROJO;
    for (;;) {
        // 1. Acción del estado actual
        switch (estadoActual) {
            case ROJO:     /* encender LED rojo, duración 5000 */    break;
            case VERDE:    /* encender LED verde, duración 4000 */   break;
            case AMARILLO: /* encender LED amarillo, duración 1500 */ break;
        }

        // 2. Esperar
        vTaskDelay(pdMS_TO_TICKS(duracion_ms));

        // 3. Transición al siguiente estado
        switch (estadoActual) {
            case ROJO:     estadoActual = VERDE;    break;
            case VERDE:    estadoActual = AMARILLO; break;
            case AMARILLO: estadoActual = ROJO;     break;
        }
    }
}
```

Este patrón de **"actuar según estado → esperar → decidir siguiente estado"** es exactamente el que vas a usar para la lógica de navegación del robot. La diferencia es que las transiciones ya no serán fijas: dependerán de sensores (`if obstáculo_detectado → estado = EVITAR`).

---

## Cómo se conecta esto con sensores reales del robot

Esta sección es donde el ejercicio académico se vuelve útil. Cada concepto del semáforo se proyecta directamente a una pieza del robot.

### Patrón 1: Sensor periódico → Queue → Control

La lectura de la mayoría de sensores sigue exactamente el patrón del semáforo:

```cpp
void TaskLecturaIMU(void *pvParameters) {
    TickType_t ultima = xTaskGetTickCount();
    const TickType_t periodo = pdMS_TO_TICKS(5);  // 200 Hz

    for (;;) {
        // 1. Leer sensor (usa mutex del I2C si el bus es compartido)
        if (xSemaphoreTake(mutexI2C, pdMS_TO_TICKS(10)) == pdTRUE) {
            DatosIMU datos = leerIMU();
            xSemaphoreGive(mutexI2C);

            // 2. Publicar a queue
            xQueueSend(colaIMU, &datos, 0);
        }

        // 3. Esperar siguiente ciclo con timing exacto
        vTaskDelayUntil(&ultima, periodo);
    }
}
```

Compara esto con `TaskSemaforo`: misma estructura, distinto sensor. Esa es la belleza del patrón.

### Patrón 2: Múltiples sensores con diferentes frecuencias

Cada sensor tiene su propia frecuencia óptima:

| Sensor                         | Frecuencia típica | Por qué                                  |
| ------------------------------ | ----------------- | ---------------------------------------- |
| IMU (acelerómetro, giroscopio) | 100-1000 Hz       | Cambia rápido, datos ruidosos            |
| Encoders de ruedas             | 100-200 Hz        | Para integración de odometría            |
| Ultrasonido (HC-SR04)          | 10-20 Hz          | El propio sensor tarda ~30ms por lectura |
| LIDAR económico                | 5-10 Hz           | Mecánicamente limitado                   |
| Voltaje de batería             | 1 Hz              | Cambia lento                             |
| Temperatura                    | 0.5 Hz            | Cambia muy lento                         |

Cada uno es **su propia tarea**, con su propia frecuencia, alimentando la misma queue (o queues separadas según convenga). El scheduler hace el malabarismo, tú solo declaras las tareas.

### Patrón 3: Fusión sensorial

Una tarea que **consume múltiples queues** para producir una estimación combinada:

```cpp
void TaskFusionSensorial(void *pvParameters) {
    DatosIMU imu;
    DatosEncoder enc;

    for (;;) {
        // Esperar al sensor más rápido (IMU)
        xQueueReceive(colaIMU, &imu, portMAX_DELAY);

        // Tomar la última lectura de encoders si hay (sin bloquear)
        xQueuePeek(colaEncoders, &enc, 0);

        // Algoritmo de fusión (filtro complementario, Kalman, etc.)
        Pose pose = fusionar(imu, enc);

        // Publicar pose estimada para la tarea de control
        xQueueSend(colaPose, &pose, 0);
    }
}
```

Esta tarea es **la inteligencia espacial** del robot: convierte sensores crudos en "dónde estoy y hacia dónde voy".

### Patrón 4: Control con setpoint dinámico

El controlador PID de motores consume:
- La pose estimada (de la fusión).
- El comando que viene de la app (desde la queue del WebSocket).

Y produce: velocidades PWM para cada motor.

```cpp
void TaskControlMotores(void *pvParameters) {
    TickType_t ultima = xTaskGetTickCount();
    const TickType_t periodo = pdMS_TO_TICKS(10);  // 100 Hz

    PID pidIzq, pidDer;
    ComandoMovimiento cmd = { 0, 0, 0 };

    for (;;) {
        // Tomar el comando más reciente si hay uno (no bloquear)
        xQueueReceive(colaComandos, &cmd, 0);

        // Tomar la pose actual (bloqueante hasta que llegue)
        Pose pose;
        xQueueReceive(colaPose, &pose, pdMS_TO_TICKS(20));

        // Calcular salida PID
        float pwmIzq = pidIzq.calcular(cmd.vx - cmd.vz, pose.v_izq);
        float pwmDer = pidDer.calcular(cmd.vx + cmd.vz, pose.v_der);

        // Aplicar a motores
        aplicarPWM(pwmIzq, pwmDer);

        // Ciclo determinista
        vTaskDelayUntil(&ultima, periodo);
    }
}
```

Aquí ves los conceptos del semáforo aplicados: `vTaskDelayUntil` para timing, dos queues como entrada, una salida a hardware, todo en una tarea aislada.

### Patrón 5: Watchdog / supervisor

Una tarea que monitorea las demás y actúa si algo deja de responder. Análogo a `TaskMonitor` del semáforo, pero con lógica de seguridad:

```cpp
void TaskWatchdog(void *pvParameters) {
    for (;;) {
        // Si la última pose recibida tiene más de 500ms, algo malo pasa
        uint32_t edad_pose = millis() - ultimaPose.timestamp_ms;
        if (edad_pose > 500) {
            pararMotoresInmediato();
            registrarFalla("Pose stale");
        }

        // Si la app no envía comandos hace más de 1s, parar
        uint32_t edad_cmd = millis() - ultimoComando.timestamp_ms;
        if (edad_cmd > 1000) {
            pararMotoresInmediato();
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
```

Este patrón es **crítico para seguridad** del robot. En el código del WebSocket que escribimos antes, ya lo implementamos como timeout en `xQueueReceive` de `TaskControl`. Esto sería una versión más explícita.

---

## Arquitectura completa proyectada

Cuando integres todo lo que vas a aprender, el sistema queda así:

```
CORE 0 — Comunicación                CORE 1 — Control en tiempo real
─────────────────────                ───────────────────────────────
TaskWebSocket (P2)                   TaskLecturaIMU (P5, 200 Hz)
  ↓ comandos                           ↓ datos IMU
[colaComandos]                       [colaIMU]
                                       ↓
TaskTelemetria (P1)                  TaskLecturaEncoders (P5, 200 Hz)
  ↑ paquetes                           ↓ ticks
[colaTelemetria]                     [colaEncoders]
                                       ↓
                                     TaskFusionSensorial (P3, 100 Hz)
                                       ↓ pose
                                     [colaPose]
                                       ↓
                                     TaskControlMotores (P4, 100 Hz)
                                       ↓ PWM
                                     [motores físicos]

                                     TaskWatchdog (P2, 10 Hz)
                                     TaskNavegacion (P2, 20 Hz)
```

Cada flecha es una queue. Cada caja es una tarea independiente. Cada tarea tiene su prioridad (P1-P5) y frecuencia. **Y todo este sistema se construye con los mismos patrones del semáforo**, multiplicados.

---

## Lo que vale la pena recordar

Si tuviera que reducir todo este documento a tres ideas, serían:

1. **Una tarea es una función con `for(;;)` que cede el CPU en algún punto.** Todo lo demás (queues, mutexes, prioridades) son herramientas para que múltiples tareas convivan limpiamente.

2. **No compartir variables — comunicar por mensajes.** Las queues son tu canal por defecto. Las variables globales protegidas por mutex son la excepción, no la regla.

3. **El timing importa.** `vTaskDelay` para "hacer pausas", `vTaskDelayUntil` para "mantener frecuencia exacta". Para control en lazo cerrado, siempre `vTaskDelayUntil`.

Con estos tres principios, ya puedes diseñar la arquitectura del robot. El resto del aprendizaje es saber cuándo aplicar cada herramienta — y eso solo viene programando.