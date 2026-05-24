# Semáforo: Algo más que simples LEDs

## Armado físico del semáforo en protoboard

> Documentación complementaria al ejemplo de FreeRTOS. Cubre el cableado, las pruebas con multímetro, y reflexiones sobre por qué este "ejercicio escolar" tiene tanto valor pedagógico real.

---

## Por qué un semáforo (y por qué importa)

Casi todo curso introductorio de electrónica empieza con un semáforo. La primera vez que lo hacemos, en la universidad, parece un ejercicio arbitrario: "enciende tres LEDs en secuencia". Pero después de programar varios años y entender cosas como SOLID, programación asíncrona y arquitecturas como VIPER o MVVM, uno se da cuenta de algo: **el semáforo no era sobre LEDs. Era sobre máquinas de estado.**

Una máquina de estado tiene tres componentes:

1. **Un conjunto finito de estados** (Rojo, Amarillo, Verde).
2. **Transiciones definidas** (Rojo → Verde → Amarillo → Rojo).
3. **Una sola acción posible por estado** (encender un LED específico, esperar una duración específica).

Este patrón está en todas partes una vez que aprendes a verlo:

| Dominio                      | Estados                                                       |
| ---------------------------- | ------------------------------------------------------------- |
| Flujo de checkout en una app | `cart → shipping → payment → confirmation`                    |
| Conexión WebSocket           | `desconectado → conectando → conectado → error`               |
| Sesión de autenticación      | `unauthenticated → authenticating → authenticated → expired`  |
| Reproductor de audio         | `stopped → loading → playing → paused → ended`                |
| Pantalla de una app iOS      | una serie de `@State` enum cases con `.transition()`          |
| Robot autónomo               | `idle → exploring → obstacle_detected → avoiding → returning` |

Si entiendes el semáforo, entiendes el patrón. Si entiendes el patrón, escribes mejor código en cualquier lenguaje.

### Una observación adicional

Cuando programas SwiftUI con `@Published` y `@State`, en realidad estás construyendo máquinas de estado donde la UI se redibuja automáticamente al cambiar de estado. La diferencia con FreeRTOS es que en iOS el "scheduler" es el run loop principal y los cambios son event-driven (toques, callbacks de red), mientras que en el ESP32 el scheduler es FreeRTOS y los cambios son time-driven (delays, sensores). Pero el modelo mental es idéntico.

---

## Lista de materiales

| Cantidad | Componente                        | Notas                                            |
| -------- | --------------------------------- | ------------------------------------------------ |
| 1        | ESP32 DevKit (cualquier variante) | El de la foto es un ESP32-WROOM-32               |
| 1        | Protoboard                        | 400 o 830 puntos, con rieles laterales `+` y `−` |
| 3        | LED 5mm                           | Rojo, amarillo y verde                           |
| 3        | Resistencia 220Ω                  | Bandas: rojo-rojo-marrón-dorado                  |
| ~6       | Cables jumper macho-macho         | De distintos colores ayuda mucho                 |
| 1        | Cable micro-USB                   | Para alimentar y programar el ESP32              |
| 1        | Multímetro                        | Aunque sea uno básico de $15 USD                 |

---

## Anatomía del protoboard

Antes del cableado, hay que entender cómo conduce un protoboard internamente. **Este es el concepto que más cuesta al inicio** y la causa principal de circuitos que no funcionan.

### Las dos zonas

**Rieles de alimentación** (los dos pares de filas largas a los costados, marcados con `+` y `−`):
- Cada fila está conectada **horizontalmente a lo largo de todo su recorrido**.
- Sirven para distribuir voltaje (`+`) y tierra (`−`) a múltiples componentes sin tener que tirar cables individuales.
- **Patrón estándar:** un cable desde GND del ESP32 al riel azul, y ya tienes GND disponible para todos los LEDs.

**Filas centrales** (las filas numeradas, típicamente del 1 al 30 o 1 al 63):
- Cada fila se divide en **dos mitades independientes** por un canal central (la ranura física en el medio).
- Cada mitad tiene **5 huecos conectados verticalmente entre sí**.
- La fila 30 del lado izquierdo NO está conectada con la fila 30 del lado derecho. El canal central las separa eléctricamente.

