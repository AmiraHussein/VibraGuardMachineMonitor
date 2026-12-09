#include "vg_mpu6050.h"
#include "sdkconfig.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"

#define MPU_ADDR 0x68
#define MPU_REG_WHO_AM_I 0x75
#define MPU_REG_PWR_MGMT_1 0x6B
#define MPU_REG_ACCEL_CONFIG 0x1C
#define MPU_REG_ACCEL_XOUT_H 0x3B

static esp_err_t reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *v, size_t n)
{
    esp_err_t err = vg_bus_lock(pdMS_TO_TICKS(CONFIG_VG_I2C_LOCK_TIMEOUT_MS));
    if (err != ESP_OK) return err;
    err = vg_bus_read(dev, reg, v, n);
    esp_err_t unlock_err=vg_bus_unlock();
    return err==ESP_OK?unlock_err:err;
}
static esp_err_t reg_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value)
{
    esp_err_t err = vg_bus_lock(pdMS_TO_TICKS(CONFIG_VG_I2C_LOCK_TIMEOUT_MS));
    if (err != ESP_OK) return err;
    err = vg_bus_write(dev, reg, &value, 1);
    esp_err_t unlock_err=vg_bus_unlock();
    return err==ESP_OK?unlock_err:err;
}
esp_err_t vg_mpu6050_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *out)
{
    if (!bus || !out) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_OK;
    if (!*out) {
        i2c_device_config_t cfg = { .dev_addr_length=I2C_ADDR_BIT_LEN_7, .device_address=MPU_ADDR, .scl_speed_hz=100000 };
        err = i2c_master_bus_add_device(bus, &cfg, out);
        if (err != ESP_OK) return err;
    }
    uint8_t id=0; err=reg_read(*out, MPU_REG_WHO_AM_I, &id, 1);
    if (err != ESP_OK || id != 0x68) return err != ESP_OK ? err : ESP_ERR_NOT_FOUND;
    err=reg_write(*out, MPU_REG_PWR_MGMT_1, 0x00);
    if(err!=ESP_OK)return err;
    return reg_write(*out, MPU_REG_ACCEL_CONFIG, 0x00);
}
esp_err_t vg_mpu6050_read(i2c_master_dev_handle_t dev, vg_mpu_sample_t *s)
{
    if (!dev || !s) return ESP_ERR_INVALID_ARG;
    uint8_t b[6]; esp_err_t err=reg_read(dev, MPU_REG_ACCEL_XOUT_H, b, sizeof b);
    if (err == ESP_OK) { s->x=(int16_t)((b[0]<<8)|b[1]); s->y=(int16_t)((b[2]<<8)|b[3]); s->z=(int16_t)((b[4]<<8)|b[5]); }
    return err;
}
