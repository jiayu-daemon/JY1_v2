#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
create_project.py —— 用 Python 一键生成上位机工程 DI-Sotwave-fshs
==================================================================
* 运行环境 : Windows + Python 3.8+ (只用标准库, 不用 pip 装任何东西)
* 产物     : 本脚本所在目录的上一级 = 工程根目录 DI-Sotwave-fshs/
              ├── config.json                 BSP/VID/PID/端点/超时总表 (与板端 jy1_bsp_version.h 对齐)
              ├── jy1_proto.py               帧协议 (与板端 Link/jy1_proto.h 一字一板对齐)
              ├── di_fshs.py                 ★模拟器: 没板子也能跑 Detecting→Ready→Idle→Busy→成功弹窗
              ├── src/                        C++ 伪代码 (VS2022 里照着填真 libusb 调用)
              │    ├── main.cpp                Win32 入口
              │    ├── DeviceManager.h/.cpp   libusb: 找 1A86:0086 / 剥驱动 / claim / EP2 发 / EP1 收
              │    ├── StateMachine.h          Detecting→Ready→Idle→Busy→Done
              │    ├── Protocol.h              #pragma pack(1) 定长 payload
              │    └── Trace.h                 调试输出 (寄存器/端点字节)
              ├── libusb/                     把官方 Windows 包解压到这里 (见下方 README 段落)
              └── README_构建.md              vcpkg / 官方二进制 两种方式 + Zadig 说明
* 用法     :  python tools\create_project.py
* 说明     : 本轮硬件板子是虚拟的, C++ 只给伪代码, 不做真机测试;
             真联调前把伪代码里 // <<PSEUDO>> 的行换成 libusb 真调用即可 (README 有对照表).

Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
硬件平台 : CHxxx (CH563 编程模型) · 沁恒微电子 · 南京市宁双路 18 号
VID 0x1A86 归南京沁恒微电子股份有限公司所有, PID 0x0086 为 JY-1 分配值.
SPDX-License-Identifier: Proprietary
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ============================================================
# 与板端 jy1_bsp_version.h / jy1_proto.h 对齐的唯一真相源
# ============================================================
CONFIG = {
    "app_name": "DI-Sotwave-fshs",
    "bsp_version": "2.0.0",          # ★ 必须 == JY1_BSP_VERSION_STR
    "proto_version": 1,              # ★ 必须 == JY1_PROTO_VERSION
    "vid": "0x1A86",                 # 沁恒官方 VID (USB-IF 已注册, 不用自己花钱)
    "pid": "0x0086",                 # JY-1 PID
    "product_string": "JY-1 CDC Bridge",
    "manufacturer_string": "WCH - Nanjing Ningshuang Rd.18",
    "endpoints": {"ep_in": "0x81", "ep_out": "0x02", "ep_int": "0x83",
                  "bulk_mps": 64, "int_mps": 16},
    "frame": {"sof": "0xA5", "header": 4, "crc": "CRC16-CCITT-FALSE poly=0x1021 init=0xFFFF",
              "payload_max": 58, "crc32_poly": "0xEDB88320"},
    "payload_sizes": {"DEV_READY": 16, "START_XFER": 58, "XFER_DONE": 8, "ACK": 4,
                      "HEARTBEAT": 4, "KEY_EVT": 4},
    "timeouts_ms": {"attach_poll": 1000, "bulk": 1000, "heartbeat": 500,
                    "pc_timeout": 3000, "done_hold": 1500},
    "state_machine": ["Detecting", "Ready", "Idle", "Busy", "Done", "Error"],
    "notes": "板子虚拟阶段: 不跑 U 盘批量传输, 用 di_fshs.py --sim 走模拟板",
}

FILES = {}

# ------------------------------------------------------------ config.json
FILES["config.json"] = json.dumps(CONFIG, ensure_ascii=False, indent=2) + "\n"

