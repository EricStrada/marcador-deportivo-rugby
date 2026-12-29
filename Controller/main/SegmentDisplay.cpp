
#include "SegmentDisplay.h"

#include <stdint.h>
#include <string.h>

#include "RugbyCommon.h"
#include "config.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"

// --------------------------------------------------
// Configuración
// --------------------------------------------------

static const char* TAG = "SegmentDisplay";

static constexpr uint8_t kTotalDigits = 4;
static constexpr uint8_t kTotalSymbols = 50;
static constexpr uint32_t kRefreshUs = 1000;

static spi_device_handle_t spiHandle = nullptr;
static TaskHandle_t refreshTaskHandle = nullptr;
static esp_timer_handle_t refreshTimer = nullptr;

static bool initialized = false;

// --------------------------------------------------
// Codificación de segmentos
// Formato: DP G F E D C B A
// --------------------------------------------------

static constexpr uint8_t SEG_A  = 1u << 0;
static constexpr uint8_t SEG_B  = 1u << 1;
static constexpr uint8_t SEG_C  = 1u << 2;
static constexpr uint8_t SEG_D  = 1u << 3;
static constexpr uint8_t SEG_E  = 1u << 4;
static constexpr uint8_t SEG_F  = 1u << 5;
static constexpr uint8_t SEG_G  = 1u << 6;
static constexpr uint8_t SEG_DP = 1u << 7;

// --------------------------------------------------
// Tabla de símbolos
// --------------------------------------------------

static constexpr uint8_t patterns[kTotalSymbols] = {
    // 0-9
    SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F,
    SEG_B | SEG_C,
    SEG_A | SEG_B | SEG_D | SEG_E | SEG_G,
    SEG_A | SEG_B | SEG_C | SEG_D | SEG_G,
    SEG_B | SEG_C | SEG_F | SEG_G,
    SEG_A | SEG_C | SEG_D | SEG_F | SEG_G,
    SEG_A | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,
    SEG_A | SEG_B | SEG_C,
    SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,
    SEG_A | SEG_B | SEG_C | SEG_D | SEG_F | SEG_G,

    // 10: espacio
    0,

    // 11: guion
    SEG_G,

    // 12: punto
    SEG_DP,

    // 13-38: A-Z
    SEG_A | SEG_B | SEG_C | SEG_E | SEG_F | SEG_G, // A
    SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,         // B
    SEG_A | SEG_D | SEG_E | SEG_F,                 // C
    SEG_B | SEG_C | SEG_D | SEG_E | SEG_G,         // D
    SEG_A | SEG_D | SEG_E | SEG_F | SEG_G,         // E
    SEG_A | SEG_E | SEG_F | SEG_G,                 // F
    SEG_A | SEG_C | SEG_D | SEG_E | SEG_F,         // G
    SEG_B | SEG_C | SEG_E | SEG_F | SEG_G,         // H
    SEG_B | SEG_C,                                 // I
    SEG_B | SEG_C | SEG_D | SEG_E,                 // J
    SEG_C | SEG_E | SEG_F | SEG_G,                 // K
    SEG_D | SEG_E | SEG_F,                         // L
    SEG_A | SEG_C | SEG_E,                         // M
    SEG_C | SEG_E | SEG_G,                         // N
    SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F, // O
    SEG_A | SEG_B | SEG_E | SEG_F | SEG_G,         // P
    SEG_A | SEG_B | SEG_C | SEG_F | SEG_G,         // Q
    SEG_E | SEG_G,                                 // R
    SEG_A | SEG_C | SEG_D | SEG_F | SEG_G,         // S
    SEG_D | SEG_E | SEG_F | SEG_G,                 // T
    SEG_B | SEG_C | SEG_D | SEG_E | SEG_F,         // U
    SEG_C | SEG_D | SEG_E,                         // V
    SEG_B | SEG_D | SEG_F,                         // W
    SEG_B | SEG_C | SEG_E | SEG_F | SEG_G,         // X
    SEG_B | SEG_C | SEG_D | SEG_F | SEG_G,         // Y
    SEG_A | SEG_B | SEG_D | SEG_E | SEG_G,         // Z

    // 39: guion bajo
    SEG_D,

    // 40: igual
    SEG_D | SEG_G,

    // 41: corchete izquierdo
    SEG_A | SEG_D | SEG_E | SEG_F,

    // 42: corchete derecho
    SEG_A | SEG_B | SEG_C | SEG_D,

    // 43: barra
    SEG_B | SEG_E,

    // 44: dos puntos
    SEG_DP,

    // 45: apóstrofo
    SEG_B,

    // 46: comillas
    SEG_B | SEG_F,

    // 47: grado
    SEG_A | SEG_B | SEG_F | SEG_G,

    // 48: paréntesis izquierdo
    SEG_A | SEG_D | SEG_E | SEG_F,

    // 49: paréntesis derecho
    SEG_A | SEG_B | SEG_C | SEG_D
};

