# 第三方组件与出处说明

本项目中的以下部分并非本人原创，特此注明：

- **STM32F10x 标准外设库（Standard Peripheral Library）**
  位于 `OneNET_ESP01S/Library/`、`OneNET_ESP01S/Start/`，版权归 STMicroelectronics 所有，按其随附的许可条款使用。

- **江协科技（江科大）STM32 入门教程工程模板**
  `OneNET_ESP01S/` 的 Keil 工程结构、`System/`、`User/stm32f10x_it.c`、`Hardware/OLED.*`、`Hardware/AD.*`、`Hardware/Key.*`、`Hardware/LED.*` 等基础驱动基于该教程的“AD 单通道”例程改写，仅供学习使用。原教程版权归江协科技所有。

- **ESP-01S AT 固件**
  烧录的是安信可（Ai-Thinker）官网固件汇总中的 **1471 号「MQTT 透传 AT 固件 V2.2.0」**（适用于 1MB Flash 模组）。固件本身未包含在本仓库中，请从安信可官方文档站下载。

- **OneNET 物联网开放平台**
  设备接入与北向 API 依据中国移动 OneNET 官方文档编写，接口与字段以官方当前文档为准。

- **AI 辅助声明**
  本项目的 STM32 代码与网页代码在 AI 助手辅助下生成，已由本人阅读、调试并在真实硬件上验证；README 中的踩坑记录来自本人实际操作过程。