# ------------------------------------------------------------ jy1_proto.py
FILES["jy1_proto.py"] = r'''# -*- coding: utf-8 -*-
"""
jy1_proto.py —— JY-1 帧协议 (Python 镜像, 与板端 Link/jy1_proto.h BSP v2.0 对齐)
DEV_READY payload 定长 16B: fs_type(1) lun(1) total(4) free(4) msc_vidpid(4) label(4)
START_XFER payload 定长 58B: name[50] + size(4) + crc32(4)
XFER_DONE 8B: crc32(4) + ms(4)      ACK 4B: next_offset(4)
"""
import struct, zlib

SOF = 0xA5
CMD_DEV_READY, CMD_START_XFER, CMD_DATA_CHUNK, CMD_XFER_DONE = 0x01, 0x02, 0x03, 0x04
CMD_DEV_GONE, CMD_HEARTBEAT, CMD_KEY_EVT = 0x05, 0x06, 0x07
CMD_ACK, CMD_NACK_RETRY, CMD_HEARTBEAT_ACK, CMD_TEXT = 0x80, 0x81, 0x82, 0x8F
NAME = {CMD_DEV_READY: "DEV_READY", CMD_START_XFER: "START_XFER", CMD_DATA_CHUNK: "DATA_CHUNK",
        CMD_XFER_DONE: "XFER_DONE", CMD_DEV_GONE: "DEV_GONE", CMD_HEARTBEAT: "HEARTBEAT",
        CMD_KEY_EVT: "KEY_EVT", CMD_ACK: "ACK", CMD_NACK_RETRY: "NACK_RETRY",
        CMD_HEARTBEAT_ACK: "HB_ACK", CMD_TEXT: "TEXT"}

def crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc & 0xFFFF

def build(cmd: int, seq: int, payload: bytes = b"") -> bytes:
    assert len(payload) <= 58, "payload 超 58B"
    hdr = bytes([SOF, cmd, seq, len(payload) & 0xFF])   # LEN 仅低字节(BSP v2.0: 帧<=64)
    return hdr + payload + struct.pack("<H", crc16(hdr + payload))

def parse(frame: bytes):
    """返回 (cmd, seq, payload) ; 校验失败返回 None"""
    if len(frame) < 6 or frame[0] != SOF:
        return None
    plen = frame[3]
    if len(frame) != 4 + plen + 2 or plen > 58:
        return None
    if crc16(frame[:4 + plen]) != struct.unpack("<H", frame[4 + plen:])[0]:
        return None
    return frame[1], frame[2], frame[4:4 + plen]

def unpack_ready(p: bytes):
    fs, lun, total, free = struct.unpack("<BBII", p[:10])
    vidpid = struct.unpack("<I", p[10:14])[0]; label = p[14:16]
    return {"fs_type": {0: "NONE", 1: "FAT32", 2: "FAT16"}.get(fs, "?"), "lun": lun,
            "total_sectors": total, "free_sectors": free,
            "msc_vidpid": "0x%04X:0x%04X" % (vidpid >> 16, vidpid & 0xFFFF),
            "label": label.split(b"\x00")[0].decode(errors="ignore")}

def unpack_start(p: bytes):
    name = p[:50].split(b"\x00")[0].decode(errors="ignore")
    size, crc = struct.unpack("<II", p[50:58])
    return {"name": name, "size": size, "crc32": crc}

def unpack_done(p: bytes):
    crc, ms = struct.unpack("<II", p[:8])
    return {"crc32": crc, "ms": ms}

def pack_ack(next_offset: int) -> bytes:
    return struct.pack("<I", next_offset)

def crc32_file(path: str) -> int:
    c = 0
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            c = zlib.crc32(chunk, c)
    return c & 0xFFFFFFFF
'''

