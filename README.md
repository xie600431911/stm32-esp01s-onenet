# STM32 + ESP-01S + OneNET 环境监测与 LED 远程控制

用 **STM32F103C8T6** 采集光敏、热敏电阻的模拟量，通过跑 **AT 固件的 ESP-01S** 走 MQTT，把温度和光照上报到&#x20;**&#x20;OneNET 物联网开放平台**，再用一个单文件网页每 5 秒轮询 OneNET 北向 API，实时查看数据和趋势；同时在网页上点「开灯 / 关灯」按钮，经平台下发 `led` 属性、远程控制面包板 LED，完整跑通上行 + 下行两条链路。

硬件很常见、功能也不复杂，这个仓库真正想留下的是：**一条 2024 年后仍可用的“新版 OneNET + AT 固件 + OneJSON”完整链路，以及踩过的坑**。

```mermaid
flowchart LR
    A["光敏电阻 AO → PA0<br/>热敏电阻 AO → PA1"] --> B["STM32F103C8T6<br/>ADC 采集 + 拼 OneJSON"]
    B -- "USART2 · AT 指令 115200" --> C["ESP-01S<br/>1471 号 MQTT AT 固件 2.2.0"]
    C -- "2.4GHz WiFi · MQTT 1883" --> D["OneNET 物联网开放平台<br/>物模型 CurrentTemperature / LightLux / led"]
    D -- "HTTPS 查询设备属性" --> E["onenet_web 网页<br/>每 5 秒刷新 + 开关灯按钮"]
    E -- "HTTPS 下发 set-device-property" --> D
    D -- "MQTT 下发 property/set" --> C
    C -- "USART2 回传 +MQTTSUBRECV" --> B
    B -- "PB0 高/低电平 + set_reply" --> F["面包板 LED 亮 / 灭"]
```

## 功能

- STM32 每 5 秒通过 ADC 读取光敏电阻（PA0）与热敏电阻（PA1）
- 热敏用 NTC 分压 + Beta 方程估算温度；光敏 ADC 线性映射为光照度（演示级近似）
- ESP-01S 上电自动完成：`AT` → `AT+CWMODE=1` → 连 WiFi → 配 MQTT → 连 OneNET，失败时 OLED 显示错误码并 3 秒后重试
- 用 `AT+MQTTPUBRAW` 上报 OneJSON 到 `$sys/{产品ID}/{设备名}/thing/property/post`，每轮递增消息 `id`
- OLED 同时显示联网状态、上报结果、温湿度/光照、两路原始 ADC，方便脱离电脑排查
- 订阅 `$sys/{产品ID}/{设备名}/thing/property/set`，解析平台下发的 `led` 属性，控制 **PB0** 外接 LED，并向 `set_reply` 回执；每轮上报的 JSON 里也带有当前 `led` 状态
- 网页版读取 OneNET 属性接口，显示最新值、上报时间、数据新鲜度（超过 15 秒未更新会变黄）和最近约 40 个点的趋势折线
- 网页上带「开灯 / 关灯」按钮：调用 `POST /thingmodel/set-device-property` 写入 `led`，并显示当前 LED 状态（亮/灭）与下发结果
- 所有账号信息集中在两个被 `.gitignore` 忽略的本地文件里：`secrets.h` 和 `config.js`

## 硬件与接线

### 物料

| 元件                   | 说明                                                   |
| -------------------- | ---------------------------------------------------- |
| STM32F103C8T6 最小系统板  | 江协科技（江科大）STM32 入门套件                                  |
| ESP-01S 模组           | 内部 ESP8266EX + 1MB（8Mbit）Flash，需烧录 1471 号 MQTT AT 固件 |
| 光敏电阻传感器模块            | 使用 AO 模拟输出                                           |
| 热敏电阻传感器模块            | 使用 AO 模拟输出，NTC 10K / B=3950 估算                       |
| OLED 0.96 寸（4 针 I2C） | 显示运行状态与数据                                            |
| LED（面包板外接）           | 串 220Ω~1kΩ 限流电阻接 PB0，高电平点亮                           |
| USB-TTL（CH340）       | 仅用于给 ESP-01S 刷固件、手动调 AT 指令                           |
| ST-LINK              | 给 STM32 下载程序                                         |

