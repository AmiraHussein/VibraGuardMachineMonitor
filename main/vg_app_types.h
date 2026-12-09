#pragma once
#include <stdint.h>
#define VG_BIT_ACCEL_READY (1U << 0)
#define VG_BIT_TEMP_READY (1U << 1)
#define VG_BIT_VIBRATION_HIGH (1U << 2)
#define VG_BIT_TEMP_HIGH (1U << 3)
#define VG_BIT_SENSOR_FAULT (1U << 4)
#define VG_BIT_ALARM_UPDATE (1U << 5)
#define VG_ALARM_BITS (VG_BIT_VIBRATION_HIGH | VG_BIT_TEMP_HIGH)
#define VG_READY_BITS (VG_BIT_ACCEL_READY | VG_BIT_TEMP_READY)
typedef struct { int16_t x,y,z; int64_t timestamp_us; } vg_sample_t;
