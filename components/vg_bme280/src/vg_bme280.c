#include "vg_bme280.h"
#include "sdkconfig.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

#define BME_ADDR 0x76
#define R_ID 0xD0
#define R_RESET 0xE0
#define R_CTRL_HUM 0xF2
#define R_STATUS 0xF3
#define R_CTRL_MEAS 0xF4
#define R_CONFIG 0xF5
#define R_PRESS_MSB 0xF7

typedef struct {
 uint16_t T1; int16_t T2,T3; uint16_t P1; int16_t P2,P3,P4,P5,P6,P7,P8,P9;
 uint8_t H1,H3; int16_t H2,H4,H5; int8_t H6; int32_t t_fine;
} calib_t;
static calib_t c;
static esp_err_t rd(i2c_master_dev_handle_t d,uint8_t r,uint8_t *p,size_t n){esp_err_t e=vg_bus_lock(pdMS_TO_TICKS(CONFIG_VG_I2C_LOCK_TIMEOUT_MS));if(e!=ESP_OK)return e;e=vg_bus_read(d,r,p,n);esp_err_t u=vg_bus_unlock();return e==ESP_OK?u:e;}
static esp_err_t wr(i2c_master_dev_handle_t d,uint8_t r,uint8_t v){esp_err_t e=vg_bus_lock(pdMS_TO_TICKS(CONFIG_VG_I2C_LOCK_TIMEOUT_MS));if(e!=ESP_OK)return e;e=vg_bus_write(d,r,&v,1);esp_err_t u=vg_bus_unlock();return e==ESP_OK?u:e;}
static uint16_t u16(const uint8_t *p){return (uint16_t)p[0]|((uint16_t)p[1]<<8);} static int16_t s16(const uint8_t*p){return (int16_t)u16(p);}
esp_err_t vg_bme280_init(i2c_master_bus_handle_t bus,i2c_master_dev_handle_t*out)
{
 if(!bus||!out)return ESP_ERR_INVALID_ARG;esp_err_t e=ESP_OK;if(!*out){i2c_device_config_t cfg={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=BME_ADDR,.scl_speed_hz=100000};e=i2c_master_bus_add_device(bus,&cfg,out);if(e!=ESP_OK)return e;}
 uint8_t id=0;e=rd(*out,R_ID,&id,1);if(e!=ESP_OK||id!=0x60)return e!=ESP_OK?e:ESP_ERR_NOT_FOUND;
 e=wr(*out,R_RESET,0xB6);if(e!=ESP_OK)return e;vTaskDelay(pdMS_TO_TICKS(10));
 uint8_t a[26],h[7];e=rd(*out,0x88,a,sizeof a);if(e!=ESP_OK)return e;e=rd(*out,0xA1,&c.H1,1);if(e!=ESP_OK)return e;e=rd(*out,0xE1,h,sizeof h);if(e!=ESP_OK)return e;
 c.T1=u16(a);c.T2=s16(a+2);c.T3=s16(a+4);c.P1=u16(a+6);c.P2=s16(a+8);c.P3=s16(a+10);c.P4=s16(a+12);c.P5=s16(a+14);c.P6=s16(a+16);c.P7=s16(a+18);c.P8=s16(a+20);c.P9=s16(a+22);c.H2=s16(h);c.H3=h[2];c.H4=(int16_t)(((int16_t)(int8_t)h[3]<<4)|(h[4]&0x0f));c.H5=(int16_t)(((int16_t)(int8_t)h[5]<<4)|(h[4]>>4));c.H6=(int8_t)h[6];
 e=wr(*out,R_CTRL_HUM,0x01);if(e!=ESP_OK)return e;e=wr(*out,R_CONFIG,0x00);if(e!=ESP_OK)return e;return wr(*out,R_CTRL_MEAS,0x27);
}
esp_err_t vg_bme280_read(i2c_master_dev_handle_t dev,vg_bme280_reading_t*r)
{
 if(!dev||!r||!c.T1||!c.P1)return ESP_ERR_INVALID_STATE;uint8_t b[8];esp_err_t e=rd(dev,R_PRESS_MSB,b,sizeof b);if(e!=ESP_OK)return e;
 int32_t adc_P=((int32_t)b[0]<<12)|((int32_t)b[1]<<4)|(b[2]>>4),adc_T=((int32_t)b[3]<<12)|((int32_t)b[4]<<4)|(b[5]>>4);int32_t adc_H=((int32_t)b[6]<<8)|b[7];
 int32_t v1=((((adc_T>>3)-((int32_t)c.T1<<1)))*c.T2)>>11;int32_t v2=(((((adc_T>>4)-(int32_t)c.T1)*((adc_T>>4)-(int32_t)c.T1))>>12)*c.T3)>>14;c.t_fine=v1+v2;int32_t t=(c.t_fine*5+128)>>8;r->temperature_c=t/100.0f;
 int64_t p1=(int64_t)c.t_fine-128000,p2=p1*p1*c.P6;p2+=((p1*c.P5)<<17);p2+=((int64_t)c.P4<<35);p1=((p1*p1*c.P3)>>8)+((p1*c.P2)<<12);p1=((((int64_t)1<<47)+p1)*c.P1)>>33;if(!p1)return ESP_ERR_INVALID_RESPONSE;int64_t p=1048576-adc_P;p=(((p<<31)-p2)*3125)/p1;p1=((int64_t)c.P9*(p>>13)*(p>>13))>>25;p2=((int64_t)c.P8*p)>>19;p=((p+p1+p2)>>8)+((int64_t)c.P7<<4);r->pressure_hpa=(float)p/25600.0f;
 int32_t h=c.t_fine-76800;h=((((adc_H<<14)-((int32_t)c.H4<<20)-((int32_t)c.H5*h))+16384)>>15)*(((((((h*c.H6)>>10)*(((h*c.H3)>>11)+32768))>>10)+2097152)*c.H2+8192)>>14);h-=(((((h>>15)*(h>>15))>>7)*c.H1)>>4);h=(h<0?0:(h>419430400?419430400:h));r->humidity_pct=(h>>12)/1024.0f;return ESP_OK;
}
