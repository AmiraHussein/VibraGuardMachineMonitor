idf_component_register(SRCS "vibraguard_app.c" INCLUDE_DIRS "." REQUIRES driver log esp_rom esp_system esp_timer esp_driver_gpio esp_driver_i2c vg_bus vg_mpu6050 vg_bme280)
