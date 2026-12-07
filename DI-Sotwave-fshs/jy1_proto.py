# -*- coding: utf-8 -*-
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
