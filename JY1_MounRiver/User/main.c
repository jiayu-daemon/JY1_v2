/*
 * ─────────────────────────────────────────────────────────────
 *  main.c —— JY-1 "姜研1号"  板端入口（重构版：按键 + 状态机）
 *
 *    ✔ USB Device 枚举（J2 → PC，VID 1A86 / PID 0086）
 *    ✔ 按键 PC5 + 状态机 jy1_link：DETECTING→READY→IDLE→BUSY→DONE
 *    ✔ DEV_READY / START_XFER / XFER_DONE / HEARTBEAT 上行；ACK 下行
 *    ✔ UART0(PB9) printf 重定向，寄存器/状态全打出来
 *    ✘ 不跑 U 盘 Host 批量传输（JY1_VIRTUAL_BOARD=1，假文件 SEND.TXT 自走）
 *
 *  Copyright (c) 2026  [你的单位/姓名].  SPDX-License-Identifier: Proprietary
 * 单位：重庆鸿汉禹网络科技有限公司
 * author：jiayu_daemon
 * ─────────────────────────────────────────────────────────────
 */
#include "board.h"
#include "jy1_bsp_version.h"   /* ★ BSP v2.0 冻结总表 */
#include "jy1_stubs.h"
#include "jy1_dbg.h"
#include "jy1_proto.h"
#include "jy1_link.h"
#include "usbd_cdc.h"
#include <stdio.h>
#include <string.h>

static jy1_link_t g_link;       /* ★ 按键 + 状态机 */
static uint32_t   g_disk_virt_at;

/* ---------- usbd_cdc.c 回调：SET_CONFIGURATION(1) → READY ---------- */
void usbd_cdc_on_configured(void)
{
    jy1_link_on_usb_configured(&g_link);
    jy1_dump_usb("SET_CONFIGURATION");
}

void usbd_cdc_on_detached(void)
{
    jy1_link_on_usb_detached(&g_link);
}

/* EP2 OUT：先喂协议帧；不是 0xA5 帧就当文本调试命令 */
void usbd_cdc_on_rx(const uint8_t *buf, uint16_t len)
{
    if (jy1_link_on_rx(&g_link, buf, len)) return;

    if (len >= 3 && memcmp(buf, "KEY", 3) == 0) {          /* 没焊按键时：PC 发 "KEY" */
        JY1_I("文本命令 KEY → 模拟按键");
        jy1_link_key_trigger_for_debug(&g_link);
    } else if (len >= 4 && memcmp(buf, "dump", 4) == 0) {
        jy1_dump_usb("cmd.dump");
        jy1_dump_ehci("cmd.dump");
    } else {
        JY1_W("EP2 OUT 非协议帧 %u 字节, 丢弃", (unsigned)len);
    }
}

/* ---------- 状态灯：DETECTING灭 / READY慢闪 / IDLE常亮 / BUSY快闪 / ERROR双闪 ---------- */
static void led_by_state(jy1_state_t st)
{
    static uint32_t t;
    uint32_t now = jy1_millis();
    switch (st) {
    case JY1_ST_DETECTING:
        jy1_led_set(JY1_LED_HS_ID, 0); jy1_led_set(JY1_LED_FS_ID, 0); break;
    case JY1_ST_READY:
        jy1_led_set(JY1_LED_FS_ID, ((now - t) < 250u) ? 1u : 0u);
        if ((now - t) >= 500u) t = now;
        jy1_led_set(JY1_LED_HS_ID, 0); break;
    case JY1_ST_IDLE:
        jy1_led_set(JY1_LED_FS_ID, 1); jy1_led_set(JY1_LED_HS_ID, 0); break;
    case JY1_ST_BUSY:
        jy1_led_set(JY1_LED_HS_ID, ((now - t) < 50u) ? 1u : 0u);
        if ((now - t) >= 100u) t = now;
        jy1_led_set(JY1_LED_FS_ID, 1); break;
    case JY1_ST_DONE:
        jy1_led_set(JY1_LED_HS_ID, 1); jy1_led_set(JY1_LED_FS_ID, 1); break;
    case JY1_ST_ERROR:
    default:
        jy1_led_set(JY1_LED_HS_ID, ((now - t) < 50u) ? 1u : 0u);
        jy1_led_set(JY1_LED_FS_ID, 0);
        if ((now - t) >= 200u) t = now;
        break;
    }
}

/* ---------- 串口输入（轮询）：工位上敲 KEY / dump ---------- */
static void uart_cli_poll(void)
{
    static char line[8];
    static uint8_t i;
    int c = jy1_uart_getc();
    while (c >= 0) {
        if (c == '\r' || c == '\n') {
            line[i] = '\0';
            if (i > 0) usbd_cdc_on_rx((const uint8_t *)line, i);
            i = 0;
        } else if (i < sizeof(line) - 1u) {
            line[i++] = (char)c;
        }
        c = jy1_uart_getc();
    }
}

int main(void)
{
    /* ① 板级：时钟96M / Systick1ms / LED PC2-4 / UART0 PB9,PB8 / ★KEY PC5 / I²C PD0,PD1 */
    jy1_board_init();
    jy1_wdg_init(3000);

    JY1_I("================ JY-1 board up ================");
    JY1_I("BSP : %s", JY1_BSP_BANNER);   /* ★ 上电第一眼确认冻结版本 */
    JY1_I("dbg UART0: TXD0=PB9(100p:111/64p:56) RXD0=PB8(110/55) @115200 8N1");
    JY1_I("KEY0     : PC5(100p:114/64p:59) low-active, debounce %u ms", (unsigned)JY1_KEY_DEBOUNCE_MS);
    JY1_I("I2C (SW) : SCL=PD0(118) SDA=PD1(119) -> AT24C02 0xA0");
    JY1_I("USB Dev  : VID=%04X PID=%04X  \"%s\"", JY1_USB_VID, JY1_USB_PID, JY1_USB_STR_PROD);

    /* ② 链路层（按键+状态机），此刻 DETECTING */
    jy1_link_init(&g_link);

    /* ③ USB Device：描述符 + 端点复位 + D+ 上拉 → PC 开始枚举 1A86:0086 */
    usbd_cdc_init();
#if JY1_VIRTUAL_BOARD
    g_disk_virt_at = jy1_millis() + 300u;      /* 虚拟板：上电 300ms 后“U 盘插好了” */
    JY1_W("虚拟板模式: 不跑 U 盘批量传输, %lums 后自动 DEV_READY", (unsigned long)g_disk_virt_at);
    usbd_cdc_virtual_attach();                  /* 虚拟板没有真 USB 中断, 直接伪造枚举完成 */
#endif

    /* ④ 主循环 */
    for (;;) {
        usbd_cdc_poll();                        /* 中断只置标志, 这里派发 */
        uart_cli_poll();

#if JY1_VIRTUAL_BOARD
        if (g_link.st == JY1_ST_READY && jy1_millis() >= g_disk_virt_at)
            jy1_link_on_disk(&g_link, true);    /* → DEV_READY → IDLE */
#endif

        jy1_link_poll(&g_link);                 /* ★ 按键采样+消抖 / 迁移 / 心跳 / 虚拟推进 */
        led_by_state(g_link.st);
        jy1_wdg_kick();
    }
}
