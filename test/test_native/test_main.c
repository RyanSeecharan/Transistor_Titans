#include "session_policy.h"
#include "app_config.h"
#include "settings.h"
#include "metrics.h"
#include "signal_processing.h"
#include "alarm.h"
#include "records.h"
#include "crc16.h"
#include "auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef USE_UNITY
#include <unity.h>
void setUp(void)
{
}
void tearDown(void)
{
}
#define CHECK(expr) TEST_ASSERT_TRUE(expr)
#else
static unsigned checks;
#define CHECK(expr)                                                            \
    do                                                                         \
    {                                                                          \
        ++checks;                                                              \
        if (!(expr))                                                           \
        {                                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            exit(1);                                                           \
        }                                                                      \
    } while (0)
#endif

static void test_settings(void)
{
    settings_t s;
    settings_defaults(&s);
    CHECK(settings_validate(&s));
    CHECK(s.interval_s == 1U && s.format == FORMAT_BOTH && s.count == 0U);
    CHECK(!settings_set(&s, "INTERVAL", "0", NULL));
    CHECK(!settings_set(&s, "HRLIMIT", "180", "40"));
    CHECK(!settings_set(&s, "HRLIMIT", "65535", "180"));
    CHECK(!settings_set(&s, "DC", "4000", "100"));
    CHECK(settings_set(&s, "INTERVAL", "5", NULL) && s.interval_s == 5U);
    CHECK(settings_set(&s, "COUNT", "60", NULL) && s.count == 60U);
    CHECK(settings_set(&s, "FORMAT", "JSON", NULL) && s.format == FORMAT_JSON);
    CHECK(settings_set(&s, "PROFILE", "DEMO", NULL) && s.alarms_enabled);
    CHECK(settings_set(&s, "ADC", "810", "-500") &&
          calibration_uv(&s, 1000U) == 809500U);
    puts("PASS settings validation and calibration");
}
static void test_metrics(void)
{
    uint16_t constant[] = {1000, 1000, 1000, 1000},
             alternating[] = {1000, 1060, 1000, 1060},
             edge[] = {1000, 1050, 1000, 1050};
    uint8_t all[] = {1, 1, 1, 1}, gap[] = {1, 0, 1, 1};
    CHECK(metrics_pnn50(constant, all, 4) == 0);
    CHECK(metrics_pnn50(alternating, all, 4) == 750);
    CHECK(metrics_pnn50(edge, all, 4) == 0);
    CHECK(metrics_pnn50(alternating, gap, 4) == 333);
    metrics_t m;
    measurement_t out = {0};
    metrics_reset(&m, 0U);
    for (uint32_t t = 0U; t <= 65000U; t += 500U)
    {
        (void)metrics_add_pulse(&m, t);
    }
    metrics_result(&m, 65000U, &out);
    CHECK(out.bpm_x10 == 1200);
    CHECK(out.pnn_x10 == 0);
    CHECK(out.intervals == 120U);
    CHECK(!metrics_add_pulse(&m, 67000U));
    CHECK(m.rejected == 1U);
    memset(&out, 0, sizeof(out));
    metrics_result(&m, 67000U, &out);
    CHECK(out.bpm_x10 == VALUE_INVALID);
    metrics_break(&m, 67000U);
    CHECK(!metrics_add_pulse(&m, 67500U));
    puts("PASS pulse intervals, strict >50ms pNN50, denominator, artifact "
         "rejection and gap");
}
static void test_signal(void)
{
    settings_t cfg;
    settings_defaults(&cfg);
    signal_t s;
    measurement_t m;
    /* Synthetic negative-going waveform. A3 in-range; test actual processing
     * pipeline. */
    unsigned hz_values[] = {30, 40, 60, 120, 180, 220};
    for (unsigned k = 0; k < sizeof(hz_values) / sizeof(hz_values[0]); ++k)
    {
        unsigned bpm = hz_values[k];
        signal_reset(&s, &cfg, 0U);
        for (uint32_t t = 0U, seq = 1U; t <= 70000U; t += 5U, ++seq)
        {
            double ph =
                2.0 * 3.141592653589793 * (double)t * (double)bpm / 60000.0;
            uint16_t ac = (uint16_t)(1800.0 - 150.0 * sin(ph));
            signal_sample(&s, t, seq, ac, 2000U);
        }
        memset(&m, 0, sizeof(m));
        signal_result(&s, 70000U, &m);
        printf("SYNTH %u BPM: measured %.1f BPM, pNN50 %.1f%%, intervals %u, "
               "flags 0x%X\n",
               bpm, m.bpm_x10 / 10.0, m.pnn_x10 / 10.0, m.intervals, m.flags);
        CHECK(abs(m.bpm_x10 - (int)bpm * 10) <= 10);
        CHECK(m.pnn_x10 == 0);
    }
    /* Alternate 1000 and 1060 ms using a triangular optical waveform. */
    signal_reset(&s, &cfg, 0U);
    unsigned phase = 0U, period = 200U;
    bool alt = false;
    for (uint32_t t = 0U, seq = 1U; t <= 70000U; t += 5U, ++seq)
    {
        unsigned depth = phase < 16U   ? phase * 24U
                         : phase < 32U ? (32U - phase) * 24U
                                       : 0U;
        signal_sample(&s, t, seq, (uint16_t)(1800U - depth), 2000U);
        if (++phase >= period)
        {
            phase = 0U;
            alt = !alt;
            period = alt ? 212U : 200U;
        }
    }
    memset(&m, 0, sizeof(m));
    signal_result(&s, 70000U, &m);
    printf("SYNTH alternating: BPM %.1f pNN50 %.1f%% (%u intervals)\n",
           m.bpm_x10 / 10.0, m.pnn_x10 / 10.0, m.intervals);
    CHECK(m.pnn_x10 >= 950 && m.pnn_x10 <= 1000);
    signal_sample(&s, 70005U, 14002U, 1800U, 0U);
    memset(&m, 0, sizeof(m));
    signal_result(&s, 70005U, &m);
    CHECK(m.bpm_x10 == VALUE_INVALID && (m.flags & QF_DC_BAD) != 0U);
    puts("PASS signal pipeline across 30-220 BPM and invalid DC");
}
static void test_records(void)
{
    CHECK(crc16("123456789", 9U) == 0x29B1U);
    uint32_t epoch;
    char ts[21], csv[LINE_MAX], json[LINE_MAX];
    CHECK(time_parse_utc("2026-11-30T16:00:00Z", &epoch));
    time_format_utc(epoch, ts);
    CHECK(strcmp(ts, "2026-11-30T16:00:00Z") == 0);
    CHECK(!time_parse_utc("2026-02-29T16:00:00Z", &epoch));
    CHECK(time_parse_utc("2024-02-29T00:00:00Z", &epoch));
    time_format_utc(epoch, ts);
    CHECK(strcmp(ts, "2024-02-29T00:00:00Z") == 0);
    record_t r = {.device = 3U,
                  .session = 1U,
                  .sequence = 42U,
                  .elapsed_ms = 42000U,
                  .utc_epoch = epoch,
                  .bpm_x10 = 1200,
                  .pnn_x10 = 125,
                  .flags = 0U,
                  .alarm = 0U};
    CHECK(records_csv(&r, csv, sizeof(csv)));
    CHECK(records_json(&r, json, sizeof(json)));
    CHECK(records_verify(csv, false));
    CHECK(records_verify(json, true));
    puts(csv);
    puts(json);
    csv[0] = '4';
    CHECK(!records_verify(csv, false));
    json[10] = '4';
    CHECK(!records_verify(json, true));
    r.bpm_x10 = VALUE_INVALID;
    r.pnn_x10 = VALUE_INVALID;
    r.flags = QF_PNN_WARM | QF_ACQUIRING;
    CHECK(records_csv(&r, csv, sizeof(csv)) && records_verify(csv, false));
    CHECK(records_json(&r, json, sizeof(json)) && records_verify(json, true) &&
          strstr(json, "\"bpm\":null") != NULL);
    CHECK(!records_csv(&r, csv, 4U));
    CHECK(!records_json(&r, json, 4U));
    puts("PASS UTC, CRC, CSV/JSON and invalid/mutated records");
}
static void test_alarm(void)
{
    settings_t cfg;
    settings_defaults(&cfg);
    alarm_t a;
    alarm_reset(&a);
    measurement_t m = {.bpm_x10 = 1840, .pnn_x10 = 500};
    CHECK(alarm_update(&a, &cfg, &m, false) == 0U);
    cfg.alarms_enabled = 1U;
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_HIGH) == 0U);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_HIGH) == 0U);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_HIGH) != 0U);
    alarm_silence(&a, 0U);
    CHECK(!alarm_beep(&a, 100U));
    CHECK(alarm_beep(&a, 60000U));
    m.bpm_x10 = 1790;
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_HIGH) != 0U);
    m.bpm_x10 = 1780;
    (void)alarm_update(&a, &cfg, &m, false);
    (void)alarm_update(&a, &cfg, &m, false);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_HIGH) == 0U);
    m.pnn_x10 = 900;
    (void)alarm_update(&a, &cfg, &m, false);
    (void)alarm_update(&a, &cfg, &m, false);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_PNN_HIGH) != 0U);
    m.pnn_x10 = VALUE_INVALID;
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_PNN_HIGH) == 0U);
    CHECK((alarm_update(&a, &cfg, &m, true) & AF_FAULT) != 0U);
    alarm_reset(&a);
    m.bpm_x10 = 370;
    m.pnn_x10 = 100;
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_NEAR) != 0U);
    (void)alarm_update(&a, &cfg, &m, false);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_LOW) == 0U);
    m.bpm_x10 = 360;
    (void)alarm_update(&a, &cfg, &m, false);
    (void)alarm_update(&a, &cfg, &m, false);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_HR_LOW) != 0U);
    alarm_silence(&a, 123U);
    m.pnn_x10 = 40;
    (void)alarm_update(&a, &cfg, &m, false);
    (void)alarm_update(&a, &cfg, &m, false);
    CHECK((alarm_update(&a, &cfg, &m, false) & AF_PNN_LOW) != 0U);
    CHECK(alarm_beep(&a, 1000U));
    m.bpm_x10 = VALUE_INVALID;
    m.pnn_x10 = VALUE_INVALID;
    CHECK((alarm_update(&a, &cfg, &m, false) & 15U) == 0U);
    puts("PASS alarms: explicit enable, margin, persistence, hysteresis, "
         "silence, invalid data");
}
static void test_auth(void)
{
    auth_t a;
    auth_reset(&a);
    CHECK(auth_verify("titans-demo"));
    CHECK(!auth_verify("wrong"));
    CHECK(!auth_login(&a, "wrong", 10));
    CHECK(!auth_login(&a, "wrong", 20));
    CHECK(!auth_login(&a, "wrong", 30));
    CHECK(auth_locked(&a, 40));
    CHECK(!auth_login(&a, "titans-demo", 40));
    CHECK(auth_login(&a, "titans-demo", 30031));
    CHECK(a.authorized);
    auth_check_timeout(&a, 330032, true);
    CHECK(a.authorized);
    auth_check_timeout(&a, 330032, false);
    CHECK(!a.authorized);
    puts("PASS salted SHA-256 verifier, lockout and timeout");
}
static void test_session_policy(void)
{
    CHECK(session_idle_ready(STATE_IDLE, false));
    CHECK(!session_idle_ready(STATE_IDLE, true));
    CHECK(!session_idle_ready(STATE_CONFIG, false));
    CHECK(!session_idle_ready(STATE_ACTIVE, false));
    CHECK(session_config_allowed(STATE_CONFIG, false));
    CHECK(!session_config_allowed(STATE_ACTIVE, false));
    CHECK(!session_config_allowed(STATE_IDLE, true));
    CHECK(!session_log_due(0U, 5U, 0U, 3U, false, false));
    CHECK(!session_log_due(1U, 5U, 0U, 3U, false, false));
    CHECK(session_log_due(5U, 5U, 0U, 3U, false, false));
    CHECK(session_log_due(10U, 5U, 2U, 3U, false, false));
    CHECK(!session_log_due(15U, 5U, 3U, 3U, false, false));
    CHECK(session_log_due(100U, 1U, 0U, 0U, false, false));
    CHECK(!session_log_due(100U, 1U, 0U, 0U, true, false));
    CHECK(!session_log_due(100U, 1U, 0U, 0U, false, true));
    CHECK(!session_log_due(100U, 0U, 0U, 0U, false, false));
    puts("PASS FSM configuration/start guards and logging count/interval "
         "policy");
}
int main(void)
{
#ifdef USE_UNITY
    UNITY_BEGIN();
    RUN_TEST(test_settings);
    RUN_TEST(test_metrics);
    RUN_TEST(test_signal);
    RUN_TEST(test_records);
    RUN_TEST(test_alarm);
    RUN_TEST(test_auth);
    RUN_TEST(test_session_policy);
    return UNITY_END();
#else
    test_settings();
    test_metrics();
    test_signal();
    test_records();
    test_alarm();
    test_auth();
    test_session_policy();
    printf("PASS: %u checks\n", checks);
    return 0;
#endif
}