### 接线

接线前先记住两条总原则：

- 所有模块统一用 **3.3V** 供电，**所有 GND 连在一起（共地）**
- ESP-01S **严禁接 5V**

#### ① 光敏电阻模块 → PA0

| 光敏模块引脚 | 接到                | 说明           |
| ------ | ----------------- | ------------ |
| AO     | **PA0**（ADC1_IN0） | 模拟量输出，采集光照   |
| VCC    | 3.3V              |              |
| GND    | GND               |              |
| DO     | 不接                | 只用模拟量，数字输出不用 |

#### ② 热敏电阻模块 → PA1

| 热敏模块引脚 | 接到                | 说明           |
| ------ | ----------------- | ------------ |
| AO     | **PA1**（ADC1_IN1） | 模拟量输出，采集温度   |
| VCC    | 3.3V              |              |
| GND    | GND               |              |
| DO     | 不接                | 只用模拟量，数字输出不用 |

#### ③ OLED 显示屏 → PB8 、PB9

| OLED 引脚 | 接到      | 说明     |
| ------- | ------- | ------ |
| SCL     | **PB8** | I2C 时钟 |
| SDA     | **PB9** | I2C 数据 |
| VCC     | 3.3V    |        |
| GND     | GND     |        |

#### ④ ESP-01S → PA2 、 PA3（USART2）

| ESP-01S 引脚 | 接到                 | 说明                    |
| ---------- | ------------------ | --------------------- |
| VCC        | **3.3V**           | 不能接 5V                |
| GND        | GND                | 与 STM32 共地            |
| TX         | **PA3**（USART2_RX） | 交叉连接                  |
| RX         | **PA2**（USART2_TX） | 交叉连接                  |
| EN         | 3.3V               | 拉高使能                  |
| IO0 / RST  | 悬空                 | IO0 接地会进入下载模式，运行时必须悬空 |

> 别接成 PA9/PA10：那是 USART1，本工程用的是 USART2（PA2/PA3）。

#### ⑤ ST-LINK 下载器 → SWD 接口

| ST-LINK | 接到            |
| ------- | ------------- |
| SWDIO   | STM32 的 SWDIO |
| SWCLK   | STM32 的 SWCLK |
| GND     | GND           |

#### ⑥ LED（面包板外接）→ PB0

| LED 支路     | 连接到                        | 说明             |
| ---------- | -------------------------- | -------------- |
| PB0        | 220Ω~1kΩ 限流电阻 → LED 长脚（正极） | 高电平点亮          |
| LED 短脚（负极） | GND                        |                |
| 提醒         | 不要直接接 PB0 和 GND 而不串电阻      | 限流电阻保护 LED 和引脚 |

> 供电提醒：ESP-01S 发射瞬间峰值电流约 300mA，STM32 板载 3.3V LDO 可能带不动，表现为连 WiFi 时反复重启。可在 ESP 的 VCC–GND 之间并一个 100µF 电容，或改用独立 3.3V 电源（必须与 STM32 共地）。

## 软件环境与固件

