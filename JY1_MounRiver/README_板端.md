# JY-1 MounRiver 工程（重构版 · 虚拟板）

> 本轮只做：**USB Device 枚举 + 按键 + 状态机 + 三条帧**，不跑 U 盘 Host 批量传输。
> BSP 已敲定不动；硬件板还是虚拟的，`JY1_VIRTUAL_BOARD=1`。

## 目录

```
JY1_MounRiver/
├── jy1.ld                    链接脚本（.usb_area 放 ring/描述符，占位）
├── Core/
│   ├── ch563_usb_core.c/.h   udc_pullup + USB 中断入口（虚拟板只打印）
│   ├── usbh_msc.h            Host/U 盘桩（本轮不使能）
│   └── chxxx_it.c            保留（旧工程兼容，可不加进编译）
├── Link/                     ★ 本轮核心
│   ├── jy1_proto.h           帧格式 + VID/PID + CRC16/CRC32
│   ├── jy1_link.h            状态机 API + 按键/心跳参数
│   └── jy1_link.c            按键消抖 + 状态机 + 组帧/拆帧 + 虚拟文件推进
└── User/
    ├── fatfs/                FatFs R0.16 FAT/FAT32/exFAT (ff.c/ffunicode.c/ff.h/ffconf.h/diskio.h)
    ├── ntfs/                 嵌入式只读 NTFS 源码（AGPLv3，平台 disk API 待接）
    ├── lwext4/               ext2/3/4 源码（GPLv2/BSD-3-Clause，MSC blockdev 待接）
    ├── board.h / board.c     时钟96M · SysTick · UART0 PB9/PB8 printf · LED PC2/3/4 · ★KEY PC5 · 软件I²C PD0/PD1 · IWDG
    ├── ch563_pins.h          引脚表（唯一一份，board.c / jy1_dbg.c 都引它）
    ├── jy1_dbg.h/.c          分级日志 JY1_E/W/I/D + jy1_dump_usb/ehi + hexdump
    ├── jy1_stubs.h           AT24C02 / DataFlash / usbh_msc 弱桩
    ├── usbd_cdc.h/.c         Device 端点层（枚举事件 + EP1 IN 发 + EP2 OUT 收，VIRT 宏包住寄存器）
    ├── main.c                回调接线 + 状态灯 + 串口 CLI(KEY/dump) + 主循环
    └── main_jy1.h            旧文件，保留不编
```

## 引脚（写死在 ch563_pins.h）

| 功能 | 引脚 | 100脚 | 64脚 |
|---|---|---|---|
| 调试串口 UART0 TXD0 | **PB9** | 111 | 56 |
| 调试串口 UART0 RXD0 | **PB8** | 110 | 55 |
| UART1 TXD1/RXD1（留 4G） | PB11 / PB10 | 113 / 112 | 58 / 57 |
| 软件 I²C SCL / SDA → AT24C02 | **PD0 / PD1** | 118 / 119 | - |
| ★按键 KEY0（低有效，上拉） | **PC5** | 114 | 59 |
| LED PWR / HS / FS | PC2 / PC3 / PC4 | - | 53/54/55 |
| USB Device D+ / D- | PA12 / PA11 | J2 Type-C 全速 | |

CH563 **没有硬件 I²C**，AT24C02 只能 PD0/PD1 GPIO 模拟；PD0/PD1 与并口存储 D0/D1 复用，别再挂并口 SRAM。

## 状态机（和上位机 DI-Sotwave-fshs 一字对齐）

```
DETECTING --SET_CONFIGURATION(1)--> READY        PC: Detecting→Ready（蓝）
READY     --U盘mount→发DEV_READY--> IDLE         PC: Ready→Idle（绿）★握手成功
IDLE      --PC5按下→发START_XFER--> BUSY         PC: Idle→Busy（橙，进度条）
BUSY      --收ACK凑够→发XFER_DONE--> DONE(1.5s)--> IDLE   PC: 弹“发送成功，可以拔下U盘”
IDLE/READY--拔U盘→发DEV_GONE--> READY
任意      --Type-C拔--> DETECTING
任意      --500ms 发 HEARTBEAT；3s 收不到 PC 帧→ERROR
```

## 帧（jy1_proto.h，单帧 ≤64B，小端，CRC16-CCITT）

| 方向 | CMD | payload |
|---|---|---|
| 板→PC | 0x01 DEV_READY | fs_type, lun, total[4], free[4], msc_vid[2], msc_pid[2], label[11] → 16B |
| 板→PC | 0x02 START_XFER | name[54 截断], size[4], crc32[4]（塞进 64B 单包） |
| 板→PC | 0x03 DATA_CHUNK | offset[4], len[4], data…（≤51B） |
| 板→PC | 0x04 XFER_DONE | crc32[4], ms[4] |
| 板→PC | 0x05 DEV_GONE | - |
| 板→PC | 0x06 HEARTBEAT | state[1], uptime[3] |
| PC→板 | 0x80 ACK | next_offset[4] |
| PC→板 | 0x82 HEARTBEAT_ACK | - |
| PC→板 | 0x8F TEXT | "KEY" = 没焊按键时模拟按下 |

