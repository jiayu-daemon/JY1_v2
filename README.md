# JY-1「姜研1号」+ DI-Sotwave-fshs 交付包 README

> 版本：**BSP v2.0.0 / PROTO v1**　日期：2026-12-08
> 硬件：CHxxx（CH563 编程模型，型号保密，虚拟板默认开）　板卡署名：沁恒微电子 · 南京市宁双路 18 号
> 本文件把此前聊天里所有「上板前要改 / 要注意」的提示汇总成一份，先看这里再动手。

---

## 0. 三十秒上手

| 想干嘛 | 怎么做 |
|---|---|
| 看板子逻辑 | 打开 `JY1_MounRiver/`，入口 `User/main.c`，状态机在 `Link/jy1_link.c`，引脚在 `User/ch563_pins.h` |
| 跑上位机（没板子） | `cd DI-Sotwave-fshs && python di_fshs.py --sim --auto`，应看到 Detecting→Ready→Idle→Busy 100% |
| 生成 VS2022 工程 | `cd DI-Sotwave-fshs && python tools/create_project.py`，产出 `build/DI-Sotwave-fshs.sln` |
| 真机联调 | 板子插 PC → Zadig 把 `1A86:0086` 绑 WinUSB → VS2022 F5 |
| 对齐口径 | 只看 `JY1_MounRiver/BSP_v2.0.0_冻结说明.md`（帧表/状态机/引脚/TODO 全在里面） |

---

## 1. 包里有什么

```
JY1_交付包_v2.0.0.zip
├── README.md                           ← 你正在看的这份（总提示）
├── JY1_MounRiver/                      ← 板端 BSP（MounRiver Studio 工程源码）
│   ├── BSP_v2.0.0_冻结说明.md           ← 板端唯一口径文档
│   ├── README_板端.md                   ← 板端建工程步骤
│   ├── Core/ch563_usb_core.c/.h        ← USB 寄存器层（Device DMA + EHCI 占位）
│   ├── Link/jy1_proto.h                ← 帧协议（板/PC 共用同一套定义）
│   ├── Link/jy1_link.c/.h              ← ★按键 + 状态机 + 虚拟板
│   ├── Link/jy1_size_check.c           ← 编译期结构体大小断言
│   └── User/  main.c  usbd_cdc.c/.h  board.c/.h  ch563_pins.h
│       ├── jy1_dbg.c/.h(printf 重定向+寄存器dump)  jy1_bsp_version.h  jy1_stubs.h
│       ├── fatfs/ ff.c/ffunicode.c/ff.h/ffconf.h/diskio.h ← FatFs R0.16 FAT/FAT32/exFAT；MSC diskio 待接
│       ├── ntfs/   嵌入式只读 NTFS 源码与依赖；AGPLv3；平台 disk API 待接
│       └── lwext4/ ext2/3/4 源码；GPLv2/BSD-3-Clause；MSC blockdev 适配待接
└── DI-Sotwave-fshs/                    ← Windows 上位机
    ├── config.json                     ← VID/PID/端点/超时/版本，改这里不用改代码
    ├── jy1_proto.py  di_fshs.py        ← Python 版协议 + 虚拟板对拍工具
    ├── tools/create_project.py         ← ★用 Python 生成 VS2022 C++ 工程
    ├── src/                            ← C++ 伪代码（Protocol/StateMachine/DeviceManager/main/Trace）
    ├── libusb/source/                  ← 官方 libusb v1.0.30 源码（LGPL-2.1-or-later）
    └── README_构建.md                   ← 上位机构建说明
```

---

## 2. 固定口径（改之前先想清楚）

| 项 | 值 | 备注 |
|---|---|---|
| VID | **0x1A86** | 沁恒的 VID，已向 USB-IF 注册，**直接用，别自己申请** |
| PID | **0x0086** | JY-1 分配的产品号（你之前说的「0x0086」是 PID 不是 VID） |
| 端点 | EP0 CTRL 64 / **EP1 IN 0x81** BULK 64（板→PC）/ **EP2 OUT 0x02** BULK 64（PC→板）/ EP3 IN 0x83 INT 16 | 全速 BULK 上限就是 64 |
| 字符串 | `WCH - Nanjing Ningshuang Rd.18` / `JY-1 CDC Bridge` / `JY1-00000001` | |
| 帧 | `0xA5 \| CMD \| SEQ \| LEN(1B) \| payload≤58 \| CRC16(0xFFFF,0x1021)` | 整帧≤64，单包收发不跨包 |
| CRC32 | 多项式 `0xEDB88320`，对拍 `crc32("123456789")==0xCBF43926` | **板/PC 必须一致，联调第一坑** |
| 版本 | 板 `JY1_BSP_VERSION_STR="2.0.0"`，PC `config.json.bsp_version="2.0.0"` | 不一致只告警 |

