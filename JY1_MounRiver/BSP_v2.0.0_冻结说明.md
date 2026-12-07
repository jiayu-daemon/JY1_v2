# JY-1 BSP v2.0.0 冻结版（CHxxx / CH563 编程模型，虚拟板默认开）

## 1. 版本与对齐
| 项 | 值 |
|---|---|
| JY1_BSP_VERSION_STR | "2.0.0" （上位机 config.json 同字段，不一致只告警） |
| JY1_PROTO_VERSION | 1 |
| VID / PID | 0x1A86 / 0x0086（沁恒 VID，PID 为 JY-1 分配） |
| 端点 | EP0 CTRL 64；EP1 IN 0x81 BULK 64（板→PC）；EP2 OUT 0x02 BULK 64（PC→板）；EP3 IN 0x83 INT 16 |
| 字符串 | MFR "WCH - Nanjing Ningshuang Rd.18" / PROD "JY-1 CDC Bridge" / SER "JY1-00000001" |
| 日期 | 2026-12-08 |

## 2. 帧格式（板 ↔ PC 唯一口径）
`SOF(0xA5) | CMD | SEQ | LEN(低字节) | PAYLOAD[0..58] | CRC16(CCITT-FALSE, init 0xFFFF, poly 0x1021, 覆盖前 4+L 字节)`
LEN 只占 1 字节 → 整帧 ≤ 64，单包收发，不跨包。

| CMD | 方向 | payload | 长度 |
|---|---|---|---|
| 0x01 DEV_READY | 板→PC | fs_type(1=FAT32) + lun + total_sectors(4) + free_sectors(4) + msc_vidpid(4) + label[4] | 16 |
| 0x02 START_XFER | 板→PC | name[50] + size(4) + crc32(4) | 58 |
| 0x03 DATA_CHUNK | 板→PC | offset(4) + len(2) + data…（虚拟版仅计数） | ≤58 |
| 0x04 XFER_DONE | 板→PC | crc32(4) + ms(4) | 8 |
| 0x05 DEV_GONE | 板→PC | 无 | 0 |
| 0x06 HEARTBEAT | 板→PC | uptime_ms(4) | 4 |
| 0x07 KEY_EVT | 板→PC | key_id(4) | 4 |
| 0x80 ACK | PC→板 | next_offset(4) | 4 |
| 0x82 HEARTBEAT_ACK | PC→板 | uptime_ms 回显(4) | 4 |
| 0x8F TEXT | 双向 | 调试字符串（串口/EP 互打） | ≤58 |

CRC32 多项式 0xEDB88320，对拍值 crc32("123456789")==0xCBF43926（板/PC 必须一致）。
PReady 板端 pack(1)=16B，MSVC 默认=18B，互拷只取前 10 字节 + vidpid，别整结构 memcpy。

## 3. 状态机（jy1_link.c，与上位机 StateMachine.h 一一对应）
```
DETECTING --SET_CONFIGURATION(枚举完+端点通)--> READY
READY     --收到 DEV_READY(U盘 mount 成功)----> IDLE      ★握手成功
IDLE      --KEY0 按下(消抖20ms) 发 START_XFER--> BUSY
BUSY      --收 ACK 发批 / 发完 XFER_DONE------> DONE --1.5s--> IDLE
READY/IDLE/BUSY --DEV_GONE(U盘拔)------------> READY
任意态    --Type-C 拔( VBUS 掉 )--------------> DETECTING
任意态    --3s 没收到 PC 的 HEARTBEAT_ACK-----> ERROR --1s--> DETECTING
```
参数：HEARTBEAT_MS 500 / PC_TIMEOUT_MS 3000 / DONE_HOLD_MS 1500 / KEY_DEBOUNCE_MS 20 / KEY_LONG_PRESS 1500（长按取消本版未使能）。