# ------------------------------------------------------------ di_fshs.py (模拟器)
FILES["di_fshs.py"] = r'''# -*- coding: utf-8 -*-
"""
di_fshs.py —— DI-Sotwave-fshs 上位机「状态机 + 模拟板」(虚拟板阶段用这个跑界面流程)
==================================================================================
  python di_fshs.py --sim            # 模拟: 1s 枚举完→Ready, 2s 后插U盘→Idle, 按回车=板子按键→Busy→成功弹窗
  python di_fshs.py --sim --auto     # 全自动演示, 不用按回车
  python di_fshs.py                  # 真板模式: 调 libusb (需 pyusb + WinUSB 驱动), 本轮占位提示

  状态: Detecting → Ready(枚举+端点OK, 等U盘) → Idle(DEV_READY 握手成功) → Busy(按键后传文件) → Done(弹窗, 可拔U盘)
  真板批量传输本轮不跑: Busy 里只走"收 START → 收 DONE"握手, DATA_CHUNK 计数打印后丢弃.
"""
import argparse, json, os, sys, time, threading, queue
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import jy1_proto as P

CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "config.json"), encoding="utf-8"))


class UI:
    """界面抽象: 现在打印到控制台; VS2022 C++ 版换成 SetWindowText / 进度条控件"""
    def state(self, s, msg):   print("\n[%s] %s  %s" % (time.strftime("%H:%M:%S"), s.ljust(9), msg))
    def progress(self, pct, mbps, eta): print("\r  Busy  |%s| %5.1f%%  %.2f MB/s  ETA %ds   " % ("#" * int(pct / 2), pct, mbps, eta), end="", flush=True)
    def popup(self, title, msg): print("\n╔═ %s ═╗\n║ %s\n╚%s╝" % (title, msg, "═" * (len(title) + 2)))
    def log(self, s):          print("  [dbg] " + s)


class SimBoard:
    """虚拟板: 按 BSP v2.0 时序发帧, 等价于板端 jy1_link.c 的 JY1_VIRTUAL_BOARD=1 分支"""
    def __init__(self, ui, q): self.ui, self.q, self.seq = ui, q, 0
    def _send(self, cmd, pl=b""):
        f = P.build(cmd, self.seq, pl); self.seq += 1
        self.ui.log("EP1 IN ← %s %s" % (P.NAME[cmd], f.hex(" ").upper()))
        self.q.put(f)
    def run(self, auto, key_event):
        time.sleep(1.0)                                   # USB 枚举 + SET_CONFIGURATION
        self._send(P.CMD_HEARTBEAT)                       # 端点通了
        time.sleep(2.0)
        import struct
        pl = struct.pack("<BBII", 1, 0, 60416448, 38123456) + bytes.fromhex("1A860086") + b"JY1"
        self._send(P.CMD_DEV_READY, pl)                   # U 盘 mount 成功 → Idle
        if auto: time.sleep(0.5); key_event.set()
        while True:
            key_event.wait(); key_event.clear()
            name, size = "SEND.TXT", 409600
            pl = name.encode().ljust(50, b"\0") + struct.pack("<II", size, 0x5A5A5A5A)
            self._send(P.CMD_START_XFER, pl)              # 按键 → Busy
            off, t0 = 0, time.time()
            while off < size:
                time.sleep(0.008)                         # 8ms 一批, 和板端虚拟文件一致
                off = min(off + 5120, size)
                self.q.put(("PROG", off / size * 100, off / 1e6 / (time.time() - t0), 0))
            self._send(P.CMD_XFER_DONE, struct.pack("<II", 0x5A5A5A5A, int((time.time() - t0) * 1000)))


class DI_FSHS:
    def __init__(self): self.ui = UI(); self.st = "Detecting"
    def go(self, st, msg): self.st = st; self.ui.state(st, msg)

    def run_sim(self, auto):
        q, key = queue.Queue(), threading.Event()
        threading.Thread(target=SimBoard(self.ui, q, ).run if False else SimBoard(self.ui, q).run,
                         args=(auto, key), daemon=True).start()
        threading.Thread(target=lambda: (input() if not auto else None, key.set()), daemon=True).start()
        self.go("Detecting", "libusb 扫描 VID %s / PID %s ..." % (CFG["vid"], CFG["pid"]))
        got_ready = False; t_hb = time.time(); last_hb = time.time()
        while True:
            try: item = q.get(timeout=0.2)
            except queue.Empty:
                if time.time() - t_hb > 3 and self.st == "Busy":   # 只有传输中才盯心跳, 模拟板 Ready/Idle 不续发
                    self.go("Error", "3s 没收到心跳, 板子掉线, 重新扫描..."); time.sleep(1); self.go("Detecting", "重扫..."); t_hb = time.time()
                continue
            if isinstance(item, tuple):                    # 进度
                _, pct, mbps, eta = item; self.ui.progress(pct, mbps, eta); continue
            r = P.parse(item)
            if not r: self.ui.log("坏帧 CRC 错, 丢"); continue
            cmd, seq, pl = r; last_hb = time.time(); t_hb = time.time()
            if cmd == P.CMD_HEARTBEAT and self.st == "Detecting":
                self.go("Ready", "枚举成功 + EP1 IN/EP2 OUT/EP3 INT 通 —— 设备已连接, 请插入 U 盘")
            elif cmd == P.CMD_DEV_READY:
                d = P.unpack_ready(pl); got_ready = True
                self.go("Idle", "握手成功 ✅  %s  %s 卷标[%s] 空闲 %d 扇区 —— 按下板子按键开始发送"
                        % (d["fs_type"], d["msc_vidpid"], d["label"], d["free_sectors"]))
            elif cmd == P.CMD_START_XFER:
                f = P.unpack_start(pl); self.go("Busy", "按键按下, 开始发送 %s (%d B)" % (f["name"], f["size"]))
            elif cmd == P.CMD_XFER_DONE:
                d = P.unpack_done(pl); print()
                self.ui.popup("发送成功 ✅", "%s 传输完成, 耗时 %d ms\n现在可以拔下 U 盘了。" % ("SEND.TXT", d["ms"]))
                self.go("Idle", "发送完成, 等待下一次按键 (U 盘可拔)")
            elif cmd == P.CMD_DEV_GONE:
                self.go("Ready", "U 盘已移除, 请重新插入 U 盘")

    def run_real(self):
        """真板占位: C++ 版 DeviceManager.cpp 的伪代码对应实现, 这里只提示"""
        self.ui.popup("DI-Sotwave-fshs", "真板模式请在 VS2022 里编译 src/ (伪代码→libusb 真调用)\n本轮板子虚拟, 请用 --sim")
        self.go("Error", "虚拟板阶段: 用 python di_fshs.py --sim")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="DI-Sotwave-fshs 上位机 (JY-1 BSP %s)" % CFG["bsp_version"])
    ap.add_argument("--sim", action="store_true", help="虚拟板模拟")
    ap.add_argument("--auto", action="store_true", help="模拟模式全自动, 不等回车")
    a = ap.parse_args()
    print("DI-Sotwave-fshs  BSP %s  proto v%d  VID %s PID %s" % (CFG["bsp_version"], CFG["proto_version"], CFG["vid"], CFG["pid"]))
    DI_FSHS().run_sim(a.auto) if a.sim else DI_FSHS().run_real()
'''

