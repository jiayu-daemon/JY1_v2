/*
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
