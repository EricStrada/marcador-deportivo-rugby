# Especificación técnica — Sistema de marcador de rugby electrónico

**Versión:** 4.6 **Fecha:** Noviembre 2026 **Estado:** Hardware, software, carcasa del marcador y presupuesto definidos. Pendiente: entrada del panel trasero en el marco y detalle de las uniones, esquema eléctrico y PCB definitivos, y código fuente.

---

## 1. Resumen del sistema

- **2× Marcador**, idénticos entre sí. Cada uno muestra la puntuación de un equipo (0-199) y se configura como local o visitante con un selector. Puede funcionar solo (modo local) o junto al controlador (modo remoto).
- **1× Controlador**, con dos secciones (local a la izquierda, visitante a la derecha): suma o resta puntos a cada marcador y muestra el mismo número. Sus displays también muestran el estado de la comunicación y la configuración (brillo, color).
- **Alimentación 5V.** Cada marcador tiene su propia fuente 5V 4A (pueden estar enchufadas a la misma toma). El controlador se alimenta por USB.
- **Comunicación ESP-NOW** (2,4GHz), bidireccional, alcance de diseño 70-150m con antena externa.

```
            ┌─────────────────────────────────┐
            │           CONTROLADOR           │
            │  [Local 3 díg.]  [Visit. 3 díg.]│
            │  ESP32-DevKitC V4 (USB 5V)      │
            └───────┬─────────────────┬───────┘
             ESP-NOW│ com1            │ com2
        ┌───────────▼──────┐   ┌──────▼────────────┐
        │  MARCADOR LOCAL  │   │ MARCADOR VISITANTE│
        │ ESP32 + 64 LED   │   │ ESP32 + 64 LED    │
        └───────────▲──────┘   └──────▲────────────┘
              5V 4A propia       5V 4A propia
```

---

## 2. Dimensionado y potencia

### 2.1 Segmentos y LED

Los segmentos verticales miden 16 × 2,8cm y los horizontales 13,8 × 2,8cm (capítulo 7). Con tira de 30 LED/m (paso 3,34cm) caben **4 LED** por segmento (13,36cm); 5 LED darían 16,7cm y no caben en ninguno.

| Parámetro | Valor |
| --- | --- |
| Segmento | Verticales 16 × 2,8 cm; horizontales 13,8 × 2,8 cm |
| LED por segmento | 4 (13,36cm) |
| Segmentos por marcador | 16: 14 de los dos dígitos + 2 de la centena, todos de 4 LED |
| LED por marcador | **64** (2,14m de tira) |
| Tira para los 2 marcadores | 4,28m → 1 rollo de 5m (150 LED); sobran 22 LED, unos 5 segmentos de repuesto |

### 2.2 Potencia por marcador

La tira de 30 LED/m a 9W/m da **0,3W por LED** (60mA a 5V en blanco al 100%).

| Consumidor | Potencia | Corriente a 5V |
| --- | --- | --- |
| 64 LED en blanco al 100% (teórico, sin limitar) | 19,2 W | 3,84 A |
| 64 LED en blanco con el nivel 10 de brillo (200 de 255) | ≈ 15 W | ≈ 3,0 A |
| ESP32 con radio (picos de \~0,5A), LED de encendido y LED de estado | ≈ 2,7 W | ≈ 0,55 A |
| **Total, peor caso (blanco, nivel 10)** | **≈ 17,8 W** | **≈ 3,56 A** |
| Típico: un solo color (rojo, ≈20mA/LED), 16 segmentos, nivel 10 | ≈ 6,5 W | ≈ 1,3 A |

**Limitación de brillo por software.** El nivel 10 de brillo no es 255 sino 200 (ajustable hasta 210). Con los 64 LED en blanco, eso limita la corriente de la tira a ≈ 3,0A (≈ 3,2A con 210), en lugar de 3,84A. Con el ESP32, el máximo del marcador es ≈ 3,6A (≈ 3,7A con 210).

### 2.3 Fuente y conector

| Elemento | Dimensionado |
| --- | --- |
| Transformador del marcador | 5V 4A (20W), uno por marcador, sin fusible. Carga ≈ 89% en el peor caso (3,56A) y ≈ 93% con el nivel 10 en 210 (3,71A) |
| Protección | La del propio transformador: comprobar que tenga protección contra cortocircuito y sobrecorriente |
| Conector de entrada | Barril jack DC 5,5 × 2,5mm de panel, con corriente nominal de 5A. La clavija del transformador es de 2,5mm |
| Cable transformador → jack | ≥ 1mm² |
| Controlador | USB-C (5V) con cargador de móvil, powerbank u otra fuente USB de ≥ 1A |

El peor caso (blanco en los 64 LED, nivel 10) no hace falta para mostrar un marcador: con un solo color la carga ronda ≈ 1,3A. Para ganar margen en el transformador se puede bajar el nivel 10 a 180: carga máxima ≈ 81% (≈ 3,25A).

---

## 3. Hardware

### 3.1 Marcador (×2)

#### Componentes

| Función | Componente |
| --- | --- |
| Controlador y radio | ESP32-DevKitC V4 con ESP32-WROOM-32U, soldado a la PCB de 5×7 |
| Antena | Antena 2,4GHz con latiguillo IPEX → SMA (longitud a confirmar: lo habitual son 10-20cm) y conector SMA en un lateral |
| Segmentos | 16 trozos de tira WS2812B 30 LED/m sin funda (IP30), 4 LED cada uno |
| Adaptador de nivel | IC SN74AHCT125N (DIP-14): un canal en la línea de datos, de 3,3V (ESP32) a 5V (tira), con un condensador cerámico de 100nF entre su VCC y GND |
| Resistencia serie de datos | 330Ω entre la salida del adaptador y el DIN del primer segmento |
| Condensador | 1000µF ≥ 10V entre 5V y GND, a la entrada de la tira |
| Alimentación | Transformador 5V 4A; entrada por barril jack DC 5,5 × 2,5mm de panel (5A). Sin fusible |
| Pulsadores | 3 pulsadores con gorro de colores: subir, bajar y emparejar |
| Selector | 1 interruptor-selector local / visitante, protegido por el diseño de la carcasa |
| LED de encendido | LED rojo entre 5V y GND con resistencia de 330Ω (≈ 9mA), sin GPIO |
| LED de estado | 1 LED rojo (sin enlace) y 1 LED verde (enlazado), colocados juntos, cada uno con 220Ω a un GPIO a 3,3V |
| PCB | 1-2 PCB de 2×8 (LED y botones) + 1 PCB de 5×7 (placa ESP32) |
| Cableado | Cables soldados a las PCB, sin regletas ni zócalos |

Con 220Ω a 3,3V el LED rojo de estado circula ≈ 7mA y el verde ≈ 5-6mA. El LED de encendido a 5V con 330Ω circula ≈ 9mA.

#### Conexionado