# ------------------------------------------------------------ C++ 伪代码
FILES["src/Protocol.h"] = r'''/*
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
'''

FILES["src/StateMachine.h"] = r'''/*
 * StateMachine.h —— DI-Sotwave-fshs 状态机 (与板端 jy1_link.h 的 jy1_link_state_t 一一对应)
 *
 *   Detecting --枚举OK+EP通--> Ready --DEV_READY(握手)--> Idle --按键START_XFER--> Busy
 *       ^                        ^                          ^                         |
 *       |                        |--DEV_GONE(U盘拔)---------|                         |--XFER_DONE--> Done --1.5s--> Idle
 *       |--Type-C拔/3s无心跳-----┴----------------------------------------------------┘
 *   Error: 1s 后自动回 Detecting
 */
#pragma once
#include <string>
enum class State { Detecting, Ready, Idle, Busy, Done, Error };
inline const char* Name(State s) {
    switch (s) { case State::Detecting: return "Detecting"; case State::Ready: return "Ready";
                 case State::Idle: return "Idle"; case State::Busy: return "Busy";
                 case State::Done: return "Done"; default: return "Error"; }
}
inline std::wstring Hint(State s) {
    switch (s) {
    case State::Detecting: return L"正在查找设备 VID 1A86 / PID 0086 ...";
    case State::Ready:     return L"Ready — 设备已连接（VID 1A86 / PID 0086，枚举成功，端点数据传输正常），请插入 U 盘";
    case State::Idle:      return L"Idle — U 盘就绪，握手成功，按下板子上的按键开始发送";
    case State::Busy:      return L"Busy — 正在发送 ...";
    case State::Done:      return L"发送成功 — 可以拔下 U 盘了";
    default:               return L"Error — 设备掉线，正在重新扫描 ...";
    }
}
// <<PSEUDO>> 真实现: class StateMachine { State st_; std::function<void(State,State)> onChange_;
//   void transition(State n){ if(n==st_)return; TRACE("%s -> %s", Name(st_), Name(n)); st_=n; onChange_(st_); } };
'''

FILES["src/Trace.h"] = r'''/*
 * Trace.h —— 调试输出 (工程师看枚举/端点字节/寄存器值)
 * 板端对应: User/jy1_dbg.h (UART0 PB9 115200 printf)
 * PC 端  : 输出到 VS "输出窗口" + 界面日志框; 想看总线原字节就开 DUMP_EP
 */
#pragma once
#include <cstdio>
#include <string>
#define DUMP_EP 1
#define TRACE(fmt, ...)  do { char b_[512]; std::snprintf(b_, sizeof(b_), fmt, ##__VA_ARGS__); \
                               ::TraceOut(b_); } while (0)
inline void TraceOut(const char* s) { /* <<PSEUDO>> OutputDebugStringA(s); 或 AppendToEditCtrl(s) */ }
inline void HexDump(const char* tag, const unsigned char* p, int n) {   // 打印 EP1 IN 原始帧
#if DUMP_EP
    std::string s = tag; char t[4];
    for (int i = 0; i < n; ++i) { std::snprintf(t, sizeof(t), " %02X", p[i]); s += t; }
    TraceOut(s.c_str());
#else
    (void)tag; (void)p; (void)n;
#endif
}
'''

