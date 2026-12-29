
/**
 * @file Controller.cpp
 * @brief Marcador de rugby electrónico: firmware del controlador (ESP32).
 *
 * El controlador maneja las puntuaciones de dos marcadores (local y visitante)
 * por radio ESP-NOW. Tiene dos displays de 3 dígitos, 8 pulsadores de valor
 * (+1, +2, +3, +5 por lado), un selector sumar/restar y un pulsador Menú.
 *
 * Puede funcionar en dos modos:
 *
 *   Conn : el controlador gestiona las puntuaciones y las sincroniza
 *          con los marcadores emparejados.
 *   Auto : el controlador funciona de forma autónoma, sin depender
 *          de que haya marcadores conectados.
 *
 * Pantallas:
 *
 *   Normal → Conn → PAIr → tESt → ZEro → briG → CoLo → ForG → ModE → Normal
 *
 *   Normal : puntuaciones; el punto de las unidades indica inconsistencia.
 *   Conn   : calidad del enlace de cada marcador.
 *   PAIr   : emparejar (pulsar cualquier botón del lado deseado).
 *   tESt   : prueba (el marcador parpadea 3 veces).
 *   ZEro   : pone a 0 la puntuación del lado pulsado.
 *   briG   : brillo individual de cada marcador (1-10).
 *   CoLo   : color individual de cada marcador (1-8).
 *   ForG   : olvidar emparejamiento (mantener 2 s un botón del lado).
 *   ModE   : seleccionar el modo Conn o Auto.
 *
 * En la pantalla ModE:
 *   - Display izquierdo: ModE.
 *   - Display derecho: Conn o Auto.
 *   - Pulsar cualquier botón de puntuación alterna entre ambos modos.
 *   - El modo seleccionado se guarda en NVS.
 *
 * Al cambiar de Auto a Conn, prevalece la puntuación que tiene el controlador
 * en ese momento y se transmite a los marcadores emparejados.
 *
 * En modo Auto, ambas puntuaciones comienzan en cero y se gestionan
 * independientemente de la conexión de los marcadores.
 *
 * Ajustes individuales:
 *   - Display izquierdo: marcador local (COM1).
 *   - Display derecho: marcador visitante (COM2).
 *   - Botones +1 y +2: disminuyen el valor en una unidad.
 *   - Botones +3 y +5: aumentan el valor en una unidad.
 *   - Cada cambio afecta únicamente al marcador del lado pulsado.
 *
 * Estructura: config.h (pines), Storage (NVS), SegmentDisplay (74HC595),
 * LinkManager (protocolo y puntuación) y este archivo (interfaz de usuario).
 * El código compartido con el marcador está en la librería RugbyCommon.
 */

 #include <RugbyCommon.h>

 #include "LinkManager.h"
 #include "SegmentDisplay.h"
 #include "Storage.h"
 #include "config.h"
 
 #include <stdio.h>
 #include <esp_log.h>
 #include <esp_timer.h>
 #include <freertos/FreeRTOS.h>
 #include <freertos/task.h>
 
 using namespace rugby;
 
 static const char* TAG = "Controller";
 
 // ---------------------------------------------------------------------------
 // Estado de la aplicación
 // ---------------------------------------------------------------------------
 
 // Pantallas disponibles en el menú.
 enum class Screen : uint8_t {
     Normal,
     Con,
     Par,
     Tst,
     Rpu,
     Bri,
     Col,
     Rco,
     Mode
 };
 
 // Objetos principales del controlador.
 static Storage storage;
 static SegmentDisplay display;
 static LinkManager links;
 static bool radioAvailable = false;
 
 // Pulsadores de puntuación: [lado][+1, +2, +3, +5].
 static Button valueBtn[2][4];
 
 // Selector sumar/restar y pulsador de menú.
 static Button addSubSwitch;
 static Button menuBtn;
 
 // Pantalla actualmente seleccionada.
 static Screen screen = Screen::Normal;
 
 // Última pulsación registrada, utilizada para cerrar el menú por inactividad.
 static uint32_t lastInput = 0;
 
 // Ajustes individuales de los marcadores:
 // índice 0 = local (COM1), índice 1 = visitante (COM2).
 static uint8_t brightnessLevel[2] = {
     kDefaultBrightnessLevel,
     kDefaultBrightnessLevel
 };
 
 static uint8_t colorIndex[2] = {
     kDefaultColor,
     kDefaultColor
 };
 
 // Indica si hay ajustes pendientes de guardar en la memoria NVS.
 static bool cfgDirty = false;
 
 // Momento del último cambio de configuración.
 static uint32_t cfgDirtyAt = 0;
 
 // Indica si ya se ha puesto a cero la puntuación de cada lado.
 static bool resetDone[2] = {false, false};
 
 // Indica si ya se ha olvidado el emparejamiento de cada lado.
 static bool forgotDone[2] = {false, false};
 
 // Lado seleccionado para la última prueba.
 // -1 = todavía no se ha seleccionado ningún lado.
 static int8_t testSide = -1;
 
 // ---------------------------------------------------------------------------
 // Utilidades
 // ---------------------------------------------------------------------------
 
 /**
  * @brief Devuelve el nombre de una pantalla para los registros serie.
  */
 static const char* screenName(Screen s) {
     switch (s) {
         case Screen::Normal: return "Normal";
         case Screen::Con:    return "Conn";
         case Screen::Par:    return "PAIr";
         case Screen::Tst:    return "tESt";
         case Screen::Rpu:    return "ZEro";
         case Screen::Bri:    return "briG";
         case Screen::Col:    return "CoLo";
         case Screen::Rco:    return "ForG";
         case Screen::Mode:   return "ModE";
         default:             return "?";
     }
 }
 
 /**
  * @brief Devuelve el nombre descriptivo de un lado.
  *
  * @param side 0 = local, 1 = visitante.
  */
 static const char* sideName(uint8_t side) {
     return side == 0 ? "local" : "visitante";
 }
 
 /**
  * @brief Marca la configuración como pendiente de guardar en NVS.
  *
  * El guardado se realiza después de un periodo sin cambios para evitar
  * escrituras innecesarias en la memoria flash.
  */
 static void markConfigDirty(uint32_t now) {
     cfgDirty = true;
     cfgDirtyAt = now;
 
     if (cfg::kDebugSerial) {
         ESP_LOGD(TAG,
                  "Configuracion pendiente: "
                  "COM1 brillo=%u color=%u; COM2 brillo=%u color=%u",
                  brightnessLevel[0], colorIndex[0],
                  brightnessLevel[1], colorIndex[1]);
     }
 }
 
 /**
  * @brief Cambia de pantalla y reinicia los estados temporales del menú.
  *
  * Si se abandona una operación de emparejamiento o prueba, se cancela
  * o se reinicia su resultado.
  */
 static void gotoScreen(Screen next, uint32_t now) {
     if (screen == Screen::Par) {
         links.cancelPairing();
     }
 
     if (screen == Screen::Tst) {
         links.resetTestResult();
         testSide = -1;
     }
 
     if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "Pantalla: %s -> %s",
                  screenName(screen), screenName(next));
     }
 
     resetDone[0] = resetDone[1] = false;
     forgotDone[0] = forgotDone[1] = false;
 
     screen = next;
     lastInput = now;
 }
 
 /**
  * @brief Devuelve la pantalla siguiente en el ciclo del menú.
  */
 static Screen nextScreen(Screen s) {
     switch (s) {
         case Screen::Normal: return Screen::Con;
         case Screen::Con:    return Screen::Par;
         case Screen::Par:    return Screen::Tst;
         case Screen::Tst:    return Screen::Rpu;
         case Screen::Rpu:    return Screen::Bri;
         case Screen::Bri:    return Screen::Col;
         case Screen::Col:    return Screen::Rco;
         case Screen::Rco:    return Screen::Mode;
         default:             return Screen::Normal;
     }
 }
 
 /**
  * @brief Devuelve el lado del primer pulsador con flanco de pulsación.
  *
  * @return 0 = local, 1 = visitante, -1 = ninguno.
  */
 static int8_t sidePressed() {
     for (uint8_t s = 0; s < 2; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             if (valueBtn[s][k].pressedEdge()) {
                 return static_cast<int8_t>(s);
             }
         }
     }
 
     return -1;
 }
 
 // ---------------------------------------------------------------------------
 // Entradas
 // ---------------------------------------------------------------------------
 
 /**
  * @brief Gestiona las pulsaciones en la pantalla normal.
  *
  * La puntuación aumenta o disminuye según la posición del selector.
  * Cada pulsador tiene el incremento definido en cfg::kValueStep.
  *
  * En modo Conn no se permite modificar una puntuación que todavía
  * no se conoce.
  *
  * En modo Auto se puede puntuar sin necesidad de tener marcadores
  * conectados.
  */
 static void handleNormal(uint32_t now) {
     const bool subtract = addSubSwitch.isDown();
 
     for (uint8_t s = 0; s < 2; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             if (!valueBtn[s][k].pressedEdge()) {
                 continue;
             }
 
             const SideState& st = links.side(s);
 
             // En modo Conn no se modifica una puntuación que todavía no se conoce.
             if ((!st.known || !radioAvailable) && links.connectedMode()) {
                 if (cfg::kDebugSerial) {
                     ESP_LOGW(TAG,
                              "Pulsacion ignorada: marcador %s sin puntuacion conocida",
                              sideName(s));
                 }
                 continue;
             }
 
             // En modo Auto, una puntuación desconocida se considera cero.
             const int currentValue = st.known ? st.value : 0;
 
             const int step = cfg::kValueStep[k];
 
             int v = currentValue + (subtract ? -1 : 1) * step;
 
             // Limita la puntuación al intervalo permitido.
             if (v < 0) {
                 v = 0;
             }
 
             if (v > MAX_SCORE) {
                 v = MAX_SCORE;
             }
 
             if (cfg::kDebugSerial) {
                 ESP_LOGI(TAG, "%s %s: %d -> %d (paso %d)",
                          subtract ? "Restar" : "Sumar",
                          sideName(s), currentValue, v, step);
             }
 
             if (v != currentValue || !st.known) {
                 links.changeScore(s, static_cast<uint8_t>(v), now);
             } else if (cfg::kDebugSerial) {
                 ESP_LOGD(TAG, "Puntuacion sin cambios: limite alcanzado");
             }
         }
     }
 }
 
 /**
  * @brief Gestiona los ajustes de brillo de ambos marcadores.
  *
  * Cada lado tiene su propio valor:
  *   - Los botones +1 y +2 disminuyen una unidad.
  *   - Los botones +3 y +5 aumentan una unidad.
  *
  * El cambio se envía exclusivamente al marcador correspondiente.
  */
 static void handleBrightnessInputs(uint32_t now) {
     for (uint8_t s = 0; s < 2; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             if (!valueBtn[s][k].pressedEdge()) {
                 continue;
             }
 
             const uint8_t previous = brightnessLevel[s];
 
             // Botones +1 y +2: disminuir.
             // Botones +3 y +5: aumentar.
             const int delta = (k < 2) ? -1 : 1;
 
             brightnessLevel[s] =
                 clampBrightnessLevel(
                     static_cast<int>(brightnessLevel[s]) + delta);
 
             if (cfg::kDebugSerial) {
                 ESP_LOGI(TAG, "Brillo %s: %u -> %u (boton +%u)",
                          sideName(s),
                          previous,
                          brightnessLevel[s],
                          cfg::kValueStep[k]);
             }
 
             // Solo se transmite y guarda si el valor realmente ha cambiado.
             if (brightnessLevel[s] != previous) {
                 links.pushConfig(s, brightnessLevel[s], colorIndex[s]);
                 markConfigDirty(now);
             } else if (cfg::kDebugSerial) {
                 ESP_LOGD(TAG, "Brillo %s sin cambios: limite alcanzado",
                          sideName(s));
             }
         }
     }
 }
 
 /**
  * @brief Gestiona los ajustes de color de ambos marcadores.
  *
  * Cada lado tiene su propio valor:
  *   - Los botones +1 y +2 disminuyen una unidad.
  *   - Los botones +3 y +5 aumentan una unidad.
  *
  * El cambio se envía exclusivamente al marcador correspondiente.
  */
 static void handleColorInputs(uint32_t now) {
     for (uint8_t s = 0; s < 2; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             if (!valueBtn[s][k].pressedEdge()) {
                 continue;
             }
 
             const uint8_t previous = colorIndex[s];
 
             // Botones +1 y +2: disminuir.
             // Botones +3 y +5: aumentar.
             const int delta = (k < 2) ? -1 : 1;
 
             colorIndex[s] =
                 clampColor(
                     static_cast<int>(colorIndex[s]) + delta);
 
             if (cfg::kDebugSerial) {
                 ESP_LOGI(TAG, "Color %s: %u -> %u (boton +%u)",
                          sideName(s),
                          previous,
                          colorIndex[s],
                          cfg::kValueStep[k]);
             }
 
             // Solo se transmite y guarda si el valor realmente ha cambiado.
             if (colorIndex[s] != previous) {
                 links.pushConfig(s, brightnessLevel[s], colorIndex[s]);
                 markConfigDirty(now);
             } else if (cfg::kDebugSerial) {
                 ESP_LOGD(TAG, "Color %s sin cambios: limite alcanzado",
                          sideName(s));
             }
         }
     }
 }
 
 /**
  * @brief Gestiona la selección del modo de funcionamiento.
  *
  * Cualquier botón de puntuación alterna entre Conn y Auto.
  * El modo seleccionado se guarda inmediatamente en NVS.
  *
  * Al pasar de Auto a Conn, LinkManager debe imponer la puntuación
  * que tiene el controlador en ese momento a los marcadores emparejados.
  */
 static void handleModeInputs(int8_t pressed, uint32_t now) {
     if (pressed < 0) {
         return;
     }
 
     const bool newConnectedMode = !links.connectedMode();
 
     // Cambia el modo y actualiza el comportamiento de LinkManager.
     links.setConnectedMode(newConnectedMode, now);
 
     // Guarda el modo inmediatamente en NVS.
     storage.saveConnectedMode(newConnectedMode);
 
     if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "Modo cambiado a: %s",
                  newConnectedMode ? "Conn" : "Auto");
     }
 }
 
 /**
  * @brief Gestiona las entradas según la pantalla seleccionada.
  */
 static void handleScreenInputs(uint32_t now) {
     const int8_t pressed = sidePressed();
 
     switch (screen) {
         // ---------------------------------------------------------
         // Pantalla normal: puntuaciones.
         // ---------------------------------------------------------
         case Screen::Normal:
             handleNormal(now);
             break;
 
         // ---------------------------------------------------------
         // Emparejamiento de un marcador.
         // ---------------------------------------------------------
         case Screen::Par:
             if (pressed >= 0) {
                 if (cfg::kDebugSerial) {
                     ESP_LOGI(TAG, "Solicitud de emparejamiento: %s",
                              sideName(pressed));
                 }
 
                 links.startPairing(static_cast<uint8_t>(pressed), now);
             }
             break;
 
         // ---------------------------------------------------------
         // Prueba del marcador.
         // ---------------------------------------------------------
         case Screen::Tst:
             if (pressed >= 0) {
                 testSide = pressed;
 
                 if (cfg::kDebugSerial) {
                     ESP_LOGI(TAG, "Solicitud de prueba: %s",
                              sideName(pressed));
                 }
 
                 links.startTest(static_cast<uint8_t>(pressed));
             }
             break;
 
         // ---------------------------------------------------------
         // Puesta a cero de la puntuación.
         // ---------------------------------------------------------
         case Screen::Rpu:
             if (pressed >= 0) {
                 const SideState& st =
                     links.side(static_cast<uint8_t>(pressed));
 
                 // En Conn no se modifica una puntuación desconocida
                 // ni se permite operar si la radio no está disponible.
                 if ((!st.known || !radioAvailable) &&
                     links.connectedMode()) {
                     if (cfg::kDebugSerial) {
                         ESP_LOGW(TAG,
                                  "Puesta a cero ignorada: marcador %s sin puntuacion conocida",
                                  sideName(pressed));
                     }
                     break;
                 }
 
                 if (cfg::kDebugSerial) {
                     ESP_LOGI(TAG, "Puesta a cero de puntuacion: %s",
                              sideName(pressed));
                 }
 
                 links.changeScore(static_cast<uint8_t>(pressed), 0, now);
 
                 resetDone[0] = resetDone[1] = false;
                 resetDone[pressed] = true;
             }
             break;
 
         // ---------------------------------------------------------
         // Ajuste individual del brillo.
         // ---------------------------------------------------------
         case Screen::Bri:
             handleBrightnessInputs(now);
             break;
 
         // ---------------------------------------------------------
         // Ajuste individual del color.
         // ---------------------------------------------------------
         case Screen::Col:
             handleColorInputs(now);
             break;
 
         // ---------------------------------------------------------
         // Olvidar emparejamiento manteniendo un botón durante 2 s.
         // ---------------------------------------------------------
         case Screen::Rco:
             for (uint8_t s = 0; s < 2; s++) {
                 for (uint8_t k = 0; k < 4; k++) {
                     if (valueBtn[s][k].crossed(
                             now, timing::kLongPressMs)) {
                         valueBtn[s][k].consume();
 
                         if (cfg::kDebugSerial) {
                             ESP_LOGI(TAG, "Olvidar emparejamiento: %s",
                                      sideName(s));
                         }
 
                         links.forget(s, now);
 
                         forgotDone[0] = forgotDone[1] = false;
                         forgotDone[s] = true;
                     }
                 }
             }
             break;
 
         // ---------------------------------------------------------
         // Selección del modo de funcionamiento.
         // ---------------------------------------------------------
         case Screen::Mode:
             handleModeInputs(pressed, now);
             break;
 
         // ---------------------------------------------------------
         // Conn: pantalla de solo lectura.
         // ---------------------------------------------------------
         default:
             break;
     }
 }
 
 /**
  * @brief Actualiza los pulsadores y gestiona el menú.
  */
 static void handleInputs(uint32_t now) {
     // Actualiza los ocho pulsadores de valor.
     for (uint8_t s = 0; s < 2; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             valueBtn[s][k].update(now);
         }
     }
 
     // Actualiza el selector sumar/restar y el pulsador Menú.
     addSubSwitch.update(now);
     menuBtn.update(now);
 
     // Cualquier pulsación reinicia el temporizador de inactividad.
     bool anyPress = menuBtn.pressedEdge();
 
     for (uint8_t s = 0; s < 2 && !anyPress; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             anyPress |= valueBtn[s][k].pressedEdge();
         }
     }
 
     if (anyPress) {
         lastInput = now;
     }
 
     // El pulsador Menú cambia a la pantalla siguiente.
     if (menuBtn.pressedEdge()) {
         gotoScreen(nextScreen(screen), now);
         return;
     }
 
     // Procesa las entradas correspondientes a la pantalla actual.
     handleScreenInputs(now);
 
     // Sale automáticamente del menú si transcurre el tiempo establecido.
     if (screen != Screen::Normal &&
         (now - lastInput) >= timing::kMenuTimeoutMs) {
         if (cfg::kDebugSerial) {
             ESP_LOGI(TAG, "Cierre automatico del menu por inactividad");
         }
 
         gotoScreen(Screen::Normal, now);
     }
 }
 
 // ---------------------------------------------------------------------------
 // Salida
 // ---------------------------------------------------------------------------
 
 /**
  * @brief Devuelve el texto correspondiente al resultado de una operación.
  *
  * @param r Resultado asíncrono.
  * @param idleText Texto que se muestra cuando no hay resultado.
  */
 static const char* resultText(AsyncResult r, const char* idleText) {
     switch (r) {
         case AsyncResult::Ok:
             return "OK";
 
         case AsyncResult::Err:
             return "Err";
 
         default:
             return idleText;
     }
 }
 
 /**
  * @brief Actualiza el contenido de los dos displays.
  *
  * En las pantallas de brillo y color, cada display muestra el valor
  * correspondiente a su propio marcador:
  *   - Display 0: local (COM1).
  *   - Display 1: visitante (COM2).
  *
  * En Test, Zero y Forg se muestra también el lado seleccionado:
  *   - 1 = local.
  *   - 2 = visitante.
  *
  * Pair conserva su presentación original.
  */
 static void refreshDisplay(uint32_t now) {
     // Restablece los indicadores y el parpadeo.
     display.setUnitsDot(0, false);
     display.setUnitsDot(1, false);
 
     display.setBlink(0, false);
     display.setBlink(1, false);
 
     switch (screen) {
         // ---------------------------------------------------------
         // Puntuaciones normales.
         // ---------------------------------------------------------
         case Screen::Normal:
             for (uint8_t s = 0; s < 2; s++) {
                 const SideState& st = links.side(s);
 
                 if (st.known) {
                     display.setNumber(s, st.value);
                 } else {
                     display.setText(s, "---");
                 }
 
                 // El punto de las unidades indica una inconsistencia.
                 display.setUnitsDot(s, links.inconsistent(s, now));
             }
             break;
 
         // ---------------------------------------------------------
         // Calidad de los enlaces.
         // ---------------------------------------------------------
         case Screen::Con: {
             display.setText(0, "Conn");
 
             // Se muestran las calidades de ambos enlaces.
             char buf[4] = {
                 links.signalChar(0, now),
                 ' ',
                 links.signalChar(1, now),
                 '\0'
             };
 
             display.setText(1, buf);
             break;
         }
 
         // ---------------------------------------------------------
         // Emparejamiento.
         // Se mantiene exactamente la presentación anterior.
         // ---------------------------------------------------------
         case Screen::Par: {
             display.setText(0, "PAIr");
 
             const AsyncResult r = links.pairResult();
 
             if (r == AsyncResult::Pending) {
                 display.setText(
                     1, links.pairingSide() == 0 ? "P. 1" : "P. 2");
 
                 // Parpadea mientras espera la respuesta del marcador.
                 display.setBlink(1, true);
             } else {
                 display.setText(1, resultText(r, "----"));
             }
             break;
         }
 
         // ---------------------------------------------------------
         // Prueba.
         // ---------------------------------------------------------
         case Screen::Tst: {
            display.setText(0, "tESt");

            const AsyncResult r = links.testResult();
        
            if (testSide < 0) {
                display.setText(1, "----");
            } else if (r == AsyncResult::Ok) {
                display.setText(1, testSide == 0 ? "1 OK" : "2 OK");
            } else if (r == AsyncResult::Err) {
                display.setText(1, testSide == 0 ? "1 Er" : "2 Er");
            } else {
                display.setText(1, testSide == 0 ? "1 --" : "2 --");
            }
        
            display.setBlink(1, r == AsyncResult::Pending);
            break;
         }
 
         // ---------------------------------------------------------
         // Puesta a cero.
         // ---------------------------------------------------------
         case Screen::Rpu:
             display.setText(0, "ZEro");
 
             if (resetDone[0]) {
                 display.setText(1, "1-00");
             } else if (resetDone[1]) {
                 display.setText(1, "2-00");
             } else {
                 display.setText(1, "----");
             }
             break;
 
         // ---------------------------------------------------------
         // Brillo individual.
         // Cada display muestra el brillo de su propio marcador.
         // Los valores de dos cifras se muestran sin espacio.
         // ---------------------------------------------------------
         case Screen::Bri:
              for (uint8_t s = 0; s < 2; s++) {
                char buf[5] = {'B', 'r', ' ', ' ', '\0'};
                const uint8_t value = brightnessLevel[s];
        
                if (value < 10) {
                    buf[3] = '0' + value;
                } else if (value < 100) {
                    buf[2] = '0' + (value / 10);
                    buf[3] = '0' + (value % 10);
                } else {
                    buf[2] = '-';
                    buf[3] = '-';
                }
        
                display.setText(s, buf);
            }
            break;
 
         // ---------------------------------------------------------
         // Color individual.
         // Cada display muestra el color de su propio marcador.
         // Los valores de dos cifras se muestran sin espacio.
         // ---------------------------------------------------------
         case Screen::Col:
              for (uint8_t s = 0; s < 2; s++) {
                char buf[5] = {'C', 'o', ' ', ' ', '\0'};
                const uint8_t value = colorIndex[s];
        
                if (value < 10) {
                    buf[3] = '0' + value;
                } else if (value < 100) {
                    buf[2] = '0' + (value / 10);
                    buf[3] = '0' + (value % 10);
                } else {
                    buf[2] = '-';
                    buf[3] = '-';
                }
        
                display.setText(s, buf);
            }
            break;
 
         // ---------------------------------------------------------
         // Olvidar emparejamiento.
         // ---------------------------------------------------------
         case Screen::Rco:
             display.setText(0, "ForG");
 
             if (forgotDone[0]) {
                 display.setText(1, "1dnE");
             } else if (forgotDone[1]) {
                 display.setText(1, "2dnE");
             } else {
                 display.setText(1, "----");
             }
             break;
 
         // ---------------------------------------------------------
         // Modo de funcionamiento.
         // ---------------------------------------------------------
         case Screen::Mode:
             display.setText(0, "ModE");
             display.setText(1, links.connectedMode() ? "Conn" : "Auto");
             break;
     }
 }
 
 /**
  * @brief Guarda los ajustes individuales en NVS.
  *
  * El guardado se realiza cuando ha transcurrido el tiempo establecido
  * desde el último cambio.
  *
  * Se guardan los dos lados para mantener persistencia independiente.
  */
 static void flushConfigIfDue(uint32_t now) {
     if (!cfgDirty ||
         (now - cfgDirtyAt) < timing::kNvsSaveDelayMs) {
         return;
     }
 
     for (uint8_t s = 0; s < 2; s++) {
         storage.saveBrightness(s, brightnessLevel[s]);
         storage.saveColor(s, colorIndex[s]);
     }
 
     cfgDirty = false;
 
     if (cfg::kDebugSerial) {
         ESP_LOGI(TAG,
                  "Configuracion guardada en NVS: "
                  "COM1 brillo=%u color=%u; COM2 brillo=%u color=%u",
                  brightnessLevel[0], colorIndex[0],
                  brightnessLevel[1], colorIndex[1]);
     }
 }
 
 // ---------------------------------------------------------------------------
 // ESP-IDF
 // ---------------------------------------------------------------------------
 
 /**
  * @brief Inicialización del controlador.
  *
  * Carga los ajustes individuales de ambos marcadores y el modo de
  * funcionamiento desde NVS, inicializa los pulsadores, los displays
  * y los enlaces ESP-NOW.
  */
 static void setup() {
     if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "Iniciando controlador");
     }
 
     // Inicializa la memoria no volátil.
     storage.begin();
 
     // Recupera el modo de funcionamiento guardado en NVS.
     const bool connectedMode = storage.loadConnectedMode();
 
     // Recupera los ajustes individuales de cada marcador.
     for (uint8_t s = 0; s < 2; s++) {
         brightnessLevel[s] = storage.loadBrightness(s);
         colorIndex[s] = storage.loadColor(s);
     }
 
     if (cfg::kDebugSerial) {
         ESP_LOGI(TAG,
                  "Configuracion NVS: "
                  "COM1 brillo=%u color=%u; COM2 brillo=%u color=%u",
                  brightnessLevel[0], colorIndex[0],
                  brightnessLevel[1], colorIndex[1]);
 
         ESP_LOGI(TAG, "Modo recuperado de NVS: %s",
                  connectedMode ? "Conn" : "Auto");
     }
 
     // Inicializa los ocho pulsadores de puntuación.
     for (uint8_t s = 0; s < 2; s++) {
         for (uint8_t k = 0; k < 4; k++) {
             valueBtn[s][k].begin(
                 cfg::kPinValue[s][k],
                 timing::kDebounceMs);
         }
     }
 
     // Inicializa el selector sumar/restar y el pulsador Menú.
     addSubSwitch.begin(
         cfg::kPinAddSub,
         timing::kDebounceMs);
 
     menuBtn.begin(
         cfg::kPinMenu,
         timing::kDebounceMs);
 
     // Inicializa los displays.
     display.begin();
 
     display.setText(0, "---");
     display.setText(1, "---");
 
     // Inicializa la radio y los dos enlaces con sus ajustes individuales
     // y el modo de funcionamiento recuperado de NVS.
     const bool radioOk =
         links.begin(&storage,
                     brightnessLevel[0], colorIndex[0],
                     brightnessLevel[1], colorIndex[1],
                     connectedMode);
 
     radioAvailable = radioOk;
 
     const uint32_t now =
         static_cast<uint32_t>(esp_timer_get_time() / 1000);
 
     if (!radioOk) {
         // La interfaz continúa funcionando aunque falle la radio.
         ESP_LOGE(TAG, "Fallo al iniciar la radio ESP-NOW");
 
         if (connectedMode) {
             display.setText(0, "Err");
             display.setText(1, "Err");
         }
     } else if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "Controlador iniciado correctamente");
     }
 
     // Inicializa el temporizador de inactividad del menú.
     lastInput = now;
 }
 
 /**
  * @brief Bucle principal de la aplicación.
  *
  * Se ejecuta aproximadamente cada 10 ms.
  */
 static void loop() {
     const uint32_t now =
         static_cast<uint32_t>(esp_timer_get_time() / 1000);
 
     // Lee y procesa las entradas.
     handleInputs(now);
 
     // Atiende la comunicación ESP-NOW.
     links.loop(now);
 
     // Actualiza los displays.
     refreshDisplay(now);
 
     // Atiende el controlador de displays.
     display.loop(now);
 
     // Guarda los ajustes si ha transcurrido el tiempo necesario.
     flushConfigIfDue(now);
 }
 
 /**
  * @brief Punto de entrada de la aplicación ESP-IDF.
  */
 extern "C" void app_main(void) {
     setup();
 
     while (true) {
         loop();
 
         vTaskDelay(pdMS_TO_TICKS(10));
     }
 }
 