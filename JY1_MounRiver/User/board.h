/*
 *  board.h —— JY-1 板级（时钟 / Systick / GPIO / UART0 / LED / KEY / WDG）
 *  CHxxx (CH563 编程模型), 96MHz 系统时钟, USB 48MHz
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 */
#ifndef __JY1_BOARD_H__
#define __JY1_BOARD_H__

#include <stdint.h>
#include "jy1_stubs.h"

/* ---------- 时钟树（CH563: 32位 RISC, 100/130MHz 级; 这里按 96M 配） ---------- */
#ifndef JY1_HSE_HZ
#define JY1_HSE_HZ              24000000ul      /* 板子焊的晶振, 8M 就改 8000000 */
#endif
#ifndef JY1_SYS_HZ
#define JY1_SYS_HZ              96000000ul
#endif
#define JY1_USB_HZ              48000000ul

/* ---------- 寄存器占位（★ 对保密 datasheet 核） ---------- */
#define JY1_RCC_BASE            0x40021000u
#define JY1_GPIO_BASE          0x40022800u     /* 占位: GPIOA/B/C/D 依次排 */
#define CH563_USB_BASE          0x00404000u     /* CH563 手册: USB 物理基址 */
#define CH563_ETH_BASE          0x00406000u

/* ---------- LED 编号（给 jy1_led_set 用） ---------- */
#define JY1_LED_PWR 0u
#define JY1_LED_PWR_ID          0u
#define JY1_LED_HS 1u
#define JY1_LED_HS_ID           1u
#define JY1_LED_FS 2u
#define JY1_LED_FS_ID           2u

/* ---------- API ---------- */
void     jy1_board_init(void);                  /* 时钟→GPIO→UART→Systick→EEPROM→dump */
void     jy1_clock_init(void);
void     jy1_uart_init(uint32_t baud);          /* UART0: TXD0=PB9 RXD0=PB8 */
void     jy1_uart_gpio_init(void);
int      jy1_uart_putc(int ch);                 /* printf 重定向落地函数 */
int      jy1_uart_getc(void);                   /* 轮询收 1 字节, 无数据返回 -1 */
void     jy1_i2c_gpio_init(void);               /* PD0/PD1 开漏 + 上拉 */
void     jy1_led_set(uint32_t which, uint8_t on);
uint8_t  jy1_key_read(void);                    /* ★ PC5, 返回 1=按下 */
void     jy1_wdg_init(uint32_t ms);
void     jy1_wdg_kick(void);
void     jy1_enter_suspend(void);

/* 计时（SysTick 1ms） */
uint32_t jy1_millis(void);
void     jy1_mdelay(uint32_t ms);
void     jy1_udelay(uint32_t us);

#endif
