/*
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
