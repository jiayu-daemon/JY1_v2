# DI-Sotwave-fshs —— Windows 上位机 (VS2022 社区版 + libusb + C++)

> JY-1「姜研1号」配套上位机 · BSP **2.0.0** / proto v1 · VID `0x1A86`（沁恒官方）/ PID `0x0086`
> 本轮板子虚拟：**C++ 是伪代码，不跑 U 盘批量传输**；界面流程先用 `di_fshs.py --sim` 验证。

## 0. 本工程由 Python 生成
```powershell
python tools\create_project.py        # 重新生成/覆盖下面所有文件(改 config.json 后重跑)
```

## 1. 状态机（与板端 jy1_link.c 对齐）
```
Detecting ─枚举OK+EP通─▶ Ready ─DEV_READY(握手)─▶ Idle ─按键START_XFER─▶ Busy ─XFER_DONE─▶ Done ─1.5s─▶ Idle
   ▲                        ▲                         │                       │
   └── Type-C拔 / 3s无心跳 ─┴──── U盘拔 DEV_GONE ─────┘                       └─ 弹窗"发送成功，可以拔下 U 盘"
Error ─1s─▶ Detecting
```
| 状态 | 界面对用户说的话 |
|---|---|
| Ready | 设备已连接（VID 1A86 / PID 0086，枚举成功，端点数据传输正常），**请插入 U 盘** |
| Idle | 握手成功（FAT32 / 卷标 / 空闲容量），**按下板子上的按键开始发送** |
| Busy | 进度条 + MB/s + 剩余秒 |
| Done | 弹窗「发送成功 ✅ 可以拔下 U 盘了」 |

## 2. 先把虚拟流程跑起来（不用 VS、不用板子）
```powershell
python di_fshs.py --sim --auto
```

## 3. VS2022 建工程（C++ / libusb 动态 dll）
1. 新建「Windows 桌面应用程序」或「空项目」，C++17，x64。
2. 把 `src/` 加进工程；`Protocol.h / StateMachine.h / Trace.h / DeviceManager.h/.cpp / main.cpp`。
3. 装 libusb（二选一）：
   - **官方二进制**：GitHub `libusb/libusb` Releases 下 `libusb-1.0.2x.7z`，按 `libusb\放置说明.txt` 摆好；
   - **vcpkg**：`vcpkg install libusb:x64-windows`，属性页指到 `vcpkg\installed\x64-windows`。
4. 链接 `libusb-1.0.lib`（**导入库**），`libusb-1.0.dll` 拷到 `$(OutDir)`。
5. 把 `DeviceManager.cpp` 里所有 `// <<PSEUDO>>` 换成注释右侧的真 libusb 调用（对照表在 `DeviceManager.h` 头注释）。
6. `main.cpp` 里 `wWinMain` 那几行取消注释，删掉控制台占位 `main`。

## 4. Windows 必踩的坑：usbser.sys 抢占
JY-1 报的是 CDC，Windows 一插上就用 `usbser.sys` 占了接口。
- 调式期：**Zadig** 选 `1A86:0086` → 绑 **WinUSB**；
- 量产：随包带 WinUSB INF（`[Standard.NT$ARCH$]%DeviceName%=USB_Install, USB\VID_1A86&PID_0086` + `WinUSB` 服务）。
- 代码里 `libusb_detach_kernel_driver` 也写了，但 Win 上对 usbser 经常不灵，别只靠它。

## 5. 与板端对齐清单（BSP v2.0 冻结）
| 项 | 板端 `jy1_bsp_version.h / jy1_proto.h` | 上位机 `config.json / Protocol.h` |
|---|---|---|
| VID/PID | 0x1A86 / 0x0086 | 同 |
| 端点 | EP1 IN 0x81 / EP2 OUT 0x02 / EP3 IN 0x83，MPS 64 | 同 |
| DEV_READY | 16B（label 仅 3 字符+0） | 16B |
| START_XFER | 58B（name[50]+size+crc32，整帧 64B 单包） | 58B |
| XFER_DONE / ACK | 8B / 4B | 同 |
| CRC | CRC16 init 0xFFFF；CRC32 poly 0xEDB88320 | 同 |
| 心跳 | 板 500ms 发，PC 3s 超时 | 同 |
| 版本 | JY1_BSP_VERSION_STR "2.0.0" | config.json bsp_version "2.0.0"（不一致只警告） |

## 6. 联调第一步（板子回来后）
1. 板子串口(PB9,115200)看 `BSP: JY-1 BSP v2.0.0 ...` 和 `DEV_READY → PC`；
2. PC 看 `EP1 IN ← A5 01 00 10 ...` hex 一模一样；
3. 对拍 `crc32("123456789") == 0xCBF43926` 再插 USB。
