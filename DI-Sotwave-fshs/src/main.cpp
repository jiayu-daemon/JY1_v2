/*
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