- **Potencia:** transformador → jack → bus de 5V y GND. Del bus salen: el pin 5V (VIN) del DevKitC, el condensador, el SN74AHCT125N y los 16 segmentos en paralelo. Cada segmento recibe 5V y GND con cable propio (inyección en cada segmento), para evitar caída de tensión.
- **Datos:** GPIO 18 → entrada 1A (pin 2) del SN74AHCT125N → salida 1Y (pin 3) → resistencia de 330Ω → DIN del segmento 0. DOUT de cada segmento va al DIN del siguiente, en serie, hasta el 15. Cable corto entre el IC y el primer segmento (menos de 10cm).
- **Adaptador de nivel SN74AHCT125N:** VCC (pin 14) a 5V, con el cerámico de 100nF pegado entre los pines 14 y 7 (GND). Habilitación 1OE (pin 1) a GND para activar el canal. En los canales no usados: entradas (pines 5, 9 y 12) a GND y habilitaciones (pines 4, 10 y 13) a 5V. Alimentado a 5V, su salida llega a 5V, y sus entradas aceptan los 3,3V del ESP32 (nivel alto mínimo ≈ 2V).
- **GND común** entre ESP32, adaptador y tira. Es obligatorio.
- **Local/visitante:** el selector va a un GPIO con pull-up interno. Abierto = local; a GND = visitante.
- **LED de estado:** LED rojo y LED verde, cada uno con una resistencia de 220Ω a un GPIO (21 y 22); los cátodos a GND.
- **LED de encendido:** LED rojo del bus de 5V a GND a través de 330Ω, sin GPIO.
- **Programación:** el DevKitC va soldado. Programar y probar el firmware antes de soldarlo, o dejar accesible su puerto USB. No conectar el USB mientras el transformador de 5V está conectado, salvo que se compruebe que la placa evita la retroalimentación.

#### Orden de segmentos en la cadena

Nombres de segmento: a (superior), b (superior derecha), c (inferior derecha), d (inferior), e (inferior izquierda), f (superior izquierda), g (central). El segmento k ocupa los LED 4k a 4k+3. El orden físico de cableado se fija en el diseño de PCB y carcasa; el firmware lo recoge en una tabla editable.

| Posición en la cadena | Segmentos | LED (índices) |
| --- | --- | --- |
| 0-6 | Unidades: a, b, c, d, e, f, g | 0-27 |
| 7-13 | Decenas: a, b, c, d, e, f, g | 28-55 |
| 14 | Centena (superior) | 56-59 |
| 15 | Centena (inferior) | 60-63 |

Los 4 LED de un segmento se encienden siempre juntos, así que el sentido de montaje dentro del segmento es indiferente.

#### PCB

- **PCB 2×8 nº 1:** 3 pulsadores y el selector local/visitante.
- **PCB 2×8 nº 2 (opcional, si no cabe todo en una):** LED de encendido y los dos LED de estado, juntos.
- **PCB 5×7:** DevKitC soldado, SN74AHCT125N con su cerámico de 100nF, resistencia serie de datos de 330Ω y condensador de 1000µF.
- Medidas en cm (supuesto: 2×8cm y 5×7cm). Verificar que el DevKitC (≈ 5,4 × 2,8cm) cabe en la 5×7 con el resto de componentes.

#### Mapa de pines (ESP32-DevKitC V4)

Se evitan GPIO 0, 2, 5, 12 y 15 (arranque), 1 y 3 (UART0), 6-11 (flash) y 34-39 (solo entrada, sin pull-up).

| Función | GPIO | Modo |
| --- | --- | --- |
| Datos de la tira (→ SN74AHCT125N, pin 2) | 18 | Salida (RMT) |
| Botón subir | 25 | Entrada, pull-up interno |
| Botón bajar | 26 | Entrada, pull-up interno |
| Botón emparejar | 32 | Entrada, pull-up interno |
| Selector local/visitante | 33 | Entrada, pull-up interno (abierto = local) |
| LED rojo de estado | 21 | Salida |
| LED verde de estado | 22 | Salida |

### 3.2 Controlador (×1)

#### Componentes

| Función | Componente |
| --- | --- |
| Controlador y radio | ESP32-DevKitC V4 con ESP32-WROOM-32U, soldado a la PCB de 5×7. Antena con latiguillo a un conector SMA en un lateral |
| Alimentación | Conector USB-C de la placa (confirmar el tipo de conector de la placa recibida) con salida por un lateral. Cargador de móvil, powerbank u otra fuente de 5V ≥ 1A. El regulador de la placa da 3,3V al resto |
| Displays | 2 módulos de 7 segmentos de 3 dígitos con 74HC595, **estáticos** (sin multiplexado), con las resistencias de limitación en cada dígito. Pines: VCC, GND, SDI, SCLK, LOAD y salida de datos para encadenar el siguiente módulo |
| Botones de valor | 8 pulsadores con gorro de colores (los mismos que en el marcador): 4 por lado, de valor 1, 2, 3 y 5 |
| Interruptor sumar/restar | 1 interruptor-selector (en PCB 2×8), protegido por el diseño de la carcasa |
| Botón de menú | 1 pulsador con gorro de colores (en PCB 2×8) |
| LED de encendido | LED simple entre el pin 5V de la placa y GND con resistencia de 330Ω (≈ 9mA), sin GPIO |
| PCB | 1 PCB de 2×8 (menú y sumar/restar) + 1 PCB de 5×7 (placa ESP32) |
| Cableado | Cables soldados a las PCB; botones de valor, displays y LED con cables entre pines o bornes |

#### Mapa de pines

Hacen falta 10 GPIO (8 botones de valor, sumar/restar y menú) + 3 de pantalla = 13.

| Función | GPIO | Modo |
| --- | --- | --- |
| Local: botones 1 / 2 / 3 / 5 | 13 / 14 / 25 / 26 | Entrada, pull-up interno |
| Visitante: botones 1 / 2 / 3 / 5 | 27 / 32 / 33 / 4 | Entrada, pull-up interno |
| Interruptor sumar/restar | 16 | Entrada, pull-up interno (abierto = sumar) |
| Botón de menú | 17 | Entrada, pull-up interno |
| Displays: SCLK | 18 | Salida (SPI) |
| Displays: SDI del módulo (datos desde el ESP32, MOSI) | 23 | Salida (SPI) |
| Displays: LOAD (latch) | 19 | Salida |

Quedan libres los GPIO 21 y 22.

#### Puntos a validar en el prototipo

- Consumo de los displays estáticos a 3,3V: con todos los segmentos y puntos encendidos puede llegar a ≈ 0,2-0,4A (estimación con 5-8mA por segmento), que se suman a la radio. Comprobar que el regulador de la placa no se calienta. Si hace falta, alimentar los displays desde el pin 5V comprobando los niveles lógicos.
- Formato de la trama y de la cascada. La descripción del fabricante habla de dos 74HC595 por módulo; se supone un 74HC595 por dígito (8 bits: segmentos a-g y punto).
- Que cada dígito tenga punto decimal accesible, porque se usa para el aviso de puntuación inconsistente.

---

## 4. Software

Este capítulo recoge lo necesario para generar el código fuente de marcador y controlador. No incluye código.

### 4.1 Entorno común

| Elemento | Especificación |
| --- | --- |
| Placa | ESP32-DevKitC V4 con ESP32-WROOM-32U (board `esp32dev`) |
| Framework | Arduino-ESP32 **3.x (IDF 5.x)**. Con PlatformIO requiere el fork pioarduino (la plataforma oficial se quedó en 2.x); alternativa: Arduino IDE. Fijar la versión exacta del core |
| Motivo del core 3.x | La callback de recepción de ESP-NOW entrega MAC de origen y RSSI. Verificar las firmas de callback de la versión fijada |
| Librerías integradas | `WiFi`, `esp_now`, `esp_wifi`, `Preferences` (NVS) |
| Antirrebote | `Bounce2`, o implementación propia con muestreo cada 5ms |
| Estructura de proyecto | `protocol.h` **compartido** entre marcador y controlador (tipos de trama, estructuras, constantes). Un `config.h` por aparato con pines y parámetros |
| Estilo | Bucle principal sin bloqueos (`millis()`); las callbacks de ESP-NOW solo encolan eventos y el trabajo se hace en el bucle |