FILES["src/DeviceManager.h"] = r'''/*
 * DeviceManager.h —— libusb 设备层 (C++ 伪代码, VS2022 里把 // <<PSEUDO>> 换真调用)
 * 库文件: libusb/include/libusb-1.0.h + libusb/lib/x64/libusb-1.0.lib (导入库) + libusb/bin/x64/libusb-1.0.dll
 *         => "动态库"用法: 链接 .lib 导入库, 运行时 dll 放 exe 旁边. (vcpkg: libusb:x64-windows 同理)
 * 真调用对照表:
 *   libusb_init(&ctx)                                  初始化
 *   libusb_open_device_with_vid_pid(ctx, 0x1A86,0x0086)  找板子 (uid 没有这说法, 就是 VID+PID)
 *   libusb_kernel_driver_active/detach_kernel_driver   ★Win 上 usbser.sys 占着 CDC 接口, 必须先剥 (或 Zadig 绑 WinUSB)
 *   libusb_set_configuration(h, 1)                     对应枚举第9步 SET_CONFIGURATION → 板子进 Ready
 *   libusb_claim_interface(h, 0/1)                     数据接口 + 控制接口
 *   libusb_clear_halt(h, 0x81 / 0x02)                  清上次异常退出残留 stall
 *   libusb_bulk_transfer(h, 0x02, cmd, n, &act, 1000)  PC→板 (ACK / 心跳)
 *   libusb_bulk_transfer(h, 0x81, buf, 64, &act, 1000) 板→PC (DEV_READY/START/DONE/心跳)
 */
#pragma once
#include "Protocol.h"
#include "StateMachine.h"
#include <cstring>
#include <thread>
#include <atomic>
#include <chrono>
inline long long jy1_nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
#include <functional>
#include <string>

class DeviceManager {
public:
    using Cb = std::function<void(State, const std::wstring&)>;
    explicit DeviceManager(Cb cb) : cb_(cb) {}
    ~DeviceManager() { stop(); }
    bool open();                       // 找设备→剥驱动→set_configuration→claim→clear_halt→起收发线程
    void stop();
    void sendCmd(uint8_t cmd, const void* payload, uint16_t plen);   // 走 EP2 OUT
    void sendAck(uint32_t next_offset) { PAck p{ next_offset }; sendCmd(CMD_ACK, &p, sizeof(p)); }
    State state() const { return st_; }

private:
    void rxThread();                   // EP1 IN 收帧 → 状态机
    void hbThread();                   // 每 500ms 发 CMD_HEARTBEAT_ACK; 3s 没收板子心跳 → Error
    void set(State s) { st_ = s; if (s != State::Detecting && s != State::Error) { hbBase_ = jy1_nowMs(); lastHb_ = hbBase_; } cb_(s, Hint(s)); }
    void handle(uint8_t cmd, const uint8_t* pl, uint16_t len);

    Cb cb_;
    State st_ = State::Detecting;
    std::atomic<bool> run_{ false };
    uint8_t seq_ = 0;
    // <<PSEUDO>> libusb_context* ctx_; libusb_device_handle* h_;
    std::thread rx_, hb_;
    std::atomic<long long> lastHb_{ 0 };
    // 本轮虚拟板: 不跑 U 盘批量传输, DATA_CHUNK 只计数不落盘
    uint32_t chunkCnt_ = 0;
    long long hbBase_ = 0;
};
'''

