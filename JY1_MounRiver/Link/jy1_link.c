/*
 * ─────────────────────────────────────────────────────────────
 *  jy1_link.c —— 按键 + 状态机 实现
 *
 *  本文件是板端"业务"的唯一落点。U 盘 Host 批量传输在虚拟板阶段
 *  被 JY1_VIRTUAL_BOARD 包住: 不碰 EHCI/QH/qTD, 用一个假文件按
 *  5KB/批 自己 ACK 自己, 让上位机的 Busy→进度→弹窗 现在就能跑通。
 *  等真板回来, 把 #if JY1_VIRTUAL_BOARD 那个分支换成
 *  fat32_open("0:/SEND.TXT") + msc_read_sectors() 即可, 状态机不动。
 *
 *  Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
 *  SPDX-License-Identifier: Proprietary
 * ─────────────────────────────────────────────────────────────
 */
#include "jy1_link.h"
#include "jy1_bsp_version.h"
#include <string.h>
#include <stdio.h>
#include <string.h>
#pragma pack(push, 1)   /* ★ 断言必须在 pack 生效区内, 否则 sizeof=20 误报 */
#include <stddef.h>
typedef char jy1_chk_ready[(offsetof(jy1_p_ready_t, label)==14)?1:-1];
typedef char jy1_chk_start[(sizeof(jy1_p_start_t)==58)?1:-1];
typedef char jy1_chk_done [(sizeof(jy1_p_done_t)==8)?1:-1];
#pragma pack(pop)
/* ★ BSP v2.0: payload 定长对齐上位机 jy1_proto.py —— READY 16B / START 58B / DONE 8B (放在 pack 生效后) */

/* ---------- 日志: 板端串口(PB9, 115200)。jy1_dbg.h 里有 JY1_I/JY1_W ---------- */
#if defined(__JY1_DBG_H__)
#  define L_I(...)  JY1_I(__VA_ARGS__)
#  define L_W(...)  JY1_W(__VA_ARGS__)
#  define L_D(...)  JY1_D(__VA_ARGS__)
#else
#  define L_I(fmt, ...)  printf("[%5lu][I][LINK] " fmt "\r\n", (unsigned long)jy1_millis(), ##__VA_ARGS__)
#  define L_W(fmt, ...)  printf("[%5lu][W][LINK] " fmt "\r\n", (unsigned long)jy1_millis(), ##__VA_ARGS__)
#  define L_D(fmt, ...)  do {} while (0)
#endif

/* =============================================================
 *  CRC16 (CCITT-FALSE, init 0xFFFF, poly 0x1021)  —— 与上位机一致
 * ============================================================= */
uint16_t jy1_crc16(const uint8_t *p, uint32_t len)
{
    uint16_t crc = 0xFFFF;
    while (len--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (uint8_t i = 0; i < 8; i++)
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
    return crc;
}

/* =============================================================
 *  CRC32 (poly 0xEDB88320, 查表) —— 板子/PC 必须同一张表
 *  对拍基线: crc32("123456789") == 0xCBF43926
 * ============================================================= */
static uint32_t s_crc32_tab[256];
static uint8_t  s_crc32_ready;

static void jy1_crc32_tab_init(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (uint8_t k = 0; k < 8; k++)
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        s_crc32_tab[i] = c;
    }
    s_crc32_ready = 1;
}

