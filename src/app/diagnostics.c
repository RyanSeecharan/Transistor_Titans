#include "runtime.h"
#include "hal.h"
#include "acquisition.h"
#include "board_config.h"
#include "sd_bridge.h"
#include "records.h"
#include "settings.h"
#include "signal_processing.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#if DIAGNOSTIC_MODE != 0
static signal_t diag_signal;
static settings_t diag_cfg;
static bool run;
static uint32_t diag_start, last_report;
static uint32_t ac_sum, dc_sum, n_samples, prev_sequence, gaps;
static uint16_t ac_min, ac_max, dc_min, dc_max;
static void line(char const * s)
{
    (void)uart_write(s, strlen(s));
    (void)uart_write("\r\n", 2U);
}
static void reset_stats(void)
{
    ac_sum = dc_sum = n_samples = 0U;
    ac_min = dc_min = 4095U;
    ac_max = dc_max = 0U;
}
static void halt(void)
{
    acquisition_stop();
    gpio_sensor(false);
    gpio_leds(false, false, false);
    buzzer_set(false, DEFAULT_BUZZER_HZ);
#if DIAGNOSTIC_MODE == 6
    if (run)
    {
        dac_stop();
    }
#endif
    run = false;
}
static void go(void)
{
    halt();
    reset_stats();
    gaps = 0U;
    prev_sequence = 0U;
    last_report = 0U;
    diag_start = rtc_ticks();
    signal_reset(&diag_signal, &diag_cfg, 0U);
#if DIAGNOSTIC_MODE == 2 || DIAGNOSTIC_MODE == 3
    gpio_sensor(true);
    acquisition_start(1U);
#elif DIAGNOSTIC_MODE == 6
    dac_init();
    dac_output(450U);
    acquisition_start(1U);
#endif
    run = true;
    line("GO: diagnostic running (no human subject)");
}

#if DIAGNOSTIC_MODE == 5
static void sd_test(void)
{
    if (!sd_mount())
    {
        line("FAIL SD mount; FAT32 card?");
        return;
    }
    char csv[LINE_MAX], json[LINE_MAX], read[LINE_MAX];
    record_t r = {.device = 3U,
                  .session = 1U,
                  .sequence = 1U,
                  .elapsed_ms = 1000U,
                  .utc_epoch = 1796040000U,
                  .bpm_x10 = 1200,
                  .pnn_x10 = 125,
                  .flags = 0U,
                  .alarm = 0U};
    bool ok = records_csv(&r, csv, sizeof(csv)) &&
              records_json(&r, json, sizeof(json));
    /* Never overwrite a user test file; reserve first unused diagnostic
     * filename. */
    char name[13];
    unsigned candidate;
    for (candidate = 1U; candidate < 1000U; ++candidate)
    {
        (void)snprintf(name, sizeof(name), "TEST%03u.TXT", candidate);
        if (!sd_exists(name))
        {
            break;
        }
    }
    if (candidate == 1000U)
    {
        line("FAIL no diagnostic filename");
        return;
    }
    ok = ok && sd_append(name, csv) && sd_append(name, json) &&
         sd_open_read(name);
    if (ok)
    {
        ok = sd_read_line(read, sizeof(read)) == 1 && strcmp(read, csv) == 0 &&
             records_verify(read, false);
        ok = ok && sd_read_line(read, sizeof(read)) == 1 &&
             strcmp(read, json) == 0 && records_verify(read, true);
        ok = ok && sd_read_line(read, sizeof(read)) == 0;
        sd_close_read();
    }
    line(ok ? "PASS SD round trip: CSV and JSON CRC verified"
            : "FAIL SD round trip");
    line(name);
}

