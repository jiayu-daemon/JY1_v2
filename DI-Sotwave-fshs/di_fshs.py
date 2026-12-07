# -*- coding: utf-8 -*-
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
