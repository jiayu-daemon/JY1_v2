/*
 * ─────────────────────────────────────────────────────────────
 *  jy1_link.h —— 按键 + 状态机 (板端唯一"业务"文件)
 *
 *  状态机与上位机 DI-Sotwave-fshs 的 StateMachine 一一对应:
 *
 *   DETECTING --USB枚举完(SET_CONFIGURATION)--> READY
 *   READY     --U盘mount成功, 发 DEV_READY-->  IDLE
 *   IDLE      --按键PC5按下, 发 START_XFER-->  BUSY
 *   BUSY      --收够 ACK, 发 XFER_DONE----->  DONE --1.5s--> IDLE
 *   IDLE/READY--U盘拔出, 发 DEV_GONE------>  READY
 *   任意态    --Type-C拔出---------------->  DETECTING
 *
 *  Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
 *  SPDX-License-Identifier: Proprietary
 * ─────────────────────────────────────────────────────────────
 */
#ifndef __JY1_LINK_H__
#define __JY1_LINK_H__

#include <stdint.h>
#include <stdbool.h>
#include "jy1_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ======================= 状态 =============================== */
typedef enum {
    JY1_ST_DETECTING = 0,   /* Type-C 没插 / 枚举中        → PC: Detecting (灰) */
    JY1_ST_READY,           /* 枚举成功 + 端点通, 等 U 盘   → PC: Ready  (蓝)  */
    JY1_ST_IDLE,            /* DEV_READY 已发, 握手成功等键 → PC: Idle   (绿)  */
    JY1_ST_BUSY,            /* START_XFER 已发, 传输中      → PC: Busy   (橙)  */
    JY1_ST_DONE,            /* XFER_DONE 已发, 弹窗后回落    → PC: Done         */
    JY1_ST_ERROR,           /* 端点 stall / 超时 / 掉盘异常  → PC: Error  (红)  */
    JY1_ST_MAX
} jy1_state_t;

static inline const char *jy1_state_name(jy1_state_t s)
{
    static const char *const n[JY1_ST_MAX] = {
        "DETECTING", "READY", "IDLE", "BUSY", "DONE", "ERROR"
    };
    return (s < JY1_ST_MAX) ? n[s] : "?";
}

/* ======================= 按键配置 =========================== */
/*
 * CH563 引脚 (board.c / ch563_pins.h 里做实际 GPIO 初始化):
 *   按键 KEY0 = PC5   低有效, 内部上拉, 按下接地
 *   (64 脚封装 PC5 = pin 59; 100 脚封装 = pin 114 —— 以原理图为准)
 * 想换脚只改这两行, board.c 的 jy1_key_read() 跟着读同一个脚。
 */
#ifndef JY1_KEY_GPIO
#define JY1_KEY_GPIO            GPIOC
#endif
#ifndef JY1_KEY_PIN
#define JY1_KEY_PIN             (1u << 5)       /* PC5 */
#endif
#define JY1_KEY_ACTIVE_LEVEL    0u              /* 0=低有效 */
#define JY1_KEY_DEBOUNCE_MS     20u             /* 消抖 */
#define JY1_KEY_LONG_PRESS_MS   1500u           /* 长按=取消当前传输(可选) */

/* ======================= 可调参数 =========================== */
#ifndef JY1_HEARTBEAT_MS
#define JY1_HEARTBEAT_MS        500u            /* 板→PC 心跳周期 */
#endif
#ifndef JY1_PC_TIMEOUT_MS
#define JY1_PC_TIMEOUT_MS       3000u           /* 3s 收不到 PC 任何帧 → 判掉线 */
#endif
#ifndef JY1_DONE_HOLD_MS
#define JY1_DONE_HOLD_MS        1500u           /* DONE 停留多久回 IDLE */
#endif
#ifndef JY1_VIRTUAL_BOARD
#define JY1_VIRTUAL_BOARD       1               /* ★ 1=虚拟板: 不跑 U 盘批量传输,
                                                 *   用假文件 + 定时 ACK 自走 BUSY→DONE */
