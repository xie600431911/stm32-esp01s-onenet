#include "stm32f10x.h"                  // Device header
#include "Delay.h"
#include "OLED.h"
#include "AD.h"
#include "ESP8266.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

/* ==================== 需要你核对/修改的参数 ==================== */

/* WiFi 与 OneNET 的账号信息放在 secrets.h 里，不提交到仓库。
 * 首次使用：把 User/secrets.example.h 复制为 User/secrets.h 并填自己的值。
 */
#include "secrets.h"

// 属性上报主题
#define TOPIC_POST		"$sys/" PRODUCT_ID "/" DEVICE_NAME "/thing/property/post"

// 平台下发属性设置的主题，以及设备执行后回执的主题
#define TOPIC_SET		"$sys/" PRODUCT_ID "/" DEVICE_NAME "/thing/property/set"
#define TOPIC_SET_REPLY	"$sys/" PRODUCT_ID "/" DEVICE_NAME "/thing/property/set_reply"

// 热敏/光敏模块方向：如果实测发现温度或光照变化方向相反，把对应宏改成 1
#define NTC_ADC_INVERT		0
#define LIGHT_ADC_INVERT	0

/* ============================================================== */

static char Payload[200];		// 上报 JSON 缓冲区
static char RxMsg[320];			// 接收缓冲区副本（解析下发指令用）
static uint8_t LED_On = 0;		// 当前 LED 状态：0=灭，1=亮

/**
  * 函    数：发送一条 AT 指令并等待指定应答
  * 返 回 值：1=等到 Expect，2=等到 Error，0=超时
  */
static uint8_t AT_SendWait(const char *Cmd, const char *Expect, const char *Error, uint16_t TimeoutMs)
{
	ESP_ClearRx();
	ESP_SendString(Cmd);
	return ESP_WaitFor(Expect, Error, TimeoutMs);
}

/**
  * 函    数：依次完成 AT -> CWMODE -> 连 WiFi -> 配 MQTT -> 连 OneNET
  * 返 回 值：0=全部成功，非 0=第几步失败（显示在 OLED 上方便排查）
  */
static uint8_t ESP_NetInit(void)
{
	char Cmd[320];

	OLED_ShowString(1, 1, "Init: AT        ");
	if (AT_SendWait("AT\r\n", "OK", "ERROR", 1000) != 1) return 1;

	OLED_ShowString(1, 1, "Init: WiFi mode ");
	if (AT_SendWait("AT+CWMODE=1\r\n", "OK", "ERROR", 1500) != 1) return 2;

	OLED_ShowString(1, 1, "Init: WiFi join ");
	if (AT_SendWait("AT+CWJAP=\"" WIFI_SSID "\",\"" WIFI_PASS "\"\r\n", "OK", "FAIL", 20000) != 1) return 3;

	OLED_ShowString(1, 1, "Init: MQTT cfg  ");
	sprintf(Cmd, "AT+MQTTUSERCFG=0,1,\"%s\",\"%s\",\"%s\",0,0,\"\"\r\n",
			DEVICE_NAME, PRODUCT_ID, MQTT_TOKEN);
	if (AT_SendWait(Cmd, "OK", "ERROR", 2500) != 1) return 4;

	OLED_ShowString(1, 1, "Init: MQTT conn ");
	if (AT_SendWait("AT+MQTTCONN=0,\"mqtts.heclouds.com\",1883,1\r\n", "OK", "ERROR", 8000) != 1) return 5;

	Delay_ms(1000);				// 给模块留一点时间发 +MQTTCONNECTED

	/* 订阅平台下发属性设置的主题，订阅后平台改 led 时模块会主动吐出 +MQTTSUBRECV */
	OLED_ShowString(1, 1, "Init: MQTT sub  ");
	sprintf(Cmd, "AT+MQTTSUB=0,\"%s\",1\r\n", TOPIC_SET);
	if (AT_SendWait(Cmd, "OK", "ERROR", 3000) != 1) return 6;

	Delay_ms(500);
	return 0;
}

/**
  * 函    数：用 AT+MQTTPUBRAW 发布一条消息
  * 说    明：JSON 里带逗号和引号，不能直接塞进 AT+MQTTPUB，
  *           要先发指令头拿到 '>'，再按声明的长度发原始数据
  */
