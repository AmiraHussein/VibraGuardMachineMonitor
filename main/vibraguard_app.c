#include <math.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "vg_bus.h"
#include "vg_mpu6050.h"
#include "vg_bme280.h"
#include "vg_app_types.h"

static const char *TAG="vibraguard";
static portMUX_TYPE s_stats_mux=portMUX_INITIALIZER_UNLOCKED;
#define GPIO_ALARM GPIO_NUM_4
#define GPIO_TIMING GPIO_NUM_5
#define MPU_COUNTS_PER_G 16384.0f
#define SAMPLE_STACK_BYTES 4096
#define PROCESS_STACK_BYTES 6144
#define TEMP_STACK_BYTES 4096
#define ALARM_STACK_BYTES 3072
#define DIAG_STACK_BYTES 5120
#define PRIORITY_SAMPLE 7
#define PRIORITY_PROCESS 6
#define PRIORITY_TEMP 5
#define PRIORITY_ALARM 8
#define PRIORITY_DIAG 1
static QueueHandle_t s_samples;
static EventGroupHandle_t s_events;
static TaskHandle_t s_sample_task,s_process_task,s_temp_task,s_alarm_task,s_diag_task;
static i2c_master_dev_handle_t s_mpu,s_bme;
static volatile uint32_t s_dropped=0,s_missed=0,s_queue_peak=0,s_drop_event=0,s_sensor_faults=0;
static volatile uint64_t s_sampler_wcet_us=0,s_window_wcet_us=0;
static volatile uint64_t s_sample_period_min_us=UINT64_MAX,s_sample_period_max_us=0,s_jitter_max_us=0;
static float s_last_rms=0,s_last_peak=0,s_last_temp=0;
static volatile bool s_mpu_bad=false,s_bme_bad=false;

static esp_err_t set_output_level(gpio_num_t pin,int level) {
    esp_err_t err=gpio_set_level(pin,level);
    if(err!=ESP_OK)ESP_LOGE(TAG,"GPIO %d write failed: %s",(int)pin,esp_err_to_name(err));
    return err;
}

static void mark_fault(const char *device, esp_err_t err) {
    bool changed=false;
    portENTER_CRITICAL(&s_stats_mux);
    if(strstr(device,"MPU6050")!=NULL) { changed=!s_mpu_bad;s_mpu_bad=true; }
    else if(strstr(device,"BME280")!=NULL) { changed=!s_bme_bad;s_bme_bad=true; }
    else { changed=!(s_mpu_bad&&s_bme_bad);s_mpu_bad=true;s_bme_bad=true; }
    s_sensor_faults++;
    portEXIT_CRITICAL(&s_stats_mux);
    if(strstr(device,"MPU6050")!=NULL)xEventGroupClearBits(s_events,VG_BIT_ACCEL_READY);
    if(strstr(device,"BME280")!=NULL)xEventGroupClearBits(s_events,VG_BIT_TEMP_READY);
    if(changed) { ESP_LOGE(TAG,"%s failure: %s",device,esp_err_to_name(err));xEventGroupSetBits(s_events,VG_BIT_SENSOR_FAULT|VG_BIT_ALARM_UPDATE); }
}
static void sensor_ok(bool accelerometer) {
    bool recovered,all_ok;
    portENTER_CRITICAL(&s_stats_mux);
    recovered=accelerometer?s_mpu_bad:s_bme_bad;
    if(accelerometer)s_mpu_bad=false;else s_bme_bad=false;
    all_ok=!s_mpu_bad&&!s_bme_bad;
    portEXIT_CRITICAL(&s_stats_mux);
    if(accelerometer)xEventGroupSetBits(s_events,VG_BIT_ACCEL_READY);else xEventGroupSetBits(s_events,VG_BIT_TEMP_READY);
    if(all_ok) { xEventGroupClearBits(s_events,VG_BIT_SENSOR_FAULT);if(recovered){ESP_LOGI(TAG,"all sensors recovered");xEventGroupSetBits(s_events,VG_BIT_ALARM_UPDATE);} }
}
static void bus_timeout(const char *device) { ESP_LOGW(TAG,"%s: I2C mutex timeout",device); }