### 4.2 Marcador

#### Librerías específicas

| Librería | Uso |
| --- | --- |
| FastLED 3.9.x o superior (soporte IDF 5) | Tira WS2812B (GRB) por RMT, 64 LED, brillo global y límite de potencia |
| Alternativa: NeoPixelBus (RMT) | Si FastLED da problemas con el core 3.x. Exige implementar el límite de corriente a mano |

La tira debe manejarse por RMT o I2S, nunca por bit-banging, para que la radio no cause parpadeos. Límite de brillo: el nivel 10 equivale a 200 de 255 (ver Visualización). Como seguro adicional, opcional: `setMaxPowerInVoltsAndMilliamps(5, 3300)` o equivalente.

#### Módulos

| Módulo | Responsabilidad |
| --- | --- |
| Entradas | Lectura y antirrebote de 3 pulsadores y del selector local/visitante; detección de pulsaciones largas (2 s y 5 s); menú de brillo y color |
| Puntuación | Valor 0-199 y marca de tiempo del último cambio |
| Visualización | Valor → segmentos → LED; color, brillo y efecto de test |
| Radio | ESP-NOW (solo en modo remoto): recepción, envío con reintentos, heartbeat, emparejamiento |
| Reloj común | Offset respecto al tiempo del controlador (ver 4.5) |
| Estado del enlace | Modo de control (local/remoto) y máquina de estados de los LED de estado |
| Almacenamiento | Lectura y escritura en NVS |

#### Arranque

1. Leer el selector → rol (local = 1, visitante = 2). Si el selector cambia con el equipo encendido, reiniciar.
2. Cargar de NVS los datos de ese rol (puntuación, MAC del controlador, brillo y color) y el modo de control (por defecto, remoto). La marca de tiempo de la puntuación restaurada es 0 (la más antigua).
3. Inicializar la tira y mostrar la puntuación guardada.
4. Si el modo es **local**: no iniciar la radio y dejar apagados los LED rojo y verde de estado. Fin del arranque.
5. Si el modo es **remoto**: Wi-Fi en modo STA, canal fijo, potencia de transmisión máxima. Iniciar ESP-NOW y añadir como peer al controlador (si hay MAC guardada) y la dirección de broadcast.
6. Iniciar el heartbeat y la sincronización de reloj. LED de estado según la tabla de LED (sin emparejar: rojo intermitente; emparejado sin enlace: rojo fijo).

Sin controlador emparejado o sin enlace, el marcador sigue funcionando con sus botones.

#### Visualización

- **Puntuación → dígitos:** centena encendida si valor ≥ 100 (los dos segmentos de la centena juntos). Decenas encendidas si valor ≥ 10; cuando hay centena, las decenas se muestran siempre. Las unidades se muestran siempre, incluido el 0.
- **Segmentos por cifra** (a b c d e f g):

| Cifra | Segmentos encendidos |
| --- | --- |
| 0 | a b c d e f |
| 1 | b c |
| 2 | a b d e g |
| 3 | a b c d g |
| 4 | b c f g |
| 5 | a c d f g |
| 6 | a c d e f g |
| 7 | a b c |
| 8 | a b c d e f g |
| 9 | a b c d f g |

- **Color:** paleta de 8 colores, un único color a la vez para toda la tira.

| Nº | Color | RGB |
| --- | --- | --- |
| 1 | Rojo | 255, 0, 0 |
| 2 | Naranja | 255, 80, 0 |
| 3 | Amarillo | 255, 180, 0 |
| 4 | Verde | 0, 255, 0 |
| 5 | Cian | 0, 255, 255 |
| 6 | Magenta | 255, 0, 255 |
| 7 | Blanco | 255, 255, 255 |
| 8 | Azul | 0, 0, 255 |

- **Brillo:** niveles 1-10 → valor de brillo global 8, 16, 28, 44, 64, 88, 112, 140, 170, 200. El nivel 10 es 200 y no 255 (ajustable hasta 210) para limitar la corriente (ver 2.2).
- **Valores por defecto** de fábrica (memoria vacía): color 8 (azul), brillo 5.
- **Test:** al recibir TEST, los 16 segmentos parpadean 3 veces (500ms encendido, 500ms apagado) y vuelve a mostrarse la puntuación.

#### Botones

| Botón | Acción |
| --- | --- |
| Subir | Pulsación corta (menos de 2 s): +1 al soltar (máximo 199). Mantener 2 s: entra en el menú de brillo y color (ver Menú de brillo y color) |
| Bajar | Pulsación corta (menos de 2 s): −1 al soltar (mínimo 0). Mantener 2 s: la puntuación pasa a 0 al cumplirse los 2 s, sin esperar a soltar, y al soltar no resta |
| Emparejar | Solo en modo remoto: pulsación corta (menos de 2 s) = modo emparejamiento durante 30 s; pulsación de 2 a 5 s = olvida el emparejamiento actual (borra la MAC del controlador). **Mantener 5 s: alterna entre modo local y modo remoto**, al cumplirse los 5 s y sin esperar a soltar. En modo local, solo vale la pulsación de 5 s |

Cada cambio de puntuación se guarda en NVS al instante. En modo remoto, además se estampa con el tiempo común y se envía al controlador.

#### Modos de control

- **Modo local:** el marcador funciona solo, con Subir, Bajar y la puesta a cero (mantener Bajar 2 s). No hay comunicaciones externas: la radio no se inicia. Los LED rojo y verde de estado están apagados.
- **Modo remoto** (por defecto): comunicaciones activas, con control remoto y local a la vez. Los cambios que llegan del controlador se aplican. Los que se hacen con Subir, Bajar o la puesta a cero se envían al controlador para que actualice su display. Los LED de estado indican en qué punto del emparejamiento está el marcador (ver LED de estado).
- El modo se guarda en NVS y se conserva tras un corte de corriente.
- Al pasar de local a remoto, la puntuación vigente se estampa con el tiempo común en cuanto se sincroniza y prevalece sobre la que tuviera el controlador.
- Para el controlador, un marcador en modo local equivale a un enlace caído.

#### Menú de brillo y color

Se usan las mismas tablas que en el controlador: brillo 1-10 → valores 8, 16, 28, 44, 64, 88, 112, 140, 170, 200, y paleta de 8 colores (ver Visualización).

| Elemento | Funcionamiento |
| --- | --- |
| Entrada | Mantener Subir 2 s, en modo local o remoto |
| Página 1: brillo | Muestra el nivel 1-10 con las dos cifras (el 10 se muestra como `10`), ya con ese brillo aplicado. Subir sube un nivel; Bajar baja un nivel |
| Página 2: color | Muestra la letra `C` (segmentos a, d, e, f) en la cifra de decenas y el número 1-8 en la de unidades, con el color elegido. Subir sube; Bajar baja |
| Cambio de página y salida | Pulsación corta de Emparejar: pasa de la página de brillo a la de color y, desde la de color, sale del menú |
| Salida automática | 30 s sin pulsar ningún botón |
| Guardado | Los cambios se aplican en directo y se guardan en NVS |

Dentro del menú, Subir y Bajar solo cambian valores: quedan desactivadas la puesta a cero con Bajar y las demás funciones de Emparejar. Los cambios hechos en el menú del marcador afectan solo a ese marcador y no se envían al controlador.