// --------------------------------------------------
// Estado compartido de los displays
//
// Índice 0: LOCAL
// Índice 1: VISITANTE
//
// Los arrays se guardan de izquierda a derecha.
// --------------------------------------------------

static uint8_t displayMasks[2][4] = {
    {0, 0, 0, 0},
    {0, 0, 0, 0}
};

static bool unitsDot[2] = {false, false};
static bool blink[2] = {false, false};
static bool phaseOn = true;

static portMUX_TYPE displayMux =
    portMUX_INITIALIZER_UNLOCKED;

// --------------------------------------------------
// Conversión de carácter a código de símbolo
// --------------------------------------------------

static uint8_t characterToSymbol(char character)
{
    if (character >= 'a' && character <= 'z') {
        character = character - 'a' + 'A';
    }

    if (character >= '0' && character <= '9') {
        return character - '0';
    }

    if (character >= 'A' && character <= 'Z') {
        return 13 + (character - 'A');
    }

    switch (character) {
        case ' ':  return 10;
        case '-':  return 11;
        case '.':  return 12;
        case '_':  return 39;
        case '=':  return 40;
        case '[':  return 41;
        case ']':  return 42;
        case '/':  return 43;
        case ':':  return 44;
        case '\'': return 45;
        case '"':  return 46;
        case '(':  return 48;
        case ')':  return 49;
        default:   return 10;
    }
}

// --------------------------------------------------
// Escritura de máscaras lógicas
// --------------------------------------------------

void SegmentDisplay::writeMasks(
    uint8_t display,
    const uint8_t masks[4]
)
{
    if (display >= 2 || masks == nullptr) {
        return;
    }

    portENTER_CRITICAL(&displayMux);

    for (uint8_t i = 0; i < 4; i++) {
        displayMasks[display][i] = masks[i];
    }

    portEXIT_CRITICAL(&displayMux);
}

// --------------------------------------------------
// Envío de un dígito
//
// VISITANTE (módulo más alejado):
//   segmentos
//   selección de dígito
//
// LOCAL (módulo más cercano):
//   segmentos
//   selección de dígito
//
// Se transmite primero el módulo más alejado.
// --------------------------------------------------

static void sendDigit(uint8_t digitIndex)
{
    uint8_t localMask;
    uint8_t visitanteMask;
    bool localDot;
    bool visitanteDot;
    bool localBlink;
    bool visitanteBlink;
    bool currentPhase;

    portENTER_CRITICAL(&displayMux);

    localMask = displayMasks[0][3 - digitIndex];
    visitanteMask = displayMasks[1][3 - digitIndex];

    localDot = unitsDot[0];
    visitanteDot = unitsDot[1];

    localBlink = blink[0];
    visitanteBlink = blink[1];

    currentPhase = phaseOn;

    portEXIT_CRITICAL(&displayMux);

    // Punto decimal de las unidades.
    if (digitIndex == 0) {
        if (localDot) {
            localMask |= SEG_DP;
        }

        if (visitanteDot) {
            visitanteMask |= SEG_DP;
        }
    }

    // Parpadeo independiente de cada display.
    if (localBlink && !currentPhase) {
        localMask = 0;
    }

    if (visitanteBlink && !currentPhase) {
        visitanteMask = 0;
    }

    uint8_t frame[4];

    frame[0] = static_cast<uint8_t>(~visitanteMask);
    frame[1] = static_cast<uint8_t>(1u << digitIndex);

    frame[2] = static_cast<uint8_t>(~localMask);
    frame[3] = static_cast<uint8_t>(1u << digitIndex);

    ESP_ERROR_CHECK(
        gpio_set_level(
            static_cast<gpio_num_t>(cfg::kPinLoad),
            0
        )
    );

    spi_transaction_t transaction = {};
    transaction.length = sizeof(frame) * 8;
    transaction.tx_buffer = frame;

    ESP_ERROR_CHECK(
        spi_device_transmit(spiHandle, &transaction)
    );

    ESP_ERROR_CHECK(
        gpio_set_level(
            static_cast<gpio_num_t>(cfg::kPinLoad),
            1
        )
    );
}

