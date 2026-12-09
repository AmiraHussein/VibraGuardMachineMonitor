#pragma once
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "vg_bus.h"

typedef struct { float temperature_c, pressure_hpa, humidity_pct; } vg_bme280_reading_t;
esp_err_t vg_bme280_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *out);
esp_err_t vg_bme280_read(i2c_master_dev_handle_t dev, vg_bme280_reading_t *reading);
