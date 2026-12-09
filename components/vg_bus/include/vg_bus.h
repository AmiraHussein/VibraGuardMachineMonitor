#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#define VG_ERR_LOCK_TIMEOUT ((esp_err_t)0x7001)

esp_err_t vg_bus_init(void);
esp_err_t vg_bus_lock(TickType_t timeout_ticks);
esp_err_t vg_bus_unlock(void);
esp_err_t vg_bus_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t len);
esp_err_t vg_bus_write(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *data, size_t len);
i2c_master_bus_handle_t vg_bus_handle(void);