## 4. 按键与引脚（ch563_pins.h 唯一来源）
| 功能 | 引脚 | 备注 |
|---|---|---|
| KEY0 | PC5 | 低有效，内部上拉，20ms 消抖；无按键时串口发文本 `KEY` 等效 |
| UART0 TXD0/RXD0 | PB9 / PB8 | 115200 8N1，printf 重定向（_write），JY1_UART_CLK 1843200 TODO 对手册 |
| UART1 TXD1/RXD1 | PB11/PB10 | CTS PA16 / RTS PA17（预留 4G） |
| SW I²C SCL/SDA | PD0 / PD1 | CH563 无硬件 I²C；AT24C02 0xA0，256B，页 8 |
| LED PWR/HS/FS | PC2 / PC3 / PC4 | 高点亮；READY=FS 闪，IDLE=FS 常亮，BUSY=HS 常亮 |
| USB Device D-/D+ | PA11 / PA12 | J2 |
| USB Host VBUS_EN/OC | PC0 / PC1 | 本版 BSP 不使能 Host（JY1_VIRTUAL_BOARD=1） |
| 片上 DataFlash | 0x0000C000 | 占位 TODO |

## 5. 虚拟板（JY1_VIRTUAL_BOARD=1，本版默认）
- 上电 300ms 后 usbd_cdc_virtual_attach() 伪造 SET_CONFIGURATION → READY；
- 再发 DEV_READY：fs_type=1, total=60416448, free=38123456, msc_vidpid=0x1A860086, label="JY1"；
- 虚拟文件 SEND.TXT 409600B（全 0x5A，crc32 实算），按键后分 80 批 ×5120B、每批 8ms，只发 DATA_CHUNK 计数 + XFER_DONE，**不走 U 盘批量读**；
- 真板分支仍未接入：FatFs R0.16（已配置 exFAT）、只读 NTFS、lwext4(ext2/3/4) 源码已加入 `User/`，USB Host MSC 与各自的扇区/blockdev 适配仍待后端 API；NTFS/lwext4 启用前须核验许可证和 SRAM。

## 6. 目录
```
JY1_MounRiver/
├── BSP_v2.0.0_冻结说明.md   ← 本文件
├── Core/        ch563_usbfs / ch563_usbhs(EHCI 占位) / ch563_it / usbh_msc(真板用)
├── Link/        jy1_proto.h(帧)  jy1_link.h/.c(按键+状态机+虚拟板)
├── User/        main.c  usbd_cdc.c  board.c/h  ch563_pins.h  jy1_bsp_version.h
│                jy1_dbg.c/h(printf 重定向+寄存器 dump)  at24c02.c/h  jy1_stubs.h
│   ├── fatfs/    FatFs R0.16 (FAT/FAT32/exFAT；ff.c+ffunicode.c；MSC diskio 适配待后端 API)
│   ├── ntfs/     libs/ntfs + core disk helpers + MBR (只读；AGPLv3；平台 disk API 待接)
│   └── lwext4/   ext2/3/4 源码 (GPLv2/BSD-3-Clause；ext4_blockdev/MSC 适配待接)
├── jy1.ld       .usb_area(NOLOAD): ring 16K + 扇区缓存 + qTD/QH
└── 板子按键与三条帧联调.md
```

## 7. 上板 TODO
1. board.h 基址 RCC/GPIO/USB 对标保密 datasheet（0x40021000 / 0x40022800 / 0x00404000 为 CH563 模型）；
2. jy1_uart_gpio_init 的 AF 编号、JY1_UART_CLK；
3. usbd_cdc.c 里 TODO(VIRT) 的 DEV_CONTROL 0x140 / FIFO_MAP 0x1A8 / FIFO_CONFIG 0x1AC / DMA_SET1 0x1C4 / SET2 0x1C8 位域；
4. SysTick 向量名（SysTick_IRQHandler vs SysTick_Handler）对 startup 文件；
5. USB Host MSC 后端/API 就绪后，实现 FatFs `diskio`（保留 64-bit `LBA_t`）、NTFS 平台 disk API 或 lwext4 `ext4_blockdev` 到 MSC 扇区 I/O 的适配；核验许可证与 SRAM 后再选择并挂载文件系统。lwext4 上游估算最低约 13 KB RAM，且 GPLv2 源文件使其整体按 GPLv2 授权。

## 8. 自检记录
- gcc -std=c11 -Wall -Wextra 主机语法检查：Core/*.c、User/*.c、Link/jy1_link.c 0 error；
- 与上位机 di_fshs.py --sim --auto 对齐跑通：Detecting→Ready→Idle→Busy 100%，无掉线误判；
- 未做 MounRiver 交叉编译与真板运行（硬件为虚拟）。
