# DRG ST-5 STM32H750 SBUS 双模式仿真输入

| 模式 | 输入链路 | PX4 SITL 设置 |
| --- | --- | --- |
| Joystick（上电默认） | AT9S PRO → R9DS → STM32 USB HID → QGC Joystick → PX4 | 普通 SITL，`COM_RC_IN_MODE=1` |
| Virtual RC | AT9S PRO → R9DS → STM32 USB CDC → Windows Python → UDP VRC1 → PX4 `input_rc` → QGC Radio | Virtual RC SITL，`COM_RC_IN_MODE=0` |

用途限定为 SITL。按 K3 切换时，保持仿真载具未解锁。K3 负责改变 STM32 的 USB 模式，SITL 侧按上表选择对应的启动入口。

## Keil 工程与烧录

| Keil 目标 | 预编译固件 | 用途 |
| --- | --- | --- |
| **SBUS** | [HEX](Firmware/sbus_joystick.hex) · [BIN](Firmware/sbus_joystick.bin) · [ELF](Firmware/sbus_joystick.elf) | 正式双模式固件，接 R9DS，按 K3 切换 |
| USB Demo | [HEX](Firmware/usb_demo.hex) · [BIN](Firmware/usb_demo.bin) · [ELF](Firmware/usb_demo.elf) | 独立 HID 测试目标，循环扫轴和按放 32 个按钮 |

1. 打开 [Keil/Joystick.uvprojx](Keil/Joystick.uvprojx)，选择 **SBUS**。本机使用 Keil MDK 5.34、Arm Compiler 6.16 和 `Keil::STM32H7xx_DFP 4.1.3`。工程自带 HAL、CMSIS 和 USB Device Core 源码，可离线重建。
2. ST-LINK 接到下表的 J3 引脚。开发板可由其原生 USB-C 口供电。
3. 在 **Options for Target → Debug** 选择 **ST-Link Debugger**，接口为 **SW**。在 **Settings → Flash Download** 选择 `STM32H7x_128k.FLM`，起始地址 `0x08000000`、大小 `0x20000`，勾选 **Erase Sectors、Program、Verify**。
4. 重建目标，按 **F8** 下载，校验完成后复位。烧录现成 HEX 时地址包含在文件里，烧录 BIN 时填写 `0x08000000`。USB Demo 和 SBUS 两份镜像都从该地址启动。

从项目目录使用 PowerShell 也可生成 `Firmware/` 下的 ELF、HEX、BIN。此路径使用与 Keil 工程相同的源文件、宏和 scatter 文件。

```powershell
.\Build.ps1
.\Build.ps1 -Target SBUS
```

## 硬件接线

接线基于 DRG ST-5 STM32H750VBT6 开发板。排针编号请以板上丝印及 1 脚标识为准。

| 功能 | 接线和配置 |
| --- | --- |
| R9DS SBUS | **R9DS CH9 信号脚 → J2 第 24 脚 PD6**（STM32 第 87 脚，USART2_RX AF7） |
| 地线 | R9DS GND → J1 第 1 或 2 脚 GND，或者 J3 第 3 脚 GND |
| 接收机电源 | 稳压 5 V，和 STM32 共地。先确认 SBUS 信号为适合 3.3 V 输入的反相输出，空闲为低电平 |
| K3 | PC1（STM32 第 16 脚，J1 第 40 脚），内部上拉，按下接地 |
| 蓝灯 LED1 | PC13（STM32 第 7 脚），低电平点亮 |
| 原生 USB-C | D− 到 PA11，D+ 到 PA12，AF10 / USB2 OTG FS。原理图的 PA9 是 USART1_TX |
| ST-LINK | J3-1 SWCLK、J3-2 SWDIO、J3-3 GND、J3-7 NRST、J3-8 3.3 V VTref。J3-4 是 5 V |