// --------------------------------------------------
// Tarea de refresco
// --------------------------------------------------

static void refreshTask(void* parameter)
{
    uint8_t digitIndex = 0;

    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        sendDigit(digitIndex);

        digitIndex++;

        if (digitIndex >= kTotalDigits) {
            digitIndex = 0;
        }
    }
}

static void refreshTimerCallback(void* parameter)
{
    if (refreshTaskHandle != nullptr) {
        xTaskNotifyGive(refreshTaskHandle);
    }
}

// --------------------------------------------------
// Inicialización
// --------------------------------------------------

void SegmentDisplay::begin()
{
    if (initialized) {
        return;
    }

    spi_bus_config_t busConfig = {};

    busConfig.mosi_io_num = cfg::kPinMosi;
    busConfig.miso_io_num = -1;
    busConfig.sclk_io_num = cfg::kPinSck;
    busConfig.quadwp_io_num = -1;
    busConfig.quadhd_io_num = -1;
    busConfig.max_transfer_sz = 4;

    ESP_ERROR_CHECK(
        spi_bus_initialize(
            SPI2_HOST,
            &busConfig,
            SPI_DMA_DISABLED
        )
    );

    spi_device_interface_config_t deviceConfig = {};

    deviceConfig.clock_speed_hz = cfg::kSpiHz;
    deviceConfig.mode = 0;
    deviceConfig.spics_io_num = -1;
    deviceConfig.queue_size = 1;

    ESP_ERROR_CHECK(
        spi_bus_add_device(
            SPI2_HOST,
            &deviceConfig,
            &spiHandle
        )
    );

    gpio_config_t loadConfig = {};

    loadConfig.pin_bit_mask = (1ULL << cfg::kPinLoad);
    loadConfig.mode = GPIO_MODE_OUTPUT;
    loadConfig.pull_up_en = GPIO_PULLUP_DISABLE;
    loadConfig.pull_down_en = GPIO_PULLDOWN_DISABLE;
    loadConfig.intr_type = GPIO_INTR_DISABLE;

    ESP_ERROR_CHECK(gpio_config(&loadConfig));

    ESP_ERROR_CHECK(
        gpio_set_level(
            static_cast<gpio_num_t>(cfg::kPinLoad),
            1
        )
    );

    BaseType_t taskResult = xTaskCreate(
        refreshTask,
        "sevenSegmentRefresh",
        2048,
        nullptr,
        5,
        &refreshTaskHandle
    );

    ESP_ERROR_CHECK(
        taskResult == pdPASS ? ESP_OK : ESP_FAIL
    );

    esp_timer_create_args_t timerConfig = {};

    timerConfig.callback = refreshTimerCallback;
    timerConfig.arg = nullptr;
    timerConfig.dispatch_method = ESP_TIMER_TASK;
    timerConfig.name = "sevenSegmentTimer";

    ESP_ERROR_CHECK(
        esp_timer_create(&timerConfig, &refreshTimer)
    );

    ESP_ERROR_CHECK(
        esp_timer_start_periodic(
            refreshTimer,
            kRefreshUs
        )
    );

    initialized = true;

    ESP_LOGI(TAG, "Displays inicializados");
    ESP_LOGI(TAG, "Refresco cada %u us", kRefreshUs);
}