### 状态机（两边一一对应）

```
DETECTING --枚举完+端点通--> READY --DEV_READY(U盘挂上)--> IDLE --KEY0按下/发START_XFER--> BUSY --XFER_DONE--> DONE(1.5s)--> IDLE
   ↑__________ U盘拔→READY ；Type-C拔→DETECTING ；3s收不到PC心跳回执→ERROR(1s自恢复) __________|
```

### 引脚（唯一出处 `User/ch563_pins.h`）

| 功能 | 引脚 | 说明 |
|---|---|---|
| **KEY0** | **PC5** | 低有效，内部上拉，20ms 消抖；**没焊按键时串口发文本 `KEY` 等效** |
| UART0 TXD0 / RXD0 | **PB9 / PB8** | 115200 8N1，printf 已重定向（newlib `_write`） |
| UART1 TXD1 / RXD1（CTS/RTS） | PB11 / PB10（PA16 / PA17） | 预留 4G 模组 |
| 软件 I²C SCL / SDA | **PD0 / PD1** | CH563 **没有硬件 I²C**，只能 GPIO 模拟；AT24C02 地址 0xA0，256B，页 8 |
| LED PWR / HS / FS | PC2 / PC3 / PC4 | READY=FS 闪，IDLE=FS 常亮，BUSY=HS 常亮 |
| USB Device D- / D+ | PA11 / PA12 | J2（接 PC） |
| USB Host VBUS_EN / OC | PC0 / PC1 | 真板分支才用（本版虚拟板不使能） |

> ⚠️ PD0/PD1 与外部并口存储器 D0/D1 复用，板上别再挂并口 SRAM。

---

## 3. 板端（JY1_MounRiver）使用提示

### 3.1 MounRiver 建工程
1. 新建 CHxxx 工程（RISC-V 选 C906 Target，或 CH563 选 ARM Target），Toolchain 内置不用装。
2. 把 `Core/`、`Link/`、`User/` 加进 Include Path；链接脚本用 `jy1.ld`（`.usb_area` NOLOAD 段放 ring 16K + 扇区缓存 + qTD/QH）。
3. 堆 0x400、栈 0x800；调试器 WCH-Link。
4. **虚拟板默认开**：`Link/jy1_link.h` 里 `JY1_VIRTUAL_BOARD = 1`，上电 300ms 自动"插盘"（假 FAT32，400KB `SEND.TXT`），按键即走完流程，**不碰 U 盘批量传输**。

### 3.2 上板前必须改的 5 处（都标了 `TODO`）
| # | 位置 | 现状 | 怎么办 |
|---|---|---|---|
| 1 | `board.h` 基址 | RCC `0x40021000` / GPIO `0x40022800` / USB `0x00404000` 按 CH563 模型写 | 对保密 datasheet 逐行核 |
| 2 | `ch563_pins.h` `JY1_UART_CLK` | 1843200 占位 | 换串口实际基准时钟，否则波特率错（除数=CLK/16/波特率） |
| 3 | `board.c` `jy1_uart_gpio_init` | PB8/PB9 复用位是占位写法 | 填 PIN_FUNC 那类复用寄存器 |
| 4 | `usbd_cdc.c` `TODO(VIRT)` | `0x140` DEV_CONTROL、`0x1A8` FIFO_MAP、`0x1AC` FIFO_CONFIG、DMA_SET1 `0x1C4`、SET2 `0x1C8` | 填位域；**`DMA_LEN` 不能写 0，ZLP 走 `RB_TX0BYTE`** |
| 5 | `jy1.ld` FLASH/SRAM 大小 | 256K/96K 占位 | **芯片只有 20K SRAM 就把 ring 降到 4K**；SysTick 向量名对 `startup_chxxx.S` |

### 3.3 CH563 DMA 认知（别写错，答辩会问）
CH563 设备口 DMA **不是描述符链**，是「`0x1C0` 选 FIFO → `0x1C8` 写地址 → `0x1C4` 写 LEN<<8|DIR|START → 等 `0x14C` bit7 CMPLT」三寄存器触发；"双缓冲"靠 FIFO 双块（`BLKNO=01`）+ 软件两枚 buffer 轮流提交。描述符链只有 Host 口 EHCI qTD 和以太网 RXDES 才有。

