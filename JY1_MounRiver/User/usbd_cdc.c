/*
 *  usbd_cdc.c —— JY-1 USB Device(CDC) 端点层
 *
 *  ★ 本轮是"虚拟板": 寄存器写操作全部用 JY1_VIRTUAL_BOARD 包起来,
 *    只走事件链(枚举完成 → EP2 OUT 收帧 → EP1 IN 发帧), 不碰真实 FIFO/DMA。
 *    真板阶段: 把 TODO(VIRT) 处换成 ch563 的 FIFO_MAP/FIFO_CONFIG/DMA_SET1/2 即可,
 *    上层 jy1_link 状态机一行不动。
 *
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 */
#include "usbd_cdc.h"
#include "jy1_link.h"
#include "jy1_proto.h"
#include "jy1_dbg.h"
#include "ch563_pins.h"
#include <string.h>

#define reg_r(a)   (*(volatile uint32_t *)(uintptr_t)(a))
#define reg_w(a,v) do { *(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v); } while (0)

/* ---------- 内部事件标志（中断 → 主循环） ---------- */
static volatile uint8_t s_evt_config;
static volatile uint8_t s_evt_detach;
static volatile uint8_t s_rx_pending;
static uint8_t s_rx_buf[64];
static volatile uint16_t s_rx_len;
static volatile uint8_t s_configured;

/* ---------- 描述符（VID 1A86 / PID 0086，上位机就认这对号） ---------- */
static const uint8_t s_dev_desc[18] = {
    18, 0x01,           /* bLength, DEVICE */
    0x00, 0x02,         /* USB2.0 */
    0x02, 0x00, 0x00,   /* class/sub/proto: 由 IAD 接管 */
    64,                 /* EP0 MPS */
    0x86, 0x1A,         /* ★ VID = 0x1A86 (沁恒) */
    0x86, 0x00,         /* ★ PID = 0x0086 (JY-1) */
    0x00, 0x01,         /* bcdDevice 1.00 */
    0x01, 0x02, 0x03,   /* 厂商/产品/序列号字符串 */
    1                   /* 1 个配置 */
};

void usbd_cdc_init(void)
{
    s_configured = 0;
#if !JY1_VIRTUAL_BOARD
    /* TODO(VIRT): CH563 设备模式例程（手册 14.5.4） */
    /* R8_MISC_CTRL_USB &= ~RB_MISC_USB_ID_EN;  R8_MISC_CTRL_USB |= RB_MISC_USB_ID_ST; */
    reg_w(CH563_USB_BASE + 0x140u, 0x00000024u);            /* DEV_CONTROL */
    reg_w(CH563_USB_BASE + 0x148u, 0x000E00CFu);            /* INT_GROP1 */
    reg_w(CH563_USB_BASE + 0x1A0u, 0x33332330u);            /* EP1_4_MAP : EP1IN→FIFO0, EP2OUT→FIFO2 */
    reg_w(CH563_USB_BASE + 0x1A8u, 0x0F020F11u);            /* FIFO_MAP */
    reg_w(CH563_USB_BASE + 0x1ACu, 0x06260626u);            /* FIFO_CONFIG: EN+双块+批量 */
    reg_w(CH563_USB_BASE + 0x160u + 0u, 0x00000040u);       /* EP1 IN  MAXPKS = 64 */
    reg_w(CH563_USB_BASE + 0x180u + 4u, 0x00000040u);       /* EP2 OUT MAXPKS = 64 */
#endif
    JY1_I("USBD init: VID=%04X PID=%04X EP1IN=0x%02X EP2OUT=0x%02X EP3INT=0x%02X virt=%d",
          JY1_USB_VID, JY1_USB_PID, JY1_EP_IN_DATA, JY1_EP_OUT_CMD, JY1_EP_IN_INT,
          (int)JY1_VIRTUAL_BOARD);
    jy1_dump_usb("usbd_init");
}

