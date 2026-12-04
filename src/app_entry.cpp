// Minimal framework bootstrap. All project application logic is C.
#include <Arduino.h>
#include <FreeRTOS_SAMD21.h>
extern "C" void app_start(void);
void setup()
{
    app_start();
}
void loop()
{
    __WFI(); /* FreeRTOS port calls this from its idle hook. */
}
