#ifndef HAL_H
#define HAL_H
#include "app_types.h"
#ifdef __cplusplus
extern "C"
{
#endif
    void gpio_init(void);
    void gpio_output(uint8_t port, uint8_t pin, bool high);
    void gpio_toggle(uint8_t port, uint8_t pin);
    bool gpio_input(uint8_t port, uint8_t pin);
    void gpio_mux(uint8_t port, uint8_t pin, uint8_t mux);
    void gpio_sensor(bool enabled);
    void gpio_leds(bool red, bool yellow, bool green);
    uint8_t gpio_identity(void);
    void clocks_enable(uint16_t id, uint16_t gen);
    void interrupt_redirect(int irq, void (*handler)(void));
    void rtc_init(void);
    uint32_t rtc_ticks(void);
    uint32_t rtc_ms(void);
    uint32_t ticks_to_ms(uint32_t ticks);
    void buzzer_init(void);
    void buzzer_set(bool on, uint16_t frequency);
    void uart_init(void);
    bool uart_read(uint8_t * c);
    bool uart_write(char const * text, size_t length);
    uint32_t uart_overruns(void);
    void dac_init(void);
    void dac_output(uint16_t code);
    void dac_stop(void);
#ifdef __cplusplus
}
#endif
#endif