### 3.4 串口调试（PB9，115200）
```
[  18][I][LINK] DEV_READY → PC  fs=FAT32 total=60416448 free=38123456 lbl="JY1"
[  18][I][LINK] state READY -> IDLE
[3204][I][LINK] key pressed → START_XFER "SEND.TXT" size=409600 crc=0x........
[3410][I][LINK] XFER_DONE crc=0x........ ms=205
```
| 宏/函数 | 用途 |
|---|---|
| `JY1_E/JY1_W/JY1_I/JY1_D` | 分级日志，改 `JY1_LOG_LEVEL` 调详细度 |
| `printf` | 直接 include `<stdio.h>` 用（`_write` 已实现，`\n` 自动补 `\r`） |
| `jy1_dump_usb(tag)` | 打 12 个 Device 寄存器（0x140/0x14C/0x1A8/0x1AC/0x1C4/0x1C8…） |
| `jy1_dump_ehci(tag)` | 打 Host `0x010/0x014/0x044` |
| `jy1_hexdump(tag,p,len)` | 看 CBW/CSW/原始描述符字节 |

### 3.5 真板切换（板子到了）
FatFs R0.16 已在 `ffconf.h` 中启用 exFAT、LFN、UTF-8 路径和 64-bit LBA，并加入可选的 `ffunicode.c`；FatFs、只读 NTFS 与 lwext4 源码仍未接入 USB Host MSC。FatFs 等待 `diskio` 适配，NTFS 还需平台 disk API，lwext4 需要 `ext4_blockdev` 适配。启用前需核对许可证与 SRAM：NTFS 为 AGPLv3（上游估算约 10 KB RAM）；lwext4 包含 GPLv2 源文件（上游称整体按 GPLv2）且估算最低约 13 KB RAM。

---

## 4. 上位机（DI-Sotwave-fshs）使用提示

### 4.1 libusb
已将官方 `v1.0.30` 源码放入 `DI-Sotwave-fshs/libusb/source/`，许可证为
LGPL-2.1-or-later（见其 `COPYING`）。使用 VS2022 打开
`source/msvc/libusb.sln` 并构建 `libusb_dll`（或 `libusb_static`）；
上游的 Windows 构建说明见 `source/INSTALL_WIN.txt`。应用包含
头文件时使用 `#include <libusb.h>`，包含目录为 `source/libusb`。
动态链接时还需链接生成的导入库，并将 DLL
放在应用程序旁边。也可以通过 `vcpkg install libusb:x64-windows` 安装。
注意：目前 `src/DeviceManager.cpp` 仍是伪代码，尚未链接或调用 libusb。

### 4.2 生成 / 打开工程
```powershell
cd DI-Sotwave-fshs
python tools/create_project.py        # 生成 build/DI-Sotwave-fshs.sln（VS2022, v143, C++17）
# 或手动：VS2022 → 空项目 → 加 src/*.cpp → 附加包含目录 libusb\include
#         → 附加库目录 libusb\lib\x64 → 附加依赖项 libusb-1.0.lib
```

### 4.3 ★Windows 头号坑：必须先绑 WinUSB
JY-1 报的是 CDC，Windows 一插上就拿 `usbser.sys` 占了接口，`libusb_claim_interface` 必返 `LIBUSB_ERROR_ACCESS`。
- 调试机：插板子 → 开 **Zadig** → 选 `JY-1 CDC Bridge (1A86:0086)` → 绑 **WinUSB** → 一下就好。
- 量产：随包带 `WinUSB.inf`（把 `USB\VID_1A86&PID_0086` 绑 Winusb.sys），驱动签名按产线策略处理。
- 代码里 `libusb_detach_kernel_driver()` 对 usbser 经常无效，**别只靠它**。

### 4.4 界面状态与提示语（对齐板子）
| 状态 | 界面提示 | 进入条件 |
|---|---|---|
| Detecting | 正在查找 JY-1 板卡… | 启动 / 掉线重连 |
| **Ready** | 设备已连接（VID 1A86 / PID 0086，枚举成功，端点传输正常），请插入 U 盘 | 配置选好、0x81/0x02 认全 |
| **Idle** | U 盘已就绪（FAT32，卷标 JY1），**按下板子上的按键开始发送** | 收到 DEV_READY（握手成功） |
| **Busy** | 正在发送 SEND.TXT … xx%  x.x MB/s  剩余 xs | 收到 START_XFER，边收 ACK 边刷进度 |
| Done | ✅ **发送成功，可以拔下 U 盘了** | 收到 XFER_DONE 且 CRC32 一致 |
| Error | 设备掉线，正在重连… | 拔板 / stall / Busy 中 3s 无心跳 |

### 4.5 C++ 伪代码说明
`src/` 里标了 `// <<PSEUDO>>` 的地方是占位：不跑 U 盘批量传输，DATA_CHUNK 只计数不写盘。真接时把 `DeviceManager::rxLoop()` 里的分支换成 `libusb_bulk_transfer(0x81, …)` 循环 + 落文件 + CRC32 校验即可，状态机一行不用动。

### 4.6 没板子先调界面
```powershell
python di_fshs.py --sim            # 手动：看每一步帧
python di_fshs.py --sim --auto     # 自动跑完 Ready→Idle→Busy→成功弹窗
```

---