#endif
static void command(char const * s)
{
    if (strcmp(s, "STOP") == 0)
    {
        halt();
        line("STOPPED");
    }
    else if (strcmp(s, "GO") == 0)
    {
#if DIAGNOSTIC_MODE == 5
        sd_test();
#else
        go();
#endif
    }
    else if (strcmp(s, "STATUS") == 0)
    {
        char out[LINE_MAX];
        (void)snprintf(
            out, sizeof(out),
            "MODE=%d run=%u RTC=%lu ticks drops=%lu RXerr=%lu heap=%lu "
            "stack=%u",
            DIAGNOSTIC_MODE, (unsigned)run, (unsigned long)rtc_ticks(),
            (unsigned long)acquisition_drops(), (unsigned long)uart_overruns(),
            (unsigned long)xPortGetFreeHeapSize(),
            (unsigned)uxTaskGetStackHighWaterMark(NULL));
        line(out);
#if DIAGNOSTIC_MODE == 6
    }
    else if (strncmp(s, "RATE ", 5U) == 0)
    {
        char * end;
        unsigned long bpm = strtoul(s + 5, &end, 10);
        if (*end == '\0' && bpm >= 30U && bpm <= 220U)
        {
            halt();
            acquisition_test_pattern((uint16_t)bpm, false);
            line("RATE set; GO to begin");
        }
        else
        {
            line("ERR RATE 30..220");
        }
    }
    else if (strcmp(s, "PATTERN") == 0)
    {
        halt();
        acquisition_test_pattern(60U, true);
        line("Pattern: 1000/1060 ms; GO");
#endif
    }
    else
    {
        line("Commands: GO STOP STATUS; test_signal adds RATE 30..220 and "
             "PATTERN");
    }
}
void task_diagnostics(void * unused)
{
    (void)unused;
    settings_defaults(&diag_cfg);
    char intro[LINE_MAX];
    (void)snprintf(intro, sizeof(intro),
                   "ECNG3006 DIAGNOSTIC MODE %d (not normal logging firmware). "
                   "GO / STOP / STATUS",
                   DIAGNOSTIC_MODE);
    line(intro);
#if DIAGNOSTIC_MODE == 6
    line("Disconnect TP6 from A1 first; jumper A0 to A1 ONLY. No person "
         "attached.");
    line("RATE 60 or PATTERN; then GO. Simulated A3 quality is used only in "
         "this test.");
    acquisition_test_pattern(60U, false);
#endif
    char input[COMMAND_MAX + 1U] = {0};
    size_t len = 0U;
    for (;;)
    {
        uint8_t ch;
        while (uart_read(&ch))
        {
            if (ch == '\r' || ch == '\n')
            {
                if (len != 0U)
                {
                    input[len] = '\0';
                    command(input);
                    len = 0U;
                }
            }
            else if (ch == 8U || ch == 127U)
            {
                if (len)
                {
                    --len;
                }
            }
            else if (ch >= 32U && ch < 127U && len < COMMAND_MAX)
            {
                input[len++] = (char)ch;
            }
        }
        if (run)
        {
            uint32_t now = ticks_to_ms(rtc_ticks() - diag_start);
#if DIAGNOSTIC_MODE == 1
            unsigned stage = (unsigned)(now / 2000U) % 6U;
            gpio_leds(stage == 0U, stage == 1U, stage == 2U);
            gpio_sensor(stage == 3U);
            buzzer_set(stage == 4U, DEFAULT_BUZZER_HZ);
            if (now / 1000U > last_report)
            {
                last_report = now / 1000U;
                char out[128];
                (void)snprintf(
                    out, sizeof(out),
                    "GPIO stage=%u DIP=%u START=%u SILENCE=%u", stage,
                    (unsigned)gpio_identity(),
                    (unsigned)!gpio_input(PIN_START_PORT, PIN_START_BIT),
                    (unsigned)!gpio_input(PIN_SILENCE_PORT, PIN_SILENCE_BIT));
                line(out);
            }
#elif DIAGNOSTIC_MODE == 2 || DIAGNOSTIC_MODE == 3 || DIAGNOSTIC_MODE == 6
            sample_t s;
            while (xQueueReceive(sample_queue, &s, 0U) == pdPASS)
            {
                if (prev_sequence != 0U && s.sequence != prev_sequence + 1U)
                {
                    ++gaps;
                }
                prev_sequence = s.sequence;
                ac_sum += s.ac;
                dc_sum += s.dc;
                ++n_samples;
                if (s.ac < ac_min)
                {
                    ac_min = s.ac;
                }
                if (s.ac > ac_max)
                {
                    ac_max = s.ac;
                }
                if (s.dc < dc_min)
                {
                    dc_min = s.dc;
                }
                if (s.dc > dc_max)
                {
                    dc_max = s.dc;
                }
#if DIAGNOSTIC_MODE == 6
                signal_sample(&diag_signal,
                              ticks_to_ms(s.rtc_tick - diag_start), s.sequence,
                              s.ac, 2000U);
#endif
            }
            if (now / 1000U > last_report)
            {
                last_report = now / 1000U;
                char out[LINE_MAX];
                unsigned ac = n_samples ? (unsigned)(ac_sum / n_samples) : 0U,
                         dc = n_samples ? (unsigned)(dc_sum / n_samples) : 0U;
                (void)snprintf(
                    out, sizeof(out),
                    "t=%lus n=%lu AC avg=%u min=%u max=%u DC avg=%u min=%u "
                    "max=%u seq=%lu gaps=%lu drops=%lu",
                    (unsigned long)last_report, (unsigned long)n_samples, ac,
                    (unsigned)ac_min, (unsigned)ac_max, dc, (unsigned)dc_min,
                    (unsigned)dc_max, (unsigned long)prev_sequence,
                    (unsigned long)gaps, (unsigned long)acquisition_drops());
                line(out);
#if DIAGNOSTIC_MODE == 6
                measurement_t m = {0};
                signal_result(&diag_signal, now, &m);
                char bpm[12], pnn[12];
                value_format(m.bpm_x10, bpm);
                value_format(m.pnn_x10, pnn);
                (void)snprintf(
                    out, sizeof(out),
                    "SYNTH BPM=%s pNN50=%s%% intervals=%u flags=%04X", bpm, pnn,
                    (unsigned)m.intervals, (unsigned)m.flags);
                line(out);
#endif
                reset_stats();
            }
#elif DIAGNOSTIC_MODE == 4
            if (now / 1000U > last_report)
            {
                last_report = now / 1000U;
                line("UART heartbeat: 115200 8N1 OK");
            }
#endif
        }
        vTaskDelay(pdMS_TO_TICKS(5U));
    }
}
#else
void task_diagnostics(void * unused)
{
    (void)unused;
    vTaskDelete(NULL);
}
#endif
