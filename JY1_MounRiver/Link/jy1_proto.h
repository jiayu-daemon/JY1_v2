/*
 * ─────────────────────────────────────────────────────────────
 *  jy1_proto.h —— JY-1 "姜研1号" 板端 ↔ DI-Sotwave-fshs 上位机 帧协议
 *
 *  Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
 *  硬件平台 : CHxxx (CH563 编程模型, 芯片型号保密)
 *  板卡署名 : 沁恒微电子 · 南京市宁双路 18 号
 *  开发工具 : MounRiver Studio (MRS) — © Nanjing Qinheng Microelectronics Co., Ltd.
 *
 *  说明 : 本文件为原创实现, 未复制 WCH SDK 源码。
 *         VID 0x1A86 为南京沁恒微电子股份有限公司合法注册的 Vendor ID,
 *         此处仅在本单位沁恒方案产品内沿用; PID 0x0086 为本项目自分配产品号。
 *         "CHxxx"/"WCH"/"沁恒"/"MounRiver" 均为沁恒商标, 仅作平台署名。
 *
 *  SPDX-License-Identifier: Proprietary
 * ─────────────────────────────────────────────────────────────
 */
#ifndef __JY1_PROTO_H__
#define __JY1_PROTO_H__

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ======================= USB 身份 =========================== */
#define JY1_USB_VID             0x1A86u     /* 沁恒官方 VID（USB-IF 注册，方案内沿用） */
#define JY1_USB_PID             0x0086u     /* JY-1 自分配 PID                        */
#define JY1_USB_STR_MFR         "WCH - Nanjing Ningshuang Rd.18"
#define JY1_USB_STR_PROD        "JY-1 CDC Bridge"
#define JY1_USB_STR_SER         "JY1-00000001"

/* ======================= 帧格式 ============================= */
/*
 *  offset: 0     1     2..3    4..      len-2..len-1
 *         [SOF][CMD][LEN(LE)][PAYLOAD][  CRC16   ]
 *  LEN = payload 字节数 (不含头 4 字节与尾 2 字节)
 *  整帧 <= 64 (全速 BULK 单包), 故 PAYLOAD <= 58
 *  CRC16: CCITT-FALSE, init 0xFFFF, poly 0x1021, 覆盖 [0 .. 4+LEN)
 */
#define JY1_SOF                 0xA5u
#define JY1_FRAME_MAX           64u
#define JY1_HDR_LEN             4u
#define JY1_CRC_LEN             2u
#define JY1_PAYLOAD_MAX         (JY1_FRAME_MAX - JY1_HDR_LEN - JY1_CRC_LEN)   /* 58 */

/* ======================= 命令字 ============================= */
/* 板 → PC */
#define JY1_CMD_DEV_READY       0x01u   /* U 盘 mount 成功, 握手                     */
#define JY1_CMD_START_XFER      0x02u   /* 按键按下, 开始传《发送文件》               */
#define JY1_CMD_DATA_CHUNK      0x03u   /* 数据块 (本轮虚拟板不上批量数据, 仅留定义)  */
#define JY1_CMD_XFER_DONE       0x04u   /* 传完                                      */
#define JY1_CMD_DEV_GONE        0x05u   /* U 盘拔出                                  */
#define JY1_CMD_HEARTBEAT       0x06u   /* 500ms 一发, PC 3s 收不到判掉线            */
#define JY1_CMD_KEY_EVT         0x07u   /* 纯按键事件(调试用, 不带文件)               */
/* PC → 板 */
#define JY1_CMD_ACK             0x80u   /* 流控: 告诉板子下一个 offset                */
#define JY1_CMD_NACK_RETRY      0x81u
#define JY1_CMD_HEARTBEAT_ACK   0x82u
#define JY1_CMD_TEXT            0x8Fu   /* 调试文本(串口兼容口, 非协议帧)             */

/* ======================= 端点 (与 usb_desc.c / jy1_conf.h 一致) ==== */
#define JY1_EP_IN_DATA          0x81u   /* EP1 IN  BULK 64  → PC 收板子数据           */
#define JY1_EP_OUT_CMD          0x02u   /* EP2 OUT BULK 64  ← PC 发 ACK/心跳          */
#define JY1_EP_IN_INT           0x83u   /* EP3 IN  INT  16  状态通知                  */
#define JY1_EP_MPS              64u

/* ======================= payload 结构 (1 字节对齐, 小端) ======== */
#pragma pack(push, 1)

typedef struct {                 /* DEV_READY  ★BSP v2.0 定长 16B (上位机同) */
    uint8_t  fs_type;            /* 1=FAT32 2=FAT16 0=无文件系统 */
    uint8_t  lun;
    uint32_t total_sectors;
    uint32_t free_sectors;
    uint32_t msc_vidpid;         /* U 盘自己的 VID:PID (高16=VID,低16=PID), 虚拟板填 0 */
    char     label[4];           /* ★ 卷标截断 3 字符+0: 1+1+4+4+4+4 = 16B 定长 */
} jy1_p_ready_t;                 /* sizeof = 16, 上位机 jy1_proto.py 同 */
/* START_XFER: name[50] + size + crc32 = 58B, +4B 头 +2B CRC = 64B 单包 */
#define JY1_START_NAME_LEN      50u

typedef struct {                 /* START_XFER ★BSP v2.0 定长 58B */
    char     name[JY1_START_NAME_LEN];
    uint32_t size;
    uint32_t crc32;
} jy1_p_start_t;                 /* sizeof = 58 → 整帧 64B 单包; jy1_link.c 有静态断言锁死 */

typedef struct {                 /* XFER_DONE 8B */
    uint32_t crc32;
    uint32_t ms;
} jy1_p_done_t;

typedef struct {                 /* ACK 4B */
    uint32_t next_offset;
} jy1_p_ack_t;

typedef struct {                 /* HEARTBEAT 4B */
    uint32_t uptime_ms;
} jy1_p_hb_t;

typedef struct {
    uint8_t  key_id;             /* 0 = 唯一按键 */
    uint8_t  press_cnt;          /* 累计按下次数, 便于上位机判丢事件 */
    uint16_t debounce_ms;
} jy1_p_key_t;

#pragma pack(pop)

/* 编译期卡尺寸: 上位机 DI-Sotwave-fshs/Protocol.h 必须完全一致 */

/* ======================= 工具函数 =========================== */
uint16_t jy1_crc16(const uint8_t *p, uint32_t len);
uint32_t jy1_crc32(const uint8_t *p, uint32_t len);      /* poly 0xEDB88320, 查表 */
uint32_t jy1_crc32_stream(uint32_t crc, const uint8_t *p, uint32_t len); /* 分块累加 */
#define JY1_CRC32_INIT 0xFFFFFFFFu

/* 组帧: 返回写进 out 的字节数(一定 <= JY1_FRAME_MAX) */
uint32_t jy1_frame_build(uint8_t *out, uint8_t cmd, uint8_t seq,
                         const void *payload, uint16_t plen);
/* 拆帧: 成功返回 true 并填 cmd/seq/payload/plen (payload 指向 in 内部, 别久留) */
bool     jy1_frame_parse(const uint8_t *in, uint32_t n,
                         uint8_t *cmd, uint8_t *seq,
                         const uint8_t **payload, uint16_t *plen);

#ifdef __cplusplus
}
#endif
#endif /* __JY1_PROTO_H__ */
