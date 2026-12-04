#ifndef SIGNAL_PROCESSING_H
#define SIGNAL_PROCESSING_H
#include "metrics.h"
typedef struct
{
    metrics_t metrics;
    settings_t cfg;
    uint32_t ma_sum, first_ms, last_seq, last_sample_ms, last_peak_ms;
    uint16_t ma[MA_LENGTH], ma_idx, ma_count;
    int32_t baseline_q8, envelope_q8, previous_q8, peak_q8;
    uint32_t peak_ms;
    uint16_t flags, ac, dc, amplitude;
    bool started, in_peak, have_peak;
} signal_t;
void signal_reset(signal_t * s, settings_t const * cfg, uint32_t now);
void signal_sample(signal_t * s, uint32_t now, uint32_t sequence, uint16_t ac,
                   uint16_t dc);
void signal_result(signal_t const * s, uint32_t now, measurement_t * out);
#endif