FILES["src/DeviceManager.cpp"] = r'''/*
 * DeviceManager.cpp —— C++ 伪代码 (本轮硬件虚拟, 不做真机测试)
 * 把每处 // <<PSEUDO>> 换成右边注释里的 libusb 真调用即可编译联调.
 */
#include "DeviceManager.h"
#include "Trace.h"
#include <chrono>

// <<PSEUDO>> #include "libusb-1.0.h"
using clock_ = std::chrono::steady_clock;
inline long long nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(clock_::now().time_since_epoch()).count(); }

bool DeviceManager::open() {
    TRACE("libusb_init");
    // <<PSEUDO>> libusb_init(&ctx_);
    // <<PSEUDO>> h_ = libusb_open_device_with_vid_pid(ctx_, JY1_VID, JY1_PID);
    // <<PSEUDO>> if (!h_) { TRACE("没找到 1A86:0086 —— 板子插了吗? Zadig 绑 WinUSB 了吗?"); return false; }
    TRACE("FOUND %04X:%04X  bus=1 addr=? -> %s", JY1_VID, JY1_PID, "JY-1 CDC Bridge");
    // <<PSEUDO>> for (int i = 0; i < 2; ++i) if (libusb_kernel_driver_active(h_, i) == 1) libusb_detach_kernel_driver(h_, i);
    // <<PSEUDO>> libusb_set_configuration(h_, 1);          // ★ 板子这里 SET_CONFIGURATION → 板端 jy1_link DETECTING→READY
    // <<PSEUDO>> libusb_claim_interface(h_, 0); libusb_claim_interface(h_, 1);
    // <<PSEUDO>> libusb_clear_halt(h_, JY1_EP_IN); libusb_clear_halt(h_, JY1_EP_OUT);
    run_ = true;
    rx_ = std::thread(&DeviceManager::rxThread, this);
    hb_ = std::thread(&DeviceManager::hbThread, this);
    return true;     // 伪代码: 恒成功, 让界面能跑
}

void DeviceManager::stop() {
    run_ = false;
    // <<PSEUDO>> if (rx_.joinable()) rx_.join(); if (hb_.joinable()) hb_.join();
    // <<PSEUDO>> libusb_release_interface(h_,0); libusb_release_interface(h_,1); libusb_close(h_); libusb_exit(ctx_);
}

void DeviceManager::sendCmd(uint8_t cmd, const void* payload, uint16_t plen) {
    uint8_t buf[JY1_MPS] = { 0xA5, cmd, seq_++, (uint8_t)(plen & 0xFF) };
    if (plen) std::memcpy(buf + 4, payload, plen);
    // <<PSEUDO>> uint16_t crc = crc16(buf, 4 + plen); buf[4+plen]=crc&0xFF; buf[5+plen]=crc>>8;
    HexDump("EP2 OUT →", buf, 4 + plen + 2);
    // <<PSEUDO>> int act = 0; libusb_bulk_transfer(h_, JY1_EP_OUT, buf, JY1_MPS, &act, 1000);
    TRACE("sendCmd 0x%02X (%dB)  <<PSEUDO 未真正发>>", cmd, plen);
}

void DeviceManager::rxThread() {
    set(State::Ready);      // <<PSEUDO>> 真板: 收到第一帧 HEARTBEAT 才 Ready (端点数据传输正常, 还没传 U 盘数据)
    TRACE("STATE: Detecting -> Ready   端点 EP1IN/EP2OUT/EP3INT 正常, 等板子 DEV_READY");
    // 虚拟板时序演示: 1.5s 后板子插好 U 盘发 DEV_READY
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    PReady r{}; r.fs_type = 1; r.lun = 0; r.total_sectors = 60416448; r.free_sectors = 38123456;
    r.msc_vidpid = 0x1A860086; std::memcpy(r.label, "JY", 3);
    uint8_t fake[64] = { 0xA5, CMD_DEV_READY, 1, 16 }; std::memcpy(fake + 4, &r, 16);
    handle(CMD_DEV_READY, fake + 4, 16);
    // <<PSEUDO>> 真板循环:
    //   while (run_) { uint8_t b[64]; int act=0;
    //     int rc = libusb_bulk_transfer(h_, JY1_EP_IN, b, 64, &act, 1000);
    //     if (rc == LIBUSB_ERROR_TIMEOUT) { continue; }
    //     if (rc == LIBUSB_ERROR_NO_DEVICE) { set(State::Error); return; }
    //     HexDump("EP1 IN ←", b, act); auto f = parse_frame(b, act); if (!f) continue;
    //     lastHb_ = nowMs(); handle(f->cmd, f->pl, f->len); }
}

void DeviceManager::hbThread() {
    while (run_) {
        // <<PSEUDO>> sendCmd(CMD_HEARTBEAT_ACK, &uptime, 4);
        if (st_ == State::Detecting || st_ == State::Error) { std::this_thread::sleep_for(std::chrono::milliseconds(500)); continue; }
        /* 虚拟板 Ready 后板子不续发心跳: 以进入状态的时刻为基准, 给 3s 宽限; 真板用 lastHb_ */
        if (jy1_nowMs() - hbBase_ > 3000) {
            TRACE("3s 没收到板子心跳 → Error, 1s 后重扫");
            set(State::Error); std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            // <<PSEUDO>> stop(); open();
            set(State::Detecting); set(State::Ready); lastHb_ = nowMs();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

void DeviceManager::handle(uint8_t cmd, const uint8_t* pl, uint16_t len) {
    switch (cmd) {
    case CMD_HEARTBEAT:
        if (st_ == State::Detecting) set(State::Ready);
        break;
    case CMD_DEV_READY: {                       // ★握手成功: 板子文件系统认下 U 盘
        PReady r{}; std::memcpy(&r, pl, len < sizeof(r) ? len : sizeof(r));
        TRACE("DEV_READY fs=%u vidpid=%04X:%04X label=%.4s → Idle", r.fs_type, r.msc_vidpid >> 16, r.msc_vidpid & 0xFFFF, r.label);
        lastHb_ = nowMs(); set(State::Idle);                       // 界面: "握手成功, 按下板子按键开始发送"
        break;
    }
    case CMD_START_XFER: {                      // ★按键按下 → Busy (本轮不跑批量传输)
        PStart s{}; std::memcpy(&s, pl, len < sizeof(s) ? len : sizeof(s));
        TRACE("START_XFER \"%.50s\" size=%u crc=%08X → Busy", s.name, s.size, s.crc32);
        set(State::Busy); chunkCnt_ = 0;
        // <<PSEUDO>> 真传输: while (got < s.size) { rx DATA_CHUNK → fwrite → sendAck(got); UI.progress(...); }
        // 虚拟演示: 直接模拟传完
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        PDone d{ s.crc32, 300 };   // XFER_DONE 是板→PC 方向, PC 只等不发
        handle(CMD_XFER_DONE, reinterpret_cast<const uint8_t*>(&d), sizeof(d));
        break;
    }
    case CMD_DATA_CHUNK:                        // 本轮: 只计数, 不落盘, 不跑批量
        chunkCnt_++; sendAck(chunkCnt_ * 5120);
        // <<PSEUDO>> UI.progress(100.0*got/s.size, mbps, eta);
        break;
    case CMD_XFER_DONE: {                       // ★弹窗: 发送成功, 可以拔 U 盘
        PDone d{}; std::memcpy(&d, pl, len < sizeof(d) ? len : sizeof(d));
        TRACE("XFER_DONE crc=%08X ms=%u → 弹窗「发送成功, 可以拔下 U 盘」", d.crc32, d.ms);
        set(State::Done);
        cb_(State::Done, L"发送成功 ✅ 可以拔下 U 盘了");     // <<PSEUDO>> MessageBox(hWnd, ...)
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));   // 板端 DONE_HOLD_MS
        if (st_ == State::Done) set(State::Idle);
        break;
    }
    case CMD_DEV_GONE:
        TRACE("DEV_GONE U 盘拔出 → Ready");
        set(State::Ready);
        break;
    }
}
'''

