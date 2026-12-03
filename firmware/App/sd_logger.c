#include "sd_logger.h"
#include <stdio.h>
#include <string.h>

static FATFS s_fs;
static FIL   s_file;
static uint8_t s_ready = 0;

FRESULT SD_Log_Init(void)
{
    FRESULT res = f_mount(&s_fs, "", 1);
    s_ready = (res == FR_OK);
    return res;
}

/* Opens in append mode, writes one line, closes. Safe against yanking power
   mid-run; open/close costs ~10-30 ms so use it for events, not 10 Hz data. */
static FRESULT write_line(const char *prefix, const char *text)
{
    if (!s_ready) return FR_NOT_READY;

    FRESULT res = f_open(&s_file, "log.txt", FA_OPEN_APPEND | FA_WRITE);
    if (res != FR_OK) return res;

    UINT bw;
    uint32_t tick = HAL_GetTick();
    char buf[160];
    int n = snprintf(buf, sizeof buf, "[%lu.%03lu] %s%s\r\n",
                     tick / 1000, tick % 1000, prefix, text);
    if (n > 0) {
        res = f_write(&s_file, buf, (UINT)n, &bw);
        if (res == FR_OK) res = f_sync(&s_file);
    }
    f_close(&s_file);
    return res;
}

FRESULT SD_Log_Event(const char *msg)  { return write_line("EVENT ", msg); }
FRESULT SD_Log_Append(const char *p, const char *l) { return write_line(p, l); }