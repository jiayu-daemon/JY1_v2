/*
 *  jy1_dbg.c —— 寄存器 dump 实现（CH563 USB 基址 0x00404000 / ETH 0x00406000）
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 */
#include "jy1_dbg.h"
#include "ch563_pins.h"
#include "jy1_proto.h"
#include <stdio.h>

#define reg_r(a)   (*(volatile uint32_t *)(uintptr_t)(a))

/* CH563 USB Device 寄存器偏移（手册 14 章，占位核对） */
#define OFF_DEV_CONTROL     0x140u
#define OFF_DEV_INT_GROP1   0x148u
#define OFF_DEV_INT_GROP2   0x14Cu
#define OFF_DEV_EP1IN_MAXP  0x160u
#define OFF_DEV_EP2OUT_MAXP  0x180u
#define OFF_DEV_EP1_4_MAP   0x1A0u
#define OFF_DEV_FIFO_MAP    0x1A8u
#define OFF_DEV_FIFO_CONFIG 0x1ACu
#define OFF_DEV_FIFO0_INFO  0x1B0u
#define OFF_DEV_DMA_TGT     0x1C0u
#define OFF_DEV_DMA_SET1    0x1C4u
#define OFF_DEV_DMA_SET2    0x1C8u
/* EHCI Host */
#define OFF_HC_USBCMD       0x010u
#define OFF_HC_USBSTS       0x014u
#define OFF_HC_PORTSC       0x044u

void jy1_dump_usb(const char *tag)
{
    uint32_t b = CH563_USB_BASE;
    JY1_I("---- USB reg dump [%s] base=0x%08X ----", tag ? tag : "-", (unsigned)b);
    JY1_I("  DEV_CONTROL    (0x140) = 0x%08X", (unsigned)reg_r(b + OFF_DEV_CONTROL));
    JY1_I("  INT_GROP1      (0x148) = 0x%08X", (unsigned)reg_r(b + OFF_DEV_INT_GROP1));
    JY1_I("  INT_GROP2      (0x14C) = 0x%08X  <-- bit7 DMA_CMPLT bit8 DMA_ERR bit0 USBRST",
          (unsigned)reg_r(b + OFF_DEV_INT_GROP2));
    JY1_I("  EP1IN_MAXPKS   (0x160) = 0x%08X", (unsigned)reg_r(b + OFF_DEV_EP1IN_MAXP));
    JY1_I("  EP2OUT_MAXPKS  (0x180) = 0x%08X", (unsigned)reg_r(b + OFF_DEV_EP2OUT_MAXP));
    JY1_I("  EP1_4_MAP      (0x1A0) = 0x%08X  (例程 0x33332330)", (unsigned)reg_r(b + OFF_DEV_EP1_4_MAP));
    JY1_I("  FIFO_MAP       (0x1A8) = 0x%08X  (例程 0x0F020F11)", (unsigned)reg_r(b + OFF_DEV_FIFO_MAP));
    JY1_I("  FIFO_CONFIG    (0x1AC) = 0x%08X  (例程 0x06260626)", (unsigned)reg_r(b + OFF_DEV_FIFO_CONFIG));
    JY1_I("  FIFO0_INFO     (0x1B0) = 0x%08X  <-- bit12 FFRST, [10:0] 已有字节数",
          (unsigned)reg_r(b + OFF_DEV_FIFO0_INFO));
    JY1_I("  DMA_TGT        (0x1C0) = 0x%08X", (unsigned)reg_r(b + OFF_DEV_DMA_TGT));
    JY1_I("  DMA_SET1       (0x1C4) = 0x%08X  <-- [24:8]LEN bit3 ABORT bit1 M2F bit0 START",
          (unsigned)reg_r(b + OFF_DEV_DMA_SET1));
    JY1_I("  DMA_SET2       (0x1C8) = 0x%08X  <-- 内存地址(4字节对齐)", (unsigned)reg_r(b + OFF_DEV_DMA_SET2));
    JY1_I("  VID/PID        = %04X / %04X   EP: IN=0x%02X OUT=0x%02X INT=0x%02X",
          JY1_USB_VID, JY1_USB_PID, JY1_EP_IN_DATA, JY1_EP_OUT_CMD, JY1_EP_IN_INT);
}

void jy1_dump_ehci(const char *tag)
{
    uint32_t b = CH563_USB_BASE;
    JY1_I("---- EHCI reg dump [%s] ----  (本轮 Host 未使能, 值可能为 0)", tag ? tag : "-");
    JY1_I("  HC_USBCMD (0x010) = 0x%08X  bit0 RS bit1 HC_RESET bit12 IAAD",
          (unsigned)reg_r(b + OFF_HC_USBCMD));
    JY1_I("  HC_USBSTS (0x014) = 0x%08X  bit12 HCHALTED", (unsigned)reg_r(b + OFF_HC_USBSTS));
    JY1_I("  HC_PORTSC (0x044) = 0x%08X  bit0 CCS 连接 bit1 PE 使能 bit2 OCA",
          (unsigned)reg_r(b + OFF_HC_PORTSC));
}

void jy1_hexdump(const char *tag, const uint8_t *p, uint32_t len)
{
    uint32_t i;
    if (tag) JY1_I("hexdump [%s] %lu byte", tag, (unsigned long)len);
    for (i = 0; i < len; i += 16) {
        uint32_t k, n = (len - i) > 16u ? 16u : (len - i);
        char asc[17];
        printf("[%5lu][D]   %04X: ", (unsigned long)jy1_millis(), (unsigned)i);
        for (k = 0; k < n; k++) printf("%02X ", p[i + k]);
        for (k = 0; k < n; k++) asc[k] = (p[i + k] >= 0x20u && p[i + k] < 0x7Fu) ? (char)p[i + k] : '.';
        asc[n] = '\0';
        printf(" |%s|\r\n", asc);
    }
}