// --------------------------------------------------
// Escritura de texto
//
// Admite hasta cuatro glifos.
// El punto se une al glifo anterior.
// Se alinea a la derecha.
// --------------------------------------------------

void SegmentDisplay::setText(
    uint8_t display,
    const char* text
)
{
    if (display >= 2) {
        return;
    }

    uint8_t masks[4] = {0, 0, 0, 0};
    uint8_t count = 0;

    if (text != nullptr) {
        uint16_t position = 0;

        while (text[position] != '\0' && count < 4) {
            uint8_t current =
                static_cast<uint8_t>(text[position]);

            // Punto decimal: se añade al glifo anterior.
            if (current == '.') {
                if (count > 0) {
                    masks[count - 1] |= SEG_DP;
                }

                position++;
                continue;
            }

            // Símbolo de grado UTF-8: C2 B0.
            if (current == 0xC2 &&
                static_cast<uint8_t>(text[position + 1]) == 0xB0) {
                masks[count++] = patterns[47];
                position += 2;
                continue;
            }

            if (current < 0x80) {
                uint8_t symbol = characterToSymbol(text[position]);
                masks[count++] = patterns[symbol];
                position++;
            } else {
                // UTF-8 no reconocido: espacio.
                masks[count++] = patterns[10];
                position++;

                while (
                    text[position] != '\0' &&
                    (static_cast<uint8_t>(text[position]) & 0xC0) == 0x80
                ) {
                    position++;
                }
            }
        }
    }

    // Alineación a la derecha.
    uint8_t aligned[4] = {0, 0, 0, 0};
    uint8_t offset = 4 - count;

    for (uint8_t i = 0; i < count; i++) {
        aligned[offset + i] = masks[i];
    }

    writeMasks(display, aligned);
}

// --------------------------------------------------
// Escritura numérica
//
// Sin ceros a la izquierda.
// --------------------------------------------------

void SegmentDisplay::setNumber(
    uint8_t display,
    int value
)
{
    if (display >= 2) {
        return;
    }

    if (value < 0) {
        value = 0;
    }

    if (value > 9999) {
        value = 9999;
    }

    uint8_t masks[4] = {0, 0, 0, 0};
    uint8_t reversed[4];
    uint8_t count = 0;

    do {
        reversed[count++] = patterns[value % 10];
        value /= 10;
    } while (value > 0 && count < 4);

    for (uint8_t i = 0; i < count; i++) {
        masks[4 - count + i] = reversed[count - 1 - i];
    }

    writeMasks(display, masks);
}

// --------------------------------------------------
// Punto decimal de las unidades
// --------------------------------------------------

void SegmentDisplay::setUnitsDot(
    uint8_t display,
    bool on
)
{
    if (display >= 2) {
        return;
    }

    portENTER_CRITICAL(&displayMux);
    unitsDot[display] = on;
    portEXIT_CRITICAL(&displayMux);
}

// --------------------------------------------------
// Parpadeo
// --------------------------------------------------

void SegmentDisplay::setBlink(
    uint8_t display,
    bool on
)
{
    if (display >= 2) {
        return;
    }

    portENTER_CRITICAL(&displayMux);
    blink[display] = on;
    portEXIT_CRITICAL(&displayMux);
}

// --------------------------------------------------
// Bucle principal
//
// Gestiona la fase de parpadeo.
// El refresco de los dígitos es independiente.
// --------------------------------------------------

void SegmentDisplay::loop(uint32_t now)
{
    static uint32_t nextToggle = 0;

    if (nextToggle == 0) {
        nextToggle = now + rugby::timing::kDisplayBlinkMs;
        return;
    }

    if (static_cast<int32_t>(now - nextToggle) >= 0) {
        portENTER_CRITICAL(&displayMux);
        phaseOn = !phaseOn;
        portEXIT_CRITICAL(&displayMux);

        nextToggle = now + rugby::timing::kDisplayBlinkMs;
    }
}