#### LED de estado

| Modo y estado | LED rojo | LED verde |
| --- | --- | --- |
| Modo local | Apagado | Apagado |
| Remoto, sin emparejar | Intermitente lento (1 s) | Apagado |
| Remoto, emparejando (ventana de 30 s) | Intermitente (250 ms) | Intermitente (250 ms), en alternancia con el rojo |
| Remoto, emparejado pero sin tramas del controlador en 3 s | Fijo | Apagado |
| Remoto, enlazado | Apagado | Fijo |

En modo remoto siempre hay un LED encendido o intermitente: si los dos están apagados, el marcador está en modo local.

#### Datos en NVS (espacio de nombres `marcador`)

Todas las claves son por rol, salvo mode, para que cambiar el selector no mezcle datos.

| Clave | Tipo | Contenido |
| --- | --- | --- |
| `score` (por rol) | uint8 | Puntuación 0-199 |
| `peer` (por rol) | 6 bytes | MAC del controlador emparejado |
| `bright` (por rol) | uint8 | Brillo 1-10 |
| `color` (por rol) | uint8 | Color 1-8 |
| `mode` (común a los dos roles) | uint8 | Modo de control: 1 = remoto (por defecto), 0 = local |

La puntuación se guarda en cada cambio. El brillo y el color, 1 s después del último cambio (recibido del controlador o hecho en el menú del marcador). El modo, al cambiarlo.

### 4.3 Controlador

#### Librerías específicas

| Librería | Uso |
| --- | --- |
| `SPI` (integrada) | Envío a los 74HC595 por SPI de hardware (SCLK 18, SDI del módulo 23) con LOAD en GPIO 19 |
| Sin librería externa para el display | La trama depende del módulo: definirla con el módulo en la mano |

Los displays son **estáticos**: el ESP32 solo envía datos cuando cambia el contenido; no hay temporizador de refresco. El parpadeo se hace reenviando la trama con los dígitos apagados cada 500ms.

Trama: 8 bits por dígito (segmentos a-g y punto), 6 dígitos → 6 bytes para los dos módulos en cascada, seguidos de un pulso en LOAD. El orden de los bytes y la asignación de bits a segmentos se confirman con el módulo real.

La tabla de caracteres de 7 segmentos debe cubrir: 0-9, A, b, C, d, E, i, L, n, o, P, r, S, t, u, guion (-), punto (.) y apagado.

#### Módulos

| Módulo | Responsabilidad |
| --- | --- |
| Entradas | 8 botones de valor, sumar/restar y menú, con antirrebote |
| Display | Envío de trama, caracteres, parpadeo, punto decimal |
| Estado de la aplicación | Máquina de estados: modo normal y menús |
| Enlaces | Dos enlaces ESP-NOW independientes: com1 (local) y com2 (visitante) |
| Reloj común | Tiempo maestro y respuesta a las sincronizaciones (ver 4.5) |
| Coherencia | Detección de puntuaciones inconsistentes por lado |
| Almacenamiento | NVS |

#### Pantallas

- **Modo normal:** display izquierdo = puntuación local (com1); display derecho = puntuación visitante (com2). Mientras no se conoce el valor de un lado (arranque), muestra `---`.
- **Puntuación inconsistente:** si el controlador y el marcador no coinciden, o no se puede comprobar, el display de ese lado enciende el **punto decimal del dígito de unidades**, además del carácter que ya muestre (por ejemplo `12.`). El punto se apaga cuando se corrige.
- **En menús:** display izquierdo = código del menú (3 caracteres); display derecho = valor. Los displays parpadean para indicar acciones en curso. El punto de inconsistencia solo se usa en modo normal.

#### Modo normal

- Cada botón de valor (1, 2, 3, 5) suma o resta ese valor a la puntuación del lado, según el interruptor sumar/restar. Resultado limitado a 0-199.
- **El display se actualiza al instante**, aunque el marcador no responda. El cambio se envía con su marca de tiempo; si no hay confirmación, el display se queda en el valor nuevo con el punto de inconsistencia encendido.
- Criterios de inconsistencia y de reconciliación: ver 4.5.

#### Datos en NVS (espacio de nombres `ctrl`)

| Clave | Tipo | Contenido |
| --- | --- | --- |
| `mac1`, `mac2` | 6 bytes | MAC de los marcadores local (com1) y visitante (com2) |
| `bright` | uint8 | Brillo 1-10 (global, para los dos marcadores). Por defecto 5 |
| `color` | uint8 | Color 1-8 (global). Por defecto 8 (azul) |

El controlador envía la configuración a los dos marcadores cuando se cambia en su menú y al terminar un emparejamiento. Si un marcador no la confirma, la reenvía al restablecerse el enlace. Cada marcador también puede cambiar su propio brillo y color desde su menú, y conserva lo último que se haya fijado. El controlador no guarda puntuaciones: al arrancar las toma de los marcadores.

### 4.4 Mapa de menús

El botón **Menú** avanza de uno en uno y, tras el último, vuelve al modo normal. Sin tocar ningún botón durante 30 s en un menú, se vuelve al modo normal.

En los menús, los botones de valor **no suman puntos**. Lo que importa es el lado: cualquiera de los 4 botones de valor del lado local actúa sobre com1 (marcador local) y cualquiera del lado visitante, sobre com2 (marcador visitante).

```
  Botón MENÚ ─►  0 Normal ─► 1 Con ─► 2 PAr ─► 3 tSt ─► 4 rPu ─► 5 bri ─► 6 CoL ─► 7 rCo ─┐
                    ▲                                                                       │
                    └───────────────────────────────────────────────────────────────────────┘
  30 s sin pulsar en cualquier menú ─► 0 Normal
```

| Nº | Código (display izq.) | Menú | Valor (display dcha.) | Botones |
| --- | --- | --- | --- | --- |
| 0 | puntuación local | Normal | puntuación visitante | 1, 2, 3, 5 con sumar/restar |
| 1 | `Con` | Comunicación | Dígitos 1 y 3: estado de com1 y de com2 (el central, apagado) | Solo lectura |
| 2 | `PAr` | Emparejar | `---`; parpadea `P.1` o `P.2` mientras espera; luego `OK` o `Err` | Lado local = com1; lado visitante = com2 |
| 3 | `tSt` | Test | `---`; luego `OK` o `Err` | Lado local = com1; lado visitante = com2. El marcador parpadea |
| 4 | `rPu` | Reset de puntuación | `---`; luego `0` | Cualquier botón local pone a cero el marcador local; cualquiera visitante, el visitante |
| 5 | `bri` | Brillo | 1-10 | Visitante sube, local baja |
| 6 | `CoL` | Color | 1-8 | Visitante sube, local baja |
| 7 | `rCo` | Reset de comunicación | `---`; luego `dnE` | Lado local = com1; lado visitante = com2. Mantener 2 s |

**Estado en el menú `Con`:** `-` = no emparejado; `0` = emparejado sin respuesta en 3 s (también si el marcador está en modo local); `1`, `2`, `3` = nivel de señal (RSSI del último paquete recibido: 3 si ≥ −70 dBm, 2 entre −70 y −82 dBm, 1 por debajo).

**Brillo y color** se aplican en directo a los dos marcadores mientras se ajustan (a los que estén en modo remoto y con enlace).

**Reset de puntuación** envía el valor 0 con marca de tiempo actual al marcador del lado pulsado y actualiza el display.

### 4.5 Comunicación ESP-NOW

#### Configuración de radio