| 项目         | 版本 / 说明                                                                                                                                                                                                              |
| ---------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 编译         | Keil MDK 5（Arm Compiler 5），STM32F10x 标准外设库                                                                                                                                                                           |
| ESP-01S 固件 | 安信可 **1471 号「MQTT 透传 AT 固件 V2.2.0」**（1MB Flash 版）。实测 `AT+GMR`：AT 2.3.0.0-dev / SDK 3.4-22 / Bin 2.2.0(ESP8266_1MB)                                                                                                   |
| 烧录 ESP 固件  | 乐鑫 Flash Download Tool（ESP8266 DownloadTool）（[Flash 下载工具用户指南 - ESP32 - — ESP 测试工具 latest 文档](https://docs.espressif.com/projects/esp-test-tools/zh_CN/latest/esp32/production_stage/tools/flash_download_tool.html)） |
| OneNET     | 物联网开放平台 `open.iot.10086.cn`，MQTT + OneJson + 物模型                                                                                                                                                                     |
| 查看端        | 任意现代浏览器，直接打开 `onenet_web/index.html`                                                                                                                                                                                 |

## 目录结构

```
.
├── OneNET_ESP01S/            Keil 工程（STM32 端）
│   ├── User/
│   │   ├── main.c            采集、联网、LED 控制、拼 JSON、上报主逻辑
│   │   └── secrets.example.h 配置模板（复制为 secrets.h 使用）
│   ├── Hardware/
│   │   ├── ESP8266.c/.h      USART2 中断接收 + AT 指令等待状态机 + ESP_GetRx
│   │   └── AD.c/.h           双通道 ADC 读取
│   ├── System/、Library/、Start/   ST 标准库与江科大基础文件
│   └── Project.uvprojx       Keil 工程文件
├── onenet_web/
│   ├── index.html            单文件查看网页（读 config.js）
│   └── config.example.js     配置模板（复制为 config.js 使用）
├── screenshots/              截图（onenet-create-product-category.png：创建产品选品类示例）
├── .gitignore
├── LICENSE                   MIT
└── THIRD_PARTY_NOTICES.md    第三方组件与出处说明
```

## 快速开始

### 第 1 步：给 ESP-01S 刷 1471 号 MQTT AT 固件

1. 在安信可官方文档站（`docs.ai-thinker.com`）的 ESP8266 固件汇总里，下载 **<u>1471</u> 号「MQTT 透传 AT 固件 V2.2.0」**，解压得到约 1MB 的 `ESP8266-AT_MQTT-1M.bin`。
   - 不要选 1112 号：它是 4MB 版本，且串口改到了 GPIO13/15，ESP-01S 按常规 TX/RX 接线会无法通信。（[安信可文档中心](https://docs.ai-thinker.com/esp8266/)）
2. 接线进入**下载模式**：ESP 的 VCC→3.3V、GND→GND、EN→3.3V、**IO0→GND**，TX/RX 交叉接 USB-TTL。**先断电接线，再上电**。
3. 打开 Flash Download Tool → ESP8266 DownloadTool，选择 COM 口、115200，配置：
   - CrystalFreq **26MHz**、SPI Speed **40MHz**、SPI Mode **DIO**、Flash Size **8Mbit**
   - 固件路径选该 bin，地址 **`0x000000`**，点 START 等 FINISH
   - 若烧完不启动，把 SPI Mode 改成 **DOUT** 重刷
4. 断电，**拔掉 IO0 的接地线**，重新上电。打开串口助手，设置 115200、8N1、无流控，切到**文本模式**，发送 `AT+GMR`（输入框只写这 5 个字符，并勾选「发送新行 / 加回车换行」，即结尾带 CRLF；若串口助手没有「发送新行」选项，改用 HEX 模式发送字节 `41 54 2B 47 4D 52 0D 0A`），应看到 `AT version:...`、`Bin version:2.2.0(ESP8266_1MB)` 和 `OK`。
5. 继续发 `AT+MQTTUSERCFG=0,1,"test","u","p",0,0,""`，返回 `OK` 说明 MQTT 指令存在，固件烧录成功。

### 第 2 步：OneNET 配置

1. 注册登录 OneNET，完成个人实名认证。
2. 创建产品。各字段按下表选，**最关键的是「选择智能化方式」要选「设备接入」**：
   | 字段      | 选什么                                            |
   | ------- | ---------------------------------------------- |
   | 产品品类    | 按需选择，图中示例为 `智慧农业 → 种植养殖 → 环境监测`（品类不影响后面控制 LED） |
   | 选择智能化方式 | **设备接入**（⚠️ 不要选「产品智能化」）                        |
   | 节点类型    | 直连设备                                           |
   | 接入协议    | MQTT                                           |
   | 数据协议    | OneJson                                        |
   | 联网方式    | Wi-Fi                                          |
   | 开发方案    | **自定义方案**                                      |
   ![OneNET 创建产品：在「选择产品品类」里选品类（示例：智慧农业 → 种植养殖 → 环境监测）](screenshots/onenet-create-product-category.png)
   > ⚠️ **必须选「设备接入」+「自定义方案」。** 如果选成「产品智能化」或「标准方案」，物模型会按品类预置成标准功能点，物模型页只有「添加系统功能点 / 添加标准功能点」，**没有「+ 添加自定义功能点」**，`led`（开灯/关灯）就加不进去，网页上也没法远程控制 LED。
3. 进入新产品的「产品开发 → 物模型」，点「**+ 添加自定义功能点**」（温度和光照可以直接添加，led需要自己添加）：

| 功能     | 标识符   | 类型   | 单位 / 读写         |
| ------ | ----- | ---- | --------------- |
| LED 开关 | `led` | bool | 无，**读写**（不能选只读） |

1. 进入「设备接入管理 → 设备管理」添加设备，设备名例如 `my_device`，所属产品选刚建的产品，记下 **设备密钥（DeviceKey）**。
2. 用设备密钥按 OneNET Token 规则生成 MQTT 密码（`et` 为过期时间戳，到期重新生成即可）：（这步可交给ai）

```python
import base64, hashlib, hmac, time
from urllib.parse import quote

key = base64.b64decode("你的设备密钥")        # 设备详情页中的 DeviceKey
pid = "你的产品ID"
dev = "你的设备名"
et = str(int(time.time()) + 365 * 86400)      # 有效期 1 年
version, method = "2018-10-31", "sha1"
res = f"products/{pid}/devices/{dev}"
org = f"{et}\n{method}\n{res}\n{version}"
sign = base64.b64encode(hmac.new(key, org.encode(), hashlib.sha1).digest()).decode()
token = f"version={version}&res={quote(res, safe='')}&et={et}&method={method}&sign={quote(sign, safe='')}"
print(token)
```

### 第 3 步：填本地配置

```text
复制 OneNET_ESP01S/User/secrets.example.h  →  OneNET_ESP01S/User/secrets.h
复制 onenet_web/config.example.js           →  onenet_web/config.js
```

- `secrets.h`：填 WiFi 名称（2.4GHz）、WiFi 密码、产品 ID、设备名、MQTT Token。
  - 中文热点名建议写成 UTF-8 转义字节（如 `"你的热点"` 的每个字节写作 `\xE4\xBD\xA0...`），避免 Keil 编码问题。
- `config.js`：填产品 ID、设备名、设备级 Token（与上一步同一个 Token 即可查询属性）。

这两个文件已经在 `.gitignore` 中，不会被提交。

### 第 4 步：编译并下载 STM32

1. 用 Keil 打开 `OneNET_ESP01S/Project.uvprojx`。
2. Options for Target → Debug 选择 **ST-Link Debugger**，Settings 里 Port 选 SW；Utilities 里也选 ST-Link，并勾选 Update Target before Debugging。
3. Rebuild（0 Error）→ Download。
4. 按下复位，OLED 依次显示：

```
Init: AT
Init: WiFi mode
Init: WiFi join
Init: MQTT cfg
Init: MQTT conn
Init: MQTT sub
```

成功后进入主循环，每 5 秒刷新一次：

```
NET:OK  Pub:OK
Temp: 25.6 C
Lux: 123.5 lx
A0:2048 A1:1500
```


`Init fail: n` 对应：1=AT 无应答、2=CWMODE、3=连 WiFi、4=MQTT 配置、5=MQTT 连接、6=订阅 property/set。

### 第 5 步：打开网页查看

直接双击 `onenet_web/index.html` 即可，页面每 5 秒调用一次：

```
GET https://iot-api.heclouds.com/thingmodel/query-device-property?product_id=...&device_name=...
Header: Authorization: <设备级 Token>
```

- 绿色 `设备在线 · 数据实时`：最近 15 秒内有新上报
- 黄色 `数据已 N 秒未更新`：设备断电/热点关闭/上报失败
- 红色 `读取失败`：网络或 Token 问题，页面底部会给出原因
- 中间「LED 远程开关」卡片显示 `当前：亮 / 灭`，点「开灯 / 关灯」下发，提示文字会显示发送结果或失败原因

### 第 6 步：远程开关 LED

1. 按接线 ⑥ 把 LED 接在 **PB0** 和 GND 之间（串限流电阻）。
2. 方式 A（网页）：直接在第 5 步打开的网页里点 **开灯 / 关灯**。页面会 `POST https://iot-api.heclouds.com/thingmodel/set-device-property`，请求体带 `product_id`、`device_name` 和 `params: { led: true/false }`。
3. 方式 B（平台控制台）：打开 OneNET 控制台 → 你的产品 → 你的设备 → **设备调试 / 属性设置** → 找到 `led`，设为 `true`（开灯）或 `false`（关灯）并下发。
4. 板子上的 LED 应立即亮/灭；平台会收到 `set_reply` 回执 `code:200`，下一次上报的 JSON 里 `led` 值也会同步。
5. 若页面提示 `控制失败：属性设置失败:设备不在线（code=10411）`：说明设备当前没连上 OneNET（检查 OLED 联网状态、热点、供电），不是按钮或 Token 的问题；等设备在线后再点即可。

> 注意：此时 ESP-01S 接在 STM32 上，电脑串口助手看不到 `+MQTTSUBRECV`，这是正常的，命令由 STM32 的 USART2 接收并解析。

## 物模型与数据格式

上报 JSON（`params` 的 key 必须与物模型标识符完全一致）：

```json
{
  "id": "1",
  "version": "1.0",
  "params": {
    "CurrentTemperature": { "value": 25.6 },
    "LightLux": { "value": 123.5 },
    "led": { "value": false }
  }
}
```

平台下发开关灯时，ESP-01S 会收到：

```json
{"id":"7","version":"1.0","params":{"led":true}}
```

设备解析后控制 PB0，并向 `set_reply` 回执：

```json
{"id":"7","code":200,"msg":"success"}
```

MQTT 主题：

| 方向      | 主题                                            | 本项目                     |
| ------- | --------------------------------------------- | ----------------------- |
| 设备 → 平台 | `$sys/{产品ID}/{设备名}/thing/property/post`       | 上报温度、光照、led 状态          |
| 平台回执    | `$sys/{产品ID}/{设备名}/thing/property/post/reply` | 平台返回 `code:200`         |
| 平台 → 设备 | `$sys/{产品ID}/{设备名}/thing/property/set`        | 已订阅，接收 `led:true/false` |
| 设备回执    | `$sys/{产品ID}/{设备名}/thing/property/set_reply`  | 执行后返回 `code:200`        |

## AT 指令链路

> 这一节说明的是 **STM32 固件上电后自动做了什么**，不需要你手动逐条敲。手动用串口助手只做两件事：刷完固件后发 `AT+GMR` 核对版本（可选再发一条 `AT+MQTTUSERCFG=...` 确认 MQTT 指令存在）。
> 烧录 STM32 后，`main.c` 的 `ESP_NetInit()` 会通过 USART2 自动依次发送下面这些指令，OLED 第一行的 `Init: AT` → `WiFi mode` → `WiFi join` → `MQTT cfg` → `MQTT conn` → `MQTT sub` 就是每一步的进度；之后主循环每 5 秒用 `AT+MQTTPUBRAW` 上报一次。

```text
AT
AT+CWMODE=1
AT+CWJAP="{ssid}","{password}"
AT+MQTTUSERCFG=0,1,"{设备名}","{产品ID}","{Token}",0,0,""
AT+MQTTCONN=0,"mqtts.heclouds.com",1883,1
AT+MQTTSUB=0,"$sys/{产品ID}/{设备名}/thing/property/set",1
```

上报（JSON 必须用 RAW 方式，先拿 `>` 提示符，再按长度发送正文字节）：

```text
AT+MQTTPUBRAW=0,"$sys/{产品ID}/{设备名}/thing/property/post",{len},0,0
等待模块返回 ">"
发送 {len} 字节 JSON
等待 "+MQTTPUB:OK"
```

## 踩坑记录

> 以下都是这次做下来**实际遇到过**的坑，不是通用清单；相关的前置注意事项已分别写在接线、第 2 步和已知局限里。

| #  | 现象 | 原因与解决 |
| -- | ---- | ---------- |
| 1 | 串口助手发 `AT` 回 `ERROR` 或乱码 | 串口助手停在 HEX 模式里发了明文；或换行只发了 LF、引号用了中文全角。AT 指令必须以 **CRLF（`0D 0A`）** 结尾：切回文本模式并勾「发送新行」，或 HEX 模式发 `41 54 0D 0A` 验证；引号用英文半角 |
| 2 | `AT` 能通，但 MQTT 相关指令总回 `ERROR` | 模块原固件是 AT 1.7.4.0（SDK 3.0.5-dev），未编入 MQTT AT 指令（`AT+MQTTUSERCFG=?` 也可能只是不支持 `=?` 查询）。刷安信可 **1471 号 1MB MQTT AT 固件 2.2.0** 后正常；1112 号是 4MB 且改了 TX/RX 引脚，ESP-01S 不能用 |
| 3 | `AT+MQTTPUB` 发 OneJSON 回 `ERROR` | JSON 里的逗号、引号会被 AT 参数解析器切碎。改用 `AT+MQTTPUBRAW`：先发指令头等 `>`，再按声明的字节长度原文发送，等 `+MQTTPUB:OK` |
| 4 | 物模型页**没有「+ 添加自定义功能点」**，加不了 `led` | 创建产品时选成了「产品智能化」+ 标准方案，物模型被按品类固定为环境监测标准功能点（工具栏只有「添加系统功能点 / 添加标准功能点」）。新建 **设备接入 + 自定义方案** 的产品，物模型用「+ 添加自定义功能点」建 `CurrentTemperature`(float) / `LightLux`(double) / `led`(bool，**读写**) |
| 5 | LED 想接 PA0，发现和光敏冲突 | 光敏 AO 已占用 PA0（ADC_Channel_0）。LED 改接 **PB0**（推挽输出，串 220Ω~1kΩ 到 GND，高电平点亮） |
| 6 | 新设备 Token 被拒，提示设备不存在 | Token 里的 `products/{产品ID}/devices/{设备名}` 必须和平台里创建的设备名一字不差；建完设备后回平台核对拼写（大小写、是否多个字母/下划线），任一不符都会被判设备不存在 |
| 7 | OneNET 一直离线、设备从未激活 | ① **忘了开手机热点**（热点要开着且是 2.4GHz；ESP 初始化只跑一次，热点中途打开要按 STM32 复位重来）；② ESP-01S **一根接线断了**，OLED 停在 `Init: AT` + `Init fail: 1`（第 1 步 AT 无应答）→ 查 IO0 悬空、EN→3.3V、VCC/GND、PA2→ESP RX / PA3←ESP TX。重接后走到 `NET:OK Pub:OK`，平台即在线 |

> 提示：遇到异常先别凭现象下结论（例如 `AT+MQTTUSERCFG=?` 回 `ERROR` 不等于固件没有 MQTT），用合法参数实测、或看 OLED 停在 `Init: ...` 哪一行，定位最快。

## 已知局限

- 光照度是把 ADC 线性映射到 0~999 lx 的**演示级近似**，不是照度计；热敏按标称 NTC 10K、B=3950 估算，未逐模块标定，读数仅供趋势参考
- 网页每 5 秒轮询一次，显示延迟最坏约为“上报周期 + 轮询周期”；需要实时推送可改用 WebSocket
- 网页中的 Token 为明文，仅适合本地学习；若要公开部署，应把 Token 移到后端
- 运行期间若 MQTT 断线，OLED 会显示 `Pub:FAIL`，程序不会自动重连，需断电重启（后续可加入检测断线并重新 `ESP_NetInit()`）
- 网页的「开灯 / 关灯」直接由浏览器调 OneNET 北向接口（`set-device-property`），要求设备在线，且 Token 以明文写在网页配置里，仅适合本地学习
- LED 控制依赖 `property/set` 订阅；程序在初始化时订阅一次，MQTT 断线后需重新上电/复位完成重连与重订阅

## 致谢与 AI 辅助声明

- 本项目的 STM32 固件与网页代码在 AI 助手辅助下编写，已由本人逐段阅读、调试，并在真实硬件（STM32F103C8T6 + ESP-01S + OneNET）上验证跑通；踩坑记录来自本人实际操作过程。
- 工程模板与基础驱动来自 **江协科技（江科大）STM32 入门教程**；STM32 端使用 ST 标准外设库；ESP-01S 固件来自安信可；云平台为 OneNET。第三方组件版权归各自作者所有，完整出处见仓库根目录的 `THIRD_PARTY_NOTICES.md`。

## License

[MIT](LICENSE)