static uint8_t ESP_Publish(const char *Topic, const char *Data, uint16_t Length)
{
	char Cmd[200];

	sprintf(Cmd, "AT+MQTTPUBRAW=0,\"%s\",%u,0,0\r\n", Topic, (unsigned int)Length);
	ESP_ClearRx();
	ESP_SendString(Cmd);
	if (ESP_WaitFor(">", "ERROR", 2000) != 1) return 1;

	ESP_ClearRx();
	ESP_SendBytes((const uint8_t *)Data, Length);
	if (ESP_WaitFor("+MQTTPUB:OK", "ERROR", 5000) != 1) return 2;

	return 0;
}

/**
  * 函    数：LED 初始化（PB0 推挽输出，低电平开头 = 灭）
  * 接    法：PB0 -> 限流电阻 220Ω~1kΩ -> LED 长脚，LED 短脚 -> GND
  */
static void LED_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_ResetBits(GPIOB, GPIO_Pin_0);
}

/**
  * 函    数：设置 LED 状态
  * 参    数：On 0=灭，1=亮（高电平点亮）
  */
static void LED_Set(uint8_t On)
{
	GPIO_WriteBit(GPIOB, GPIO_Pin_0, On ? Bit_SET : Bit_RESET);
}

/**
  * 函    数：检查并处理平台下发的属性设置指令
  * 说    明：模块收到 property/set 消息后会主动吐出类似：
  *           +MQTTSUBRECV:0,"$sys/.../thing/property/set",52,{"id":"7","version":"1.0","params":{"led":true}}
  *           这里从中解析出 led 的值，控制 PB0，并往 set_reply 发回执
  */
static void ESP_HandleSet(void)
{
	char *p, *led, *idp, *q;
	char Id[24];
	char Reply[80];
	uint8_t On;
	uint16_t n;

	n = ESP_GetRx(RxMsg, sizeof(RxMsg));
	if (n == 0) return;

	p = strstr(RxMsg, "+MQTTSUBRECV:");
	if (p == 0) return;						// 没有收到下行消息

	led = strstr(p, "\"led\":");
	if (led == 0) return;					// 不是 led 属性
	if (strchr(led, '}') == 0) return;		// JSON 还没收完整，下一轮再解析

	led += 6;								// 跳过 "led":
	while (*led == ' ') led ++;
	if (strncmp(led, "true", 4) == 0 || *led == '1') On = 1;
	else if (strncmp(led, "false", 5) == 0 || *led == '0') On = 0;
	else return;

	/* 提取消息 id，回执要带同一个 id */
	strcpy(Id, "0");
	idp = strstr(p, "\"id\":\"");
	if (idp != 0)
	{
		idp += 6;
		q = idp;
		while (*q != '\0' && *q != '"' && (q - idp) < 23) q ++;
		if (*q == '"')
		{
			memcpy(Id, idp, (size_t)(q - idp));
			Id[q - idp] = '\0';
		}
	}

	LED_On = On;
	LED_Set(On);

	ESP_ClearRx();							// 这条下发已处理完，清掉避免重复触发

	/* 向 property/set_reply 发回执，告诉平台命令已执行 */
	sprintf(Reply, "{\"id\":\"%s\",\"code\":200,\"msg\":\"success\"}", Id);
	ESP_Publish(TOPIC_SET_REPLY, Reply, (uint16_t)strlen(Reply));
}

/**
  * 函    数：热敏电阻模块 ADC -> 温度（摄氏度）
  * 说    明：默认按 NTC 10K、B=3950、10K 上拉（10K 电阻在上、NTC 在下）估算，
  *           属于近似算法，不同模块可能有偏差；方向反了把 NTC_ADC_INVERT 改 1
  */
static float ADC_ToTemp(uint16_t Adc)
{
	float R, Tk, Tc;

#if NTC_ADC_INVERT
	Adc = 4095 - Adc;
#endif

	if (Adc < 5) Adc = 5;
	if (Adc > 4090) Adc = 4090;

	R = 10000.0f * (float)Adc / (4095.0f - (float)Adc);
	Tk = 1.0f / (1.0f / 298.15f + logf(R / 10000.0f) / 3950.0f);
	Tc = Tk - 273.15f;

	if (Tc < -40.0f) Tc = -40.0f;		// 限制在物模型范围内
	if (Tc > 80.0f)  Tc = 80.0f;
	return Tc;
}

/**
  * 函    数：光敏电阻模块 ADC -> 光照度（近似，0~999 lx 演示范围）
  * 说    明：不是专业照度计，只是把 ADC 线性映射到 lux；
  *           默认 AO 越亮电压越低（常见模块），方向反了把 LIGHT_ADC_INVERT 改 1
  */
