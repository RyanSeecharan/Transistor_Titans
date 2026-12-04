#ifndef APP_TYPES_H
#define APP_TYPES_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef enum
{
    STATE_IDLE = 0,
    STATE_CONFIG,
    STATE_ACTIVE
} state_t;
typedef enum
{
    FORMAT_CSV = 1,
    FORMAT_JSON = 2,
    FORMAT_BOTH = 3
} format_t;
enum
{
    QF_ACQUIRING = 1U << 0,
    QF_DC_BAD = 1U << 1,
    QF_WEAK = 1U << 2,
    QF_CLIP = 1U << 3,
    QF_GAP = 1U << 4,
    QF_STALE = 1U << 5,
    QF_PNN_WARM = 1U << 6,
    QF_TIME_UNSET = 1U << 7,
    QF_SD_ERROR = 1U << 8,
    QF_ARTIFACT = 1U << 9,
    QF_LOG_COMPLETE = 1U << 10
};
enum
{
    AF_HR_LOW = 1U,
    AF_HR_HIGH = 2U,
    AF_PNN_LOW = 4U,
    AF_PNN_HIGH = 8U,
    AF_NEAR = 16U,
    AF_FAULT = 32U
};
#define VALUE_INVALID ((int16_t)-1)

typedef struct
{
    uint32_t generation;
    uint32_t sequence;
    uint32_t rtc_tick;
    uint16_t ac;
    uint16_t dc;
} sample_t;

typedef struct
{
    uint16_t interval_s;
    uint16_t count;
    uint16_t hr_low, hr_high, pnn_low, pnn_high;
    uint16_t hr_err, pnn_err;
    uint16_t dc_min, dc_max, ac_min, ac_max, min_amp;
    uint16_t buzzer_hz;
    uint8_t format;
    uint8_t invert;
    uint8_t alarms_enabled;
    uint8_t reserved;
    uint32_t adc_uv_per_count;
    int32_t adc_offset_uv;
} settings_t;

typedef struct
{
    uint32_t generation;
    uint32_t elapsed_ms;
    uint32_t sample_sequence;
    uint32_t accepted;
    uint32_t rejected;
    int16_t bpm_x10;
    int16_t pnn_x10;
    uint16_t flags;
    uint16_t intervals;
    uint16_t ac, dc, amplitude;
} measurement_t;

typedef struct
{
    uint32_t sequence;
    uint32_t elapsed_ms;
    uint32_t utc_epoch;
    int16_t bpm_x10;
    int16_t pnn_x10;
    uint16_t flags;
    uint8_t device;
    uint16_t session;
    uint8_t alarm;
} record_t;
#endif
