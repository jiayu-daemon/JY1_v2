/*
 *  ch563_usb_core.h —— Core 层桩（本轮虚拟板不跑真寄存器收发）
 *  真板阶段：把 ch563 的 DEV_CONTROL/FIFO_MAP/DMA_SET1/2 写进 usbd_cdc.c 即可，
 *  本文件只保留“中断入口 + udc_pullup”的占位，保证 main.c 能编过。
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 */
#ifndef __CH563_USB_CORE_H__
#define __CH563_USB_CORE_H__

#include <stdint.h>

void udc_pullup(uint8_t on);        /* D+ 上拉：1=连接 PC，0=断开 */
void USBHS_IRQHandler(void);        /* USB 中断入口（真板在 startup 向量表里） */

#endif
