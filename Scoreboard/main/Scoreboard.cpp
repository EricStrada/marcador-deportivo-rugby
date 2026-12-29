
/**
 * @file Scoreboard.cpp
 * @brief Marcador de rugby electrónico: firmware del marcador (ESP32).
 *
 * Un mismo firmware sirve para el marcador local y el visitante; el rol lo
 * fija un selector físico leído al arrancar (y vigilado después: si cambia, el
 * equipo se reinicia para adoptar el otro rol).
 *
 * Modos de control
 * ----------------
 *  - Local:  se controla solo con sus pulsadores. La radio está apagada.
 *  - Remoto: además puede controlarse desde el controlador por ESP-NOW. Los
 *            pulsadores siguen funcionando y los cambios se sincronizan.
 *
 * Pulsadores
 * ----------
 *  Subir   : corta (al soltar) +1 · larga (2 s) abre el menú de brillo/color.
 *  Bajar   : corta (al soltar) −1 · larga (2 s) pone la puntuación a 0.
 *  Emparejar (solo modo remoto, fuera del menú):
 *            corta → modo emparejamiento (30 s) · 2-5 s → olvida el
 *            emparejamiento · 5 s (sin soltar) → vuelve al modo local.
 *  Emparejar (modo local): solo la pulsación de 5 s, que pasa a modo remoto.
 *  En el menú: Subir/Bajar cambian el valor; Emparejar (corta) cambia de
 *  página (brillo → color → salir). Sin pulsar nada 30 s se sale solo.
 *
 * Estructura del código
 * ---------------------
 *  config.h        pines y parámetros de montaje
 *  Storage         persistencia en NVS
 *  LedDisplay      pintado de la tira WS2812B
 *  StatusLeds      LED bicolor de estado del enlace
 *  ScoreboardLink  protocolo por radio (emparejamiento, reloj, puntuación)
 *  Scoreboard.cpp  entradas, menús y coordinación (este archivo)
 *
 * Las librerías compartidas con el controlador están en RugbyCommon.
 */

 #include <RugbyCommon.h>

 #include "LedDisplay.h"
 #include "ScoreboardLink.h"
 #include "StatusLeds.h"
 #include "Storage.h"
 #include "config.h"
 
 #include <esp_log.h>
 #include <esp_system.h>
 #include <esp_timer.h>
 #include <esp_mac.h>
 #include <freertos/FreeRTOS.h>
 #include <freertos/task.h>
 #include <stdio.h>
 
 // ---------------------------------------------------------------------------
 // Tiempo y registro
 // ---------------------------------------------------------------------------
 
 static const char* TAG = "Scoreboard";
 
 /// Tiempo monotónico del marcador, expresado en milisegundos.
 static uint32_t nowMs() {
   return static_cast<uint32_t>(esp_timer_get_time() / 1000);
 }
 
 using namespace rugby;
 
 // ---------------------------------------------------------------------------
 // Tipos y estado de la aplicación
 // ---------------------------------------------------------------------------
 
 enum class ControlMode : uint8_t { Local, Remote };
 enum class MenuPage : uint8_t { None, Brightness, Color };
 
 static Storage storage;
 static LedDisplay display;
 static StatusLeds statusLeds;
 static ScoreboardLink scoreLink;
 static ScoreState score;
 
 static Button btnUp, btnDown, btnPair, roleSwitch;
 
 static uint8_t role = ROLE_LOCAL;
 static ControlMode mode = ControlMode::Local;
 static uint8_t brightnessLevel = kDefaultBrightnessLevel;
 static uint8_t colorIndex = kDefaultColor;
 
 static MenuPage menuPage = MenuPage::None;
 static uint32_t menuLastInput = 0;
 
 static bool needRender = true;     // hay que repintar la tira
 static bool cfgDirty = false;      // brillo/color pendientes de guardar
 static uint32_t cfgDirtyAt = 0;
 
 static bool testActive = false;    // parpadeo de prueba en curso
 static uint32_t testStart = 0;
 static int8_t testShown = -1;      // último estado pintado en el test (-1 = ninguno)
 
 // ---------------------------------------------------------------------------
 // Diagnóstico serie
 // ---------------------------------------------------------------------------
 
 /// Devuelve el nombre del color correspondiente a su índice.
 static const char* colorName(uint8_t color) {
   switch (clampColor(color)) {
     case 1: return "ROJO";
     case 2: return "NARANJA";
     case 3: return "AMARILLO";
     case 4: return "VERDE";
     case 5: return "CIAN";
     case 6: return "MAGENTA";
     case 7: return "BLANCO";
     case 8: return "AZUL";
     default: return "DESCONOCIDO";
   }
 }
 
 /// Convierte una MAC de 6 bytes en una cadena legible.
 static void formatMac(const uint8_t* mac, char* output) {
   snprintf(output, 18,
            "%02X:%02X:%02X:%02X:%02X:%02X",
            mac[0], mac[1], mac[2],
            mac[3], mac[4], mac[5]);
 }
 
 /// Devuelve una descripción del estado actual del enlace.
 static const char* linkStateName(LinkState state) {
   switch (state) {
     case LinkState::Local: return "LOCAL (RADIO APAGADA)";
     case LinkState::Pairing: return "EN EMPAREJAMIENTO";
     case LinkState::Unpaired: return "SIN EMPAREJAR";
     case LinkState::PairedNoLink: return "EMPAREJADO, SIN ENLACE";
     case LinkState::Linked: return "ENLACE ACTIVO";
     default: return "DESCONOCIDO";
   }
 }
 
 /// Imprime por el puerto serie todos los parámetros modificables del marcador.
 static void printStartupDiagnostics() {
   if (!cfg::kDebugSerial) return;
 
   uint8_t localMac[6] = {};
   uint8_t peerMac[6] = {};
 
   char localMacText[18] = "NO DISPONIBLE";
   char peerMacText[18] = "NINGUNA";
 
   // MAC propia de la interfaz Wi-Fi STA del ESP32.
   if (esp_read_mac(localMac, ESP_MAC_WIFI_STA) == ESP_OK) {
     formatMac(localMac, localMacText);
   }
 
   // MAC del controlador guardada para el rol actual.
   const bool paired = scoreLink.isPaired();
 
   if (paired && storage.loadPeer(role, peerMac)) {
     formatMac(peerMac, peerMacText);
   }
 
   const LinkState currentLinkState = scoreLink.state(nowMs());
 
   ESP_LOGI(TAG, "");
   ESP_LOGI(TAG, "========== ESTADO DEL MARCADOR ==========");
 
   ESP_LOGI(TAG, "MAC PROPIA:          %s", localMacText);
   ESP_LOGI(TAG, "MAC REMOTA:          %s", peerMacText);
 
   ESP_LOGI(TAG, "ROL:                 %s",
            role == ROLE_LOCAL ? "LOCAL" : "VISITANTE");
 
   ESP_LOGI(TAG, "MODO:                %s",
            mode == ControlMode::Local ? "LOCAL" : "REMOTO");
 
   ESP_LOGI(TAG, "PUNTUACION:          %u",
            static_cast<unsigned>(score.value));
 
   ESP_LOGI(TAG, "BRILLO:              %u/10 (%u/255)",
            static_cast<unsigned>(brightnessLevel),
            static_cast<unsigned>(brightnessValue(brightnessLevel)));
 
   ESP_LOGI(TAG, "COLOR:               %u - %s",
            static_cast<unsigned>(colorIndex),
            colorName(colorIndex));
 
   ESP_LOGI(TAG, "EMPAREJADO:          %s",
            paired ? "SI" : "NO");
 
   ESP_LOGI(TAG, "ESTADO DEL ENLACE:   %s",
            linkStateName(currentLinkState));
 
   ESP_LOGI(TAG, "RADIO ACTIVA:        %s",
            scoreLink.running() ? "SI" : "NO");
 
   ESP_LOGI(TAG, "=========================================");
   ESP_LOGI(TAG, "");
 }
 
 // ---------------------------------------------------------------------------
 // Utilidades
 // ---------------------------------------------------------------------------
 
 /// Marca brillo/color como modificados; se guardan 1 s después del último cambio.
 static void markConfigDirty(uint32_t now) {
   cfgDirty = true;
   cfgDirtyAt = now;
 }
 
 static void applyBrightness(uint8_t level, uint32_t now) {
   const uint8_t previous = brightnessLevel;
   brightnessLevel = clampBrightnessLevel(level);
 
   if (cfg::kDebugSerial && previous != brightnessLevel) {
     ESP_LOGI(TAG, "Brillo: %u -> %u (nivel 0-10, valor %u/255)",
              previous,
              brightnessLevel,
              brightnessValue(brightnessLevel));
   }
 
   display.setBrightnessLevel(brightnessLevel);
   markConfigDirty(now);
   needRender = true;
 }
 
 static void applyColor(uint8_t color, uint32_t now) {
   const uint8_t previous = colorIndex;
   colorIndex = clampColor(color);
 
   if (cfg::kDebugSerial && previous != colorIndex) {
     ESP_LOGI(TAG, "Color: %u (%s) -> %u (%s)",
              previous, colorName(previous),
              colorIndex, colorName(colorIndex));
   }
 
   display.setColor(colorIndex);
   markConfigDirty(now);
   needRender = true;
 }
 
 /// Cambia la puntuación por una acción local y, en modo remoto, la propaga.
 static void changeScore(uint8_t newValue, uint32_t now) {
   if (newValue == score.value) return;
 
   const uint8_t previous = score.value;
   score.value = newValue;
 
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "Puntuacion local: %u -> %u", previous, newValue);
   }
 
   storage.saveScore(role, newValue);
 
   if (mode == ControlMode::Remote) {
     scoreLink.onLocalScoreChange(now);
   }
 
   needRender = true;
 }
 
 static void enterMenu(uint32_t now) {
   menuPage = MenuPage::Brightness;
   menuLastInput = now;
   needRender = true;
 
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "MENU: entrada en pagina BRILLO (nivel actual=%u)",
              brightnessLevel);
   }
 }
 
 static void exitMenu(bool automatic = false) {
   if (menuPage == MenuPage::None) return;
 
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "MENU: salida %s",
              automatic ? "AUTOMATICA (timeout)" : "MANUAL");
   }
 
   menuPage = MenuPage::None;
   needRender = true;
 }
 
 static void startTest(uint32_t now) {
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "Iniciando prueba de LED");
   }
 
   testActive = true;
   testStart = now;
   testShown = -1;
 }
 
 /// Pasa de modo local a remoto o viceversa.
 static void setMode(ControlMode newMode, uint32_t now) {
   if (newMode == mode) return;
 
   const ControlMode previous = mode;
   mode = newMode;
 
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "Cambio de modo: %s -> %s",
              previous == ControlMode::Local ? "LOCAL" : "REMOTO",
              mode == ControlMode::Local ? "LOCAL" : "REMOTO");
   }
 
   storage.saveRemoteMode(mode == ControlMode::Remote);
 
   if (mode == ControlMode::Local) {
     scoreLink.stop();
   } else {
     // La puntuación vigente se estampará con el tiempo común en cuanto haya
     // sincronía y prevalecerá sobre la que tuviera el controlador.
     score.stampPending = true;
 
     const bool started = scoreLink.start(now);
 
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Inicio de radio al entrar en REMOTO: %s",
                started ? "CORRECTO" : "ERROR");
     }
   }
 }
 
 // ---------------------------------------------------------------------------
 // Entradas
 // ---------------------------------------------------------------------------
 
 static void handleNormalInputs(uint32_t now) {
   // Subir: pulsación larga abre el menú; corta suma 1 al soltar.
   if (btnUp.crossed(now, timing::kLongPressMs)) {
     btnUp.consume();
     enterMenu(now);
     return;
   }
 
   if (btnUp.releasedEdge() && score.value < MAX_SCORE) {
     changeScore(score.value + 1, now);
   }
 
   // Bajar: pulsación larga pone a cero; corta resta 1 al soltar.
   if (btnDown.crossed(now, timing::kLongPressMs)) {
     btnDown.consume();
     changeScore(0, now);
   } else if (btnDown.releasedEdge() && score.value > 0) {
     changeScore(score.value - 1, now);
   }
 
   // Emparejar: 5 s (sin soltar) alterna el modo, en cualquier modo.
   if (btnPair.crossed(now, timing::kModePressMs, 1)) {
     btnPair.consume();
     setMode(mode == ControlMode::Local
                 ? ControlMode::Remote
                 : ControlMode::Local,
             now);
     return;
   }
 
   // El resto de funciones de Emparejar solo existen en modo remoto y se
   // deciden al soltar según la duración.
   if (btnPair.releasedEdge() && mode == ControlMode::Remote) {
     const uint32_t held = btnPair.lastHoldMs();
 
     if (held < timing::kLongPressMs) {
       if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "Boton EMPAREJAR: pulsacion corta");
       }
 
       scoreLink.startPairing(now);          // pulsación corta: emparejar
 
     } else if (held < timing::kModePressMs) {
       if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "Boton EMPAREJAR: solicitud de olvidar enlace (%lu ms)",
                  (unsigned long)held);
       }
 
       scoreLink.forgetPairing();            // 2 a 5 s: olvidar el emparejamiento
     }
   }
 }
 
 static void handleMenuInputs(uint32_t now) {
   // Cualquier pulsación reinicia el temporizador de salida automática.
   if (btnUp.pressedEdge() ||
       btnDown.pressedEdge() ||
       btnPair.pressedEdge()) {
     menuLastInput = now;
   }
 
   const int8_t step =
       btnUp.pressedEdge() ? 1 :
       (btnDown.pressedEdge() ? -1 : 0);
 
   if (step != 0) {
     if (menuPage == MenuPage::Brightness) {
       applyBrightness(clampBrightnessLevel(brightnessLevel + step), now);
     } else {
       applyColor(clampColor(colorIndex + step), now);
     }
   }
 
   // Emparejar (corta) cambia de página; en la última, sale. Las demás
   // funciones de Emparejar quedan desactivadas dentro del menú.
   if (btnPair.releasedEdge() &&
       btnPair.lastHoldMs() < timing::kLongPressMs) {
 
     if (menuPage == MenuPage::Brightness) {
       if (cfg::kDebugSerial) {
         ESP_LOGI(TAG, "MENU: cambio de pagina BRILLO -> COLOR (color=%u %s)",
                  colorIndex, colorName(colorIndex));
       }
 
       menuPage = MenuPage::Color;
       needRender = true;
 
     } else {
       exitMenu(false);
     }
   }
 
   if (now - menuLastInput >= timing::kMenuTimeoutMs) {
     exitMenu(true);
   }
 }
 
 static void handleInputs(uint32_t now) {
   btnUp.update(now);
   btnDown.update(now);
   btnPair.update(now);
   roleSwitch.update(now);
 
   // Mensajes de depuración de los cuatro controles físicos.
   if (cfg::kDebugSerial) {
     static bool lastUp = false;
     static bool lastDown = false;
     static bool lastPair = false;
     static bool lastRoleSwitch = false;
 
     if (btnUp.isDown() != lastUp) {
       lastUp = btnUp.isDown();
       ESP_LOGI(TAG, "Boton SUBIR GPIO25: %s",
                lastUp ? "PULSADO" : "SOLTADO");
     }
 
     if (btnDown.isDown() != lastDown) {
       lastDown = btnDown.isDown();
       ESP_LOGI(TAG, "Boton BAJAR GPIO26: %s",
                lastDown ? "PULSADO" : "SOLTADO");
     }
 
     if (btnPair.isDown() != lastPair) {
       lastPair = btnPair.isDown();
       ESP_LOGI(TAG, "Boton EMPAREJAR GPIO32: %s",
                lastPair ? "PULSADO" : "SOLTADO");
     }
 
     if (roleSwitch.isDown() != lastRoleSwitch) {
       lastRoleSwitch = roleSwitch.isDown();
       ESP_LOGI(TAG, "Switch GPIO33: %s",
                lastRoleSwitch ? "VISITANTE" : "LOCAL");
     }
   }
 
   // El selector de rol se vigila en marcha: si cambia, se reinicia.
   const uint8_t selected =
       roleSwitch.isDown() ? ROLE_VISITOR : ROLE_LOCAL;
 
   if (selected != role) {
     if (cfg::kDebugSerial) {
       ESP_LOGW(TAG, "Cambio de selector de rol: %s -> %s. Reiniciando...",
                role == ROLE_LOCAL ? "LOCAL" : "VISITANTE",
                selected == ROLE_LOCAL ? "LOCAL" : "VISITANTE");
     }
 
     storage.saveScore(role, score.value);  // por si acaso
     esp_restart();
   }
 
   if (menuPage == MenuPage::None) {
     handleNormalInputs(now);
   } else {
     handleMenuInputs(now);
   }
 }
 
 // ---------------------------------------------------------------------------
 // Salida
 // ---------------------------------------------------------------------------
 
 static void updateTest(uint32_t now) {
   if (!testActive) return;
 
   // 'now' puede ser anterior a testStart (el test se arranca dentro de la misma vuelta).
   int32_t elapsed = static_cast<int32_t>(now - testStart);
   if (elapsed < 0) elapsed = 0;
 
   if (elapsed >= 3000) {  // 3 parpadeos de 500 ms encendido + 500 ms apagado
     testActive = false;
     needRender = true;
 
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Prueba de LED finalizada");
     }
 
     return;
   }
 
   const int8_t on = (elapsed % 1000) < 500 ? 1 : 0;
 
   if (on != testShown) {
    testShown = on;

    if (on == 1) {
      display.showScore(188);
    } else {
      display.showAll(false);
    }

    if (cfg::kDebugSerial) {
      ESP_LOGI(TAG, "Prueba de LED: %s", on == 1 ? "188 encendido" : "apagado");
    }
  }
 }
 
 static void render() {
   if (testActive) return;  // el test pinta por su cuenta
 
   switch (menuPage) {
     case MenuPage::Brightness:
       display.showBrightnessPage(brightnessLevel);
       break;
 
     case MenuPage::Color:
       display.showColorPage(colorIndex);
       break;
 
     default:
       display.showScore(score.value);
       break;
   }
 }
 
 /// Guarda brillo y color 1 s después del último cambio (evita desgastar la NVS).
 static void flushConfigIfDue(uint32_t now) {
   if (cfgDirty &&
       (now - cfgDirtyAt) >= timing::kNvsSaveDelayMs) {
 
     storage.saveBrightness(role, brightnessLevel);
     storage.saveColor(role, colorIndex);
     cfgDirty = false;
 
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Configuracion guardada en NVS: brillo=%u color=%u",
                brightnessLevel, colorIndex);
     }
   }
 }
 
 // ---------------------------------------------------------------------------
 // ESP-IDF
 // ---------------------------------------------------------------------------
 
 static void setup() {
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "Iniciando marcador");
   }
 
   storage.begin();
 
   btnUp.begin(cfg::kPinUp, timing::kDebounceMs);
   btnDown.begin(cfg::kPinDown, timing::kDebounceMs);
   btnPair.begin(cfg::kPinPair, timing::kDebounceMs);
   roleSwitch.begin(cfg::kPinRoleSwitch, timing::kDebounceMs);
 
   // Rol según el selector: a GND = visitante, abierto = local.
   role = roleSwitch.isDown() ? ROLE_VISITOR : ROLE_LOCAL;
 
   // Estado persistente. La marca de tiempo de la puntuación restaurada es 0 (la más antigua).
   score.value = storage.loadScore(role);
   score.stamp = 0;
   score.stampPending = false;
   brightnessLevel = storage.loadBrightness(role);
   colorIndex = storage.loadColor(role);
   mode = storage.loadRemoteMode() ? ControlMode::Remote : ControlMode::Local;
 
   display.begin(brightnessLevel, colorIndex);
   statusLeds.begin();
 
   // Enlace: los callbacks traducen los eventos del protocolo en acciones de la aplicación.
   ScoreboardLink::Events events;
 
   events.onRemoteScore = [](uint8_t value, uint32_t stamp) {
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Puntuacion recibida del controlador: %u (marca=%lu)",
                value, (unsigned long)stamp);
     }
 
     score.value = value;
     score.stamp = stamp;
     storage.saveScore(role, value);
     needRender = true;
   };
 
   events.onConfig = [](uint8_t brightness, uint8_t color) {
     const uint32_t now = nowMs();
 
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Configuracion remota recibida: brillo=%u color=%u",
                brightness, color);
     }
 
     applyBrightness(brightness, now);
     applyColor(color, now);
   };
 
   events.onTest = []() {
     startTest(nowMs());
   };
 
   events.onPaired = [](const uint8_t* mac) {
     if (cfg::kDebugSerial) {
       char address[18];
       formatMac(mac, address);
       ESP_LOGI(TAG, "Guardando controlador emparejado: %s", address);
     }
 
     storage.savePeer(role, mac);
   };
 
   events.onUnpaired = []() {
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Eliminando controlador emparejado de NVS");
     }
 
     storage.clearPeer(role);
   };
 
   scoreLink.begin(role, &score, events);
 
   uint8_t peerMac[6];
 
   if (storage.loadPeer(role, peerMac)) {
     scoreLink.setPeer(peerMac);
   }
 
   // En modo local la radio permanece apagada.
   if (mode == ControlMode::Remote) {
     if (cfg::kDebugSerial) {
       ESP_LOGI(TAG, "Arranque en modo REMOTO: iniciando radio");
     }
 
     const bool started = scoreLink.start(nowMs());
 
     if (cfg::kDebugSerial && !started) {
       ESP_LOGE(TAG, "No se pudo iniciar la radio en el arranque");
     }
 
   } else if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "Arranque en modo LOCAL: radio apagada");
   }
 
   needRender = true;
 
   // Muestra el estado inicial después de cargar la configuración y el emparejamiento.
   printStartupDiagnostics();
 }
 
 static void loop() {
   const uint32_t now = nowMs();
 
   handleInputs(now);
   scoreLink.loop(now);
   updateTest(now);
 
   if (needRender) {
     needRender = false;
     render();
   }
 
   statusLeds.update(scoreLink.state(now), now);
   flushConfigIfDue(now);
 }
 
 // ---------------------------------------------------------------------------
 // Punto de entrada ESP-IDF
 // ---------------------------------------------------------------------------
 
 extern "C" void app_main(void) {
   setup();
 
   if (cfg::kDebugSerial) {
     ESP_LOGI(TAG, "Marcador iniciado");
   }
 
   while (true) {
     loop();
     vTaskDelay(pdMS_TO_TICKS(10));
   }
 }
 