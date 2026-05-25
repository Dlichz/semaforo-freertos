/*
 * Ejemplo práctico: Semáforo inteligente con FreeRTOS en ESP32
 * Proyecto: Robot móvil diferencial
 *
 * Demuestra los conceptos fundamentales:
 *   - Múltiples tareas corriendo en paralelo
 *   - Distribución entre Core 0 y Core 1
 *   - Comunicación entre tareas con Queue
 *   - Protección de recurso compartido con Mutex
 *   - Timing determinista con vTaskDelayUntil
 *   - Prioridades distintas
 *
 * Hardware:
 *   - ESP32 (cualquier modelo)
 *   - LED Rojo    -> GPIO 25
 *   - LED Amarillo-> GPIO 26
 *   - LED Verde   -> GPIO 27
 *   - LED interno -> GPIO 2 (heartbeat)
 *   - Cada LED con resistencia de 220Ω a GND
 */

#include <Arduino.h>

// ============================================================
// CONFIGURACIÓN DE PINES
// ============================================================
#define PIN_LED_ROJO 25
#define PIN_LED_AMARILLO 26
#define PIN_LED_VERDE 27
#define PIN_LED_INTERNO 2

// ============================================================
// ESTADOS DEL SEMÁFORO
// ============================================================
enum EstadoSemaforo
{
  ROJO,
  AMARILLO,
  VERDE
};

// ============================================================
// ESTRUCTURA DE DATOS PARA TELEMETRÍA
// ============================================================
struct PaqueteTelemetria
{
  EstadoSemaforo estado;
  uint32_t timestamp_ms;
  int sensor_simulado;
};

// ============================================================
// HANDLES DE OBJETOS FreeRTOS
// ============================================================
QueueHandle_t colaTelemetria;
SemaphoreHandle_t mutexSerial;

// ============================================================
// PROTOTIPOS DE FUNCIONES // Protocolo de tareas (necesario en PlatformIO)
// ------------------------------------------------------------
// En PlatformIO (que usa C++ estándar) es necesario declarar
// los prototipos antes de usarlos. En Arduino IDE el preprocesador
// los genera automáticamente, pero aquí no.
// ============================================================
void TaskSemaforo(void *pvParameters);
void TaskHeartbeat(void *pvParameters);
void TaskTelemetria(void *pvParameters);
void TaskMonitor(void *pvParameters);

// ============================================================
// TAREA 1: Control del semáforo
// ============================================================
void TaskSemaforo(void *pvParameters)
{
  EstadoSemaforo estadoActual = ROJO;

  for (;;)
  {
    digitalWrite(PIN_LED_ROJO, LOW);
    digitalWrite(PIN_LED_AMARILLO, LOW);
    digitalWrite(PIN_LED_VERDE, LOW);

    uint32_t duracion_ms = 0;
    switch (estadoActual)
    {
    case ROJO:
      digitalWrite(PIN_LED_ROJO, HIGH);
      duracion_ms = 5000;
      break;
    case VERDE:
      digitalWrite(PIN_LED_VERDE, HIGH);
      duracion_ms = 4000;
      break;
    case AMARILLO:
      digitalWrite(PIN_LED_AMARILLO, HIGH);
      duracion_ms = 1500;
      break;
    }

    PaqueteTelemetria paquete = {
        .estado = estadoActual,
        .timestamp_ms = millis(),
        .sensor_simulado = (int)random(0, 100)};

    xQueueSend(colaTelemetria, &paquete, pdMS_TO_TICKS(10)); // Envía datos a la cola (no bloqueante), el primer paramtero es el identificador de la cola, el segundo es un puntero a los datos a enviar, el tercero es el tiempo máximo que se bloqueará si la cola está llena (en este caso, 10 ms)
    // pdMS_TO_TICKS indica cuánto tiempo espera la tarea si la cola está llena antes de poder insertar el elemento. La macro convierte 10 milisegundos a "ticks" del sistema operativo, que es la unidad de tiempo que FreeRTOS usa internamente. Si la cola no tiene espacio y transcurren esos 10 ms sin poder enviar, la función retorna un error.
    vTaskDelay(pdMS_TO_TICKS(duracion_ms)); // Bloquea la tarea durante la duración del estado actual del semáforo (convertida a ticks)

    switch (estadoActual)
    {
    case ROJO:
      estadoActual = VERDE;
      break;
    case VERDE:
      estadoActual = AMARILLO;
      break;
    case AMARILLO:
      estadoActual = ROJO;
      break;
    }
  }
}