static float ADC_ToLux(uint16_t Adc)
{
	float Lux;

#if LIGHT_ADC_INVERT
	Adc = 4095 - Adc;
#endif

	Lux = (float)(4095 - Adc) * 999.0f / 4095.0f;
	if (Lux < 0.0f) Lux = 0.0f;
	if (Lux > 999.0f) Lux = 999.0f;
	return Lux;
}

/**
  * 函    数：在 OLED 上显示一位小数的浮点数
  */
static void OLED_ShowFloat(uint8_t Line, uint8_t Column, float Value, uint8_t IntWidth)
{
	int32_t v;
	v = (int32_t)(Value * 10.0f);
	if (v < 0)
	{
		OLED_ShowChar(Line, Column, '-');
		Column ++;
		v = -v;
	}
	OLED_ShowNum(Line, Column, (uint32_t)(v / 10), IntWidth);
	OLED_ShowChar(Line, Column + IntWidth, '.');
	OLED_ShowNum(Line, Column + IntWidth + 1, (uint32_t)(v % 10), 1);
}

int main(void)
{
	uint16_t AdcLight, AdcTemp, Len, k;
	float Temp, Lux;
	int16_t Temp10, Lux10;
	uint32_t Id;
	uint8_t Ret;

	/* 初始化 */
	OLED_Init();
	AD_Init();
	LED_Init();
	ESP_Init();
	OLED_ShowString(1, 1, "OneNET ESP-01S  ");

	/* 联网 + 连 OneNET，失败就显示错误码并重试 */
	while (1)
	{
		Ret = ESP_NetInit();
		if (Ret == 0) break;

		sprintf(Payload, "Init fail: %u   ", (unsigned int)Ret);
		OLED_ShowString(2, 1, Payload);
		Delay_ms(3000);
	}

	OLED_ShowString(1, 1, "NET:OK  Pub:--  ");
	Id = 1;

	while (1)
	{
		/* 0. 先处理平台可能下发的控制指令（比如设置 led） */
		ESP_HandleSet();

		/* 1. 读两路传感器 */
		AdcLight = AD_GetValue(ADC_Channel_0);	// PA0 光敏 AO
		AdcTemp  = AD_GetValue(ADC_Channel_1);	// PA1 热敏 AO

		Temp = ADC_ToTemp(AdcTemp);
		Lux  = ADC_ToLux(AdcLight);

		/* 2. 拼 OneJSON（用整数拼小数，避免 printf 浮点格式问题） */
		Temp10 = (int16_t)(Temp * 10.0f);
		Lux10  = (int16_t)(Lux * 10.0f);

		sprintf(Payload,
			"{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":"
			"{\"CurrentTemperature\":{\"value\":%d.%d},"
			"\"LightLux\":{\"value\":%d.%d},"
			"\"led\":{\"value\":%s}}}",
			(unsigned long)Id,
			Temp10 / 10, (Temp10 % 10 >= 0) ? (Temp10 % 10) : -(Temp10 % 10),
			Lux10 / 10,  (Lux10 % 10 >= 0)  ? (Lux10 % 10)  : -(Lux10 % 10),
			LED_On ? "true" : "false");

		Len = (uint16_t)strlen(Payload);

		/* 3. 用 MQTTPUBRAW 上报 */
		Ret = ESP_Publish(TOPIC_POST, Payload, Len);

		/* 4. OLED 上显示当前状态与数据，方便没电脑时排查 */
		if (Ret == 0)
			OLED_ShowString(1, 1, "NET:OK  Pub:OK  ");
		else
			OLED_ShowString(1, 1, "NET:OK  Pub:FAIL");

		OLED_ShowString(2, 1, "Temp:           ");
		OLED_ShowFloat(2, 6, Temp, 2);
		OLED_ShowChar(2, 11, 'C');

		OLED_ShowString(3, 1, "Lux:            ");
		OLED_ShowFloat(3, 5, Lux, 3);
		OLED_ShowString(3, 11, "lx");

		sprintf(Payload, "A0:%4u A1:%4u ", (unsigned int)AdcLight, (unsigned int)AdcTemp);
		OLED_ShowString(4, 1, Payload);

		Id ++;

		/* 5. 等待下一次上报的 5 秒里，每 20ms 查一次有没有平台下发的指令 */
		for (k = 0; k < 250; k ++)
		{
			ESP_HandleSet();
			Delay_ms(20);
		}
	}
}