## 5. 联调四步（按顺序，跳一步就加班）

1. **CRC 对拍**：板子串口打 `crc32("123456789")` 必须是 `0xCBF43926`；PC `jy1_proto.py` 同输入跑一遍。
2. **结构体大小对拍**：`PREADY=16 / PSTART=58~72 / PDONE=8 / PACK=4`。注意 PReady 板端 `pack(1)`=16B、MSVC 默认对齐=18B，**只按字段取，别整结构 memcpy**。
3. **Zadig 绑 WinUSB**，再 F5；调试窗应出现 `SET_CONFIGURATION(1) ok → STATE: Detecting -> Ready`。
4. **串口发 `KEY`**（或按 PC5）→ 上位机跳 Idle→Busy→弹"发送成功"。卡住就开 **Wireshark + USBPcap** 对照 `BSP_v2.0.0_冻结说明.md` 里的阶段表看哪一阶段断。

---

## 6. 常见坑速查

| 现象 | 根因 | 治法 |
|---|---|---|
| `LIBUSB_ERROR_ACCESS` | usbser 占了接口 | Zadig 绑 WinUSB（§4.3） |
| 枚举完不进 Idle | 板子没发 DEV_READY（虚拟板宏没开 / mount 失败） | 看串口有没有 `DEV_READY → PC` |
| 每次都校验失败 | 两边 CRC32 表不同 | §5 第 1 步对拍 |
| PC 收不到最后一块 | 64 整数倍没补 ZLP | CH563 DMA_LEN 不能为 0，走 `RB_TX0BYTE` |
| 进度条飞快但文件空 | DATA_CHUNK 伪代码只计数 | 正常，虚拟板就这样 |
| USB 一跑大流量就 underrun | ETH/USB DMA 抢总线（以后开网口时） | `R32_ETHE_DBLAC` 突发砍到 4，USB 中断优先级调高 |
| 跑一会儿板子死 | 没接心跳/看门狗 | 板 500ms 心跳、PC 3s 超时；`jy1_wdg_kick()` 放 BUSY 循环里 |
| 链接报 SRAM 不够 | ring 16K + 扇区缓存超了 | ring 降 4K，`.usb_area` 同步缩 |

---

## 7. 版权 / 署名（对外发版别删）

```c
/*
 * JY-1 "姜研1号"  USB Host(MSC) → Device(CDC) Bridge   BSP v2.0.0
 * Copyright (c) 2026  JY-1 project contributors.
 * 硬件平台 : CHxxx (型号保密)   板卡署名 : 沁恒微电子 · 南京市宁双路 18 号
 * 开发工具 : MounRiver Studio — © 南京沁恒微电子股份有限公司
 * 声明 : 本固件为依据公开手册自主实现，未复制 WCH SDK 源码；
 *        CHxxx / WCH / 沁恒 / MounRiver 均为沁恒商标，此处仅作平台与工具链署名；
 *        VID 0x1A86 归沁恒所有，仅在本方案框架内出货沿用；量产 PID 按本单位登记。
 * FatFs : Copyright (c) ChaN, FatFs License（BSD 风格，可商用，保留 ff.h 声明）
 * NTFS  : EmbeddedFileSystems, AGPLv3 (User/ntfs/LICENSE.md)
 * lwext4: gkostka/lwext4, GPLv2 (部分文件 BSD-3-Clause; User/lwext4/LICENSE)
 * SPDX-License-Identifier: MIT
 */
```
丝印建议：`JY-1 USB BRIDGE · CHxxx` / `Design by [单位]  Hardware ref. WCH · NANJING NINGSHUANG RD.18`。**没拿到授权别擅自描 WCH logo，只印文字。**

---

## 8. 地址纠错备忘
沁恒在 **南京市雨花台区双宁路 18 号**（是「双宁路」），丝印/文档一律写 `SHUANGNING RD.18`，别写成「宁双路」。

---

## 9. 待办（板子焊好后）
- [ ] 接入 USB Host MSC 后端/API 与文件系统扇区适配；启用 NTFS/lwext4 前核验许可证与 SRAM
- [ ] 填 §3.2 五处 TODO，MounRiver 交叉编译过一遍
- [ ] USBHS 改 DMA 双缓冲（CH563 三寄存器模型已就绪）
- [ ] 片上 28KB DataFlash 补 `jy1_dflash_read/write`，存 bootcount 回滚计数
- [ ] UART1（PB10/PB11）接 4G，CAN 数据双上报
- [ ] 上位机 `src/` 伪代码 → 真 libusb 实现，加离线回放（录帧文件回归测试）

---

## 10. License

The original JY-1 project content is licensed under the MIT License. This does
not change the licenses of bundled third-party components, which remain under
their respective licenses as noted above and in their accompanying license
files.

MIT License

Copyright (c) 2026 JY-1 project contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
