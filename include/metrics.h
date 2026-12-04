#ifndef METRICS_H
#define METRICS_H
#include "app_types.h"
#include "app_config.h"
typedef struct
{
    uint32_t end_ms;
    uint32_t chain;
    uint16_t ibi_ms;
    uint8_t valid;
} ibi_entry_t;
typedef struct
{
    ibi_entry_t entries[IBI_HISTORY_DEPTH];
    uint16_t head, count;
    uint32_t chain, accepted, rejected;
    uint32_t last_pulse_ms, last_valid_ms, first_ms;
    uint8_t have_pulse, have_valid, reject_run;
} metrics_t;
void metrics_reset(metrics_t * m, uint32_t now_ms);
void metrics_break(metrics_t * m, uint32_t now_ms);
bool metrics_add_pulse(metrics_t * m, uint32_t pulse_ms);
void metrics_result(metrics_t const * m, uint32_t now_ms, measurement_t * out);
int16_t metrics_pnn50(uint16_t const * ibi, uint8_t const * valid, size_t n);
#endif