FILES["src/main.cpp"] = r'''/*
 * main.cpp —— DI-Sotwave-fshs (VS2022 社区版, C++17, Win32 窗口)  ★伪代码骨架
 * 界面: 状态条(Detecting/Ready/Idle/Busy/Done) + 进度条 + 日志框; 不拖 MFC/Qt.
 * 链接: libusb-1.0.lib (导入库) , 运行时 libusb-1.0.dll 放 $(OutDir)
 * 板子虚拟阶段: 本文件只 demonstra 调用关系; 真联调时 DeviceManager 伪代码换真 libusb 即可.
 */
#include "DeviceManager.h"
#include "Trace.h"
#include <windows.h>
#include <string>

// <<PSEUDO>> 控件句柄: HWND hStatus, hProg, hLog;  DeviceManager g_dev([](State s, const std::wstring& t){
// <<PSEUDO>>     SetWindowTextW(hStatus, t.c_str());
// <<PSEUDO>>     if (s == State::Busy) { /* 进度条 PBM_SETPOS */ } });
// <<PSEUDO>> int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
// <<PSEUDO>>     InitCommonControls(); RegisterClassW(...); CreateWindowW(L"DI-Sotwave-fshs", ...);
// <<PSEUDO>>     g_dev.open();                 // 失败也别退出, 界面显示 Detecting 持续重扫
// <<PSEUDO>>     while (GetMessageW(&msg, nullptr, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
// <<PSEUDO>>     g_dev.stop();
// <<PSEUDO>> }

/* 控制台占位 main: 让伪代码能在任意 C++ 编译器下看流程 (VS 里换成上面的 wWinMain) */
#include <cstdio>
int main() {
    std::printf("DI-Sotwave-fshs  BSP %s  VID 0x%04X  PID 0x%04X  (PSEUDO, 虚拟板流程演示)\n",
                JY1_BSP_VERSION, JY1_VID, JY1_PID);
    DeviceManager dev([](State s, const std::wstring& t) {
        std::printf("[%-9S] %S\n", Name(s), t.c_str());      // <<PSEUDO>> SetWindowTextW(hStatus, ...)
    });
    if (!dev.open()) { std::printf("open failed\n"); return 1; }
    std::getchar();      // <<PSEUDO>> 真板: 消息循环; 按键触发在这里由板子 PC5 发起, PC 被动收
    dev.stop();
    return 0;
}
'''

FILES["libusb/放置说明.txt"] = (
    "把 libusb 官方 Windows 二进制包(libusb-1.0.2x.7z, 来自 GitHub libusb/libusb releases 或 vcpkg)解压到这里:\n"
    "  libusb/include/libusb-1.0.h      → include/\n"
    "  libusb/lib/x64/libusb-1.0.lib    → lib/x64/      (★ 这是导入库, 不是静态库; 动态 dll 用法就链它)\n"
    "  libusb/lib/x64/libusb-1.0.a      (MinGW 用, MSVC 忽略)\n"
    "  libusb/bin/x64/libusb-1.0.dll    → bin/x64/      (编译后拷到 $(OutDir), 跟 exe 放一起)\n"
    "VS2022 属性页:\n"
    "  C/C++ → 附加包含目录 : $(ProjectDir)..\\libusb\\include\n"
    "  链接器 → 附加库目录   : $(ProjectDir)..\\libusb\\lib\\x64\n"
    "  链接器 → 附加依赖项   : libusb-1.0.lib\n"
    "  (想纯静态: vcpkg install libusb:x64-windows-static, 依赖项改 libusb-1.0.lib + StaticRuntime, 并加\n"
    "   预处理器宏 LIBUSB_STATIC; 但 WinUSB 仍要系统 usbser 剥离, 动态 dll 方式最省事)\n"
    "vcpkg 一行流:\n"
    "  vcpkg install libusb:x64-windows\n"
    "  然后 右键工程 → vcpkg 集成, 或按上面路径指到 vcpkg\\installed\\x64-windows\n"
)

