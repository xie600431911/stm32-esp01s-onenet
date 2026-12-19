#include "stm32f10x.h"                  // Device header
#include "ESP8266.h"
#include "Delay.h"
#include <string.h>

/*
 * ESP-01S 通过 USART2 与 STM32 通信
 *   PA2 -> USART2_TX -> ESP-01S 的 RX
 *   PA3 -> USART2_RX <- ESP-01S 的 TX
 * 波特率 115200，8N1
 */

#define ESP_RX_BUF_SIZE		640			//接收缓冲区大小

static char ESP_RxBuffer[ESP_RX_BUF_SIZE];	//接收缓冲区（中断里逐个字节追加）
static volatile uint16_t ESP_RxLength = 0;	//当前收到的字节数

/**
  * 函    数：串口2初始化
  */
void ESP_Init(void)
{
	/*开启时钟*/
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
	
	/*GPIO配置：PA2 复用推挽输出（TX），PA3 上拉输入（RX）*/
	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3;
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	
	/*USART2配置*/
	USART_InitTypeDef USART_InitStructure;
	USART_InitStructure.USART_BaudRate = 115200;
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
	USART_InitStructure.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
	USART_InitStructure.USART_Parity = USART_Parity_No;
	USART_InitStructure.USART_StopBits = USART_StopBits_1;
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;
	USART_Init(USART2, &USART_InitStructure);
	
	/*开启接收中断*/
	USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);
	
	/*NVIC中断配置*/
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
	NVIC_InitTypeDef NVIC_InitStructure;
	NVIC_InitStructure.NVIC_IRQChannel = USART2_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
	NVIC_Init(&NVIC_InitStructure);
	
	/*使能USART2*/
	USART_Cmd(USART2, ENABLE);
	ESP_ClearRx();
}

/**
  * 函    数：清空接收缓冲区（发每条指令前调用）
  */
void ESP_ClearRx(void)
{
	__disable_irq();
	ESP_RxLength = 0;
	ESP_RxBuffer[0] = '\0';
	__enable_irq();
}

/**
  * 函    数：安全复制当前接收缓冲区内容到调用者缓冲区
  * 参    数：Dst 目标缓冲区，DstSize 目标缓冲区大小
  * 返 回 值：复制到的字节数
  */
uint16_t ESP_GetRx(char *Dst, uint16_t DstSize)
{
	uint16_t Length;
	__disable_irq();
	Length = ESP_RxLength;
	if (Length > DstSize - 1) Length = DstSize - 1;
	memcpy(Dst, ESP_RxBuffer, Length);
	Dst[Length] = '\0';
	__enable_irq();
	return Length;
}

/**
  * 函    数：发送一个字节
  */
static void ESP_SendByte(uint8_t Byte)
{
	USART_SendData(USART2, Byte);
	while (USART_GetFlagStatus(USART2, USART_FLAG_TXE) == RESET);
}

/**
  * 函    数：发送字符串（以 '\0' 结尾）
  */
void ESP_SendString(const char *String)
{
	while (*String != '\0')
	{
		ESP_SendByte((uint8_t)*String);
		String ++;
	}
}

/**
  * 函    数：发送指定长度的原始字节（用于 MQTTPUBRAW 的 JSON 正文）
  */
void ESP_SendBytes(const uint8_t *Data, uint16_t Length)
{
	uint16_t i;
	for (i = 0; i < Length; i ++)
	{
		ESP_SendByte(Data[i]);
	}
}

/**
  * 函    数：检查接收缓冲区中是否出现指定字符串
  */
static uint8_t ESP_RxContains(const char *Text)
{
	uint8_t Found;
	__disable_irq();							//读缓冲时短暂关中断，避免和中断写入冲突
	Found = (strstr(ESP_RxBuffer, Text) != 0) ? 1 : 0;
	__enable_irq();
	return Found;
}

/**
  * 函    数：等待模块返回指定字符串
  * 参    数：Expect 期望出现的关键字，如 "OK"、">"、"+MQTTPUB:OK"
  * 参    数：Error 出错关键字，如 "ERROR"、"FAIL"；不需要则传 0
  * 参    数：TimeoutMs 超时时间（毫秒）
  * 返 回 值：1=等到 Expect，2=等到 Error，0=超时
  */
uint8_t ESP_WaitFor(const char *Expect, const char *Error, uint16_t TimeoutMs)
{
	uint16_t i;
	for (i = 0; i < TimeoutMs; i ++)
	{
		if (Expect != 0 && ESP_RxContains(Expect)) return 1;
		if (Error != 0 && ESP_RxContains(Error)) return 2;
		Delay_ms(1);
	}
	return 0;
}

/**
  * 函    数：USART2 接收中断
  * 说    明：ESP-01S 回显和应答的每个字节都存进 ESP_RxBuffer
  */
void USART2_IRQHandler(void)
{
	if (USART_GetITStatus(USART2, USART_IT_RXNE) != RESET)
	{
		uint8_t Data = (uint8_t)USART_ReceiveData(USART2);
		if (ESP_RxLength < ESP_RX_BUF_SIZE - 1)
		{
			ESP_RxBuffer[ESP_RxLength] = (char)Data;
			ESP_RxLength ++;
			ESP_RxBuffer[ESP_RxLength] = '\0';
		}
	}
}