static void sampler_task(void *arg) {
    (void)arg;
    const TickType_t period=pdMS_TO_TICKS(CONFIG_VG_ACCEL_PERIOD_MS);
    TickType_t wake=xTaskGetTickCount();
    const int64_t period_us=(int64_t)CONFIG_VG_ACCEL_PERIOD_MS*1000;
    int64_t expected_release=esp_timer_get_time(),previous_release=0;
    esp_err_t wdt=esp_task_wdt_add(NULL);
    if(wdt!=ESP_OK) ESP_LOGW(TAG,"TWDT subscribe failed: %s",esp_err_to_name(wdt));
    for(;;) {
        vTaskDelayUntil(&wake,period);
        const int64_t start=esp_timer_get_time();
        expected_release+=period_us;
        int64_t lateness=start-expected_release;if(lateness<0)lateness=-lateness;
        portENTER_CRITICAL(&s_stats_mux);
        if((uint64_t)lateness>s_jitter_max_us)s_jitter_max_us=(uint64_t)lateness;
        if(previous_release){uint64_t observed=(uint64_t)(start-previous_release);if(observed<s_sample_period_min_us)s_sample_period_min_us=observed;if(observed>s_sample_period_max_us)s_sample_period_max_us=observed;}
        portEXIT_CRITICAL(&s_stats_mux);
        previous_release=start;
        esp_err_t pulse_start_err=gpio_set_level(GPIO_TIMING,1);
        vg_mpu_sample_t raw={0};
        esp_err_t err=vg_mpu6050_read(s_mpu,&raw);
        if(err==ESP_OK) {
#if CONFIG_VG_ACCEL_STRESS_ENABLE
            esp_rom_delay_us(CONFIG_VG_ACCEL_STRESS_DELAY_US);
#endif
            vg_sample_t sample={.x=raw.x,.y=raw.y,.z=raw.z,.timestamp_us=esp_timer_get_time()};
            if(xQueueSend(s_samples,&sample,0)!=pdPASS) { portENTER_CRITICAL(&s_stats_mux);s_dropped++;s_drop_event++;portEXIT_CRITICAL(&s_stats_mux); }
            UBaseType_t fill=uxQueueMessagesWaiting(s_samples);portENTER_CRITICAL(&s_stats_mux);if(fill>s_queue_peak)s_queue_peak=fill;portEXIT_CRITICAL(&s_stats_mux);
        }
        esp_err_t pulse_end_err=gpio_set_level(GPIO_TIMING,0);
        const int64_t elapsed=esp_timer_get_time()-start;
        int64_t completion=esp_timer_get_time();
        portENTER_CRITICAL(&s_stats_mux);
        if(completion>expected_release+period_us)s_missed++;
        if((uint64_t)elapsed>s_sampler_wcet_us)s_sampler_wcet_us=(uint64_t)elapsed;
        portEXIT_CRITICAL(&s_stats_mux);
        if(pulse_start_err!=ESP_OK)ESP_LOGE(TAG,"timing GPIO set failed: %s",esp_err_to_name(pulse_start_err));
        if(pulse_end_err!=ESP_OK)ESP_LOGE(TAG,"timing GPIO clear failed: %s",esp_err_to_name(pulse_end_err));
        if(err==VG_ERR_LOCK_TIMEOUT) bus_timeout("sampler");
        else if(err!=ESP_OK) { mark_fault("MPU6050",err);esp_err_t retry=vg_mpu6050_init(vg_bus_handle(),&s_mpu);if(retry!=ESP_OK)ESP_LOGW(TAG,"MPU6050 reinitialization failed: %s",esp_err_to_name(retry)); }
        else sensor_ok(true);
        if(wdt==ESP_OK) { esp_err_t feed=esp_task_wdt_reset(); if(feed!=ESP_OK)ESP_LOGW(TAG,"TWDT feed failed: %s",esp_err_to_name(feed)); }
    }
}

