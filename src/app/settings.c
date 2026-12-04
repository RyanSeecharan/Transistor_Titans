#include "settings.h"
#include "app_config.h"
#include <string.h>
#include <stdlib.h>
#include <errno.h>

void settings_defaults(settings_t * s)
{
    memset(s, 0, sizeof(*s));
    s->interval_s = DEFAULT_INTERVAL_S;
    s->count = DEFAULT_COUNT;
    s->format = FORMAT_BOTH;
    s->hr_low = DEFAULT_HR_LOW_X10;
    s->hr_high = DEFAULT_HR_HIGH_X10;
    s->pnn_low = DEFAULT_PNN_LOW_X10;
    s->pnn_high = DEFAULT_PNN_HIGH_X10;
    s->hr_err = DEFAULT_HR_ERR_X10;
    s->pnn_err = DEFAULT_PNN_ERR_X10;
    s->dc_min = DEFAULT_DC_MIN;
    s->dc_max = DEFAULT_DC_MAX;
    s->ac_min = DEFAULT_AC_MIN;
    s->ac_max = DEFAULT_AC_MAX;
    s->min_amp = DEFAULT_MIN_AMP;
    s->buzzer_hz = DEFAULT_BUZZER_HZ;
    s->invert = DEFAULT_POLARITY;
    s->alarms_enabled =
        0U; /* Explicitly configure/enable the demonstration profile. */
    s->adc_uv_per_count = 806U;
    s->adc_offset_uv = 0;
}

bool settings_validate(settings_t const * s)
{
    return s->interval_s >= 1U && s->interval_s <= 60U &&
           s->format >= FORMAT_CSV && s->format <= FORMAT_BOTH &&
           s->hr_low >= 300U && s->hr_low < s->hr_high && s->hr_high <= 2200U &&
           s->pnn_low < s->pnn_high && s->pnn_high <= 1000U &&
           s->hr_err <= 300U && s->pnn_err <= 300U && s->dc_min < s->dc_max &&
           s->dc_max <= ADC_MAX_COUNT && s->ac_min < s->ac_max &&
           s->ac_max <= ADC_MAX_COUNT && s->min_amp >= 1U &&
           s->min_amp <= 1000U && s->buzzer_hz >= 500U &&
           s->buzzer_hz <= 8000U && s->invert <= 1U &&
           s->alarms_enabled <= 1U && s->adc_uv_per_count >= 600U &&
           s->adc_uv_per_count <= 1100U && s->adc_offset_uv >= -300000 &&
           s->adc_offset_uv <= 300000;
}

static bool number(char const * p, long min, long max, long * out)
{
    char * end;
    long n;
    if (p == NULL || *p == '\0')
    {
        return false;
    }
    errno = 0;
    n = strtol(p, &end, 10);
    if (errno != 0 || *end != '\0' || n < min || n > max)
    {
        return false;
    }
    *out = n;
    return true;
}

bool settings_set(settings_t * s, char const * key, char const * a,
                  char const * b)
{
    settings_t t = *s;
    long x = 0, y = 0;
    if (key == NULL || a == NULL)
    {
        return false;
    }
    if (strcmp(key, "FORMAT") == 0)
    {
        if (strcmp(a, "CSV") == 0)
        {
            t.format = FORMAT_CSV;
        }
        else if (strcmp(a, "JSON") == 0)
        {
            t.format = FORMAT_JSON;
        }
        else if (strcmp(a, "BOTH") == 0)
        {
            t.format = FORMAT_BOTH;
        }
        else
        {
            return false;
        }
    }
    else if (strcmp(key, "PROFILE") == 0)
    {
        if (strcmp(a, "DEMO") == 0)
        {
            t.hr_low = DEFAULT_HR_LOW_X10;
            t.hr_high = DEFAULT_HR_HIGH_X10;
            t.pnn_low = DEFAULT_PNN_LOW_X10;
            t.pnn_high = DEFAULT_PNN_HIGH_X10;
            t.alarms_enabled = 1U;
        }
        else if (strcmp(a, "OFF") == 0)
        {
            t.alarms_enabled = 0U;
        }
        else if (strcmp(a, "ON") == 0)
        {
            t.alarms_enabled = 1U;
        }
        else
        {
            return false;
        }
    }
    else if (strcmp(key, "ADC") == 0)
    {
        if (!number(a, 600, 1100, &x) || !number(b, -300000, 300000, &y))
        {
            return false;
        }
        t.adc_uv_per_count = (uint32_t)x;
        t.adc_offset_uv = (int32_t)y;
    }
    else
    {
        if (!number(a, 0, 65535, &x))
        {
            return false;
        }
        if (strcmp(key, "INTERVAL") == 0)
        {
            t.interval_s = (uint16_t)x;
        }
        else if (strcmp(key, "COUNT") == 0)
        {
            t.count = (uint16_t)x;
        }
        else if (strcmp(key, "HRLIMIT") == 0 && x <= 220 &&
                 number(b, 0, 220, &y))
        {
            t.hr_low = (uint16_t)(x * 10);
            t.hr_high = (uint16_t)(y * 10);
        }
        else if (strcmp(key, "PNNLIMIT") == 0 && x <= 100 &&
                 number(b, 0, 100, &y))
        {
            t.pnn_low = (uint16_t)(x * 10);
            t.pnn_high = (uint16_t)(y * 10);
        }
        else if (strcmp(key, "HRERROR") == 0 && x <= 30)
        {
            t.hr_err = (uint16_t)(x * 10);
        }
        else if (strcmp(key, "PNNERROR") == 0 && x <= 30)
        {
            t.pnn_err = (uint16_t)(x * 10);
        }
        else if (strcmp(key, "DC") == 0 && x <= 4095 && number(b, 0, 4095, &y))
        {
            t.dc_min = (uint16_t)x;
            t.dc_max = (uint16_t)y;
        }
        else if (strcmp(key, "AC") == 0 && x <= 4095 && number(b, 0, 4095, &y))
        {
            t.ac_min = (uint16_t)x;
            t.ac_max = (uint16_t)y;
        }
        else if (strcmp(key, "AMP") == 0)
        {
            t.min_amp = (uint16_t)x;
        }
        else if (strcmp(key, "INVERT") == 0 && x <= 1)
        {
            t.invert = (uint8_t)x;
        }
        else if (strcmp(key, "BUZZER") == 0)
        {
            t.buzzer_hz = (uint16_t)x;
        }
        else
        {
            return false;
        }
    }
    if (!settings_validate(&t))
    {
        return false;
    }
    *s = t;
    return true;
}

uint32_t calibration_uv(settings_t const * s, uint16_t count)
{
    int32_t v = (int32_t)(s->adc_uv_per_count * count) + s->adc_offset_uv;
    return v > 0 ? (uint32_t)v : 0U;
}
