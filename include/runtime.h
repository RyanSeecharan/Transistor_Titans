#ifndef RUNTIME_H
#define RUNTIME_H
#include <FreeRTOS.h>
#include <task.h>
#include <queue.h>
#include "app_types.h"
#include "app_config.h"

typedef struct
{
    state_t state;
    uint32_t generation, start_tick, start_utc;
    settings_t cfg;
    uint16_t session;
    uint8_t device;
    bool authorized, sd_ready, time_set, fault, log_complete, busy;
    uint32_t committed;
    uint32_t utc;
} session_view_t;
typedef struct
{
    uint32_t generation, report;
    uint8_t mask;
} alarm_view_t;
typedef struct
{
    bool protected_data;
    char text[LINE_MAX];
} output_t;
typedef struct
{
    char text[COMMAND_MAX + 1U];
} command_t;
typedef enum
{
    STORE_BOOT,
    STORE_OPEN,
    STORE_RECORD,
    STORE_SAVE,
    STORE_LIST,
    STORE_DUMP,
    STORE_TEST
} store_op_t;
typedef struct
{
    store_op_t op;
    settings_t cfg;
    record_t record;
    uint8_t device;
    char filename[13];
} store_request_t;
typedef struct
{
    store_op_t op;
    bool ok, config_valid;
    uint16_t session;
    settings_t cfg;
} store_reply_t;

extern QueueHandle_t sample_queue, command_queue, store_queue, reply_queue,
    output_queue;
extern TaskHandle_t alarm_handle;
void runtime_get(session_view_t * v);
void runtime_publish(session_view_t const * v);
void runtime_auth(bool authorized);
uint32_t runtime_output_drops(void);
void runtime_stack_words(uint32_t words[5]);
void runtime_measurement_get(measurement_t * m);
void runtime_measurement_publish(measurement_t const * m);
void runtime_alarm_get(alarm_view_t * a);
void runtime_alarm_publish(alarm_view_t const * a);
bool output_send(bool protected_data, char const * text, TickType_t wait);
bool output_format(bool protected_data, TickType_t wait, char const * fmt, ...);
void task_processing(void * unused);
void task_session(void * unused);
void task_alarm(void * unused);
void task_uart(void * unused);
void task_storage(void * unused);
void task_diagnostics(void * unused);
#ifdef __cplusplus
extern "C"
{
#endif
    void app_start(void);
#ifdef __cplusplus
}
#endif
#endif