static void processor_task(void *arg) {
    (void)arg; vg_sample_t sample; vg_sample_t window[CONFIG_VG_WINDOW_SAMPLES]; uint32_t count=0; int64_t window_start=0;
    for(;;) {
        /* No timeout is intentional: processing sleeps until a producer queues a sample. */
        if(xQueueReceive(s_samples,&sample,portMAX_DELAY)!=pdPASS) continue;
        if(count==0) window_start=esp_timer_get_time();
        window[count]=sample;
        if(++count>=CONFIG_VG_WINDOW_SAMPLES) {
            int64_t t0=esp_timer_get_time();double mx=0,my=0,mz=0;for(uint32_t i=0;i<count;i++){mx+=window[i].x;my+=window[i].y;mz+=window[i].z;}mx/=count;my/=count;mz/=count;
            double sum_sq=0;float peak=0;for(uint32_t i=0;i<count;i++){float x=(window[i].x-(float)mx)/MPU_COUNTS_PER_G,y=(window[i].y-(float)my)/MPU_COUNTS_PER_G,z=(window[i].z-(float)mz)/MPU_COUNTS_PER_G;float mag=sqrtf(x*x+y*y+z*z);sum_sq+=(double)mag*mag;if(mag>peak)peak=mag;}
            float rms=sqrtf((float)(sum_sq/count));int64_t dur=esp_timer_get_time()-t0;portENTER_CRITICAL(&s_stats_mux);s_last_rms=rms;s_last_peak=peak;if((uint64_t)dur>s_window_wcet_us)s_window_wcet_us=(uint64_t)dur;portEXIT_CRITICAL(&s_stats_mux);
            EventBits_t bits=xEventGroupGetBits(s_events);float threshold=CONFIG_VG_VIBRATION_RMS_THRESHOLD_MG/1000.0f;float hyst=CONFIG_VG_VIBRATION_HYST_MG/1000.0f;
            if((bits&VG_BIT_VIBRATION_HIGH)?(s_last_rms<threshold-hyst):(s_last_rms>=threshold))xEventGroupSetBits(s_events,VG_BIT_VIBRATION_HIGH|VG_BIT_ALARM_UPDATE);
            else if(s_last_rms<threshold-hyst) { xEventGroupClearBits(s_events,VG_BIT_VIBRATION_HIGH);xEventGroupSetBits(s_events,VG_BIT_ALARM_UPDATE); }
            ESP_LOGI(TAG,"vibration window=%" PRIu32 " ms rms=%.4f g peak_ac=%.4f g",(uint32_t)((esp_timer_get_time()-window_start)/1000),s_last_rms,s_last_peak);
            count=0;
        }
    }
}

static void temperature_task(void *arg) {
    (void)arg;const TickType_t period=pdMS_TO_TICKS(CONFIG_VG_TEMP_PERIOD_MS);TickType_t wake=xTaskGetTickCount();bool high=false;
    for(;;) {
        vTaskDelayUntil(&wake,period);vg_bme280_reading_t r;
        esp_err_t err=vg_bme280_read(s_bme,&r);
        if(err==VG_ERR_LOCK_TIMEOUT) { bus_timeout("temperature");continue; }
        if(err!=ESP_OK) { mark_fault("BME280",err);esp_err_t retry=vg_bme280_init(vg_bus_handle(),&s_bme);if(retry!=ESP_OK)ESP_LOGW(TAG,"BME280 reinitialization failed: %s",esp_err_to_name(retry));continue; }
        portENTER_CRITICAL(&s_stats_mux);s_last_temp=r.temperature_c;portEXIT_CRITICAL(&s_stats_mux);sensor_ok(false);ESP_LOGI(TAG,"temperature=%.2f C",r.temperature_c);
        if(!high&&r.temperature_c>=CONFIG_VG_TEMP_HIGH_C) { high=true;xEventGroupSetBits(s_events,VG_BIT_TEMP_HIGH|VG_BIT_ALARM_UPDATE); }
        else if(high&&r.temperature_c<=CONFIG_VG_TEMP_HIGH_C-CONFIG_VG_TEMP_HYST_C) { high=false;xEventGroupClearBits(s_events,VG_BIT_TEMP_HIGH);xEventGroupSetBits(s_events,VG_BIT_ALARM_UPDATE); }
    }
}

