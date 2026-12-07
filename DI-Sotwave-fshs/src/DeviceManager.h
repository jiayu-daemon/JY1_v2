/*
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