// ============================================================
// TAREA 2: Heartbeat
// La función TaskHeartbeat es una tarea de FreeRTOS que hace parpadear un LED interno de forma periódica.
// Recibe un parámetro pvParameters que no se usa dentro de esta tarea, pero la firma es la habitual para las funciones de tarea de FreeRTOS.
// La primera línea obtiene el recuento actual de ticks del kernel con xTaskGetTickCount() y lo guarda en ultimaEjecucion.
// Esta variable se usa como referencia para el temporizador periódico, de modo que el periodo de parpadeo sea estable incluso si la tarea tarda un poco en ejecutarse.
// Luego se calcula el periodo deseado en ticks con pdMS_TO_TICKS(500), equivalente a 500 milisegundos
// Dentro del bucle infinito for (;;) la tarea invierte el estado de la variable estado y escribe ese valor en el pin del LED interno con digitalWrite.Después de cambiar el LED,
// llama a vTaskDelayUntil(&ultimaEjecucion, periodo), que bloquea la tarea hasta que haya transcurrido el intervalo completo desde la última activación, manteniendo un parpadeo regular
// ============================================================
void TaskHeartbeat(void *pvParameters)
{
  TickType_t ultimaEjecucion = xTaskGetTickCount(); // Obtiene el número de ticks transcurridos desde que se arrancó el scheduler y lo guarda como referencia para el delay periódico
  const TickType_t periodo = pdMS_TO_TICKS(500);

  bool estado = false;
  for (;;)
  {
    estado = !estado;
    digitalWrite(PIN_LED_INTERNO, estado ? HIGH : LOW);
    vTaskDelayUntil(&ultimaEjecucion, periodo);
  }
}

// ============================================================
// TAREA 3: Telemetría
// ============================================================
void TaskTelemetria(void *pvParameters)
{
  PaqueteTelemetria paqueteRecibido;

  for (;;)
  {
    if (xQueueReceive(colaTelemetria, &paqueteRecibido, portMAX_DELAY) == pdPASS)
    {
      if (xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(100)) == pdTRUE)
      {

        const char *nombreEstado = "?";
        switch (paqueteRecibido.estado)
        {
        case ROJO:
          nombreEstado = "ROJO";
          break;
        case AMARILLO:
          nombreEstado = "AMARILLO";
          break;
        case VERDE:
          nombreEstado = "VERDE";
          break;
        }

        Serial.printf("[TELEMETRIA] t=%lu ms | Estado=%s | Sensor=%d | Core=%d\n",
                      paqueteRecibido.timestamp_ms,
                      nombreEstado,
                      paqueteRecibido.sensor_simulado,
                      xPortGetCoreID());

        xSemaphoreGive(mutexSerial);
      }
    }
  }
}

// ============================================================
// TAREA 4: Monitor del sistema
// ============================================================
void TaskMonitor(void *pvParameters)
{
  for (;;)
  {
    vTaskDelay(pdMS_TO_TICKS(5000));

    if (xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(100)) == pdTRUE)
    {
      Serial.println("\n--- MONITOR DEL SISTEMA ---");
      Serial.printf("Heap libre: %u bytes\n", ESP.getFreeHeap());
      Serial.printf("Core del monitor: %d\n", xPortGetCoreID());
      Serial.printf("Tick count: %lu\n", xTaskGetTickCount());
      Serial.println("---------------------------\n");
      xSemaphoreGive(mutexSerial);
    }
  }
}

// ============================================================
// SETUP
// ============================================================
void setup()
{
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== Semáforo FreeRTOS en ESP32 (PlatformIO) ===\n");

  pinMode(PIN_LED_ROJO, OUTPUT);
  pinMode(PIN_LED_AMARILLO, OUTPUT);
  pinMode(PIN_LED_VERDE, OUTPUT);
  pinMode(PIN_LED_INTERNO, OUTPUT);

  colaTelemetria = xQueueCreate(10, sizeof(PaqueteTelemetria));
  if (colaTelemetria == NULL)
  {
    Serial.println("ERROR: no se pudo crear la queue");
    while (1)
      ;
  }

  mutexSerial = xSemaphoreCreateMutex();
  if (mutexSerial == NULL)
  {
    Serial.println("ERROR: no se pudo crear el mutex");
    while (1)
      ;
  }

  // CORE 1: Control en tiempo real
  xTaskCreatePinnedToCore(TaskSemaforo, "Semaforo", 4096, NULL, 3, NULL, 1);   // Crea la tarea de control del semáforo en el Core 1 con prioridad 3 (más alta), 4096 bytes de stack, sin parámetros, y sin necesidad de guardar el handle de la tarea (NULL)
  xTaskCreatePinnedToCore(TaskHeartbeat, "Heartbeat", 2048, NULL, 1, NULL, 1); // Crea la tarea de heartbeat en el Core 1 con prioridad 1 (más baja), 2048 bytes de stack, sin parámetros, y sin necesidad de guardar el handle de la tarea (NULL)

  // CORE 0: Comunicación y diagnóstico
  xTaskCreatePinnedToCore(TaskTelemetria, "Telemetria", 4096, NULL, 2, NULL, 0); // Crea la tarea de telemetría en el Core 0 con prioridad 2 (media), 4096 bytes de stack, sin parámetros, y sin necesidad de guardar el handle de la tarea (NULL)
  xTaskCreatePinnedToCore(TaskMonitor, "Monitor", 3072, NULL, 1, NULL, 0);       // Crea la tarea de monitor en el Core 0 con prioridad 1 (más baja), 3072 bytes de stack, sin parámetros, y sin necesidad de guardar el handle de la tarea (NULL)

  Serial.println("Tareas creadas. Iniciando scheduler...\n");
}

// ============================================================
// LOOP
// ============================================================
void loop()
{
  vTaskDelay(pdMS_TO_TICKS(1000));
}
