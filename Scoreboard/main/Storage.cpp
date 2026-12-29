
#include "Storage.h"

#include <RugbyCommon.h>

#include <stdio.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <esp_err.h>

using namespace rugby;

// ---------------------------------------------------------------------------
// Acceso a NVS
// ---------------------------------------------------------------------------

static nvs_handle_t openStorage(nvs_open_mode_t mode) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open("marcador", mode, &handle);

  // Si el espacio todavía no existe, lo abrimos en modo escritura.
  // Las lecturas posteriores devolverán NOT_FOUND para las claves
  // inexistentes y el programa utilizará sus valores predeterminados.
  if (err == ESP_ERR_NVS_NOT_FOUND && mode == NVS_READONLY) {
    err = nvs_open("marcador", NVS_READWRITE, &handle);
  }

  ESP_ERROR_CHECK(err);
  return handle;
}

void Storage::begin() {
  esp_err_t err = nvs_flash_init();

  if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
      err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }

  ESP_ERROR_CHECK(err);
}

// ---------------------------------------------------------------------------
// Claves
// ---------------------------------------------------------------------------

void Storage::makeKey(char* out, size_t size, const char* base, uint8_t role) {
  snprintf(out, size, "%s%u", base, static_cast<unsigned>(role));
}

// ---------------------------------------------------------------------------
// Puntuación
// ---------------------------------------------------------------------------

uint8_t Storage::loadScore(uint8_t role) {
  char key[16];
  makeKey(key, sizeof(key), "score", role);

  nvs_handle_t handle = openStorage(NVS_READONLY);

  uint8_t value = 0;
  esp_err_t err = nvs_get_u8(handle, key, &value);

  nvs_close(handle);

  if (err != ESP_OK) return 0;
  return value > MAX_SCORE ? 0 : value;  // protege frente a datos corruptos
}

void Storage::saveScore(uint8_t role, uint8_t value) {
  char key[16];
  makeKey(key, sizeof(key), "score", role);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, key, value));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Emparejamiento
// ---------------------------------------------------------------------------

bool Storage::loadPeer(uint8_t role, uint8_t mac[6]) {
  char key[16];
  makeKey(key, sizeof(key), "peer", role);

  nvs_handle_t handle = openStorage(NVS_READONLY);

  size_t length = 6;
  esp_err_t err = nvs_get_blob(handle, key, mac, &length);

  nvs_close(handle);

  return err == ESP_OK && length == 6;
}

void Storage::savePeer(uint8_t role, const uint8_t mac[6]) {
  char key[16];
  makeKey(key, sizeof(key), "peer", role);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_blob(handle, key, mac, 6));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

void Storage::clearPeer(uint8_t role) {
  char key[16];
  makeKey(key, sizeof(key), "peer", role);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  esp_err_t err = nvs_erase_key(handle, key);

  if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
    ESP_ERROR_CHECK(err);
  }

  if (err == ESP_OK) {
    ESP_ERROR_CHECK(nvs_commit(handle));
  }

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Brillo
// ---------------------------------------------------------------------------

uint8_t Storage::loadBrightness(uint8_t role) {
  char key[16];
  makeKey(key, sizeof(key), "bright", role);

  nvs_handle_t handle = openStorage(NVS_READONLY);

  uint8_t value = kDefaultBrightnessLevel;
  esp_err_t err = nvs_get_u8(handle, key, &value);

  nvs_close(handle);

  if (err != ESP_OK) value = kDefaultBrightnessLevel;

  return clampBrightnessLevel(value);
}

void Storage::saveBrightness(uint8_t role, uint8_t level) {
  char key[16];
  makeKey(key, sizeof(key), "bright", role);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, key, level));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Color
// ---------------------------------------------------------------------------

uint8_t Storage::loadColor(uint8_t role) {
  char key[16];
  makeKey(key, sizeof(key), "color", role);

  nvs_handle_t handle = openStorage(NVS_READONLY);

  uint8_t value = kDefaultColor;
  esp_err_t err = nvs_get_u8(handle, key, &value);

  nvs_close(handle);

  if (err != ESP_OK) value = kDefaultColor;

  return clampColor(value);
}

void Storage::saveColor(uint8_t role, uint8_t color) {
  char key[16];
  makeKey(key, sizeof(key), "color", role);

  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, key, color));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}

// ---------------------------------------------------------------------------
// Modo de control
// ---------------------------------------------------------------------------

bool Storage::loadRemoteMode() {
  nvs_handle_t handle = openStorage(NVS_READONLY);

  uint8_t value = 0;
  esp_err_t err = nvs_get_u8(handle, "mode", &value);

  nvs_close(handle);

  return err == ESP_OK && value == 1;
}

void Storage::saveRemoteMode(bool remote) {
  nvs_handle_t handle = openStorage(NVS_READWRITE);

  ESP_ERROR_CHECK(nvs_set_u8(handle, "mode", remote ? 1 : 0));
  ESP_ERROR_CHECK(nvs_commit(handle));

  nvs_close(handle);
}