- Wi-Fi en modo STA, sin conexión a ningún punto de acceso, **canal fijo** definido en `protocol.h` (por defecto 1).
- Potencia de transmisión máxima. Opcional, a validar en campo: modo de largo alcance (`WIFI_PROTOCOL_LR`), que exige ESP32 en ambos extremos y reduce la velocidad.
- El controlador añade como peers: la dirección de broadcast, y las MAC de com1 y com2 una vez emparejados.

#### Identidad

Cada trama lleva el **rol** (1 = local / com1, 2 = visitante / com2). El marcador solo procesa tramas de su rol procedentes de la MAC de su controlador emparejado. El controlador solo acepta tramas de la MAC guardada para cada enlace. Un marcador en modo de control local no transmite ni recibe: para el controlador equivale a un enlace caído.

#### Tramas

Cabecera: versión (1 byte), tipo (1), rol (1), secuencia (1). Después, el contenido.

| Tipo | Sentido | Contenido |
| --- | --- | --- |
| `PAIR_REQ` (broadcast) | Controlador → marcador | Rol |
| `PAIR_ACK` | Marcador → controlador | Rol |
| `SCORE` | Ambos sentidos | Valor 0-199, marca de tiempo común (uint32, ms) |
| `ACK` | Ambos sentidos | Secuencia confirmada |
| `HEARTBEAT` | Marcador → controlador, 1 Hz | Valor, marca de tiempo del último cambio |
| `TIME_REQ` | Marcador → controlador | Tiempo local del marcador (t1) |
| `TIME_RESP` | Controlador → marcador | t1 devuelto + tiempo común del controlador al responder |
| `CONFIG` | Controlador → marcador | Brillo 1-10, color 1-8 |
| `TEST` / `TEST_ACK` | Controlador → marcador / respuesta | Vacío |
| `UNPAIR` | Controlador → marcador | Vacío |

#### Referencia de tiempo común

- **Maestro:** el controlador. El tiempo común T son los milisegundos desde su arranque (uint32).
- Cada marcador mantiene un offset: T = tiempo local + offset.
- **Medición** (tipo NTP): el marcador envía `TIME_REQ` con su tiempo local t1. El controlador responde con t1 y su T. Al recibirla en t2, el marcador calcula offset = T + (t2 − t1)/2 − t2. Se queda con la medición de menor ida y vuelta de las últimas 5.
- Se mide al establecer el enlace y cada 30 s. Error objetivo: ≤ 20 ms.
- Si el controlador se reinicia, T vuelve a 0. El marcador detecta el salto (más de 1 s) y pone a 0 la marca de tiempo de su puntuación vigente.
- Un marcador que aún no se ha sincronizado estampa sus cambios con el tiempo común en cuanto se sincroniza. Al pasar de modo local a remoto, su puntuación vigente se estampa en ese momento, así que prevalece sobre el valor que tuviera el controlador.

#### Reglas

- **Conflictos de puntuación:** el último cambio gana. Gana la marca de tiempo común más reciente. Con marcas iguales y valores distintos, prevalece el valor del marcador. El perdedor adopta el valor ganador.
- **Fiabilidad:** todo `SCORE`, `CONFIG`, `TEST` y `UNPAIR` espera un `ACK`; hasta 3 reintentos cada 100ms.
- **Enlace activo:** cualquier trama válida recibida en los últimos 3 s.
- **Puntuación inconsistente** (el controlador enciende el punto decimal de unidades de ese lado) si se cumple cualquiera de estas condiciones:
  1. Enlace caído (más de 3 s sin tramas).
  2. Hay un `SCORE` enviado que sigue sin `ACK` tras los 3 reintentos.
  3. El valor del `HEARTBEAT` difiere del mostrado durante más de 2 s.
- **Corrección:** cuando el enlace vuelve, o los valores difieren, se aplica la regla de conflictos. Cuando el enlace está activo, no hay envíos pendientes y el valor del `HEARTBEAT` coincide con el mostrado, el punto se apaga.
- **Arranque del controlador:** adopta el valor de cada marcador a partir de su primer `HEARTBEAT`.
- **Emparejamiento:**
  1. En el controlador, menú `PAr` y un botón del lado deseado: envía `PAIR_REQ` por broadcast cada 500ms durante 30 s.
  2. En el marcador de ese rol, pulsación corta de Emparejar: LED rojo y verde intermitentes, escucha 30 s (solo en modo remoto).
  3. El marcador responde `PAIR_ACK` y guarda la MAC del controlador. El controlador guarda la MAC del marcador.
  4. El orden de los pasos 1 y 2 es indiferente, mientras coincidan las ventanas de 30 s. Si vence el tiempo, `Err`.
- **Olvidar emparejamiento:** desde el controlador (`rCo`), que borra la MAC del enlace y envía `UNPAIR` si hay enlace; o desde el marcador, manteniendo Emparejar de 2 a 5 s.
- **Seguridad:** sin cifrado en esta versión.

### 4.6 Parámetros de tiempo

| Parámetro | Valor |
| --- | --- |
| Antirrebote | 25 ms |
| Pulsación larga (Subir: menú; Bajar: cero; Emparejar de 2 a 5 s: olvidar emparejamiento; `rCo`) | 2 s |
| Cambio de modo local/remoto (Emparejar) | 5 s |
| Heartbeat | 1 s |
| Enlace caído | 3 s sin tramas |
| Reintentos de envío | 3 × 100 ms |
| Sincronización de reloj | Al enlazar y cada 30 s |
| Valor distinto al mostrado → inconsistente | 2 s |
| Ventana de emparejamiento | 30 s |
| Salida automática del menú (controlador y marcador) | 30 s |
| Parpadeo de displays | 500 ms |
| Parpadeo de los LED de estado (sin emparejar / emparejando) | 1 s / 250 ms |
| Guardado de brillo y color en NVS | 1 s tras el último cambio |

---

## 5. Manual de uso

### 5.1 Puesta en marcha

1. Poner el selector de cada marcador en su posición (local o visitante) **antes** de encenderlo. Si se cambia con el marcador encendido, se reinicia.
2. Conectar el transformador de 5V al jack del marcador. No tiene interruptor: se enciende al conectar. Se ilumina el LED de encendido.
3. Conectar el controlador por USB-C a un cargador, una powerbank o cualquier fuente de 5V. Se enciende al conectar. Los displays muestran `---` hasta recibir la puntuación de cada marcador.
4. Si los equipos ya están emparejados, los marcadores pasan a LED verde y los displays del controlador muestran las puntuaciones sin punto decimal.

### 5.2 Primer emparejamiento (una vez por marcador)

Se guarda en memoria: no hay que repetirlo en cada partido. Se repite si se cambia el selector de un marcador, o tras olvidar el emparejamiento.

1. En el controlador, pulsar **Menú** hasta ver `PAr`.
2. Pulsar cualquier botón de valor del lado **local** (com1) o del lado **visitante** (com2). El display derecho parpadea `P.1` o `P.2`.
3. En el marcador de ese rol, **pulsación corta** del botón Emparejar. Sus LED rojo y verde parpadean. El marcador debe estar en modo remoto.
4. Al enlazar, el LED pasa a verde y el display derecho muestra `OK`. Si pasan 30 s, muestra `Err`: repetir.

### 5.3 Durante el partido

