/*
 * ─────────────────────────────────────────────────────────────
 *  jy1_bsp_version.h —— JY-1 "姜研1号" BSP 版本总表（★ BSP v2.0 冻结版）
 *
 *  「板子的 BSP 敲定了，就不动了」——本文件就是那条冻结线。
 *  以后谁要改引脚 / 端点 / 协议号 / 状态机时序，先改这里的版本号并写
 *  CHANGELOG，再动代码。上位机 DI-Sotwave-fshs 的 config.json 里
 *  "bsp_version" 必须和 JY1_BSP_VERSION_STR 一致，不一致上位机弹
 *  「BSP 版本不匹配」但照常工作（向下兼容只认 proto_ver）。
 *
 *  冻结清单（v2.0）：
 *    [PIN ] UART0 TXD0=PB9 / RXD0=PB8      （调试 printf，115200 8N1）
 *    [PIN ] UART1 TXD1=PB11 / RXD1=PB10    （预留 4G / RS485）
 *    [PIN ] I2C0  SCL=PD0  / SDA=PD1       （软件模拟，CH563 无硬件 I²C）→ AT24C02 0xA0
 *    [PIN ] KEY0  =PC5 低有效，内部上拉，20ms 消抖，长按 1500ms=取消传输
 *    [PIN ] LED   PWR=PC2 / HS=PC3 / FS=PC4（高电平点亮，反了改 jy1_led_set）
 *    [PIN ] USB Device D+/D- = PA12/PA11（J2 Type-C，全速）
 *    [PIN ] USB Host 口 VBUS_EN=PC0 / OC=PC1（本版不使能）
 *    [CLK ] HSE 24MHz（或 8MHz，宏切换）→ SYS 96MHz → USB 48MHz
 *    [USB ] VID=0x1A86（沁恒） PID=0x0086（JY-1）
 *    [USB ] EP1 IN 0x81 BULK 64 / EP2 OUT 0x02 BULK 64 / EP3 IN 0x83 INT 16 / EP0 64
 *    [PROTO] SOF 0xA5, HDR 4B(小端 LEN), CRC16-CCITT-FALSE, 整帧 ≤64B, payload ≤58
 *    [SM  ] DETECTING→READY→IDLE→BUSY→DONE→IDLE；HEARTBEAT 500ms；PC 超时 3000ms
 *    [BSP ] 虚拟板 JY1_VIRTUAL_BOARD=1：不跑 U 盘 Host 批量传输，假文件 SEND.TXT 自走
 *
 *  Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
 *  硬件平台 : CHxxx（CH563 编程模型，芯片型号保密）
 *  板卡署名 : 沁恒微电子 · 南京市宁双路 18 号
 *  开发工具 : MounRiver Studio (MRS) — © Nanjing Qinheng Microelectronics Co., Ltd.
 *  说明     : 本文件为原创实现，未复制 WCH SDK 源码；寄存器偏移/位域依据公开
 *             CH563DS1 手册自行编写，绝对地址以保密版 datasheet 为准。
 *  SPDX-License-Identifier: Proprietary
 * ─────────────────────────────────────────────────────────────
 */
#ifndef __JY1_BSP_VERSION_H__
#define __JY1_BSP_VERSION_H__

#define JY1_BSP_VERSION_MAJOR   2u
#define JY1_BSP_VERSION_MINOR   0u
#define JY1_BSP_VERSION_PATCH   0u
#define JY1_BSP_VERSION_STR     "2.0.0"

/* 协议版本：板端 ↔ 上位机握手里带，改帧格式才 +1（上位机靠它拒联） */
#define JY1_PROTO_VERSION       1u

/* BSP 冻结构建日期（手工维护，别用 __DATE__，不然每次编译都变） */
#define JY1_BSP_DATE_STR        "2026-12-08"

/* 一键确认当前编的是哪套配置：编译期就把关键宏摊出来看 */
#define JY1_BSP_BANNER                                                        \
    "JY-1 BSP v" JY1_BSP_VERSION_STR " (" JY1_BSP_DATE_STR ") proto=v"        \
    " VID=0x1A86 PID=0x0086 KEY=PC5 UART0=PB9/PB8 I2C=PD0/PD1"

/*
 * CHANGELOG
 *  v2.0.0  冻结 BSP：引脚表/端点表/协议号入总表；按键+状态机定稿；
 *          虚拟板默认开（JY1_VIRTUAL_BOARD=1），不跑 U 盘批量端点；
 *          上位机 DI-Sotwave-fshs 状态机与本表逐态对齐。
 *  v1.x    迭代期：EHCI QH/qTD、FAT32 多扇区连读、DMA 三寄存器模型（保留在 Core/ 供真板启用）
 */

#endif /* __JY1_BSP_VERSION_H__ */
