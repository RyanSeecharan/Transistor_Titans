#include "runtime.h"
#include <sam.h>
#include "hal.h"
#include "acquisition.h"
#include "settings.h"
#include "signal_processing.h"
#include "alarm.h"
#include "board_config.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

QueueHandle_t sample_queue, command_queue, store_queue, reply_queue,
    output_queue;
TaskHandle_t alarm_handle;
static TaskHandle_t processing_handle, session_handle, uart_handle,
    storage_handle;
static uint32_t output_drops;
static session_view_t shared_view;
static measurement_t shared_measurement;
static alarm_view_t shared_alarm;
static signal_t signal_state;

void runtime_get(session_view_t * v)
{
    taskENTER_CRITICAL();
    *v = shared_view;
    taskEXIT_CRITICAL();
}
void runtime_publish(session_view_t const * v)
{
    taskENTER_CRITICAL();
    bool auth = shared_view.authorized;
    shared_view = *v;
    shared_view.authorized = auth;
    taskEXIT_CRITICAL();
}
void runtime_auth(bool authorized)
{
    taskENTER_CRITICAL();
    shared_view.authorized = authorized;
    taskEXIT_CRITICAL();
}
void runtime_measurement_get(measurement_t * m)
{
    taskENTER_CRITICAL();
    *m = shared_measurement;
    taskEXIT_CRITICAL();
}
void runtime_measurement_publish(measurement_t const * m)
{
    taskENTER_CRITICAL();
    shared_measurement = *m;
    taskEXIT_CRITICAL();
}
void runtime_alarm_get(alarm_view_t * a)
{
    taskENTER_CRITICAL();
    *a = shared_alarm;
    taskEXIT_CRITICAL();
}
void runtime_alarm_publish(alarm_view_t const * a)
{
    taskENTER_CRITICAL();
    shared_alarm = *a;
    taskEXIT_CRITICAL();
}
uint32_t runtime_output_drops(void)
{
    uint32_t result;
    taskENTER_CRITICAL();
    result = output_drops;
    taskEXIT_CRITICAL();
    return result;
}
static void output_drop(void)
{
    taskENTER_CRITICAL();
    ++output_drops;
    taskEXIT_CRITICAL();
}
void runtime_stack_words(uint32_t words[5])
{
    TaskHandle_t handles[5] = {processing_handle, session_handle, alarm_handle,
                               uart_handle, storage_handle};
    for (unsigned i = 0; i < 5U; ++i)
    {
        words[i] =
            handles[i] == NULL ? 0U : uxTaskGetStackHighWaterMark(handles[i]);
    }
}
bool output_send(bool protected_data, char const * text, TickType_t wait)
{
    output_t o;
    memset(&o, 0, sizeof(o));
    o.protected_data = protected_data;
    size_t n = strlen(text);
    if (n >= sizeof(o.text))
    {
        output_drop();
        return false;
    }
    memcpy(o.text, text, n + 1U);
    bool ok = xQueueSend(output_queue, &o, wait) == pdPASS;
    if (!ok)
    {
        output_drop();
    }
    return ok;
}
bool output_format(bool protected_data, TickType_t wait, char const * fmt, ...)
{
    char line[LINE_MAX];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(line))
    {
        output_drop();
        return false;
    }
    return output_send(protected_data, line, wait);
}
void task_processing(void * unused)
{
    (void)unused;
    uint32_t generation = 0U, report = 0U, last_sample = 0U, drop_prev = 0U,
             reject_prev = 0U;
    bool ready = false;
    for (;;)
    {
        sample_t s;
        session_view_t v;
        bool got =
            xQueueReceive(sample_queue, &s, pdMS_TO_TICKS(100U)) == pdPASS;
        runtime_get(&v);
        if (v.state != STATE_ACTIVE)
        {
            ready = false;
            continue;
        }
        if (!ready || v.generation != generation)
        {
            generation = v.generation;
            report = 0U;
            last_sample = 0U;
            drop_prev = 0U;
            reject_prev = 0U;
            signal_reset(&signal_state, &v.cfg, 0U);
            ready = true;
        }
        uint32_t now = ticks_to_ms(rtc_ticks() - v.start_tick);
        if (got && s.generation == generation)
        {
            uint32_t at = ticks_to_ms(s.rtc_tick - v.start_tick);
            signal_sample(&signal_state, at, s.sequence, s.ac, s.dc);
            last_sample = at;
        }
        /* Publish only once per scheduled second, never reuse a stale reading.
         */
        uint32_t target = now / REPORT_MS;
        if (target > report)
        {
            report = target;
            measurement_t m = {0};
            m.generation = generation;
            m.elapsed_ms = report * REPORT_MS;
            signal_result(&signal_state, now, &m);
            if (!signal_state.started || now - last_sample > 20U)
            {
                m.flags |= QF_GAP;
                m.bpm_x10 = VALUE_INVALID;
                m.pnn_x10 = VALUE_INVALID;
            }
            uint32_t drop = acquisition_drops();
            if (drop != drop_prev)
            {
                m.flags |= QF_GAP;
                m.bpm_x10 = VALUE_INVALID;
                m.pnn_x10 = VALUE_INVALID;
                drop_prev = drop;
            }
            if (m.rejected != reject_prev)
            {
                m.flags |= QF_ARTIFACT;
                reject_prev = m.rejected;
            }
            runtime_measurement_publish(&m);
        }
    }
}
void task_alarm(void * unused)
{
    (void)unused;
    alarm_t alarm;
    alarm_reset(&alarm);
    uint32_t generation = 0U, last_report = 0U;
    TickType_t release = xTaskGetTickCount();
    for (;;)
    {
        session_view_t v;
        measurement_t m;
        runtime_get(&v);
        runtime_measurement_get(&m);
        uint32_t now = rtc_ms();
        if (v.state == STATE_ACTIVE)
        {
            if (generation != v.generation)
            {
                generation = v.generation;
                last_report = 0U;
                alarm_reset(&alarm);
            }
            uint32_t r = m.elapsed_ms / REPORT_MS;
            if (m.generation == generation && r != 0U && r != last_report)
            {
                if (r != last_report + 1U)
                {
                    alarm_reset(&alarm);
                }
                last_report = r;
                (void)alarm_update(&alarm, &v.cfg, &m, v.fault);
                alarm_view_t a = {generation, r, alarm.mask};
                runtime_alarm_publish(&a);
            }
            if (v.fault)
            {
                alarm.mask |= AF_FAULT;
            }
            if (ulTaskNotifyTake(pdTRUE, 0U) != 0U)
            {
                alarm_silence(&alarm, now);
            }
            bool phys = (alarm.mask & 15U) != 0U;
            bool fault = (alarm.mask & AF_FAULT) != 0U;
            bool near = (alarm.mask & AF_NEAR) != 0U;
            bool valid = m.generation == generation && m.bpm_x10 >= 0;
            if (fault)
            {
                gpio_leds((now % 500U) < 250U, false, false);
            }
            else if (phys)
            {
                gpio_leds(true, false, false);
            }
            else if (near)
            {
                gpio_leds(false, (now % 500U) < 250U, false);
            }
            else if (valid)
            {
                gpio_leds(false, m.pnn_x10 < 0 && (now % 1000U) < 300U, true);
            }
            else
            {
                gpio_leds(false, true, false);
            }
            buzzer_set(alarm_beep(&alarm, now), v.cfg.buzzer_hz);
        }
        else
        {
            alarm_reset(&alarm);
            generation = 0U;
            last_report = 0U;
            (void)ulTaskNotifyTake(pdTRUE, 0U);
            buzzer_set(false, v.cfg.buzzer_hz);
            gpio_leds(v.fault && (now % 500U) < 250U,
                      !v.fault &&
                          (v.state == STATE_CONFIG || now % 2000U < 200U),
                      false);
        }
        vTaskDelayUntil(&release, pdMS_TO_TICKS(ALARM_PERIOD_MS));
    }
}
static void fatal(void)
{
    __disable_irq();
    gpio_sensor(false);
    PORT->Group[PIN_BUZZER_PORT].PINCFG[PIN_BUZZER_BIT].reg = 0U;
    gpio_output(PIN_BUZZER_PORT, PIN_BUZZER_BIT, false);
    gpio_leds(true, false, false);
    for (;;)
    {
    }
}
void vApplicationMallocFailedHook(void)
{
    fatal();
}
void vApplicationStackOverflowHook(TaskHandle_t task, char * name)
{
    (void)task;
    (void)name;
    fatal();
}
void app_start(void)
{
    gpio_init();
    rtc_init();
    uart_init();
    buzzer_init();
    sample_queue = xQueueCreate(SAMPLE_QUEUE_DEPTH, sizeof(sample_t));
    if (sample_queue == NULL)
    {
        fatal();
    }
    acquisition_init(sample_queue);
    settings_defaults(&shared_view.cfg);
#if DIAGNOSTIC_MODE != 0
    if (xTaskCreate(task_diagnostics, "diag", 768U, NULL, 2U, NULL) != pdPASS)
    {
        fatal();
    }
#else
    command_queue = xQueueCreate(COMMAND_QUEUE_DEPTH, sizeof(command_t));
    store_queue = xQueueCreate(STORAGE_QUEUE_DEPTH, sizeof(store_request_t));
    reply_queue = xQueueCreate(STORAGE_QUEUE_DEPTH + 2U, sizeof(store_reply_t));
    output_queue = xQueueCreate(OUTPUT_QUEUE_DEPTH, sizeof(output_t));
    if (command_queue == NULL || store_queue == NULL || reply_queue == NULL ||
        output_queue == NULL)
    {
        fatal();
    }
    /* Stack depths are 32-bit words on Cortex-M0+, checked on hardware. */
    if (xTaskCreate(task_processing, "signal", 384U, NULL, 4U,
                    &processing_handle) != pdPASS ||
        xTaskCreate(task_session, "session", 512U, NULL, 3U, &session_handle) !=
            pdPASS ||
        xTaskCreate(task_alarm, "alarm", 256U, NULL, 3U, &alarm_handle) !=
            pdPASS ||
        xTaskCreate(task_uart, "uart", 448U, NULL, 2U, &uart_handle) !=
            pdPASS ||
        xTaskCreate(task_storage, "storage", 768U, NULL, 1U, &storage_handle) !=
            pdPASS)
    {
        fatal();
    }
#endif
    vTaskStartScheduler();
    fatal();
}