static void alarm_task(void *arg) {
    (void)arg;
    EventBits_t ready=xEventGroupWaitBits(s_events,VG_READY_BITS,pdFALSE,pdTRUE,pdMS_TO_TICKS(CONFIG_VG_SENSOR_READY_TIMEOUT_MS));
    if((ready&VG_READY_BITS)!=VG_READY_BITS) {
        EventBits_t missing=VG_READY_BITS&~ready;
        ESP_LOGE(TAG,"readiness timeout: missing accel_ready=%s temp_ready=%s",(missing&VG_BIT_ACCEL_READY)?"yes":"no",(missing&VG_BIT_TEMP_READY)?"yes":"no");
        mark_fault("startup readiness",ESP_ERR_TIMEOUT);
        (void)set_output_level(GPIO_ALARM,1);
    }
    xEventGroupSetBits(s_events,VG_BIT_ALARM_UPDATE);
    EventBits_t previous=0xFFFFFFFFU;bool fault_led=false;
    for(;;) {
        EventBits_t bits=xEventGroupGetBits(s_events);bool fault=(bits&VG_BIT_SENSOR_FAULT)!=0,alarm=(bits&VG_ALARM_BITS)!=0;
        EventBits_t state=bits&(VG_ALARM_BITS|VG_BIT_SENSOR_FAULT);
        if(state!=previous) {
            if(alarm)ESP_LOGW(TAG,"ALARM vibration=%s temperature=%s",(bits&VG_BIT_VIBRATION_HIGH)?"HIGH":"normal",(bits&VG_BIT_TEMP_HIGH)?"HIGH":"normal");
            if(fault)ESP_LOGE(TAG,"sensor fault state active");
            previous=state;
        }
        if(fault) { fault_led=!fault_led;(void)set_output_level(GPIO_ALARM,fault_led);(void)xEventGroupWaitBits(s_events,VG_BIT_ALARM_UPDATE,pdTRUE,pdFALSE,pdMS_TO_TICKS(250)); }
        else { (void)set_output_level(GPIO_ALARM,alarm);/* No timeout: the event group signals state changes. */(void)xEventGroupWaitBits(s_events,VG_BIT_ALARM_UPDATE,pdTRUE,pdFALSE,portMAX_DELAY); }
    }
}

