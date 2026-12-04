#include "runtime.h"
#include "session_policy.h"
#include "hal.h"
#include "settings.h"
#include "records.h"
#include "acquisition.h"
#include "board_config.h"
#include <stdio.h>
#include <string.h>

typedef struct
{
    bool stable, last_raw;
    uint32_t changed_at;
} button_t;
static session_view_t view;
static uint32_t epoch_base, epoch_tick, last_report;
static uint16_t pending, submitted;
static bool opening, cancel_open, operations_busy, logging_failed;
static bool card_initialized;

static bool button_press(button_t * b, bool raw, uint32_t now)
{
    if (raw != b->last_raw)
    {
        b->last_raw = raw;
        b->changed_at = now;
    }
    if (raw != b->stable && now - b->changed_at >= DEBOUNCE_MS)
    {
        b->stable = raw;
        return raw;
    }
    return false;
}
static void say(char const * s)
{
    (void)output_send(false, s, pdMS_TO_TICKS(100U));
}
static char const * state_name(state_t s)
{
    return s == STATE_ACTIVE   ? "ACTIVE"
           : s == STATE_CONFIG ? "CONFIGURATION"
                               : "IDLE";
}
static void publish(void)
{
    view.busy = opening || operations_busy || pending != 0U;
    if (view.time_set)
    {
        view.utc = epoch_base + (rtc_ticks() - epoch_tick) / RTC_HZ;
    }
    runtime_publish(&view);
}
static bool request(store_request_t const * r)
{
    return xQueueSend(store_queue, r, 0U) == pdPASS;
}
static void stop_session(void)
{
    if (opening)
    {
        cancel_open = true;
        say("Stop requested while opening");
        return;
    }
    if (view.state == STATE_ACTIVE)
    {
        acquisition_stop();
        gpio_sensor(false);
        view.state = STATE_IDLE;
        last_report = 0U;
        say("STOPPED: pending records will finish; wait for BUSY=0 before "
            "switching off");
        publish();
    }
    else
    {
        say("Already idle");
    }
}
static void start_session(void)
{
    session_view_t current;
    runtime_get(&current);
    if (!session_idle_ready(view.state,
                            opening || operations_busy || pending != 0U))
    {
        say("ERR return to IDLE; storage busy");
        return;
    }
    if (!current.authorized)
    {
        say("ERR LOGIN required");
        return;
    }
    if (!view.time_set)
    {
        say("ERR set UTC with TIME YYYY-MM-DDTHH:MM:SSZ");
        return;
    }
    if (!view.sd_ready)
    {
        say("ERR SD unavailable; insert FAT32 card and reboot");
        return;
    }
    store_request_t r = {0};
    r.op = STORE_OPEN;
    r.device = gpio_identity();
    r.cfg = view.cfg;
    if (!request(&r))
    {
        say("ERR storage queue full");
        return;
    }
    view.device = r.device;
    opening = true;
    cancel_open = false;
    view.fault = false;
    publish();
    say("Opening new session...");
}
static void show_config(void)
{
    settings_t const * c = &view.cfg;
    (void)output_format(true, pdMS_TO_TICKS(100U),
                        "CONFIG interval=%us count=%u (0=unlimited) format=%s "
                        "alarms=%s HR=%u..%u BPM PNN=%u..%u%% err=%u BPM/%u pp",
                        (unsigned)c->interval_s, (unsigned)c->count,
                        c->format == FORMAT_BOTH  ? "BOTH"
                        : c->format == FORMAT_CSV ? "CSV"
                                                  : "JSON",
                        c->alarms_enabled ? "ON" : "OFF",
                        (unsigned)c->hr_low / 10U, (unsigned)c->hr_high / 10U,
                        (unsigned)c->pnn_low / 10U, (unsigned)c->pnn_high / 10U,
                        (unsigned)c->hr_err / 10U, (unsigned)c->pnn_err / 10U);
    (void)output_format(true, pdMS_TO_TICKS(100U),
                        "CAL DC=%u..%u AC=%u..%u min_amp=%u invert=%u ADC=%lu "
                        "uV/count + %ld uV buzzer=%uHz",
                        (unsigned)c->dc_min, (unsigned)c->dc_max,
                        (unsigned)c->ac_min, (unsigned)c->ac_max,
                        (unsigned)c->min_amp, (unsigned)c->invert,
                        (unsigned long)c->adc_uv_per_count,
                        (long)c->adc_offset_uv, (unsigned)c->buzzer_hz);
}
static void status(void)
{
    char utc[21];
    time_format_utc(view.time_set ? view.utc : 0U, utc);
    session_view_t current;
    runtime_get(&current);
    /* Public status exposes system availability, not athlete readings. */
    (void)output_format(false, pdMS_TO_TICKS(100U),
                        "STATE=%s SD=%s UTC=%s ACCESS=%s BUSY=%u ALARMS=%s",
                        state_name(view.state),
                        view.sd_ready ? "READY" : "ERROR", utc,
                        current.authorized ? "UNLOCKED" : "LOCKED",
                        (unsigned)(opening || operations_busy || pending != 0U),
                        view.cfg.alarms_enabled ? "ON" : "OFF");
    if (current.authorized)
    {
        (void)output_format(
            true, pdMS_TO_TICKS(100U),
            "DEVICE=%02u SESSION=%03u saved=%lu pending=%u log=%s fault=%u",
            (unsigned)view.device, (unsigned)view.session,
            (unsigned long)view.committed, (unsigned)pending,
            view.log_complete ? "COMPLETE"
            : logging_failed  ? "FAILED"
                              : "READY",
            (unsigned)view.fault);
    }
}
static bool restricted(void)
{
    if (!session_config_allowed(view.state,
                                opening || operations_busy || pending != 0U))
    {
        say("ERR stop session and wait for storage");
        return true;
    }
    return false;
}
static void process_command(command_t * command)
{
    char * save;
    char * cmd = strtok_r(command->text, " \t", &save);
    char *a = strtok_r(NULL, " \t", &save), *b = strtok_r(NULL, " \t", &save),
         *c = strtok_r(NULL, " \t", &save);
    if (cmd == NULL)
    {
        return;
    }
    session_view_t current;
    runtime_get(&current);
    if (strcmp(cmd, "STATUS") == 0)
    {
        status();
        return;
    }
    if (strcmp(cmd, "STOP") == 0)
    {
        stop_session();
        return;
    }
    if (strcmp(cmd, "SILENCE") == 0)
    {
        xTaskNotifyGive(alarm_handle);
        say("Alarm mute requested (60 s)");
        return;
    }
    if (!current.authorized)
    {
        say("ERR LOGIN required");
        return;
    }
    if (strcmp(cmd, "START") == 0)
    {
        start_session();
    }
    else if (strcmp(cmd, "CONFIG") == 0)
    {
        if (!restricted())
        {
            view.state = STATE_CONFIG;
            publish();
            say("CONFIGURATION: use SET, SAVE, EXIT");
        }
    }
    else if (strcmp(cmd, "EXIT") == 0)
    {
        if (!restricted())
        {
            view.state = STATE_IDLE;
            publish();
            say("IDLE");
        }
    }
    else if (strcmp(cmd, "TIME") == 0)
    {
        uint32_t epoch;
        if (!restricted())
        {
            if (a == NULL || b != NULL || !time_parse_utc(a, &epoch))
            {
                say("ERR TIME YYYY-MM-DDTHH:MM:SSZ (UTC)");
            }
            else
            {
                epoch_base = epoch;
                epoch_tick = rtc_ticks();
                view.time_set = true;
                publish();
                say("UTC set");
            }
        }
    }
    else if (strcmp(cmd, "SHOW") == 0 && a != NULL && strcmp(a, "CONFIG") == 0)
    {
        show_config();
    }
    else if (strcmp(cmd, "SET") == 0)
    {
        if (!restricted())
        {
            if (view.state != STATE_CONFIG)
            {
                say("ERR enter CONFIG first");
            }
            else if (a == NULL || b == NULL ||
                     !settings_set(&view.cfg, a, b, c))
            {
                say("ERR invalid setting/value");
            }
            else
            {
                publish();
                say("Setting updated (RAM); SAVE to retain");
            }
        }
    }
    else if (strcmp(cmd, "SAVE") == 0 || strcmp(cmd, "LIST") == 0 ||
             strcmp(cmd, "DUMP") == 0)
    {
        if (!restricted())
        {
            if (!view.sd_ready)
            {
                say("ERR SD unavailable");
                return;
            }
            store_request_t r = {0};
            r.op = strcmp(cmd, "SAVE") == 0   ? STORE_SAVE
                   : strcmp(cmd, "LIST") == 0 ? STORE_LIST
                                              : STORE_DUMP;
            r.cfg = view.cfg;
            if (r.op == STORE_DUMP)
            {
                if (a == NULL || strlen(a) >= sizeof(r.filename))
                {
                    say("ERR DUMP D03S001.CSV");
                    return;
                }
                memcpy(r.filename, a, strlen(a) + 1U);
            }
            if (request(&r))
            {
                operations_busy = true;
                publish();
            }
            else
            {
                say("ERR storage queue full");
            }
        }
    }
    else if (strcmp(cmd, "DIAG") == 0)
    {
        measurement_t m;
        runtime_measurement_get(&m);
        (void)output_format(
            true, pdMS_TO_TICKS(100U),
            "DIAG heap_free=%lu B min_ever=%lu B sample_queue=%u drops=%lu "
            "uart_errors=%lu output_drops=%lu",
            (unsigned long)xPortGetFreeHeapSize(),
            (unsigned long)xPortGetMinimumEverFreeHeapSize(),
            (unsigned)uxQueueMessagesWaiting(sample_queue),
            (unsigned long)acquisition_drops(), (unsigned long)uart_overruns(),
            (unsigned long)runtime_output_drops());
        uint32_t words[5];
        runtime_stack_words(words);
        (void)output_format(true, pdMS_TO_TICKS(100U),
                            "STACK min free words signal=%lu session=%lu "
                            "alarm=%lu uart=%lu SD=%lu",
                            (unsigned long)words[0], (unsigned long)words[1],
                            (unsigned long)words[2], (unsigned long)words[3],
                            (unsigned long)words[4]);
        (void)output_format(
            true, pdMS_TO_TICKS(100U),
            "ADC AC=%u (%lu uV) DC=%u (%lu uV) amp=%u accepted=%lu "
            "rejected=%lu intervals=%u flags=0x%04X",
            (unsigned)m.ac, (unsigned long)calibration_uv(&view.cfg, m.ac),
            (unsigned)m.dc, (unsigned long)calibration_uv(&view.cfg, m.dc),
            (unsigned)m.amplitude, (unsigned long)m.accepted,
            (unsigned long)m.rejected, (unsigned)m.intervals,
            (unsigned)m.flags);
    }
    else
    {
        say("ERR unknown command; HELP");
    }
}
static void process_reply(store_reply_t const * r)
{
    if (r->op == STORE_BOOT)
    {
        card_initialized = true;
        view.sd_ready = r->ok;
        view.cfg = r->cfg;
        view.fault = !r->ok;
        say(r->ok ? (r->config_valid ? "SD READY; saved config validated"
                                     : "SD READY; using defaults")
                  : "SD ERROR; insert FAT32 card and reboot");
    }
    else if (r->op == STORE_OPEN)
    {
        opening = false;
        session_view_t current;
        runtime_get(&current);
        if (r->ok && !cancel_open && current.authorized)
        {
            view.session = r->session;
            view.generation++;
            view.start_tick = rtc_ticks();
            view.start_utc =
                epoch_base + (view.start_tick - epoch_tick) / RTC_HZ;
            view.state = STATE_ACTIVE;
            view.committed = 0U;
            view.log_complete = false;
            view.fault = false;
            pending = 0U;
            submitted = 0U;
            logging_failed = false;
            last_report = 0U;
            publish();
            gpio_sensor(true);
            acquisition_start(view.generation);
            (void)output_format(true, pdMS_TO_TICKS(100U),
                                "SESSION %03u ACTIVE; 3 s settling; pNN50 "
                                "requires 60 s valid history",
                                (unsigned)view.session);
            (void)output_send(true, "LIVE fields: " RECORD_CSV_HEADER,
                              pdMS_TO_TICKS(100U));
        }
        else
        {
            if (!r->ok)
            {
                view.fault = true;
                view.sd_ready = false;
                say("ERR cannot create session; check card");
            }
            else
            {
                say("Session opening cancelled");
            }
        }
    }
    else if (r->op == STORE_RECORD)
    {
        if (pending > 0U)
        {
            --pending;
        }
        if (r->ok)
        {
            ++view.committed;
        }
        else
        {
            if (!logging_failed)
            {
                say("ERROR SD write failed; logging stopped (check both "
                    "files)");
            }
            logging_failed = true;
            view.fault = true;
            view.sd_ready = false;
        }
        if (!logging_failed && view.cfg.count != 0U &&
            view.committed >= view.cfg.count && pending == 0U)
        {
            view.log_complete = true;
            say("LOG COMPLETE: count reached; live monitoring continues");
        }
    }
    else
    {
        operations_busy = false;
        say(r->ok ? "OK storage operation complete"
                  : "ERR storage operation failed or invalid record(s) "
                    "encountered");
        if (!r->ok && r->op == STORE_SAVE)
        {
            view.fault = true;
        }
    }
    publish();
}
static void handle_report(void)
{
    measurement_t m;
    alarm_view_t a;
    runtime_measurement_get(&m);
    runtime_alarm_get(&a);
    uint32_t report = m.elapsed_ms / REPORT_MS;
    if (m.generation != view.generation || report == 0U ||
        report <= last_report || a.generation != view.generation ||
        a.report != report)
    {
        return;
    }
    if (last_report != 0U && report != last_report + 1U)
    {
        m.flags |= QF_GAP;
        m.bpm_x10 = VALUE_INVALID;
        m.pnn_x10 = VALUE_INVALID;
    }
    last_report = report;
    record_t record = {0};
    record.device = view.device;
    record.session = view.session;
    record.sequence = report;
    record.elapsed_ms = m.elapsed_ms;
    record.utc_epoch = view.start_utc + m.elapsed_ms / 1000U;
    record.bpm_x10 = m.bpm_x10;
    record.pnn_x10 = m.pnn_x10;
    record.flags = m.flags;
    record.alarm = a.mask;
    if (view.fault)
    {
        record.flags |= QF_SD_ERROR;
        record.alarm |= AF_FAULT;
    }
    if (view.log_complete)
    {
        record.flags |= QF_LOG_COMPLETE;
    }
    session_view_t current;
    runtime_get(&current);
    if (current.authorized)
    {
        char bpm[12], pnn[12], wire[LINE_MAX];
        value_format(record.bpm_x10, bpm);
        value_format(record.pnn_x10, pnn);
        if (records_csv(&record, wire, sizeof(wire)))
        {
            char const * quality = m.bpm_x10 < 0   ? "INVALID/ACQUIRING"
                                   : m.pnn_x10 < 0 ? "HRV WARMUP"
                                                   : "VALID";
            char const * alarm_text = (record.alarm & AF_FAULT)  ? "FAULT"
                                      : (record.alarm & 15U)     ? "LIMIT"
                                      : (record.alarm & AF_NEAR) ? "NEAR"
                                                                 : "NONE";
            (void)output_format(true, 0U,
                                "BPM=%s  pNN50=%s%%  %s  alarm=%s | LIVE %s",
                                bpm, pnn, quality, alarm_text, wire);
        }
    }
    if (session_log_due(report, view.cfg.interval_s, submitted, view.cfg.count,
                        logging_failed, view.log_complete))
    {
        store_request_t r = {0};
        r.op = STORE_RECORD;
        r.record = record;
        if (request(&r))
        {
            ++pending;
            if (view.cfg.count != 0U)
            {
                ++submitted;
            }
        }
        else
        {
            view.fault = true;
            logging_failed = true;
            say("ERROR logging backlog full; no silent overwrite");
        }
    }
    publish();
}
void task_session(void * unused)
{
    (void)unused;
    memset(&view, 0, sizeof(view));
    settings_defaults(&view.cfg);
    view.state = STATE_IDLE;
    view.device = gpio_identity();
    publish();
    button_t start = {false, false, 0U}, silence = {false, false, 0U};
    TickType_t release = xTaskGetTickCount();
    for (;;)
    {
        store_reply_t reply;
        while (xQueueReceive(reply_queue, &reply, 0U) == pdPASS)
        {
            process_reply(&reply);
        }
        uint32_t now = rtc_ms();
        if (button_press(&start, !gpio_input(PIN_START_PORT, PIN_START_BIT),
                         now))
        {
            if (view.state == STATE_ACTIVE || opening)
            {
                stop_session();
            }
            else if (card_initialized)
            {
                start_session();
            }
        }
        if (button_press(&silence,
                         !gpio_input(PIN_SILENCE_PORT, PIN_SILENCE_BIT), now))
        {
            xTaskNotifyGive(alarm_handle);
        }
        command_t c;
        if (xQueueReceive(command_queue, &c, 0U) == pdPASS)
        {
            process_command(&c);
        }
        if (view.state == STATE_ACTIVE)
        {
            handle_report();
        }
        publish();
        vTaskDelayUntil(&release, pdMS_TO_TICKS(BUTTON_PERIOD_MS));
    }
}