AT9S PRO 的 **SYSTEM → CH-SELECT** 选择 `10CH`。R9DS 完成对码后，在 1 秒内短按 ID SET 两次切换信号模式，蓝色或紫色 LED 表示 SBUS。USART2 设置 **100000 baud、8E2、RX 硬件反相**。 [乐迪 AT9S PRO 手册](https://radiolink.com/cn/at9spro_manual) · [R9DS 手册](https://www.radiolink.com/cn/r9ds_manual)

## 按键、蓝灯和 USB 重新枚举

- 按下稳定 25 ms 后切换一次，释放也消抖。开机时持续按住 K3 不触发切换。
- STM32 软断开 USB，停止旧类和端点，清除发送缓冲，等待约 350 ms 后以新 PID 枚举。Windows 加载新设备还会有额外延时。
- Joystick 枚举为 `H750 SBUS Joystick`（`1209:0001`），保留原有六个 16 位绝对轴和 32 个按钮，Interrupt IN 端点 `0x81`，报告 16 字节，约 100 Hz。Virtual RC 枚举为 `H750 Virtual RC`（`1209:0002`），为 CDC ACM，Windows 使用自带的 `usbser.sys`，打开 COM 后发送。两个 PID 都是共享的私人测试 ID。 [Windows USB Serial 驱动](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/usb-driver-installation-based-on-compatible-ids) · [HID 测试 PID](https://pid.codes/1209/0001/) · [CDC 测试 PID](https://pid.codes/1209/0002/)

| SBUS 状态及模式 | LED1 |
| --- | --- |
| Joystick，输入正常 | 常亮 |
| Virtual RC，输入正常 | 1 Hz 闪烁（亮 500 ms、灭 500 ms） |
| 未收到有效输入、丢帧、Failsafe 或异常帧 | 优先 5 Hz 闪烁（亮 100 ms、灭 100 ms） |

Joystick 失联后回中、最低油门、释放全部按钮，两个连续好帧后恢复。Virtual RC 保留已收到的帧的原始通道与接收机状态位。坏帧或接收停止时，停止发送有效数据，PX4 按接收端超时策略置失联。若 R9DS 在 RF 失联时继续输出格式正确、状态位为零的保持帧，Virtual RC 无法识别这种状态。需在 AT9S PRO 设置 F/S 并关发射机实测 R9DS 的输出。旧版本可选的低位失联标记仍仅作用于 HID 保护和 LED。

## USB 时钟及 Flash 检查

- Y1 为 25 MHz HSE。PLL1P = 25 / 5 × 80 / 4 = **100 MHz** 系统时钟，APB1 为 **50 MHz**。PLL3Q = 25 / 5 × 48 / 5 = **48 MHz** USB 时钟。采样时间与系统节拍都以晶振为基准。USB 使用内置 Full Speed PHY 和 PIO，PA9 VBUS 检测关闭。
- [scatter 文件](Keil/STM32H750VB.sct) 将加载区限制在 **0x08000000–0x0801FFFF**（128 KiB），启动向量位于起始处，运行数据使用 AXI SRAM `0x24000000`。Keil 工程和烧录算法的 Flash 起点与容量相同。
- USB 设备描述符中的不同 PID、HID 报告布局，以及 CDC ACM 控制/数据接口、Union 功能描述符、`0x82` 中断端点和 `0x01/0x81` Bulk 端点均纳入镜像检查。 [ST 数据手册 DS12556](https://www.st.com/resource/en/datasheet/stm32h750vb.pdf) · [ST 参考手册 RM0433](https://www.st.com/resource/en/reference_manual/rm0433-stm32h742-stm32h743753-and-stm32h750-value-line-advanced-arm-based-32-bit-mcus-stmicroelectronics.pdf)

## Windows 转发程序

程序入口为 [vrc_bridge.py](Windows/vrc_bridge.py)，建议用 [Start-VirtualRC.ps1](Windows/Start-VirtualRC.ps1) 启动。需要 Python 3.9+ 和 pySerial。若项目目录有 `.venv`，启动脚本会优先使用。解压或迁移后，请在所用 Python 环境安装依赖。

```powershell
python -m pip install -r .\Windows\requirements.txt
.\Windows\Start-VirtualRC.ps1 -WslIp <WSL_IP>
# 如需固定 COM：
.\Windows\Start-VirtualRC.ps1 -WslIp <WSL_IP> -ComPort COM7 -UdpPort 14600
```

把 `<WSL_IP>` 替换成实际 IPv4。省略 `-WslIp` 时脚本读取发行版 `Ubuntu-22.04` 的 eth0 地址。可用 `-Distro`、`-SerialNumber` 或 `-Python` 指定发行版、板子 USB 序列号或 Python 路径。脚本默认显示十路原值、序号和状态，`-NoMonitor` 仅保留状态变化。串口枚举按 CDC PID 过滤，设备断开后自动重新查找。

### VRC1 与失联语义

CDC 是字节流。每个完整包原样作为一个 **44 字节小端 UDP 数据报**发送，默认端口 **14600**。协议依据 WSL 工程的 `Tools/virtual_rc/send_rc.py` 和 `src/modules/simulation/virtual_rc/Protocol.hpp`。

| 偏移 | 内容 |
| --- | --- |
| 0–7 | ASCII `VRC1`，版本 1，标志 bit0 Frame Lost / bit1 Failsafe，通道数 10，保留字节 0 |
| 8–11 | uint32 帧序号，模 2³² 递增 |
| 12–19 | uint64 MCU 单调采样时间，微秒单位 |
| 20–39 | CH1～CH10 原始 SBUS 11 位值，逐路 uint16 |
| 40–43 | 前 40 字节的 CRC-32/IEEE |

STM32 在接收有效帧结构时赋序号和时间，带失联标志的帧也保留该帧的实际通道。它使用 64 位连续时基，保持 K3 切换前后的序号和时钟连续。CDC 忙时跳过该帧，无应用层待发送队列。Windows 检查 CRC、长度、范围、序号和时间，丢弃过时或重复数据。串口重连时清空缓存并跳过首批数据，保留同一个 UDP socket 和源序号检查。发生物理断线或切回 HID 时，桥接器停止发送，PX4 按既有默认 **250 ms** 超时处理。

**若 STM32 重启或 Windows 转发程序重启**，PX4 原模块保留上一个源端口、序号和源时钟。先停旧转发器，在当前 SITL 的 `pxh>` 执行 `virtual_rc stop` 与 `virtual_rc start -p 14600 -b <WSL_IP> -t 250`，再启动转发器。只按 K3 且两端进程继续运行时不需要重启接收器。

若 Windows 转发窗口持续显示新序号和 `flags=0`，而 QGC 提示失联，可在 SITL 控制台运行 `virtual_rc status`，检查 `accepted` 是否继续增长以及 `stale` 是否增加。本机已修正 WSL 计时偏差导致的过期误判。更新后的 PX4 SITL 接收端使用 `CLOCK_MONOTONIC_RAW` 做数据判龄和 250 ms 失联计时，继续沿用原 VRC1 数据格式与板端固件。

实板复测 135 秒，Windows 接收 10,045 帧，PX4 的 `stale`、`invalid`、`foreign` 均为 0。测试中主动停发 UDP 约 0.85 秒，PX4 按预期报告失联，恢复发送新帧后重新获得输入。复测使用隔离 Gazebo/PX4 实例和实际 COM12。

## PX4 v1.18.0 SITL 与 QGC

Virtual RC 需要 WSL2 中已安装支持 VRC1 的 PX4 v1.18.0 SITL 接收模块及 `Tools/virtual_rc` 启动脚本。此工程提供 STM32 固件和 Windows 转发器。PX4 v1.18.0 接收模块、集成补丁、协议及校准说明见 [PX4 Virtual RC](PX4/VirtualRC/README.md)。

先确认 QGC 活动载具是仿真机，保持未解锁。此 WSL 启动器默认 instance 3、MAVLink 系统 ID 4。普通与 Virtual RC 启动器共用该默认实例，切换时先退出当前 SITL。

在项目根目录可用 [Start-SITL.ps1](Windows/Start-SITL.ps1) 打开 QGC 和 Gazebo。Virtual RC 模式同时打开 Windows 转发窗口，自动使用当前 WSL 地址。请按 K3 使开发板的 USB 模式与脚本参数一致。

将命令中的 Linux 路径替换为 WSL 内的 PX4 项目目录。发行版名称可用 `wsl -l -q` 查看，按需传入 `-Distro` 和 `-WslUser`。QGC 未运行且安装路径与默认值不同时，可用 `-QgcPath` 指定 `QGroundControl.exe`。

```powershell
.\Windows\Start-SITL.ps1 -Mode VirtualRC -WslProject /home/your-user/PX4-Autopilot-v1.18-virtual-rc
.\Windows\Start-SITL.ps1 -Mode Joystick -WslProject /home/your-user/PX4-Autopilot-v1.18-virtual-rc
```

每次运行其中一条。在 SITL 控制台按 Ctrl+C 结束仿真；QGC 可留待下一次使用。

### Joystick 模式

1. 将开发板通过支持数据的 USB-C 线接 Windows。默认进入 Joystick。打开 `joy.cpl`，在 `H750 SBUS Joystick` 属性页观察主轴和拨杆。
2. 启动普通 SITL，进入 QGC 的 **Vehicle Configuration → Joystick**。选择设备，完成轴校准。常规油门杆可选 **Full down stick is zero throttle**，并确认油门方向。

```powershell
wsl -d Ubuntu-22.04 -- bash /home/your-user/PX4-Autopilot-v1.18-virtual-rc/Tools/virtual_rc/start_normal_sitl.sh
```

HID 的默认映射为 CH1–4 横滚、俯仰、油门、偏航，CH9/10 辅助轴，CH5 两段、CH6 三段、CH7×CH8 六档按钮组合。需要调整时修改 [controller.c](App/Src/controller.c) 的轴与拨杆表。 [QGC Joystick 设置](https://docs.qgroundcontrol.com/Stable_V5.0/en/qgc-user-guide/setup_view/joystick.html)

### Virtual RC 模式

1. 在 PowerShell 查询 WSL 地址，从结果取 eth0 IPv4。下列命令中的 `<WSL_IP>` 与 Windows 转发程序中的值相同。UDP 14600 用于 RC，QGC 继续用 MAVLink UDP 14550。

```powershell
wsl -d Ubuntu-22.04 -- ip -4 addr show eth0
wsl -d Ubuntu-22.04 -- bash /home/your-user/PX4-Autopilot-v1.18-virtual-rc/Tools/virtual_rc/start_virtual_rc.sh --rc-bind <WSL_IP> --rc-port 14600
```

2. K3 切到 Virtual RC，启动 Windows 转发器。在 PX4 控制台执行 `virtual_rc status` 和 `listener input_rc -n 1`，确认有十路输入且 `rc_lost=false`。跨 WSL NAT 使用实际 WSL IP。 [Microsoft WSL 网络说明](https://learn.microsoft.com/en-us/windows/wsl/networking)
3. QGC 中选择仿真载具 4，在 **Joystick** 关闭 Enable，在 **Radio** 检查十路通道后开始校准。按向导逐轴移动 AT9S PRO，再让拨杆和旋钮走满行程，保存实物端点和方向。
4. 在遥控器上将两段与三段拨杆组合为**同一个 SBUS 通道上的六个不同电平**，例如 CH5。Virtual RC 保留 CH5 原值，PX4 的 `RC_MAP_FLTMODE=5` 负责选档。在 **Flight Modes** 逐档检查高亮，并按需分配 `COM_FLTMODE1…6`。原 HID 的 CH7×CH8 组合表在此模式无效。 [QGC PX4 Flight Modes](https://docs.qgroundcontrol.com/master/en/qgc-user-guide/setup_view/flight_modes_px4.html)
5. 使用 QGC **Radio** 或 Parameters 的 `RC_MAP_AUX1…5` 进行辅助通道配置。现有 SITL 配置默认分配 CH6–CH10。可通过 `listener manual_control_setpoint -n 1` 检查 `aux1…aux5`。
6. 保持未解锁，分别关闭遥控器、拔掉 SBUS 信号线、按 K3 切回 HID，检查转发状态与 PX4 的 `rc_lost` / `rc_failsafe`。恢复后确认只使用新帧。

## 验证记录

- 两个 Keil 目标以 **0 错误、0 警告**重建。正式版占 21,736 字节，Demo 占 16,232 字节。已校对启动向量、HID/CDC 描述符及 ELF、HEX、BIN 的烧录字节。按键消抖、LED 时序、SBUS 解码和 VRC1 编解码通过离线测试。
- 已在 Windows 用 pySerial 回环模拟 CDC，将同一个转发器送出的 UDP 数据送到 WSL2 内实际运行的独立 PX4 v1.18.0 + Gazebo 实例（instance 8、UDP 14608）。PX4 `input_rc` 显示十路对应 PWM，`manual_control_switches` 依次得到六档，`manual_control_setpoint` 显示 AUX1–5。Failsafe、持续 Frame Lost、冻结数据、停止输入与恢复均通过检查。
- 正式版已上板，Windows 实际枚举 CDC 为 COM12，收到连续的实板 VRC1 帧。通过 Windows 转发和 WSL2 的真实 PX4/Gazebo 实例，确认 PX4 的 `input_rc` 显示 `channel_count=10`、`rc_lost=False`、`rc_failsafe=False`，QGC Radio 的 Raw Channel Monitor 显示 1–10 路。
- WSL 上游项目的 `Tools/virtual_rc/readme.md` 记录了 QGC 5.1.5 用合成输入完成 Radio 校准和六档显示的验证。本次实板在线校准、K3 重枚举、HID 模式和实物断线试验仍待验证。

```powershell
python -B Tests/check_images.py
python -B Tests/test_bridge.py
```

固件 C 逻辑可在 Visual Studio 的 x64 Native Tools 命令行运行离线测试。

```bat
mkdir .build
cl /nologo /std:c11 /utf-8 /W4 /WX /IApp\Inc /Fo.build\ /Fe.build\check_protocol.exe Tests\check_protocol.c App\Src\sbus.c App\Src\controller.c App\Src\mode_control.c App\Src\vrc.c
.build\check_protocol.exe
```

## 许可证

STM32 工程的原创代码和文档采用 [MIT](LICENSE)。[PX4 Virtual RC 模块](PX4/VirtualRC/README.md)随附 BSD 3-Clause 许可证。`Vendor/`、Keil 烧录算法以及固件中包含的第三方组件适用各自的许可证。第三方许可和来源见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。STM32CubeH7 依赖固定到 v1.12.1。 [STM32CubeH7 源码](https://github.com/STMicroelectronics/STM32CubeH7/tree/v1.12.1) · [Keil STM32H7 DFP](https://www.keil.arm.com/packs/stm32h7xx_dfp-keil/)
