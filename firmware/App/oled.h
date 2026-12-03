#ifndef OLED_H
#define OLED_H
#include "main.h"

void OLED_Init(I2C_HandleTypeDef *hi2c);
void OLED_Clear(void);
void OLED_PrintLine(uint8_t line, const char *text);  /* line 0..7, pads to 21 chars */
void OLED_Update(void);                               /* push framebuffer (~100 ms @100 kHz) */

#endif