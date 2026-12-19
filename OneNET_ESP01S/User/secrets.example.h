#ifndef __SECRETS_H
#define __SECRETS_H

/* 复制本文件为 secrets.h，把下面的值换成你自己的（secrets.h 不会被提交）。
 *
 * 说明：
 *  - WIFI_SSID 建议按 UTF-8 字节写（中文热点名用 \x 转义），避免 Keil 编码问题
 *  - MQTT_TOKEN 用“设备密钥”按 OneNET 规则计算，不是设备密钥本身
 *  - 计算脚本与说明见 README 的「第 2 步：OneNET 配置」
 */

#define WIFI_SSID		"你的2.4GHz热点名"
#define WIFI_PASS		"你的热点密码"

#define PRODUCT_ID		"你的产品ID"
#define DEVICE_NAME		"你的设备名"

#define MQTT_TOKEN		"version=2018-10-31&res=products%2F产品ID%2Fdevices%2F设备名&et=过期时间戳&method=sha1&sign=签名"

#endif
