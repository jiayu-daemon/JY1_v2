/*
 *  usbd_cdc.h —— JY-1 USB Device(CDC) 端点层（本轮精简: 只做枚举 + EP1 IN 发 + EP2 OUT 收）
 *  不跑 U 盘批量传输; 状态机在 Link/jy1_link.c
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 */
#ifndef __USBD_CDC_H__
#define __USBD_CDC_H__

#include <stdint.h>

/* 上层回调（main.c 实现, 转给 jy1_link） */
void usbd_cdc_on_configured(void);      /* SET_CONFIGURATION(1) 完成 → READY */
void usbd_cdc_on_detached(void);        /* USB 拔掉 → DETECTING */
void usbd_cdc_on_rx(const uint8_t *buf, uint16_t len);   /* EP2 OUT 收到一帧 */

void usbd_cdc_init(void);
void usbd_cdc_poll(void);               /* 主循环调用: 派发挂起的枚举/收包事件 */

/* 板 → PC: 走 EP1 IN。len 为 64 整数倍时内部补 ZLP(CH563 DMA_LEN 不能为 0, 走端点 TX0) */
int  usbd_cdc_send(const uint8_t *buf, uint16_t len);

/* 供 USB 中断调用（board/芯片层在中断里转调这两个, 中断里只置标志） */
void usbd_cdc_isr_reset(void);
void usbd_cdc_isr_setup(const uint8_t *setup8);
void usbd_cdc_isr_set_config(uint8_t cfg);
void usbd_cdc_isr_out(const uint8_t *buf, uint16_t len);
void usbd_cdc_isr_in_done(void);

/* 虚拟板: 没有真硬件时, 由 main 调它伪造 "枚举完成" */
void usbd_cdc_virtual_attach(void);

#endif