#endif
#define JY1_VIRT_FILE_NAME      "SEND.TXT"
#define JY1_VIRT_FILE_SIZE      409600u         /* 虚拟文件 400KB, 够看进度条 */
#define JY1_VIRT_CHUNK          5120u           /* 每"批" 5KB, 共 80 批走完 */

/* ======================= 统计 =============================== */
typedef struct {
    uint32_t tx_frame, tx_bytes;
    uint32_t rx_frame, rx_bad;
    uint32_t key_press;         /* 按键有效按下次数 */
    uint32_t state_cnt[JY1_ST_MAX];
} jy1_link_stat_t;

/* ======================= 句柄 =============================== */
typedef struct {
    /* ---- 状态 ---- */
    jy1_state_t st;
    uint32_t    st_entered;     /* 进入当前态的 jy1_millis() */
    /* ---- 按键去抖 ---- */
    uint8_t     key_raw_last;   /* 上一次采到的原始电平 */
    uint8_t     key_stable;     /* 去抖后的稳定值: 1=按下 */
    uint32_t    key_change_ms;
    uint32_t    key_down_ms;    /* 本次按下起始时刻, 0=没按着 */
    /* ---- 传输上下文(虚拟板也走这套, 只是数据源是假的) ---- */
    char        file_name[64];
    uint32_t    file_size;
    uint32_t    file_crc;
    uint32_t    sent;           /* 已"发"出去的字节 */
    uint32_t    ack;            /* PC ACK 回来的 next_offset */
    uint32_t    t0;
    uint8_t     seq_tx;
#if JY1_VIRTUAL_BOARD
    uint32_t    virt_last;     /* 上一次虚拟推进的时刻 */
#endif
    /* ---- 心跳 / 掉线 ---- */
    uint32_t    hb_last_tx;
    uint32_t    pc_last_rx;
    /* ---- U 盘在位 ---- */
    uint8_t     disk_mounted;
    /* ---- 统计 ---- */
    jy1_link_stat_t stat;
    jy1_state_t prev;
} jy1_link_t;

/* ======================= API ================================ */
/* main() 里, USB 枚举完成后调一次 */
void jy1_link_init(jy1_link_t *l);

/* main() 主循环里调 (中断外上下文), 内部干四件事:
 *   ① 按键采样+消抖   ② 状态机迁移   ③ 心跳   ④ 虚拟板数据推进        */
void jy1_link_poll(jy1_link_t *l);

/* USB Device 层事件: SET_CONFIGURATION 完成时调 → DETECTING 转 READY */
void jy1_link_on_usb_configured(jy1_link_t *l);
/* Type-C 拔掉(USB suspend + VBUS 掉) → 回 DETECTING */
void jy1_link_on_usb_detached(jy1_link_t *l);
/* Host 侧 U 盘 mount 成功/拔出 → 发 DEV_READY / DEV_GONE
 * ★ 虚拟板: main 里上电 300ms 后直接 notify_disk(true) 就能把状态推到 IDLE */
void jy1_link_on_disk(jy1_link_t *l, bool mounted);

/* EP2 OUT 收到原始字节先喂它; 返回 true = 是 0xA5 协议帧已吃掉
 * false = 不是协议帧, 交给老的 HELP/DIR/GET 文本命令解析器      */
bool jy1_link_on_rx(jy1_link_t *l, const uint8_t *buf, uint32_t n);

/* 状态迁移(带串口日志, 上位机靠 HEARTBEAT 里的 state 字段也能对上) */
void jy1_link_set_state(jy1_link_t *l, jy1_state_t s);

/* 工位调试: 没焊按键时串口发 "KEY" 调它, 等价 PC5 按一下 (虚拟板联调用) */
void jy1_link_key_trigger_for_debug(jy1_link_t *l);

/* 底层要由 board.c / usbd_cdc.c 提供 ------------------------------ */
uint32_t jy1_millis(void);                                  /* board.c: SysTick 1ms */
uint8_t  jy1_key_read(void);                                /* board.c: 读 PC5, 1=按下 */
int      jy1_link_send(const uint8_t *buf, uint32_t n);    /* usbd_cdc.c: EP1 IN 推一包 */

#ifdef __cplusplus
}
#endif
#endif /* __JY1_LINK_H__ */
