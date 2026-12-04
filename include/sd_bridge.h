#ifndef SD_BRIDGE_H
#define SD_BRIDGE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif
    bool sd_mount(void);
    bool sd_exists(char const * name);
    bool sd_append(char const * name, char const * line);
    bool sd_replace(char const * name, void const * bytes, size_t len);
    bool sd_read_exact(char const * name, void * bytes, size_t len);
    bool sd_open_read(char const * name);
    int sd_read_line(char * line, size_t cap);
    void sd_close_read(void);
    bool sd_list_open(void);
    int sd_list_next(char * name, size_t cap, uint32_t * size);
    void sd_list_close(void);
#ifdef __cplusplus
}
#endif
#endif
