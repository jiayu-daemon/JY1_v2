/*
 * ─────────────────────────────────────────────────────────────
 *  ch563_pins.h —— 重构版板端「占位层」
 *
 *  本轮只做 按键 + 状态机 + USB Device 枚举, 下面这些原本属于
 *  Host(U盘)/EEPROM/片上Flash 的接口统一在这里给弱实现,
 *  保证工程在 MounRiver 里能直接编过、能在虚拟板上跑状态机。
 *  真板回来后把对应的 #warning 那几个函数换成真实现即可,
 *  jy1_link.c / main.c 一行都不用动。
 *
 *  Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
 *  SPDX-License-Identifier: Proprietary
 * ─────────────────────────────────────────────────────────────
 */
#include "../Link/jy1_proto.h"
#ifndef __JY1_STUBS_H__
#define __JY1_STUBS_H__

#include <stdint.h>

/* ============ CH563 引脚（board.c 里做实际 GPIO 复用） =========== */
/*
 *  功能            CH563 引脚   100脚封装   64脚封装   备注
 *  -------------------------------------------------------------------------
 *  调试串口 TXD0   PB9          111        56         UART0, 115200 8N1, printf
 *  调试串口 RXD0   PB8          110        55
 *  UART1 TXD1      PB11         113        58         留给 4G / RS485
 *  UART1 RXD1      PB10         112        57
 *  UART1 CTS1      PA16         102        51
 *  UART1 RTS1      PA17         103        -
 *  I2C-SCL (软件)  PD0          118        -          CH563 无硬件 I²C, GPIO 模拟
 *  I2C-SDA (软件)  PD1          119        -          各接 4.7k 上拉到 3.3V
 *  ★按键 KEY0      PC5          114        59         低有效, 内部上拉, 按下接地
 *  LED_PWR         PC2          111?       53         （以原理图为准）
 *  LED_HS          PC3                     54         U 盘/传输指示
 *  LED_FS          PC4                     55         USB Device 枚举/Idle 指示
 *  USB Device D+/D- PA12/PA11   -          -          J2 Type-C, 全速
 *  USB Host  (EHCI) 专用管脚     -          -          J1 Type-A, 本轮不使能
 *
 *  ⚠ PD0/PD1 与并口存储 D0/D1 复用, 板子上别再挂并口 SRAM。
 */
#define JY1_UART0_TX_PIN        (1u << 9)       /* PB9  */
#define JY1_UART0_RX_PIN        (1u << 8)       /* PB8  */
#define JY1_UART1_TX_PIN        (1u << 11)      /* PB11 */
#define JY1_UART1_RX_PIN        (1u << 10)      /* PB10 */
#define JY1_I2C_SCL_PIN         (1u << 0)       /* PD0  */
#define JY1_I2C_SDA_PIN         (1u << 1)       /* PD1  */
#define JY1_KEY_PIN             (1u << 5)       /* PC5  ★按键 */
/* ★ BSP v2.0 冻结：ID 与 board.h 统一 PWR=0 / HS=1 / FS=2（main.c 按 ID 点灯） */
#define JY1_LED_PWR 0u
#define JY1_LED_PWR_PIN         (1u << 2)       /* PC2  */
#define JY1_LED_HS 1u
#define JY1_LED_HS_PIN          (1u << 3)       /* PC3  */
#define JY1_LED_FS 2u
#define JY1_LED_FS_PIN          (1u << 4)       /* PC4  */
#define JY1_LED_PWR_ID          JY1_LED_PWR
#define JY1_LED_HS_ID           JY1_LED_HS
#define JY1_LED_FS_ID           JY1_LED_FS
#define JY1_UART_BAUDRATE       115200u
#define JY1_UART_CLK            1843200u        /* TODO: 对手册填串口基准时钟, 波特率除数=CLK/16/BAUD */

/* ============ Host / U 盘（本轮不跑, 留桩） ============ */
typedef struct { uint16_t id_vendor; uint16_t id_product; uint8_t configured; } usbh_device_t;
typedef struct { usbh_device_t dev; uint8_t ready; } usbh_msc_t;

static inline void     usbh_msc_init(usbh_msc_t *m) { m->ready = 0; m->dev.configured = 0; }
static inline uint8_t  usbh_msc_ready(usbh_msc_t *m) { return m->ready; }   /* 虚拟板恒 0 */
static inline uint16_t usbh_msc_msc_vid(const usbh_msc_t *m) { return m->dev.id_vendor; }
static inline uint16_t usbh_msc_msc_pid(const usbh_msc_t *m) { return m->dev.id_product; }

/* ============ AT24C02 (PD0/PD1 软件 I²C, 本轮只留接口) ============ */
#define JY1_AT24C02_ADDR        0xA0u
#define JY1_AT24C02_SIZE        256u            /* 2Kbit */
#define JY1_AT24C02_PAGE        8u
static inline int at24c02_probe(void) { return -1; }        /* 桩: 虚拟板当没扫到 */
static inline int at24c02_read(uint16_t off, uint8_t *b, uint16_t n) { (void)off; (void)b; (void)n; return -1; }
static inline int at24c02_write(uint16_t off, const uint8_t *b, uint16_t n) { (void)off; (void)b; (void)n; return -1; }

/* ============ CH563 片上 DataFlash（28KB, 留接口） ============ */
#define JY1_DFLASH_BASE         0x0000C000u     /* TODO: 对保密手册填真实地址 */
static inline int jy1_dflash_read (uint32_t off, void *b, uint32_t n) { (void)off; (void)b; (void)n; return -1; }
static inline int jy1_dflash_write(uint32_t off, const void *b, uint32_t n) { (void)off; (void)b; (void)n; return -1; }

#endif /* __JY1_STUBS_H__ */

/* 按键有效电平: PC5 低有效 */
#ifndef JY1_KEY_ACTIVE_LEVEL
#define JY1_KEY_ACTIVE_LEVEL  0u
#endif
