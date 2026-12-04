#ifndef SETTINGS_H
#define SETTINGS_H
#include "app_types.h"
void settings_defaults(settings_t * s);
bool settings_validate(settings_t const * s);
bool settings_set(settings_t * s, char const * key, char const * a,
                  char const * b);
uint32_t calibration_uv(settings_t const * s, uint16_t count);
#endif
