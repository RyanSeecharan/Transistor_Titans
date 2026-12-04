#ifndef ACQUISITION_H
#define ACQUISITION_H
#include <FreeRTOS.h>
#include <queue.h>
#include "app_types.h"
#include "app_config.h"
void acquisition_init(QueueHandle_t queue);
void acquisition_start(uint32_t generation);
void acquisition_stop(void);
uint32_t acquisition_drops(void);
#if DIAGNOSTIC_MODE == 6
void acquisition_test_pattern(uint16_t bpm, bool alternating);
#endif
#endif
