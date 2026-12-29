
#include "Storage.h"

#include <RugbyCommon.h>

#include <nvs.h>
#include <nvs_flash.h>
#include <esp_err.h>

using namespace rugby;

// ---------------------------------------------------------------------------
// NVS
// ---------------------------------------------------------------------------

/// Abre el espacio de nombres NVS del controlador.
static nvs_handle_t openStorage(nvs_open_mode_t mode) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open("controlador", mode, &handle);

  // Si el espacio todavía no existe, lo abrimos en modo escritura.
  if (err == ESP_ERR_NVS_NOT_FOUND && mode == NVS_READONLY) {
    err = nvs_open("controlador", NVS_READWRITE, &handle);
  }

  ESP_ERROR_CHECK(err);
  return handle;
}

void Storage::begin() {
  esp_err_t err = nvs_flash_init();

  // Si la partición NVS no es compatible o no tiene espacio disponible,
  // se borra y se inicializa de nuevo.
  if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
      err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }

  ESP_ERROR_CHECK(err);
}

// ---------------------------------------------------------------------------
// Emparejamiento
// ---------------------------------------------------------------------------

bool Storage::loadMac(uint8_t side, uint8_t mac[6]) {
  if (side > 1) return false;

  const char* key = side == 0 ? "mac1" : "mac2";

  nvs_handle_t handle = openStorage(NVS_READONLY);

  size_t length = 6;
  const esp_err_t err = nvs_get_blob(handle, key, mac, &length);

  nvs_close(handle);

  return err == ESP_OK && length == 6;
}

void Storage::saveMac(uint8_t side, const uint8_t mac[6]) {
  if (side > 1) return;

  const char* key = side == 0 ? "mac1" : "mac2";

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_blob(handle, key, mac, 6));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

void Storage::clearMac(uint8_t side) {
  if (side > 1) return;

  const char* key = side == 0 ? "mac1" : "mac2";

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  const esp_err_t err = nvs_erase_key(handle, key);

  if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
    nvs_close(handle);
    ESP_ERROR_CHECK(err);
  }

  if (err == ESP_OK) {
    ESP_ERROR_CHECK(nvs_commit(handle));
  }

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Brillo individual
// ---------------------------------------------------------------------------

uint8_t Storage::loadBrightness(uint8_t side) {
  if (side > 1) return kDefaultBrightnessLevel;

  const char* key = side == 0 ? "bright1" : "bright2";

  nvs_handle_t handle = openStorage(NVS_READONLY);

  uint8_t level = kDefaultBrightnessLevel;
  esp_err_t err = nvs_get_u8(handle, key, &level);

  if (err == ESP_ERR_NVS_NOT_FOUND) {
    // Migración: recuperar el antiguo brillo global.
    uint8_t legacyLevel = kDefaultBrightnessLevel;
    const esp_err_t legacyErr = nvs_get_u8(handle, "bright", &legacyLevel);

    if (legacyErr == ESP_OK) {
      level = clampBrightnessLevel(legacyLevel);
    } else {
      level = kDefaultBrightnessLevel;
    }

    nvs_close(handle);

    // Guardar el valor individual para no repetir la migración.
    saveBrightness(side, level);
    return level;
  }

  nvs_close(handle);

  if (err != ESP_OK) {
    level = kDefaultBrightnessLevel;
  }

  return clampBrightnessLevel(level);
}

void Storage::saveBrightness(uint8_t side, uint8_t level) {
  if (side > 1) return;

  const char* key = side == 0 ? "bright1" : "bright2";

  level = clampBrightnessLevel(level);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, key, level));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Color individual
// ---------------------------------------------------------------------------

uint8_t Storage::loadColor(uint8_t side) {
  if (side > 1) return kDefaultColor;

  const char* key = side == 0 ? "color1" : "color2";

  nvs_handle_t handle = openStorage(NVS_READONLY);

  uint8_t color = kDefaultColor;
  esp_err_t err = nvs_get_u8(handle, key, &color);

  if (err == ESP_ERR_NVS_NOT_FOUND) {
    // Migración: recuperar el antiguo color global.
    uint8_t legacyColor = kDefaultColor;
    const esp_err_t legacyErr = nvs_get_u8(handle, "color", &legacyColor);

    if (legacyErr == ESP_OK) {
      color = clampColor(legacyColor);
    } else {
      color = kDefaultColor;
    }

    nvs_close(handle);

    // Guardar el valor individual para no repetir la migración.
    saveColor(side, color);
    return color;
  }

  nvs_close(handle);

  if (err != ESP_OK) {
    color = kDefaultColor;
  }

  return clampColor(color);
}

void Storage::saveColor(uint8_t side, uint8_t color) {
  if (side > 1) return;

  const char* key = side == 0 ? "color1" : "color2";

  color = clampColor(color);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, key, color));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Modo de funcionamiento
// ---------------------------------------------------------------------------

bool Storage::loadConnectedMode() {
  nvs_handle_t handle = openStorage(NVS_READONLY);

  // Por defecto se mantiene el modo conectado.
  uint8_t connected = 1;
  const esp_err_t err = nvs_get_u8(handle, "connected", &connected);

  nvs_close(handle);

  if (err != ESP_OK) {
    return true;
  }

  return connected != 0;
}

void Storage::saveConnectedMode(bool connected) {
  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, "connected", connected ? 1 : 0));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}
