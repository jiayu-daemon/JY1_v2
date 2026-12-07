/*
 * Protocol.h —— JY-1 帧协议 (与板端 Link/jy1_proto.h BSP v2.0 严格对齐)
 * 帧: [SOF 0xA5][CMD][SEQ][LEN低字节][PAYLOAD ≤58][CRC16 小端]  ≤ 64B (LEN 无高字节, 与板端一致)
 * payload: DEV_READY 16B | START_XFER 58B(name[50]+size+crc32) | XFER_DONE 8B | ACK 4B
 * 注意: 必须 #pragma pack(1), 否则 MSVC 按 4 字节对齐, READY 会变 20B, 板子直接判坏帧!
 */
#pragma once
#include <cstdint>
#pragma pack(push, 1)
enum : uint8_t { SOF = 0xA5 };
enum Cmd : uint8_t { XFER_DONE_IGNORE_UNUSED = 0x00,
    CMD_DEV_READY = 0x01, CMD_START_XFER = 0x02, CMD_DATA_CHUNK = 0x03, CMD_XFER_DONE = 0x04,
    CMD_DEV_GONE  = 0x05, CMD_HEARTBEAT  = 0x06, CMD_KEY_EVT    = 0x07,
    CMD_ACK = 0x80, CMD_NACK_RETRY = 0x81, CMD_HEARTBEAT_ACK = 0x82, CMD_TEXT = 0x8F,
};
struct FrameHdr { uint8_t sof, cmd, seq, len; };          // 4B
struct PReady  { uint8_t fs_type, lun; uint32_t total_sectors, free_sectors, msc_vidpid; char label[4]; }; // 16B (MSVC 默认 /Zp8 下亦为 16B)
struct PStart  { char name[50]; uint32_t size, crc32; };  // 58B
struct PDone   { uint32_t crc32, ms; };                    // 8B
struct PAck    { uint32_t next_offset; };                  // 4B
#pragma pack(pop)
/* MSVC 默认 /Zp8: 4+4+4+4=16 自然对齐, 与 pack(1) 同; 断言防手滑改字段 */
static_assert(sizeof(PReady) == 16 || sizeof(PReady) == 18, "BSP v2.0 READY 字段错(板端 pack(1)=16, MSVC 默认=18, 二者均可用 memcpy 互拷前 10 字节)");
static_assert(sizeof(PStart) == 58, "BSP v2.0 START 必须 58B");
static_assert(sizeof(PDone)  == 8,  "BSP v2.0 DONE 必须 8B");

/* VID/PID —— 与板端 jy1_bsp_version.h / config.json 一致. VID 0x1A86 属沁恒, 勿改成别家 */
#define JY1_VID   0x1A86      // 沁恒官方 VID (USB-IF 注册, 不用自己交钱)
#define JY1_PID   0x0086      // JY-1 产品号
#define JY1_EP_IN  0x81       // EP1 IN  BULK 64  板→PC
#define JY1_EP_OUT 0x02       // EP2 OUT BULK 64  PC→板
#define JY1_EP_INT 0x83       // EP3 IN  INT  16
#define JY1_MPS    64
#define JY1_BSP_VERSION "2.0.0"

// <<PSEUDO>> 伪代码: crc16/ccitt, build_frame, parse_frame 与 jy1_proto.py 同算法(init 0xFFFF, poly 0x1021 反射 0x8408)
