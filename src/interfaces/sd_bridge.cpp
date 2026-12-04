// Only the authorised SD/SPI interface uses Arduino C++ library calls.
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include "sd_bridge.h"
#include <string.h>

static File reader;
static File directory;

bool sd_mount(void)
{
    return SD.begin(SDCARD_SS_PIN);
}
bool sd_exists(char const * name)
{
    return SD.exists(name);
}
bool sd_append(char const * name, char const * line)
{
    File f = SD.open(name, FILE_WRITE);
    if (!f)
    {
        return false;
    }
    size_t len = strlen(line);
    bool ok = f.write((uint8_t const *)line, len) == len &&
              f.write((uint8_t)'\n') == 1U;
    f.flush();
    ok = ok && f.getWriteError() == 0;
    f.close();
    // Read back the appended bytes. This detects logical write failure, not
    // loss of power while the card's internal flash controller is busy.
    if (!ok)
    {
        return false;
    }
    File check = SD.open(name, FILE_READ);
    if (!check || check.size() < len + 1U ||
        !check.seek(check.size() - len - 1U))
    {
        if (check)
        {
            check.close();
        }
        return false;
    }
    for (size_t i = 0U; i < len; ++i)
    {
        if (check.read() != (uint8_t)line[i])
        {
            ok = false;
            break;
        }
    }
    if (ok)
    {
        ok = check.read() == '\n';
    }
    check.close();
    return ok;
}
bool sd_replace(char const * name, void const * bytes, size_t len)
{
    if (SD.exists(name) && !SD.remove(name))
    {
        return false;
    }
    File f = SD.open(name, FILE_WRITE);
    if (!f)
    {
        return false;
    }
    bool ok = f.write((uint8_t const *)bytes, len) == len;
    f.flush();
    ok = ok && f.getWriteError() == 0;
    f.close();
    return ok;
}
bool sd_read_exact(char const * name, void * bytes, size_t len)
{
    File f = SD.open(name, FILE_READ);
    if (!f)
    {
        return false;
    }
    bool ok = f.size() == len && f.read(bytes, len) == (int)len;
    f.close();
    return ok;
}
bool sd_open_read(char const * name)
{
    if (reader)
    {
        reader.close();
    }
    reader = SD.open(name, FILE_READ);
    return (bool)reader && !reader.isDirectory();
}
int sd_read_line(char * line, size_t cap)
{
    if (!reader || cap < 2U)
    {
        return -1;
    }
    size_t n = 0U;
    bool too_long = false;
    while (reader.available())
    {
        int ch = reader.read();
        if (ch < 0)
        {
            return -1;
        }
        if (ch == '\n')
        {
            line[n] = '\0';
            return too_long ? -1 : 1;
        }
        if (ch == '\r')
        {
            continue;
        }
        if (n + 1U < cap)
        {
            line[n++] = (char)ch;
        }
        else
        {
            too_long = true;
        }
    }
    line[n] = '\0';
    return n == 0U && !too_long ? 0 : -1; // incomplete tail
}
void sd_close_read(void)
{
    if (reader)
    {
        reader.close();
    }
}
bool sd_list_open(void)
{
    if (directory)
    {
        directory.close();
    }
    directory = SD.open("/");
    return (bool)directory && directory.isDirectory();
}
int sd_list_next(char * name, size_t cap, uint32_t * size)
{
    if (!directory)
    {
        return -1;
    }
    while (true)
    {
        File f = directory.openNextFile();
        if (!f)
        {
            return 0;
        }
        if (!f.isDirectory())
        {
            size_t n = strlen(f.name());
            if (n >= cap)
            {
                f.close();
                return -1;
            }
            memcpy(name, f.name(), n + 1U);
            *size = f.size();
            f.close();
            return 1;
        }
        f.close();
    }
}
void sd_list_close(void)
{
    if (directory)
    {
        directory.close();
    }
}
