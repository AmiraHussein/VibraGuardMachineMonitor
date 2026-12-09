#pragma once
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "vg_bus.h"
#include <stdint.h>

typedef struct { int16_t x, y, z; } vg_mpu_sample_t;
esp_err_t vg_mpu6050_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *out);
esp_err_t vg_mpu6050_read(i2c_master_dev_handle_t dev, vg_mpu_sample_t *sample);
