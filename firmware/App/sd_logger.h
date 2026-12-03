#ifndef SD_LOGGER_H
#define SD_LOGGER_H
#include "main.h"
#include "ff.h"

FRESULT SD_Log_Init(void);
FRESULT SD_Log_Event(const char *msg);
FRESULT SD_Log_Append(const char *prefix, const char *line);

#endif