static uint64_t runtime_counter(int core) {
    UBaseType_t capacity=uxTaskGetNumberOfTasks();
    TaskStatus_t *tasks=calloc(capacity,sizeof(*tasks));
    if(!tasks)return UINT64_MAX;
    UBaseType_t count=uxTaskGetSystemState(tasks,capacity,NULL);
    if(count==0){free(tasks);return UINT64_MAX;}
    const char *idle_name=core==0?"IDLE0":"IDLE1";
    uint64_t result=0;
    for(UBaseType_t i=0;i<count;i++) {
        if(strcmp(tasks[i].pcTaskName,idle_name)==0) { result=tasks[i].ulRunTimeCounter; break; }
    }
    free(tasks);return result;
}
static void log_stack_margin(const char *name,TaskHandle_t task,uint32_t allocated_bytes) {
    uint32_t free_bytes=task?(uint32_t)uxTaskGetStackHighWaterMark(task):0;
    uint32_t free_pct=allocated_bytes?(free_bytes*100U)/allocated_bytes:0;
    ESP_LOGI(TAG,"stack task=%s free=%" PRIu32 " B (%" PRIu32 "%%) allocated=%" PRIu32 " B",name,free_bytes,free_pct,allocated_bytes);
}
static void diagnostics_task(void *arg) {
    (void)arg;uint64_t prev0=runtime_counter(0),prev1=runtime_counter(1);int64_t last_cpu_snapshot=esp_timer_get_time();float cpu0=0,cpu1=0;uint32_t cpu_interval_s=0;
    for(;;) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_VG_DIAGNOSTICS_PERIOD_MS));
        int64_t now=esp_timer_get_time();
        if(now-last_cpu_snapshot>=60000000){uint64_t now0=runtime_counter(0),now1=runtime_counter(1);if(now0!=UINT64_MAX&&now1!=UINT64_MAX){uint64_t total=(uint64_t)(now-last_cpu_snapshot),d0=now0-prev0,d1=now1-prev1;cpu0=total?(100.0f*(1.0f-(float)d0/(float)total)):0;cpu1=total?(100.0f*(1.0f-(float)d1/(float)total)):0;prev0=now0;prev1=now1;cpu_interval_s=(uint32_t)(total/1000000);last_cpu_snapshot=now;}else ESP_LOGW(TAG,"runtime statistics snapshot unavailable");}
        uint64_t wcet,window_wc,period_min,period_max,jitter;uint32_t missed,dropped,q_peak,faults,drops_interval;float rms,peak,temp;
        portENTER_CRITICAL(&s_stats_mux);wcet=s_sampler_wcet_us;window_wc=s_window_wcet_us;period_min=s_sample_period_min_us;period_max=s_sample_period_max_us;jitter=s_jitter_max_us;missed=s_missed;dropped=s_dropped;q_peak=s_queue_peak;faults=s_sensor_faults;drops_interval=s_drop_event;s_drop_event=0;rms=s_last_rms;peak=s_last_peak;temp=s_last_temp;portEXIT_CRITICAL(&s_stats_mux);
        ESP_LOGI(TAG,"diag wcet_us=%" PRIu64 " window_wc_us=%" PRIu64 " period_min_us=%" PRIu64 " period_max_us=%" PRIu64 " jitter_abs_max_us=%" PRIu64 " missed=%" PRIu32 " dropped=%" PRIu32 " q_peak=%" PRIu32 "/%d temp=%.2fC rms=%.4fg peak=%.4fg cpu0=%.1f%% cpu1=%.1f%% cpu_interval_s=%" PRIu32 " faults=%" PRIu32,wcet,window_wc,period_min,period_max,jitter,missed,dropped,q_peak,CONFIG_VG_SAMPLE_QUEUE_LEN,temp,rms,peak,cpu0,cpu1,cpu_interval_s,faults);
        log_stack_margin("sampler",s_sample_task,SAMPLE_STACK_BYTES);log_stack_margin("processor",s_process_task,PROCESS_STACK_BYTES);log_stack_margin("temperature",s_temp_task,TEMP_STACK_BYTES);log_stack_margin("alarm",s_alarm_task,ALARM_STACK_BYTES);log_stack_margin("diagnostics",s_diag_task,DIAG_STACK_BYTES);
        if(drops_interval)ESP_LOGW(TAG,"drops since report=%" PRIu32,drops_interval);
    }
}
void app_main(void) {
    gpio_config_t out={.pin_bit_mask=(1ULL<<GPIO_ALARM)|(1ULL<<GPIO_TIMING),.mode=GPIO_MODE_OUTPUT,.pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_DISABLE,.intr_type=GPIO_INTR_DISABLE};
    esp_err_t err=gpio_config(&out);if(err!=ESP_OK) { ESP_LOGE(TAG,"GPIO init: %s",esp_err_to_name(err));return; }
    (void)set_output_level(GPIO_ALARM,0);(void)set_output_level(GPIO_TIMING,0);s_events=xEventGroupCreate();s_samples=xQueueCreate(CONFIG_VG_SAMPLE_QUEUE_LEN,sizeof(vg_sample_t));
    if(!s_events||!s_samples) { ESP_LOGE(TAG,"queue/event allocation failed");return; }
    err=vg_bus_init();if(err!=ESP_OK)mark_fault("I2C bus init",err);
    else {
        err=vg_mpu6050_init(vg_bus_handle(),&s_mpu);if(err!=ESP_OK)mark_fault("MPU6050 init",err);
        err=vg_bme280_init(vg_bus_handle(),&s_bme);if(err!=ESP_OK)mark_fault("BME280 init",err);
    }
    if(xTaskCreate(sampler_task,"vg_sampler",SAMPLE_STACK_BYTES,NULL,PRIORITY_SAMPLE,&s_sample_task)!=pdPASS)ESP_LOGE(TAG,"create sampler failed");
    if(xTaskCreate(processor_task,"vg_processor",PROCESS_STACK_BYTES,NULL,PRIORITY_PROCESS,&s_process_task)!=pdPASS)ESP_LOGE(TAG,"create processor failed");
    if(xTaskCreate(temperature_task,"vg_temperature",TEMP_STACK_BYTES,NULL,PRIORITY_TEMP,&s_temp_task)!=pdPASS)ESP_LOGE(TAG,"create temperature failed");
    if(xTaskCreate(alarm_task,"vg_alarm",ALARM_STACK_BYTES,NULL,PRIORITY_ALARM,&s_alarm_task)!=pdPASS)ESP_LOGE(TAG,"create alarm failed");
    if(xTaskCreate(diagnostics_task,"vg_diagnostics",DIAG_STACK_BYTES,NULL,PRIORITY_DIAG,&s_diag_task)!=pdPASS)ESP_LOGE(TAG,"create diagnostics failed");
}
