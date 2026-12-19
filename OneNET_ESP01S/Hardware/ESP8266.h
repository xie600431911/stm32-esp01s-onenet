#ifndef __ESP8266_H
#define __ESP8266_H

#include <stdint.h>

void ESP_Init(void);
void ESP_ClearRx(void);
uint16_t ESP_GetRx(char *Dst, uint16_t DstSize);
void ESP_SendString(const char *String);
void ESP_SendBytes(const uint8_t *Data, uint16_t Length);
uint8_t ESP_WaitFor(const char *Expect, const char *Error, uint16_t TimeoutMs);

#endif