uint32_t jy1_crc32(const uint8_t *p, uint32_t len)
{
    uint32_t c = 0xFFFFFFFFu;
    if (!s_crc32_ready) jy1_crc32_tab_init();
    while (len--) c = s_crc32_tab[(c ^ *p++) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* =============================================================
 *  组帧 / 拆帧
 * ============================================================= */
uint32_t jy1_frame_build(uint8_t *out, uint8_t cmd, uint8_t seq,
                         const void *payload, uint16_t plen)
{
    if (plen > JY1_PAYLOAD_MAX) plen = JY1_PAYLOAD_MAX;
    out[0] = JY1_SOF;
    out[1] = cmd;
    out[2] = (uint8_t)(seq);
    out[3] = (uint8_t)(plen & 0xFFu);          /* LEN 2B 小端 (无高位: 帧 ≤64B) */
    if (plen && payload) memcpy(&out[JY1_HDR_LEN], payload, plen);
    uint16_t crc = jy1_crc16(out, JY1_HDR_LEN + plen);
    out[JY1_HDR_LEN + plen + 0] = (uint8_t)(crc & 0xFFu);
    out[JY1_HDR_LEN + plen + 1] = (uint8_t)(crc >> 8);
    return JY1_HDR_LEN + plen + JY1_CRC_LEN;
}

bool jy1_frame_parse(const uint8_t *in, uint32_t n,
                     uint8_t *cmd, uint8_t *seq,
                     const uint8_t **payload, uint16_t *plen)
{
    if (n < JY1_HDR_LEN + JY1_CRC_LEN) return false;
    if (in[0] != JY1_SOF)               return false;

    uint16_t p = (uint16_t)in[2] | ((uint16_t)in[3] << 8);
    if ((uint32_t)(JY1_HDR_LEN + p + JY1_CRC_LEN) > n) return false;

    uint16_t crc = jy1_crc16(in, JY1_HDR_LEN + p);
    uint16_t got = (uint16_t)in[JY1_HDR_LEN + p] | ((uint16_t)in[JY1_HDR_LEN + p + 1] << 8);
    if (crc != got) return false;

    *cmd  = in[1];
    *seq  = in[2];          /* ★ BSP v2.0: 帧头 = SOF|CMD|SEQ|LEN_LE, seq 真取 in[2] (上位机回显校验) */
    *plen = p;
    *payload = p ? (in + JY1_HDR_LEN) : NULL;
    return true;
}

static void on_key_pressed(jy1_link_t *l);   /* 前向声明, 调试触发要用 */

/* =============================================================
 *  内部: 发一帧
 * ============================================================= */
static void link_tx(jy1_link_t *l, uint8_t cmd, const void *pl, uint16_t plen)
{
    uint8_t buf[JY1_FRAME_MAX];
    uint32_t n = jy1_frame_build(buf, cmd, l->seq_tx++, pl, plen);
    int r = jy1_link_send(buf, n);
    if (r == 0) {
        l->stat.tx_frame++;
        l->stat.tx_bytes += n;
    } else {
        L_W("EP1 IN 推送失败 cmd=0x%02X len=%lu r=%d", cmd, (unsigned long)n, r);
    }
}

/* =============================================================
 *  状态迁移
 * ============================================================= */
/* 工位调试: 没焊按键时, 串口/PC 发 "KEY" 走这里, 等价于 PC5 按一下 */
void jy1_link_key_trigger_for_debug(jy1_link_t *l)
{
    l->key_down_ms = jy1_millis();
    on_key_pressed(l);
}

void jy1_link_set_state(jy1_link_t *l, jy1_state_t s)
{
    if (l->st == s) return;
    l->prev       = l->st;
    l->st         = s;
    l->st_entered = jy1_millis();
    l->stat.state_cnt[s]++;
    L_I("state %s -> %s", jy1_state_name(l->prev), jy1_state_name(s));

    /* 进 BUSY 把计时基准打上; 进 IDLE 清掉上一轮传输上下文 */
    if (s == JY1_ST_BUSY) {
        l->t0  = jy1_millis();
        l->ack = 0;
        l->sent = 0;
#if JY1_VIRTUAL_BOARD
        l->virt_last = l->t0;
#endif
    }
    if (s == JY1_ST_IDLE) {
        l->sent = 0;
        l->ack  = 0;
        l->seq_tx = 0;
    }
}

/* =============================================================
 *  各状态出口动作
 * ============================================================= */
static void enter_ready(jy1_link_t *l)
{
    jy1_link_set_state(l, JY1_ST_READY);
    L_I("USB 枚举完成: VID=%04X PID=%04X, EP1IN=0x%02X EP2OUT=0x%02X EP3IN=0x%02X",
        JY1_USB_VID, JY1_USB_PID, JY1_EP_IN_DATA, JY1_EP_OUT_CMD, JY1_EP_IN_INT);
}

static void send_dev_ready(jy1_link_t *l)
{
    jy1_p_ready_t p;
    memset(&p, 0, sizeof(p));
    p.fs_type       = 1;                 /* FAT32 */
    p.lun           = 0;
    p.total_sectors = 60416448u;        /* 虚拟: 约 28.8GB */
    p.free_sectors  = 38123456u;        /* 虚拟: 约 18.2GB */
    p.msc_vidpid = 0x1A860086u;         /* 虚拟 U 盘也报沁恒号段; 真板取 ehci_get_dev()->id_vendor<<16|id_product */
    memcpy(p.label, "JY1", sizeof(p.label));   /* ★ 定长 4B, 只放 3 字符+0 (BSP v2.0) */

    link_tx(l, JY1_CMD_DEV_READY, &p, (uint16_t)sizeof(p));   /* 16B */
    L_I("DEV_READY → PC  fs=FAT32 total=%lu free=%lu lbl=\"%s\"",
        (unsigned long)p.total_sectors, (unsigned long)p.free_sectors, p.label);
    jy1_link_set_state(l, JY1_ST_IDLE);
}

static void send_dev_gone(jy1_link_t *l)
{
    link_tx(l, JY1_CMD_DEV_GONE, NULL, 0);
    L_W("DEV_GONE → PC  (U 盘拔出)");
    jy1_link_set_state(l, JY1_ST_READY);
}

/* 按键按下: 组 START_XFER 并进 BUSY */
static void on_key_pressed(jy1_link_t *l)
{
    l->stat.key_press++;

    if (l->st == JY1_ST_BUSY) {          /* 传长按=取消, 这里简化成忽略 */
        L_W("BUSY 中忽略按键(长按取消未使能)");
        return;
    }
    if (l->st != JY1_ST_IDLE) {
        L_W("按键在 %s 态按下, 丢弃 (要等 Idle 绿灯)", jy1_state_name(l->st));
        /* 仍上报一次按键事件, 方便上位机调试窗看到"键确实按到了" */
        jy1_p_key_t k; k.key_id = 0; k.press_cnt = (uint8_t)l->stat.key_press; k.debounce_ms = JY1_KEY_DEBOUNCE_MS;
        link_tx(l, JY1_CMD_KEY_EVT, &k, (uint16_t)sizeof(k));
        return;
    }

    /* ---- 组《发送文件》描述符 ---- */
    jy1_p_start_t p;
    memset(&p, 0, sizeof(p));

#if JY1_VIRTUAL_BOARD
    /* 虚拟板: 没有 U 盘, 用假文件。CRC32 对一段固定的伪内容算一次,
     * 目的是让上位机那边能跑完整的 crc 比对流程(虚拟内容全 0x5A) */
    static uint8_t s_virt_buf[256];
    static uint8_t s_virt_init;
    static uint32_t s_virt_crc;
    if (!s_virt_init) {                 /* 虚拟内容全 0x5A, 只算一次, 和上位机对拍用 */
        memset(s_virt_buf, 0x5A, sizeof(s_virt_buf));
        uint32_t crc = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < JY1_VIRT_FILE_SIZE; i += sizeof(s_virt_buf)) {
            uint32_t n = (JY1_VIRT_FILE_SIZE - i) > sizeof(s_virt_buf)
                       ? sizeof(s_virt_buf) : (JY1_VIRT_FILE_SIZE - i);
            crc = jy1_crc32_stream(crc, s_virt_buf, n);
        }
        s_virt_crc = crc ^ 0xFFFFFFFFu;
        s_virt_init = 1;
    }
    p.crc32 = s_virt_crc;
    p.size  = JY1_VIRT_FILE_SIZE;
    snprintf(p.name, sizeof(p.name), "%s", JY1_VIRT_FILE_NAME);
#else
    /* 真板: fat32_open("0:/SEND.TXT") → 拿 size, 边读边算 crc32 */
    p.size = g_fat_dirent.size;
    p.crc32 = fat32_file_crc32(fs, &g_fat_dirent);
    snprintf(p.name, sizeof(p.name), "%s", g_fat_dirent.name);
#endif

    /* ★ START_XFER 必须塞进 64B 单包: 4 头 + 72 体会爆, 所以按 54B 截断名字 */
    link_tx(l, JY1_CMD_START_XFER, &p, (uint16_t)sizeof(p));   /* ★ payload 定长 58 → 整帧 64B 单包, 与上位机 unpack_start 对齐 */

    L_I("key pressed → START_XFER \"%s\" size=%lu crc=0x%08X",
        p.name, (unsigned long)p.size, (unsigned int)p.crc32);
    jy1_link_set_state(l, JY1_ST_BUSY);
}

/* BUSY 里推一批数据(虚拟板) */
static void busy_pump_virtual(jy1_link_t *l)
{
    uint32_t now = jy1_millis();
    if (now - l->virt_last < 8u) return;        /* 8ms 一批 → 80 批 ≈ 640ms 走完 400KB */
    l->virt_last = now;

    uint32_t remain = l->file_size - l->sent;
    uint32_t n = (remain > JY1_VIRT_CHUNK) ? JY1_VIRT_CHUNK : remain;

    /* 真板这里换成: msc_read_sectors(...) → 切 51B/帧 → link_tx(DATA_CHUNK)
     * 虚拟板省掉批量端点, 只把 offset 往前推, 不等 ACK 也走(上位机 ACK 照样收) */
    l->sent += n;

    /* 进度每 12.5% 打一条, 别刷屏 */
    if ((l->sent % (JY1_VIRT_FILE_SIZE / 8u)) < JY1_VIRT_CHUNK) {
        L_D("BUSY %lu/%lu (%lu%%)", (unsigned long)l->sent, (unsigned long)l->file_size,
            (unsigned long)(l->sent * 100u / l->file_size));
    }

    if (l->sent >= l->file_size) {
        jy1_p_done_t d;
        d.crc32 = l->file_crc;
        d.ms    = jy1_millis() - l->t0;
        link_tx(l, JY1_CMD_XFER_DONE, &d, (uint16_t)sizeof(d));
        L_I("XFER_DONE crc=0x%08X ms=%lu sent=%lu (虚拟板, 未走批量端点)",
            (unsigned int)d.crc32, (unsigned long)d.ms, (unsigned long)l->sent);
        jy1_link_set_state(l, JY1_ST_DONE);
    }
}

/* =============================================================
 *  按键采样 (20ms 消抖, 下降沿触发)
 * ============================================================= */
static void key_sample(jy1_link_t *l)
{
    uint32_t now = jy1_millis();
    uint8_t  raw = jy1_key_read() ? 1u : 0u;

    if (raw != l->key_raw_last) {
        l->key_raw_last = raw;
        l->key_change_ms = now;
    }
    if ((now - l->key_change_ms) >= JY1_KEY_DEBOUNCE_MS && raw != l->key_stable) {
        l->key_stable = raw;

        if (l->key_stable) {                       /* 去抖确认: 按下了 */
            l->key_down_ms = now;
            on_key_pressed(l);
        } else {                                   /* 松开了 */
            uint32_t held = now - l->key_down_ms;
            l->key_down_ms = 0;
            if (held >= JY1_KEY_LONG_PRESS_MS && l->st == JY1_ST_BUSY) {
                L_W("长按 %lums → 取消传输", (unsigned long)held);
                jy1_link_set_state(l, JY1_ST_IDLE);
            }
        }
    }
}

/* =============================================================
 *  对外 API
 * ============================================================= */
void jy1_link_init(jy1_link_t *l)
{
    memset(l, 0, sizeof(*l));
    if (!s_crc32_ready) jy1_crc32_tab_init();

    l->st           = JY1_ST_DETECTING;
    l->st_entered   = jy1_millis();
    l->key_raw_last = jy1_key_read() ? 1u : 0u;
    l->key_stable   = l->key_raw_last;
    l->pc_last_rx   = l->st_entered;
    l->hb_last_tx   = l->st_entered;
    l->stat.state_cnt[JY1_ST_DETECTING]++;

#if JY1_VIRTUAL_BOARD
    /* 虚拟文件名/大小先摆好, 真按下键时再算 crc */
    snprintf(l->file_name, sizeof(l->file_name), "%s", JY1_VIRT_FILE_NAME);
    l->file_size = JY1_VIRT_FILE_SIZE;
#endif

    L_I("init OK — VID=%04X PID=%04X, KEY=PC5(low-active, debounce %u ms), virtual_board=%d",
        JY1_USB_VID, JY1_USB_PID, (unsigned)JY1_KEY_DEBOUNCE_MS, JY1_VIRTUAL_BOARD);
    L_I("crc32 self-test \"123456789\" = 0x%08X (期望 0xCBF43926)",
        (unsigned int)jy1_crc32((const uint8_t *)"123456789", 9));
}

void jy1_link_on_usb_configured(jy1_link_t *l)
{
    /* SET_CONFIGURATION(1) 走完, 端点已配, 这就是上位机的 Ready */
    if (l->st == JY1_ST_DETECTING || l->st == JY1_ST_ERROR) enter_ready(l);
}

void jy1_link_on_usb_detached(jy1_link_t *l)
{
    l->disk_mounted = 0;
    L_W("Type-C 拔出 → DETECTING");
    jy1_link_set_state(l, JY1_ST_DETECTING);
}

void jy1_link_on_disk(jy1_link_t *l, bool mounted)
{
    if (mounted) {
        l->disk_mounted = 1;
        if (l->st == JY1_ST_READY || l->st == JY1_ST_ERROR ||
            l->st == JY1_ST_DONE) {
            send_dev_ready(l);                 /* → IDLE, 上位机握手成功 */
        } else {
            L_D("disk up 但当前态 %s, 不重复发 DEV_READY", jy1_state_name(l->st));
        }
    } else {
        l->disk_mounted = 0;
        if (l->st == JY1_ST_IDLE || l->st == JY1_ST_BUSY || l->st == JY1_ST_DONE)
            send_dev_gone(l);                  /* → READY */
    }
}

bool jy1_link_on_rx(jy1_link_t *l, const uint8_t *buf, uint32_t n)
{
    uint8_t cmd, seq;
    const uint8_t *pl;
    uint16_t plen;

    if (!jy1_frame_parse(buf, n, &cmd, &seq, &pl, &plen))
        return false;                       /* 文本命令, 交回老解析器 */

    l->pc_last_rx = jy1_millis();           /* 收到任何合法帧都算 PC 活着 */
    l->stat.rx_frame++;

    switch (cmd) {
    case JY1_CMD_ACK: {
        uint32_t off = 0;
        if (plen >= 4) off = (uint32_t)pl[0] | ((uint32_t)pl[1] << 8) |
                                 ((uint32_t)pl[2] << 16) | ((uint32_t)pl[3] << 24);
        l->ack = off;
        if (l->st == JY1_ST_BUSY)
            L_D("ACK next_offset=%lu (sent=%lu)", (unsigned long)off, (unsigned long)l->sent);
        break;
    }
    case JY1_CMD_NACK_RETRY:
        if (l->st == JY1_ST_BUSY) {
            uint32_t off = (plen >= 4) ? ((uint32_t)pl[0] | ((uint32_t)pl[1] << 8) |
                           ((uint32_t)pl[2] << 16) | ((uint32_t)pl[3] << 24)) : 0;
            l->sent = off;                  /* 回退重发 */
            L_W("NACK → 回退到 offset=%lu 重发", (unsigned long)off);
        }
        break;

    case JY1_CMD_HEARTBEAT_ACK:
        /* PC 回的心跳, 啥也不干, pc_last_rx 上面已经刷新 */
        break;

    default:
        l->stat.rx_bad++;
        L_W("收到未知 CMD=0x%02X len=%u", cmd, plen);
        return true;
    }
    return true;
}

void jy1_link_poll(jy1_link_t *l)
{
    uint32_t now = jy1_millis();

    /* ① 按键 —— 任何态都采样, 只在 IDLE 里真的起传输 */
    key_sample(l);

    /* ② 状态机 */
    switch (l->st) {

    case JY1_ST_DETECTING:
        /* 等 usbd_cdc 的 SET_CONFIGURATION 回调把状态推到 READY */
        break;

    case JY1_ST_READY:
        /* 等 U 盘: 真板 = Host 枚举+fat32_mount 成功后 jy1_link_on_disk(true)
         *        虚拟板 = main 里上电 300ms 后调一次 jy1_link_on_disk(true) */
        break;

    case JY1_ST_IDLE:
        if (!l->disk_mounted) { jy1_link_set_state(l, JY1_ST_READY); break; }
        break;

    case JY1_ST_BUSY:
#if JY1_VIRTUAL_BOARD
        busy_pump_virtual(l);               /* ★ 虚拟板: 不碰 USB Host 批量端点 */
#else
        /* 真板: 按 l->ack 从 FAT32 簇链读下一批 → 切 51B 帧 → link_tx(DATA_CHUNK)
         *       发完 XFER_DONE。状态机骨架完全一样, 只换数据源。 */
        busy_pump_fat32(l, &g_fs, &g_msc);
#endif
        /* PC 掉线保护 */
        if (now - l->pc_last_rx > JY1_PC_TIMEOUT_MS) {
            L_W("PC %u ms 没回帧 → 判掉线, BUSY 中止", (unsigned)JY1_PC_TIMEOUT_MS);
            jy1_link_set_state(l, JY1_ST_ERROR);
        }
        break;

    case JY1_ST_DONE:
        if (now - l->st_entered >= JY1_DONE_HOLD_MS)
            jy1_link_set_state(l, l->disk_mounted ? JY1_ST_IDLE : JY1_ST_READY);
        break;

    case JY1_ST_ERROR:
        /* 1s 后自己爬回 READY, 让上位机能自动重连上 */
        if (now - l->st_entered >= 1000u)
            jy1_link_set_state(l, l->disk_mounted ? JY1_ST_IDLE : JY1_ST_READY);
        break;

    default:
        break;
    }

    /* ③ 心跳: 500ms 一发, 顺带把当前状态塞给上位机做双保险 */
    if (now - l->hb_last_tx >= JY1_HEARTBEAT_MS) {
        jy1_p_hb_t h;
        h.uptime_ms = now;
        link_tx(l, JY1_CMD_HEARTBEAT, &h, (uint16_t)sizeof(h));
        l->hb_last_tx = now;
    }
}

/* -------------------------------------------------------------
 *  流式 CRC32 (分段累加) —— 上位机 Protocol.h 里同一套
 *  真板读 U 盘时按扇区一段段喂, 虚拟板拿它算 0x5A 填充文件的校验值
 * ------------------------------------------------------------- */
uint32_t jy1_crc32_stream(uint32_t crc, const uint8_t *p, uint32_t len)
{
    if (!s_crc32_ready) jy1_crc32_tab_init();
    while (len--) crc = s_crc32_tab[(crc ^ *p++) & 0xFFu] ^ (crc >> 8);
    return crc;
}