- **Sumar puntos:** interruptor en sumar y pulsar 1, 2, 3 o 5 en el lado del equipo.
- **Restar puntos (corrección):** interruptor en restar y pulsar el valor.
- **Corrección en el marcador:** botones Subir y Bajar, de 1 en 1. En modo remoto se refleja en el controlador.
- **Poner a cero desde el marcador:** mantener **Bajar** 2 s. Una pulsación corta solo resta 1.
- **Punto decimal encendido en un display del controlador** (por ejemplo `12.`): la puntuación de ese lado no coincide con la del marcador, o no se puede comprobar. Revisar el enlace. Se apaga solo cuando se corrige.
- **Sin enlace:** el controlador sigue sumando y restando y muestra el valor nuevo con el punto encendido. Al volver el enlace gana el cambio más reciente.
- **Marcador en modo local:** el controlador lo ve como un enlace caído y enciende el punto de su lado.
- **Corte de corriente en un marcador:** al volver la tensión, recupera la última puntuación y el último modo.

### 5.4 Modos de control y menú del marcador

#### Cambiar de modo

Mantener **Emparejar** 5 s en el marcador alterna entre modo local y modo remoto. El cambio es inmediato al cumplirse los 5 s: no hace falta esperar a soltar.

| Modo | Qué hace | LED rojo y verde |
| --- | --- | --- |
| Local | Funciona solo, con Subir, Bajar y la puesta a cero (mantener Bajar 2 s). Sin comunicaciones | Los dos apagados |
| Remoto | Control remoto y local a la vez: aplica los cambios del controlador y envía al controlador los suyos | Según el emparejamiento (tabla siguiente) |

| Situación en modo remoto | LED rojo | LED verde |
| --- | --- | --- |
| Sin emparejar | Intermitente lento | Apagado |
| Emparejando (30 s) | Intermitente | Intermitente, alternando con el rojo |
| Emparejado, sin enlace | Fijo | Apagado |
| Enlazado | Apagado | Fijo |

En modo remoto, mantener Emparejar de 2 a 5 s olvida el emparejamiento actual. En modo local, Emparejar solo sirve para la pulsación de 5 s.

#### Menú de brillo y color del marcador

1. Mantener **Subir** 2 s para entrar, en modo local o remoto. Se abre la página de brillo.
2. **Brillo:** el marcador muestra el nivel 1-10 con las dos cifras. Subir sube un nivel; Bajar baja un nivel.
3. Pulsación corta de **Emparejar:** pasa a la página de color.
4. **Color:** el marcador muestra la letra `C` en la cifra de decenas y el número 1-8 en la de unidades, con el color elegido. Subir y Bajar cambian el color. Colores: 1 rojo, 2 naranja, 3 amarillo, 4 verde, 5 cian, 6 magenta, 7 blanco, 8 azul.
5. Pulsación corta de **Emparejar** otra vez: sale del menú. También sale solo tras 30 s sin pulsar nada.

Los cambios se aplican en directo y quedan guardados. Afectan solo a ese marcador. Para igualar los dos marcadores, usar los menús `bri` y `CoL` del controlador.

### 5.5 Menús del controlador

Pulsar **Menú** para avanzar por los menús (ver mapa en 4.4). En cada menú, el display izquierdo muestra el código y el derecho el valor. En los menús, el lado del botón de valor elige entre com1 (local) y com2 (visitante).

| Menú | Para qué sirve | Cómo se usa |
| --- | --- | --- |
| `Con` | Ver el estado de la comunicación | Solo se mira. Dígito izquierdo = com1 (local); dígito derecho = com2 (visitante). `-` no emparejado, `0` sin respuesta, `1`-`3` señal de débil a buena |
| `PAr` | Emparejar un marcador | Botón local = com1; botón visitante = com2. Ver 5.2 |
| `tSt` | Comprobar un enlace | Botón local prueba com1; botón visitante prueba com2. El marcador parpadea 3 veces y el display muestra `OK`; si no responde, `Err` |
| `rPu` | Poner un marcador a cero | Cualquier botón local pone a cero el local; cualquier botón visitante, el visitante |
| `bri` | Brillo de los dos marcadores (1-10) | Botón visitante sube; botón local baja |
| `CoL` | Color de los dos marcadores (1-8) | Botón visitante sube; botón local baja. Colores: 1 rojo, 2 naranja, 3 amarillo, 4 verde, 5 cian, 6 magenta, 7 blanco, 8 azul |
| `rCo` | Olvidar el emparejamiento de un enlace | Mantener 2 s un botón local (com1) o visitante (com2). Muestra `dnE` |

Sin tocar nada durante 30 s, el controlador vuelve al modo normal.

### 5.6 Resolución de problemas

| Síntoma | Causa probable | Qué hacer |
| --- | --- | --- |
| LED rojo de estado intermitente lento | Marcador sin emparejar | Emparejar (apartado 5.2). En el menú `Con`, `-` indica no emparejado |
| LED rojo de estado fijo | Emparejado, pero sin enlace o fuera de alcance | Menú `Con`: si muestra `0`, acercarse o revisar la antena y la alimentación |
| Los dos LED de estado apagados | Marcador en modo local | Mantener 5 s el botón Emparejar para pasar a modo remoto |
| Punto decimal encendido en un display | Puntuación sin confirmar, enlace caído o marcador en modo local | Menú `tSt`. Comprobar alimentación y modo del marcador. Se apaga al recuperar el enlace |
| El marcador no enciende | Transformador o conector | Comprobar el transformador y el jack |
| LED de la tira parpadean o el marcador se reinicia | Caída de tensión o corriente excesiva | Bajar el brillo (menú `bri`); comprobar cable, jack y temperatura |
| Los segmentos no se encienden o muestran colores erróneos | Línea de datos | Revisar el SN74AHCT125N (VCC a 5V, 1OE a GND, entrada en el GPIO 18) y la resistencia de 330Ω |
| El marcador muestra el equipo contrario | Selector en la posición equivocada | Cambiar el selector (el marcador se reinicia) y emparejar ese rol |
| Brillo o color no cambian en un marcador | Enlace caído o marcador en modo local | Si lo cambió el controlador, se reenvía al volver el enlace. En modo local no se reciben cambios |
| Brillo o color distintos en cada marcador | Se cambió el valor en el menú de uno de ellos | Igualarlos desde el menú del controlador (`bri` y `CoL`) |

---

## 6. Presupuesto

Precios aportados por el usuario. Los componentes se compran en packs completos. Los componentes que ya se tienen cuestan 0 € (apartado 6.2). Carcasas excluidas.

### 6.1 Lista de compra

| Componente | Uds. necesarias | Formato de compra | Packs | Coste |
| --- | --- | --- | --- | --- |
| ESP32-DevKitC V4 WROOM-32U + antena | 3 (2 marcadores + controlador) | 5,69 €/ud | 3 | 17,07 € |
| Tira WS2812B 30 LED/m (9W/m) | 4,28m (128 LED) | Rollo 5m: 6,09 € | 1 | 6,09 € |
| Transformador 5V 4A | 2 (uno por marcador) | 5,44 €/ud | 2 | 10,88 € |
| Barril jack DC 2,5mm | 2 (uno por marcador) | 2,33 € / 5 uds | 1 | 2,33 € |
| Pulsador con gorro de colores | 15 (6 marcadores + 8 de valor + 1 menú) | 1,57 € / 12 uds | 2 | 3,14 € |
| Interruptor-selector | 3 (2 local/visitante + 1 sumar/restar) | 1,57 € / 20 uds | 1 | 1,57 € |
| IC SN74AHCT125N | 2 (uno por marcador) | 2,31 € / 5 uds | 1 | 2,31 € |
| Display 7 segmentos triple 74HC595 | 2 (controlador) | 1,88 €/ud | 2 | 3,76 € |
| PCB 2×8 | Hasta 5 (2 por marcador + 1 controlador) | 2,89 € / 10 uds | 1 | 2,89 € |
| PCB 5×7 | 3 (una por placa ESP32) | 2,81 € / 5 uds | 1 | 2,81 € |
| **Total** |  |  |  | **52,85 €** |

