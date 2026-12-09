#include "vg_bus.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "string.h"

static const char *TAG="vg_bus";
static i2c_master_bus_handle_t s_bus;
static SemaphoreHandle_t s_mutex;

esp_err_t vg_bus_init(void)
{
    if (s_bus && s_mutex) return ESP_OK;
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = GPIO_NUM_8,
        .scl_io_num = GPIO_NUM_9,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = false,
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) return err;
    s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex) {
        esp_err_t cleanup=i2c_del_master_bus(s_bus);
        if(cleanup!=ESP_OK)ESP_LOGE(TAG,"I2C cleanup after mutex allocation failure: %s",esp_err_to_name(cleanup));
        else s_bus = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
esp_err_t vg_bus_lock(TickType_t timeout_ticks)
{
    if (!s_mutex) return ESP_ERR_INVALID_STATE;
    return xSemaphoreTake(s_mutex, timeout_ticks) == pdTRUE ? ESP_OK : VG_ERR_LOCK_TIMEOUT;
}
esp_err_t vg_bus_unlock(void) { if (!s_mutex)return ESP_ERR_INVALID_STATE;return xSemaphoreGive(s_mutex)==pdTRUE?ESP_OK:ESP_ERR_INVALID_STATE; }
i2c_master_bus_handle_t vg_bus_handle(void) { return s_bus; }
esp_err_t vg_bus_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t len)
{
    if (!dev || !data || !len) return ESP_ERR_INVALID_ARG;
    return i2c_master_transmit_receive(dev, &reg, 1, data, len, CONFIG_VG_I2C_TRANSFER_TIMEOUT_MS);
}
esp_err_t vg_bus_write(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *data, size_t len)
{
    if (!dev || (len && !data) || len > 31) return ESP_ERR_INVALID_ARG;
    uint8_t buf[32]; buf[0] = reg;
    if (len) memcpy(&buf[1], data, len);
    return i2c_master_transmit(dev, buf, len + 1, CONFIG_VG_I2C_TRANSFER_TIMEOUT_MS);
}