/* ================= 中断侧（真板） ================= */
void usbd_cdc_isr_reset(void)
{
    s_configured = 0;
    s_evt_detach = 1;                       /* 复位也当"链路要重来" */
#if !JY1_VIRTUAL_BOARD
    reg_w(CH563_USB_BASE + 0x140u, 0x00000024u);
#endif
}

void usbd_cdc_isr_setup(const uint8_t *s8)
{
    /* 真板: 从 0x1D0 按字读 8 字节; 这里只关心 SET_CONFIGURATION / GET_DESCRIPTOR(DEVICE) */
    uint8_t bRequest = s8[1];
    uint16_t wValue  = (uint16_t)(s8[2] | (s8[3] << 8));
    if (bRequest == 0x09u && wValue == 1u) {        /* SET_CONFIGURATION */
        usbd_cdc_isr_set_config(1);
    } else if (bRequest == 0x06u && s8[0] == 0x80u) {
        TRACE_ENUM("GET_DESCRIPTOR");
    }
}

void usbd_cdc_isr_set_config(uint8_t cfg)
{
    if (cfg != 1u) return;
#if !JY1_VIRTUAL_BOARD
    /* TODO(VIRT): 配 EP1 IN / EP2 OUT / EP3 INT, 并给 EP2 OUT 预挂接收缓冲(漏了首包必丢) */
#endif
    s_configured = 1;
    s_evt_config = 1;
    TRACE_ENUM("SET_CONFIGURATION");
}

void usbd_cdc_isr_out(const uint8_t *buf, uint16_t len)
{
    if (len == 0u || len > sizeof(s_rx_buf)) return;
    memcpy(s_rx_buf, buf, len);
    s_rx_len = len;
    s_rx_pending = 1;
}

void usbd_cdc_isr_in_done(void)
{
    /* CH563: INT_GROP2 bit7 DMA_CMPLT —— 真板在这里清标志 + 放行下一包 */
}

/* ================= 主循环侧 ================= */
void usbd_cdc_poll(void)
{
    if (s_evt_detach) {
        s_evt_detach = 0;
        if (!s_configured) usbd_cdc_on_detached();
    }
    if (s_evt_config) {
        s_evt_config = 0;
        usbd_cdc_on_configured();           /* → jy1_link: DETECTING → READY */
    }
    if (s_rx_pending) {
        uint8_t tmp[64];
        uint16_t n;
        __builtin_memcpy(tmp, (const void *)s_rx_buf, sizeof(tmp)); /* volatile 拷贝 */
        n = s_rx_len;
        s_rx_pending = 0;
        usbd_cdc_on_rx(tmp, n);             /* → jy1_link_on_rx → ACK/TEXT */
    }
}

int usbd_cdc_send(const uint8_t *buf, uint16_t len)
{
    if (!s_configured && !JY1_VIRTUAL_BOARD) return -1;
#if !JY1_VIRTUAL_BOARD
    /* TODO(VIRT): DMA_SET2 = buf; DMA_SET1 = (len<<8)|DMA_TYPE_M2F|DMA_START; */
    if ((len & 63u) == 0u) {
        /* CH563 DMA_LEN 不能写 0 → ZLP 走端点 RB_TX0BYTE 手工推 */
        reg_w(CH563_USB_BASE + 0x1C4u, (uint32_t)(0u << 8) | (1u << 1) | 1u); /* 占位示意 */
    }
    JY1_D("EP1IN send %u byte", (unsigned)len);
#else
    JY1_D("EP1IN(virt) send %u byte: %02X %02X %02X %02X", (unsigned)len,
          buf[0], buf[1], buf[2], buf[3]);
#endif
    usbd_cdc_isr_in_done();
    return 0;
}

/* 描述符给真板 GET_DESCRIPTOR 用（避免被优化掉） */
const uint8_t *usbd_cdc_dev_desc(void) { return s_dev_desc; }

/* ================= 虚拟板: 伪造枚举 ================= */
void usbd_cdc_virtual_attach(void)
{
    JY1_I("VIRT: USB 插入 PC（枚举 13 阶段略），SET_CONFIGURATION(1)");
    usbd_cdc_isr_set_config(1);
}
