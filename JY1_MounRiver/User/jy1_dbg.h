/*
 *  jy1_dbg.h —— 串口分级日志 + 寄存器 dump（UART0 PB9, 115200）
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 */
#ifndef __JY1_DBG_H__
#define __JY1_DBG_H__

#include <stdint.h>
#include <stdio.h>
#include "board.h"

#define JY1_LOG_LEVEL_E     1
#define JY1_LOG_LEVEL_W     2
#define JY1_LOG_LEVEL_I     3
#define JY1_LOG_LEVEL_D     4

#ifndef JY1_LOG_LEVEL
#define JY1_LOG_LEVEL       JY1_LOG_LEVEL_D       /* 调试期全开, 量产改 W */
#endif

#define JY1_E(fmt, ...)  do { printf("[%5lu][E] " fmt "\r\n", (unsigned long)jy1_millis(), ##__VA_ARGS__); } while (0)
#if JY1_LOG_LEVEL >= JY1_LOG_LEVEL_W
#  define JY1_W(fmt, ...)  do { printf("[%5lu][W] " fmt "\r\n", (unsigned long)jy1_millis(), ##__VA_ARGS__); } while (0)
#else
#  define JY1_W(...)  do {} while (0)
#endif
#if JY1_LOG_LEVEL >= JY1_LOG_LEVEL_I
#  define JY1_I(fmt, ...)  do { printf("[%5lu][I] " fmt "\r\n", (unsigned long)jy1_millis(), ##__VA_ARGS__); } while (0)
#else
#  define JY1_I(...)  do {} while (0)
#endif
#if JY1_LOG_LEVEL >= JY1_LOG_LEVEL_D
#  define JY1_D(fmt, ...)  do { printf("[%5lu][D] " fmt "\r\n", (unsigned long)jy1_millis(), ##__VA_ARGS__); } while (0)
#else
#  define JY1_D(...)  do {} while (0)
#endif

/* 枚举阶段打点（和上位机 pc 侧那张 13 阶段表同一套 stage 名） */
#define TRACE_ENUM(stage)  JY1_I("ENUM %-14s", (stage))

/* 寄存器 dump —— 工程师看板子到底配没配上, 全靠这两个 */
void jy1_dump_usb(const char *tag);     /* USB Device 0x140/0x14C/0x1A0/0x1A8/0x1AC/0x1C4/0x1C8 */
void jy1_dump_ehci(const char *tag);    /* Host 0x010/0x014/0x044（本轮占位, 打印 0） */
void jy1_hexdump(const char *tag, const uint8_t *p, uint32_t len);

/* 让 jy1_link.c 能用 JY1_I/W/D */
#define __JY1_DBG_H__

#endif
