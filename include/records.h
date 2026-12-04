#ifndef RECORDS_H
#define RECORDS_H
#include "app_types.h"
#define RECORD_CSV_HEADER                                                      \
    "device,session,sequence,utc,elapsed_ms,bpm,pnn50,flags,alarm,crc"
bool time_parse_utc(char const * str, uint32_t * epoch);
void time_format_utc(uint32_t epoch, char out[21]);
bool records_csv(record_t const * r, char * out, size_t n);
bool records_json(record_t const * r, char * out, size_t n);
bool records_verify(char const * line, bool json);
void value_format(int16_t value, char out[12]);
#endif