Si solo se contase la parte usada de cada pack, el total bajaría a ≈ 44,99 €.

### 6.2 Componentes sin coste y partidas sin precio

**Componentes que ya tienes (coste 0):**

- 2 condensadores de 1000µF (uno por marcador) y 2 condensadores cerámicos de 100nF (uno por SN74AHCT125N).
- Resistencias: 5 de 330Ω (2 de datos y 3 de LED de encendido a 5V) y 4 de 220Ω (LED de estado a 3,3V).
- 7 LED normales: en cada marcador 2 rojos y 1 verde, y 1 en el controlador.

**Partidas sin precio (no incluidas en el total):**

- Cable para el bus de 5V y GND (≥ 1mm²), cable de datos y de botones, y estaño.
- Conector SMA de panel y latiguillo: se supone incluidos en el pack de la placa (confirmar tipo y longitud).
- Cargador USB-C del controlador: se usará uno ya disponible.

---

## 7. Carcasa

### 7.1 Marcador: visión general

Caja plana de 45,0 × 45,0 × 2,5cm con el frontal transparente. Los dígitos se ven sobre fondo negro. El panel trasero y la pieza derecha de 20mm del marco se pueden retirar sin separar el frontal (ver el conflicto de entrada del panel trasero en el apartado 7.4). Los perfiles de los dígitos de 7 segmentos van pegados en el panel trasero.

### 7.2 Geometría del frontal

Dimensiones en cm. Las paredes del marco son de 0,2cm por lado, así que la caja útil es de 44,6cm.

**Vertical (45,0 cm):**

| Elemento | Medida |
| --- | --- |
| Pared superior | 0,2 |
| Margen negro superior | 6,3 |
| Altura de los dígitos | 32,0 |
| Margen negro inferior | 6,3 |
| Pared inferior | 0,2 |

**Horizontal (45,0 cm):**

| Elemento | Medida |
| --- | --- |
| Pared izquierda | 0,2 |
| Margen interior izquierdo (fondo negro) | 0,8 |
| Bloque de dígitos | 40,0 |
| Margen interior derecho (fondo negro) | 0,8 |
| Zona reservada para componentes | 3,0 |
| Pared derecha | 0,2 |

**Bloque de dígitos (40,0 cm):**

| Elemento | Ancho |
| --- | --- |
| Indicador de centena (el «1») | 2,8 |
| Separación | 4,8 |
| Dígito de decenas | 13,8 |
| Separación | 4,8 |
| Dígito de unidades | 13,8 |

Los segmentos verticales miden 16 × 2,8cm y los horizontales 13,8 × 2,8cm. El «1» de la centena tiene el ancho de un segmento vertical.

### 7.3 Piezas

| Pieza | Medidas | Notas |
| --- | --- | --- |
| Panel trasero | 44,5 × 44,5 × 0,2 cm | Opaco. Va en la ranura de las piezas del marco. Lleva pegados los perfiles de los dígitos |
| Panel frontal | 44,8 × 44,8 × 0,2 cm | Transparente. Pegado al marco, apoyado en un escalón de 2,0mm |
| Marco: esquinas | 8 subpiezas de 75mm | Dos por esquina, unidas a inglete de 45°. Perfil completo (z 0 a 25,0) |
| Marco: lados superior, inferior e izquierdo | 3 piezas de 300mm | Perfil completo. Se unen a las esquinas con un tornillo prisionero |
| Marco: lado derecho | 2 piezas de 300mm | Una de 5mm de profundidad (z 0 a 5,0) que sujeta el frontal, y otra de 20mm (z 5,0 a 25,0) que encaja el panel trasero y lleva las muescas de los componentes |

### 7.4 Montaje y desmontaje

- **Parte fija:** panel frontal pegado al marco.
- **Parte desmontable:** panel trasero (con los perfiles de los dígitos) junto con el panel de componentes del lateral derecho.
- Lo que se retira lleva consigo las tiras, las PCB y los componentes del lateral derecho.
- El panel trasero va en guía. La forma exacta del resto de uniones no está decidida.

#### Posición de los paneles en profundidad

| Elemento | Profundidad (cm) |
| --- | --- |
| Panel frontal | 0 – 0,2 |
| Marco | 0 – 2,5 |
| Hueco interior entre paneles (tiras, PCB, cables) | 0,2 – 2,12 (1,92cm) |
| Panel trasero | 2,12 – 2,32 |
| Tramo de marco detrás del panel trasero | 2,32 – 2,5 |

El conjunto mide 2,5cm de grosor y cabe en las guías de 2,7cm del campo con 2mm de holgura.

#### Encaje de los paneles

- El panel frontal va pegado al marco y lo sujeta la pieza derecha de 5mm.
- La pieza derecha de 20mm encaja el panel trasero y lleva las muescas de los componentes.
- Las piezas del marco se unen con un tornillo prisionero que atraviesa el extremo de cada lado y el de la esquina (apartado Piezas del marco).
- El panel trasero va en una ranura de 2,3mm. Con las cuatro esquinas cerradas no puede entrar deslizando por un lado: ver el conflicto en Piezas del marco.

Valoración del encaje de 1mm con paredes de 2mm:

- **Pared que queda:** 2mm menos 1mm de ranura dejan 1mm de pared. Impresa en PETG son 2-3 perímetros y se agrieta con facilidad.
- **Holgura:** un panel de 44,8cm en una ranura que llega justo a 44,8cm no entra, porque la impresión tiene ±0,2-0,3mm. Con 0,3mm de holgura por lado el panel mide ≈ 44,7cm y el encaje real baja a 0,7mm.
- **Dilatación:** un panel de 45cm de PMMA o PETG varía ≈ 0,03mm por °C, casi 1mm entre 0 y 35°C. La holgura debe cubrirlo.
- **Frontal frente a trasero:** el frontal va pegado, así que el adhesivo aporta la unión y le basta el rebaje de 1mm. El trasero se desliza y se retira: es el que necesita más encaje.

| Opción | Pared en la zona de la ranura | Ranura | Panel | Holgura por lado | Encaje real | Pared tras la ranura |
| --- | --- | --- | --- | --- | --- | --- |
| Actual | 2 mm | 1 mm | 44,8 cm | 0 mm (no entra) | — | 1 mm |
| Actual, con holgura | 2 mm | 1 mm | 44,7 cm | 0,3 mm | 0,7 mm | 1 mm |
| Recomendada para el trasero | 4 mm | 2 mm | 44,5 cm | 0,5 mm | 1,5 mm | 2 mm |

La opción recomendada engrosa el marco a 4mm solo en el tramo de la guía (un saliente interior de 2mm) y lleva la ranura a 2mm de profundidad, con una holgura de 0,5mm por lado.

#### Perfil del marco

Medidas en mm. z = profundidad desde el frontal (0) hasta el trasero (25,0). t = espesor desde la cara exterior (0) hacia el interior. El perfil interno es el mismo en todas las piezas.

