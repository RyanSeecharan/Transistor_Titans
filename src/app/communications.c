#include "runtime.h"
#include "auth.h"
#include "hal.h"
#include <string.h>
#include <stdio.h>

static void print_line(char const * s)
{
    (void)uart_write(s, strlen(s));
    (void)uart_write("\r\n", 2U);
}
static void help(void)
{
    print_line("HELP STATUS LOGIN <password> LOGOUT CONFIG EXIT TIME <UTC> "
               "START STOP SILENCE");
    print_line("SET INTERVAL 1..60 | COUNT 0..65535 | FORMAT CSV/JSON/BOTH");
    print_line(
        "SET HRLIMIT low high | PNNLIMIT low high | HRERROR n | PNNERROR n");
    print_line("SET PROFILE DEMO/ON/OFF (DEMO limits are bench examples only)");
    print_line("SET DC min max | AC min max | AMP counts | INVERT 0/1 | ADC "
               "uV/count offset_uV | BUZZER Hz");
    print_line("SHOW CONFIG | SAVE | LIST | DUMP D03S001.CSV | DIAG");
}
static void process_line(auth_t * auth, char * text)
{
    char const * p = text;
    while (*p == ' ')
    {
        ++p;
    }
    uint32_t now = rtc_ms();
    auth->last_input = now;
    if (strcmp(p, "HELP") == 0)
    {
        help();
        return;
    }
    if (strncmp(p, "LOGIN ", 6U) == 0)
    {
        if (auth_locked(auth, now))
        {
            print_line("ERR locked for 30 s after three failures");
        }
        else if (auth_login(auth, p + 6U, now))
        {
            print_line("OK authenticated");
        }
        else
        {
            print_line("ERR login failed");
        }
        runtime_auth(auth->authorized);
        return;
    }
    if (strcmp(p, "LOGOUT") == 0)
    {
        auth_logout(auth);
        runtime_auth(false);
        print_line("LOCKED");
        return;
    }
    if (strcmp(p, "STATUS") != 0 && strcmp(p, "STOP") != 0 &&
        strcmp(p, "SILENCE") != 0 && !auth->authorized)
    {
        print_line("ERR LOGIN required; HELP");
        return;
    }
    command_t c = {0};
    size_t len = strlen(p);
    if (len > COMMAND_MAX)
    {
        print_line("ERR command too long");
        return;
    }
    memcpy(c.text, p, len + 1U);
    if (xQueueSend(command_queue, &c, pdMS_TO_TICKS(50U)) != pdPASS)
    {
        print_line("ERR command queue busy");
    }
}
void task_uart(void * unused)
{
    (void)unused;
    auth_t auth;
    auth_reset(&auth);
    char line[COMMAND_MAX + 1U] = {0};
    size_t n = 0U;
    bool discard = false;
    uint32_t errors = uart_overruns();
    print_line("========================================");
    print_line("TRANSISTOR TITANS | ECNG 3006 | FW " APP_VERSION);
    print_line("Athlete IR pulse rate & pNN50 prototype");
    print_line("UART 115200 8N1 | LOCKED | HELP for commands");
    print_line(
        "Demo limits disabled until SET PROFILE DEMO. Not a medical device.");
    print_line("========================================");
    for (;;)
    {
        session_view_t v;
        runtime_get(&v);
        bool old = auth.authorized;
        auth_check_timeout(&auth, rtc_ms(),
                           v.state == STATE_ACTIVE || v.state == STATE_CONFIG);
        if (old && !auth.authorized)
        {
            runtime_auth(false);
            print_line("LOCKED: inactivity timeout");
        }
        uint32_t current = uart_overruns();
        if (current != errors)
        {
            discard = true;
            n = 0U;
            errors = current;
            print_line("ERR UART overrun; re-enter command");
        }
        uint8_t ch;
        unsigned budget = UART_RX_CAPACITY;
        while (budget-- != 0U && uart_read(&ch))
        {
            if (ch == '\r' || ch == '\n')
            {
                if (discard)
                {
                    discard = false;
                    n = 0U;
                    continue;
                }
                if (n != 0U)
                {
                    line[n] = '\0';
                    process_line(&auth, line);
                    /* Do not echo or retain plaintext credentials. */
                    memset(line, 0, sizeof(line));
                    n = 0U;
                }
            }
            else if (ch == 8U || ch == 127U)
            {
                if (n > 0U && !discard)
                {
                    --n;
                }
            }
            else if (ch >= 32U && ch <= 126U && !discard)
            {
                if (n < COMMAND_MAX)
                {
                    line[n++] = (char)ch;
                }
                else
                {
                    discard = true;
                    n = 0U;
                    print_line("ERR command too long");
                }
            }
        }
        output_t out;
        /* A single bounded consumer; do not let retrieval starve incoming
         * commands. */
        for (unsigned i = 0U;
             i < 2U && xQueueReceive(output_queue, &out, 0U) == pdPASS; ++i)
        {
            if (!out.protected_data || auth.authorized)
            {
                print_line(out.text);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5U));
    }
}