**VID=0x1A86（沁恒，已向 USB-IF 注册）/ PID=0x0086（JY-1）**。

## 虚拟板怎么“传文件”

`JY1_VIRTUAL_BOARD=1` 时 BUSY 不自走假数据——**照样等 PC 的 ACK**，每收到一帧 ACK 就“读”出 5120B 假内容（全 0x5A）发 51B/帧的 DATA_CHUNK，80 批走完发 XFER_DONE。
所以上位机的 进度条 / ACK 流控 / CRC 校验 全是真跑的，只是数据源不是 FatFs。

FatFs R0.16 的核心源码已放入 `User/fatfs/`。真板接入时，需要先把 FatFs 的 `diskio` API 接到 USB Host MSC 扇区读写后端，再用 `f_mount()`/`f_open("0:/SEND.TXT")`/`f_read()` 替换虚拟文件数据源，并在卷挂载成功后调用 `jy1_link_on_disk(true)`。

## MounRiver 建工程

1. 新建 CH563 工程（RISC-V/ARM 模板按你 SDK 来），加 `Core/`、`Link/`、`User/`、`User/fatfs/` 进 Include Path（**别加旧 User/fat32.c、usbh_msc.c，本轮不编**）。
2. 链接脚本指 `jy1.ld`，堆 0x400 栈 0x800。
3. 编译烧录，串口助手 115200 开：
```
[   12][I] board init done. KEY=PC5 ...
[   13][I] USB Dev : VID=1A86 PID=0086
[   13][W] 虚拟板模式: 300ms 后自动 DEV_READY
[   13][I] udc_pullup(1) [虚拟板: 仅打印]
[   13][I] SET_CONFIGURATION ...        → READY
[   313][I][LINK] DEV_READY → PC        → IDLE
```
4. 按 PC5（或串口敲 `KEY` 回车）→ 看 BUSY 进度 → XFER_DONE → 回 IDLE。

### FatFs

`User/fatfs/` contains the official FatFs R0.16 core and its project configuration;
the original license is preserved in `LICENSE.txt`. exFAT is enabled through
FatFs (`FF_FS_EXFAT=1`) with `ffunicode.c` for long filenames. The configuration
uses a static LFN workspace, UTF-8 path strings, 512-byte sectors, and 64-bit
LBAs. See `User/fatfs/README.md` for the settings and source provenance.

Include `User/fatfs/` in the header search path. Once the USB MSC `diskio`
adapter is available, add `ff.c`, `ffunicode.c`, and the adapter source to the
MounRiver build using C99 or later. Until then, keep them out of the active
target: FatFs calls `disk_*` functions that are not implemented yet. The static
LFN workspace is not thread-safe; keep filesystem calls single-threaded.

FatFs, including exFAT, is not yet connected to USB storage: the USB Host MSC
backend and its sector I/O API are still pending. Do not expect `f_mount()` to
succeed until the MSC `diskio` adapter is connected to that backend.

### NTFS

The read-only C implementation and required upstream helpers are under
`User/ntfs/`; see its README for the pinned upstream revision and build paths.
It is AGPLv3, requires C99/64-bit arithmetic, and upstream estimates roughly
10 KB RAM. The board's disk API/USB MSC hooks are not implemented, so this
source is not yet linked into the active firmware or mounted from `main.c`.
Add the three include paths and NTFS source files listed in `User/ntfs/README.md`
only after those platform hooks are implemented.

### ext2/3/4 (lwext4)

`User/lwext4/` contains the upstream lwext4 sources; see its README for the
pinned commit, configuration, RAM estimates, and licensing details. Some
upstream source files are GPLv2, which upstream says makes the complete
library GPLv2; obtain a licensing decision before linking it into this
proprietary firmware. Its minimum upstream RAM estimate is about 13 KB, so
verify the target SRAM map before considering integration.

The USB Host MSC backend and `ext4_blockdev` adapter are not implemented.
Do not add lwext4 to the active target or expect it to mount a drive yet.

## 上板必核（TODO）

- `board.c` 里 RCC/PLL/SysTick/UART/IWDG 偏移是 CH563 公开编程模型占位 → 对保密 datasheet 填。
- `SysTick_IRQHandler` 名字对 `startup_chxxx.S` 向量表。
- PB9/PB8 复用位（PIN_FUNC 那类）。
- CH563 USB `0x1C4 DMA_LEN` 不能为 0 → ZLP 走端点 TX0BYTE（usbd_cdc.c 里 TODO(VIRT)）。