### La regla mental

> Para que dos componentes se conecten entre sí en el protoboard, sus patitas deben estar **en la misma fila Y en la misma mitad** (mismo lado del canal central).

Si una patita está en el lado izquierdo de la fila 30 y otra patita está en el lado derecho de la fila 30, **no están conectadas**, aunque visualmente parezca que sí.

### El error más común al colocar una resistencia

Una resistencia debe ir **acostada cruzando dos filas distintas**:
- Patita 1 en una fila (ej: fila 30).
- Patita 2 en otra fila distinta (ej: fila 35).

Si las dos patitas terminan en la misma fila vertical (mismo grupo de 5 huecos), la resistencia está **cortocircuitada por el protoboard**: la corriente entra y sale por el mismo nodo eléctrico, como si la resistencia no estuviera ahí.

---

## Conexiones del semáforo

| GPIO    | Color del LED           | Conexión Física (Ánodo)                            |
| ------- | ----------------------- | -------------------------------------------------- |
| GPIO 25 | Rojo                    | Va a la pata LARGA del LED Rojo (vía resistencia)  |
| GPIO 26 | Amarillo                | Va a la pata LARGA del LED Amar. (vía resistencia) |
| GPIO 27 | Verde                   | Va a la pata LARGA del LED Verde (vía resistencia) |
| GPIO 2  | LED interno (heartbeat) | (No requiere cableado externo)                     |

## Simulación en protoboard

![Simulación en Fritzing](images/diagramaProtoboard.png)

### Path completo de un LED (ejemplo: el verde)

```
ESP32 pin GPIO 27 (Fila 7 de tu protoboard)
  ↓ Cable Jumper
Fila de la Pata LARGA del LED Verde (ej: Fila 40, Columna E)
  ↓ Pasa por el cuerpo del LED
Fila de la Pata CORTA del LED Verde (ej: Fila 40, Columna C)
  ↓ Resistencia de 220Ω (Cruzando horizontalmente hacia la orilla)
Riel azul lateral con el signo (−) (GND)
  ↓ Cable Negro de retorno
ESP32 pin GND (Fila 3 de tu protoboard)
```

Para los otros dos LEDs, repites el mismo patrón usando otras filas (puedes usar 20-25 para el rojo y 10-15 para el amarillo, por ejemplo). Todos los cátodos terminan en el mismo riel azul.

### Polaridad del LED

Los LEDs solo conducen en una dirección. Conectarlo al revés no lo daña, pero no enciende.

- **Patita larga** = ánodo = lado positivo = va al GPIO (vía resistencia).
- **Patita corta** = cátodo = lado negativo = va a GND.
- Si las patitas están iguales (porque alguien las cortó), el lado del cuerpo del LED con **borde plano** es el cátodo.

### Por qué la resistencia es obligatoria

Los GPIOs del ESP32 dan 3.3V. Un LED típico:
- Cae alrededor de 2V cuando conduce.
- Quiere alrededor de 15-20mA.

Sin resistencia: el LED se quema rápido y el GPIO entrega más corriente de la que puede soportar (~40mA máximo absoluto, pero conviene no acercarse). Con 220Ω, la corriente que circula es:

```
I = (3.3V - 2V) / 220Ω ≈ 6mA
```

Suficiente para que el LED se vea bien, lejos de cualquier límite. Si solo tienes resistencias de 330Ω o 470Ω, también funcionan (el LED se verá un poco más tenue pero igual de visible).

La resistencia **no tiene polaridad**: puedes ponerla en cualquier dirección.

### Por qué estos GPIOs específicos

GPIO 25, 26 y 27 son **pines sin restricciones** del ESP32: no afectan el arranque, no tienen funciones especiales, y pueden configurarse como salida sin problemas.

Otros pines como GPIO 0, 2, 12 y 15 tienen funciones especiales durante el boot (modo de arranque, configuración de flash). Para el robot eventualmente vas a usar muchos GPIOs, conviene memorizar los **pines libres de problemas**:

```
GPIO 4, 5, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33
```

## Verificación con multímetro

Antes de energizar el ESP32, conviene probar el circuito con el multímetro. Esto evita cargar el código y perseguir un problema de software que en realidad es de hardware.

### Configuración del multímetro

- **Punta roja** → terminal `VΩmA` (positivo).
- **Punta negra** → terminal `COM` (común/negativo).

Las funciones que vas a usar:

| Símbolo  | Función     | Cuándo                      |
| -------- | ----------- | --------------------------- |
| `🔊` o `▷ | `           | Continuidad / diodo         | Verificar conexiones |
| `Ω`      | Resistencia | Medir resistencias          |
| `V⎓`     | Voltaje DC  | Medir voltajes en operación |

### Test inicial del multímetro

1. Selector en continuidad.
2. Toca las dos puntas entre sí.
3. Debe pitar y marcar cerca de `0Ω`. Esto confirma que el multímetro funciona.

### Pruebas previas a energizar (ESP32 sin USB)

**Cables jumper:**

Toca una punta a cada extremo del cable. Debe pitar. Los cables baratos a veces tienen el alma rota dentro del aislante.

**Resistencias:**

Selector en `Ω`, rango 2kΩ. Toca una punta a cada patita. Debe marcar entre 209 y 231 (220Ω ±5%). Si marca 2.2kΩ o 22Ω, tienes una resistencia equivocada.

Lectura de las bandas: **rojo-rojo-marrón-dorado** = 22 × 10 = 220Ω con ±5% de tolerancia.

**LEDs:**

Selector en modo diodo (`▷|`). Punta roja al ánodo (patita larga), punta negra al cátodo (patita corta). El LED debe encender débilmente y la pantalla mostrar entre 1.8 y 2.5 (caída de voltaje en volts). Al revés: no enciende y marca `OL`.

**Cableado completo (sin energía):**

| Prueba                           | Cómo                                              | Resultado esperado                        |
| -------------------------------- | ------------------------------------------------- | ----------------------------------------- |
| Continuidad GPIO → ánodo del LED | Una punta en GPIO 27, otra en ánodo del LED verde | Debe pitar                                |
| Continuidad cátodo → GND         | Una punta en cátodo, otra en pin GND del ESP32    | Debe pitar                                |
| Ausencia de corto GPIO → GND     | Una punta en GPIO 27, otra en GND                 | **NO debe pitar** (crítico)               |
| Resistencia total del path       | Selector `Ω` 2kΩ, una punta en GPIO, otra en GND  | Entre 220Ω y 500Ω, o `OL` según polaridad |

Si la prueba de "sin corto" pita: el GPIO está conectado directo a GND sin pasar por la resistencia y el LED. Al energizar, dañas el pin. **No conectes USB hasta resolver esto.**

Repite las cuatro pruebas para los tres LEDs.

---
## Conexión en protoboard

![Simulación en Fritzing](images/conexionProtoboard.jpeg)

### Pruebas con el ESP32 energizado

Solo después de pasar las pruebas anteriores, conecta el USB y carga este código mínimo (sin FreeRTOS aún) para verificar que el hardware responde:

```cpp
void setup() {
  pinMode(25, OUTPUT);
  pinMode(26, OUTPUT);
  pinMode(27, OUTPUT);
}
void loop() {
  digitalWrite(25, HIGH); delay(500); digitalWrite(25, LOW);
  digitalWrite(26, HIGH); delay(500); digitalWrite(26, LOW);
  digitalWrite(27, HIGH); delay(500); digitalWrite(27, LOW);
}
```

Si los tres LEDs encienden en secuencia, el hardware está perfecto.

**Voltaje en el GPIO mientras el LED debería estar encendido:**

Selector `V⎓`, rango 20V. Punta negra en GND, punta roja en el pin GPIO. Debe marcar entre 3.0 y 3.3V.

Cuando el LED debería estar apagado: misma medición, debe marcar entre 0 y 0.1V.
