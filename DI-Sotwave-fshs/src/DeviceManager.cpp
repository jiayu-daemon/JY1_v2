/*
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