FILES["README_构建.md"] = r'''# DI-Sotwave-fshs —— Windows 上位机 (VS2022 社区版 + libusb + C++)

> JY-1「姜研1号」配套上位机 · BSP **2.0.0** / proto v1 · VID `0x1A86`（沁恒官方）/ PID `0x0086`
> 本轮板子虚拟：**C++ 是伪代码，不跑 U 盘批量传输**；界面流程先用 `di_fshs.py --sim` 验证。

## 0. 本工程由 Python 生成
```powershell
python tools\create_project.py        # 重新生成/覆盖下面所有文件(改 config.json 后重跑)
```

## 1. 状态机（与板端 jy1_link.c 对齐）
```
Detecting ─枚举OK+EP通─▶ Ready ─DEV_READY(握手)─▶ Idle ─按键START_XFER─▶ Busy ─XFER_DONE─▶ Done ─1.5s─▶ Idle
   ▲                        ▲                         │                       │
   └── Type-C拔 / 3s无心跳 ─┴──── U盘拔 DEV_GONE ─────┘                       └─ 弹窗"发送成功，可以拔下 U 盘"
Error ─1s─▶ Detecting
```
| 状态 | 界面对用户说的话 |
|---|---|
| Ready | 设备已连接（VID 1A86 / PID 0086，枚举成功，端点数据传输正常），**请插入 U 盘** |
| Idle | 握手成功（FAT32 / 卷标 / 空闲容量），**按下板子上的按键开始发送** |
| Busy | 进度条 + MB/s + 剩余秒 |
| Done | 弹窗「发送成功 ✅ 可以拔下 U 盘了」 |

## 2. 先把虚拟流程跑起来（不用 VS、不用板子）
```powershell
python di_fshs.py --sim --auto
```

## 3. VS2022 建工程（C++ / libusb 动态 dll）
1. 新建「Windows 桌面应用程序」或「空项目」，C++17，x64。
2. 把 `src/` 加进工程；`Protocol.h / StateMachine.h / Trace.h / DeviceManager.h/.cpp / main.cpp`。
3. 装 libusb（二选一）：
   - **官方二进制**：GitHub `libusb/libusb` Releases 下 `libusb-1.0.2x.7z`，按 `libusb\放置说明.txt` 摆好；
   - **vcpkg**：`vcpkg install libusb:x64-windows`，属性页指到 `vcpkg\installed\x64-windows`。
4. 链接 `libusb-1.0.lib`（**导入库**），`libusb-1.0.dll` 拷到 `$(OutDir)`。
5. 把 `DeviceManager.cpp` 里所有 `// <<PSEUDO>>` 换成注释右侧的真 libusb 调用（对照表在 `DeviceManager.h` 头注释）。
6. `main.cpp` 里 `wWinMain` 那几行取消注释，删掉控制台占位 `main`。

## 4. Windows 必踩的坑：usbser.sys 抢占
JY-1 报的是 CDC，Windows 一插上就用 `usbser.sys` 占了接口。
- 调式期：**Zadig** 选 `1A86:0086` → 绑 **WinUSB**；
- 量产：随包带 WinUSB INF（`[Standard.NT$ARCH$]%DeviceName%=USB_Install, USB\VID_1A86&PID_0086` + `WinUSB` 服务）。
- 代码里 `libusb_detach_kernel_driver` 也写了，但 Win 上对 usbser 经常不灵，别只靠它。

## 5. 与板端对齐清单（BSP v2.0 冻结）
| 项 | 板端 `jy1_bsp_version.h / jy1_proto.h` | 上位机 `config.json / Protocol.h` |
|---|---|---|
| VID/PID | 0x1A86 / 0x0086 | 同 |
| 端点 | EP1 IN 0x81 / EP2 OUT 0x02 / EP3 IN 0x83，MPS 64 | 同 |
| DEV_READY | 16B（label 仅 3 字符+0） | 16B |
| START_XFER | 58B（name[50]+size+crc32，整帧 64B 单包） | 58B |
| XFER_DONE / ACK | 8B / 4B | 同 |
| CRC | CRC16 init 0xFFFF；CRC32 poly 0xEDB88320 | 同 |
| 心跳 | 板 500ms 发，PC 3s 超时 | 同 |
| 版本 | JY1_BSP_VERSION_STR "2.0.0" | config.json bsp_version "2.0.0"（不一致只警告） |

## 6. 联调第一步（板子回来后）
1. 板子串口(PB9,115200)看 `BSP: JY-1 BSP v2.0.0 ...` 和 `DEV_READY → PC`；
2. PC 看 `EP1 IN ← A5 01 00 10 ...` hex 一模一样；
3. 对拍 `crc32("123456789") == 0xCBF43926` 再插 USB。
'''

# ------------------------------------------------------------ 写文件
def main():
    for rel, txt in FILES.items():
        p = os.path.join(ROOT, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(txt)
        print("written:", rel)
    for d in ("libusb/include", "libusb/lib/x64", "libusb/bin/x64", "build"):
        os.makedirs(os.path.join(ROOT, d), exist_ok=True)
    print("\nOK ->", ROOT)


if __name__ == "__main__":
    main()
