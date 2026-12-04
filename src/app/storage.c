#include "runtime.h"
#include "sd_bridge.h"
#include "records.h"
#include "settings.h"
#include "crc16.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <ctype.h>

#define CFG_MAGIC 0x54543243UL
#define CFG_VERSION 1U
typedef struct
{
    uint32_t magic, version, generation;
    settings_t cfg;
    uint16_t crc;
} config_file_t;

static uint32_t cfg_generation;
static uint8_t cfg_slot;
static bool mounted;
static uint16_t open_session;
static uint8_t open_device, open_format;
static char csv_file[13], json_file[13];
static char const * const config_names[2] = {"CFG0.BIN", "CFG1.BIN"};

static bool config_read(uint8_t slot, config_file_t * c)
{
    return sd_read_exact(config_names[slot], c, sizeof(*c)) &&
           c->magic == CFG_MAGIC && c->version == CFG_VERSION &&
           c->crc == crc16(c, offsetof(config_file_t, crc)) &&
           settings_validate(&c->cfg);
}
static bool config_load(settings_t * cfg)
{
    config_file_t a, b;
    bool va = config_read(0U, &a), vb = config_read(1U, &b);
    if (!va && !vb)
    {
        cfg_generation = 0U;
        cfg_slot = 1U;
        settings_defaults(cfg);
        return false;
    }
    bool use_b = vb && (!va || (int32_t)(b.generation - a.generation) > 0);
    config_file_t const * c = use_b ? &b : &a;
    *cfg = c->cfg;
    cfg_generation = c->generation;
    cfg_slot = use_b ? 1U : 0U;
    return true;
}
static bool config_save(settings_t const * cfg)
{
    config_file_t c = {0}, check;
    c.magic = CFG_MAGIC;
    c.version = CFG_VERSION;
    c.generation = cfg_generation + 1U;
    c.cfg = *cfg;
    c.crc = crc16(&c, offsetof(config_file_t, crc));
    uint8_t slot = (uint8_t)(cfg_slot ^ 1U);
    if (!sd_replace(config_names[slot], &c, sizeof(c)) ||
        !config_read(slot, &check) || memcmp(&c, &check, sizeof(c)) != 0)
    {
        return false;
    }
    cfg_generation = c.generation;
    cfg_slot = slot;
    return true;
}
static bool new_session(uint8_t device, uint8_t format, uint16_t * id)
{
    for (uint16_t s = 1U; s <= 999U; ++s)
    {
        (void)snprintf(csv_file, sizeof(csv_file), "D%02uS%03u.CSV",
                       (unsigned)device, (unsigned)s);
        (void)snprintf(json_file, sizeof(json_file), "D%02uS%03u.JSN",
                       (unsigned)device, (unsigned)s);
        if (!sd_exists(csv_file) && !sd_exists(json_file))
        {
            if ((format & FORMAT_CSV) != 0U &&
                !sd_append(csv_file, RECORD_CSV_HEADER))
            {
                return false;
            }
            /* A JSON-only session must reserve its filename even with zero
             * records. */
            if ((format & FORMAT_JSON) != 0U && !sd_replace(json_file, "", 0U))
            {
                return false;
            }
            open_session = s;
            open_device = device;
            open_format = format;
            *id = s;
            return true;
        }
        /* Avoid holding the processor on long directory scans. */
        if (s % 16U == 0U)
        {
            vTaskDelay(1U);
        }
    }
    return false;
}
static bool log_record(record_t const * r)
{
    if (r->session != open_session || r->device != open_device)
    {
        return false;
    }
    char line[LINE_MAX];
    if ((open_format & FORMAT_CSV) != 0U &&
        (!records_csv(r, line, sizeof(line)) || !sd_append(csv_file, line)))
    {
        return false;
    }
    if ((open_format & FORMAT_JSON) != 0U &&
        (!records_json(r, line, sizeof(line)) || !sd_append(json_file, line)))
    {
        return false;
    }
    return true;
}
static bool valid_filename(char const * s)
{
    return strlen(s) == 11U && s[0] == 'D' && isdigit((unsigned char)s[1]) &&
           isdigit((unsigned char)s[2]) && s[3] == 'S' &&
           isdigit((unsigned char)s[4]) && isdigit((unsigned char)s[5]) &&
           isdigit((unsigned char)s[6]) && s[7] == '.' &&
           (strcmp(s + 8, "CSV") == 0 || strcmp(s + 8, "JSN") == 0);
}
static bool authorized(void)
{
    session_view_t v;
    runtime_get(&v);
    return v.authorized;
}
static bool list_sessions(void)
{
    if (!sd_list_open())
    {
        return false;
    }
    char name[32];
    uint32_t bytes;
    int result;
    while ((result = sd_list_next(name, sizeof(name), &bytes)) > 0)
    {
        if (!authorized())
        {
            sd_list_close();
            return false;
        }
        if (valid_filename(name) &&
            !output_format(true, pdMS_TO_TICKS(500U), "%s  %lu bytes", name,
                           (unsigned long)bytes))
        {
            sd_list_close();
            return false;
        }
    }
    sd_list_close();
    return result == 0;
}
static bool dump_session(char const * filename)
{
    if (!valid_filename(filename) || !sd_open_read(filename))
    {
        return false;
    }
    bool json = strcmp(filename + 8, "JSN") == 0, ok = true;
    char line[LINE_MAX];
    uint32_t count = 0U, bad = 0U;
    int result;
    if (!output_format(true, pdMS_TO_TICKS(500U), "BEGIN %s", filename))
    {
        sd_close_read();
        return false;
    }
    while ((result = sd_read_line(line, sizeof(line))) != 0)
    {
        if (!authorized())
        {
            ok = false;
            break;
        }
        if (result < 0)
        {
            ++bad;
            (void)output_send(true, "! incomplete/overlong record",
                              pdMS_TO_TICKS(500U));
            break;
        }
        if (!json && strcmp(line, RECORD_CSV_HEADER) == 0)
        {
            if (!output_send(true, line, pdMS_TO_TICKS(500U)))
            {
                ok = false;
                break;
            }
            continue;
        }
        if (!records_verify(line, json))
        {
            ++bad;
            (void)output_send(true, "! CRC INVALID - record omitted",
                              pdMS_TO_TICKS(500U));
            continue;
        }
        ++count;
        if (!output_send(true, line, pdMS_TO_TICKS(500U)))
        {
            ok = false;
            break;
        }
    }
    sd_close_read();
    (void)output_format(true, pdMS_TO_TICKS(500U), "END valid=%lu invalid=%lu",
                        (unsigned long)count, (unsigned long)bad);
    return ok && bad == 0U;
}
void task_storage(void * unused)
{
    (void)unused;
    store_reply_t reply = {0};
    reply.op = STORE_BOOT;
    mounted = sd_mount();
    reply.ok = mounted;
    settings_defaults(&reply.cfg);
    if (mounted)
    {
        reply.config_valid = config_load(&reply.cfg);
    }
    (void)xQueueSend(reply_queue, &reply, portMAX_DELAY);
    for (;;)
    {
        store_request_t r;
        if (xQueueReceive(store_queue, &r, portMAX_DELAY) != pdPASS)
        {
            continue;
        }
        memset(&reply, 0, sizeof(reply));
        reply.op = r.op;
        if (mounted)
        {
            switch (r.op)
            {
            case STORE_OPEN:
                reply.ok = new_session(r.device, r.cfg.format, &reply.session);
                break;
            case STORE_RECORD:
                reply.ok = log_record(&r.record);
                if (!reply.ok)
                {
                    open_session = 0U;
                }
                break;
            case STORE_SAVE:
                reply.ok = config_save(&r.cfg);
                break;
            case STORE_LIST:
                reply.ok = authorized() && list_sessions();
                break;
            case STORE_DUMP:
                reply.ok = authorized() && dump_session(r.filename);
                break;
            case STORE_TEST:
                reply.ok = false;
                break;
            default:
                break;
            }
        }
        (void)xQueueSend(reply_queue, &reply, portMAX_DELAY);
    }
}
