#ifndef ALARM_H
#define ALARM_H
#include "app_types.h"
typedef struct
{
    uint8_t mask;
    uint8_t on_count[4], off_count[4];
    bool muted;
    uint32_t mute_until;
} alarm_t;
void alarm_reset(alarm_t * a);
uint8_t alarm_update(alarm_t * a, settings_t const * cfg,
                     measurement_t const * m, bool fault);
void alarm_silence(alarm_t * a, uint32_t now);
bool alarm_beep(alarm_t * a, uint32_t now);
#endif