| z (mm) | Elemento | t (mm) |
| --- | --- | --- |
| 0 – 2,2 | Rebaje del panel frontal: solo queda el labio exterior | 0 – 1,0 |
| 2,2 – 3,4 | Saliente de apoyo del panel frontal (el escalón está en z = 2,2) | 0 – 3,0 |
| 3,4 – 20,0 | Pared base | 0 – 2,0 |
| 9,0 – 15,0 | Canal del tornillo prisionero: nervio cilíndrico de Ø6,0 con taladro de Ø2,5, eje en z = 12,0 y t = 5,0 | 2,0 – 8,0 |
| 20,0 – 21,0 | Saliente anterior de la guía | 0 – 4,0 |
| 21,0 – 23,3 | Ranura del panel trasero: 2,3 de ancho, fondo en t = 2,0 | 0 – 2,0 |
| 23,3 – 25,0 | Retén del panel trasero | 0 – 4,0 |

| Panel | Posición z (mm) | Medidas (cm) | Encaje y holguras |
| --- | --- | --- | --- |
| Frontal | 0 – 2,0 | 44,8 × 44,8 | Apoyo de 2,0mm (t 1,0 a 3,0) sobre el escalón; 0,2mm de holgura en z para el adhesivo |
| Trasero | 21,2 – 23,2 | 44,5 × 44,5 | Encaje de 1,5mm; 0,5mm de holgura por lado; 0,2mm por delante y 0,1mm por detrás en z |

El hueco libre entre paneles es de 19,2mm (z 2,0 a 21,2).

#### Piezas del marco

| Pieza | Cantidad | Largo (mm) | Perfil | Notas |
| --- | --- | --- | --- | --- |
| Esquina (subpieza) | 8 (2 por esquina) | 75 en la cara exterior | Completo (z 0 a 25,0) | Un extremo a inglete de 45° y el otro a escuadra |
| Lado | 3 (superior, inferior, izquierdo) | 300 | Completo | Extremos a escuadra |
| Lado derecho, pieza de 5mm | 1 | 300 | z 0 a 5,0 | Sujeta el panel frontal |
| Lado derecho, pieza de 20mm | 1 | 300 | z 5,0 a 25,0 | Encaja el panel trasero. Lleva las muescas de los componentes |

Cada lado del marco suma 75 + 300 + 75 = 450mm. En total son 13 piezas.

Largo de una subpieza de esquina según t: 75 en t = 0, 73 en t = 2,0, 71 en t = 4,0 y 67 en t = 8,0 (el inglete de 45° quita 1mm de largo por cada mm de t).

- **Unión lado–esquina:** tornillo prisionero (varilla roscada M3 sin cabeza, de unos 30mm) en el taladro axial del canal. Atraviesa el extremo del lado y el de la pata de la esquina.
- **Pieza de 5mm:** no llega al canal (z 9 a 15). Se pega a las esquinas y queda sujeta por el panel frontal.
- **Conflicto de entrada del panel trasero:** con las cuatro esquinas cerradas, entre las patas de un lado solo quedan 300mm y el panel trasero mide 445mm, así que no puede entrar deslizando. Propuesta: partir también por profundidad las dos patas derechas de las esquinas de la derecha (5mm fijos y 20mm desmontables), y retirar su parte de 20mm junto con la pieza de lado de 20mm.

### 7.5 Decisiones pendientes

1. Cómo entra el panel trasero con las esquinas cerradas (conflicto en Piezas del marco), posición del tornillo prisionero y cómo se pega el frontal.
2. Encaje de los paneles: pared y ranura (apartado 7.4).
3. Estanqueidad y juntas.
4. Material de las piezas (el PETG previsto vale para las opacas) y del frontal transparente.
5. Muescas de la pieza derecha de 20mm: 3 pulsadores con gorro, selector, 3 LED, jack de alimentación, conector SMA y acceso al puerto USB del DevKitC para actualizar el firmware.
6. Latiguillo de la antena: longitud (habitual 10-20cm) y radio de curvatura dentro del hueco interior de 1,9cm.
7. Ubicación de las PCB. La zona reservada de 3,0cm admite las PCB de 2×8 de pie. La PCB de 5×7 podría ir en el margen negro superior o inferior, que mide 6,3cm. El hueco interior es de 1,92cm de profundidad. A comprobar con las medidas reales.
8. Térmica: con los LED dentro de la caja, el marcador puede disipar hasta ≈ 18W en el peor caso.
9. Perfiles de los dígitos (altura dentro del hueco de 1,9cm) y difusor de metacrilato opal por segmento.
10. Protección de los transformadores de 5V (uso interior) frente a la lluvia.

### 7.6 Consecuencias para los LED y la fuente

Los segmentos verticales miden 16cm y los horizontales 13,8cm. En los dos caben 4 LED (13,36cm), así que se confirman los 64 LED por marcador y los cálculos de los capítulos 2 y 6.

| Comprobación | Resultado |
| --- | --- |
| LED que caben (verticales de 16cm, horizontales de 13,8cm; paso 3,34cm) | 4 (13,36cm); 5 darían 16,7cm |
| LED por marcador | 64 |
| Potencia en blanco al 100% | 19,2 W (3,84A) |
| Peor caso con nivel 10 = 200, con el ESP32 | ≈ 3,56A (89% del transformador de 4A) |

### 7.7 Controlador

Sin diseño de carcasa todavía. Dato de partida de versiones anteriores, por confirmar: ≈ 20 × 30 × 10cm. Necesita sitio para dos displays de 3 dígitos, 8 botones de valor, el botón de menú y el interruptor sumar/restar, y una salida lateral para el USB-C y otra para la antena SMA.

---

## 8. Puntos abiertos

1. **Modelo del transformador 5V 4A:** protección contra cortocircuito y sobrecorriente. Con 3,56A en el peor caso la carga es ≈ 89%: medir el consumo real y valorar bajar el nivel 10 de brillo. La clavija de 2,5mm y el jack de 5A están confirmados.
2. **Encaje de los paneles:** decidir entre el rebaje de 1mm actual y la guía de 2mm con pared de 4mm propuesta para el panel trasero (apartado 7.4). Probar un ajuste impreso antes de imprimir la caja.
3. Probar la línea de datos con el SN74AHCT125N y el cable corto al primer segmento.
4. Confirmar con los módulos reales: funcionamiento a 3,3V, formato de trama, cascada, punto decimal en cada dígito y consumo.
5. Confirmar el tipo de conector USB de la placa recibida (el DevKitC V4 original es micro-USB; se ha supuesto USB-C).
6. Elegir y fijar versiones del core Arduino-ESP32 y de FastLED; comprobar la firma de las callbacks de ESP-NOW.
7. Medir en prototipo la temperatura del jack (5A de capacidad) y del marcador cerrado al sol.
8. Probar el alcance real (70-150m), con y sin modo de largo alcance.
9. Comprobar la precisión de la sincronización de reloj y el comportamiento del punto decimal con enlace intermitente.
10. Validar en prototipo los modos local y remoto del marcador: pulsaciones de 2 s y 5 s de Emparejar, menú de brillo y color (entrada con Subir 2 s) y reenvío de la configuración desde el controlador.
11. Decidir cómo entra el panel trasero con las esquinas cerradas, cerrar las decisiones pendientes de la carcasa (apartado 7.5), diseñar la carcasa del controlador y presupuestarlas.
12. Esquema eléctrico y diseño de las PCB (2×8 y 5×7), con las medidas reales.
13. Escribir el código fuente de marcador y controlador a partir del capítulo 4.
14. Valorar cifrado de ESP-NOW.
