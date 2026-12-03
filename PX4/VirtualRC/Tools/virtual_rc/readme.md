# PX4 v1.18.0 SITL + Virtual RC

原验证日期为 2026-12-03，使用 WSL2 SITL 和合成输入。

## 1. 基线和启动方式

基于官方 PX4 v1.18.0，提交 `935addf1d6bec6e955b155494a52e7eb4b750eb3`。下文保留原 M6 场景的配置和验证步骤。运行 M6 需自备 `assets/` 中的资源。如果只装了官方 Gazebo 模型，请按发布包根目录 README 使用 `gz_x500`。

本记录中的 `results/` 是原工作区生成的日志目录。发布包的 `validation/` 汇总了协议、集成和 QGC 测试证据。

## 2. 一键启动

先打开 Windows 上的 QGC，再将示例里的发行版和 PX4 路径替换为实际值。PowerShell 中运行：

```powershell
wsl -d Ubuntu-22.04 -- bash /home/your-user/PX4-Autopilot-v1.18-virtual-rc/Tools/virtual_rc/start_virtual_rc.sh
```

这个命令启动草地 Gazebo、M6 六旋翼、PX4 v1.18 和 Virtual RC 接收模块。默认显示 Gazebo 窗口及下视相机面板；PX4 控制台留在当前终端。接收模块不会自行产生操纵数据，测试发送器需要在另一个终端运行。

普通 SITL 入口：

```powershell
wsl -d Ubuntu-22.04 -- bash /home/your-user/PX4-Autopilot-v1.18-virtual-rc/Tools/virtual_rc/start_normal_sitl.sh
```

普通模式不开启 Virtual RC，`COM_RC_IN_MODE=1`；Virtual RC 模式固定 `COM_RC_IN_MODE=0`。普通模式可以按原来的方式使用 QGC Joystick。两种模式的参数目录独立，默认 instance=3、MAVLink system ID=4，不能同时占用同一实例端口。

启动器自动识别 WSL NAT 的 Windows 网关，发送 MAVLink 到 Windows UDP 14550。可覆盖：
`--qgc-host <WindowsIPv4> --qgc-port 14550`。
`--no-qgc` 用于隔离测试；`--no-console` 将 PX4 控制台写入日志；`--headless` 运行无界面 EGL 渲染（见已知限制）。
保留 `MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA` 默认设置，用户已有环境变量优先。

**QGC 同时存在实体机时，先在 Fly 顶部的载具选择器明确选择飞机 4，再进入 Configure。仅勾选多机列表不等于切换活动载具。** 本次实际验证时实体载具 1 也在列表中，未对它执行校准或修改参数。

退出时在启动终端按 Ctrl+C，脚本只结束自己创建的进程。不要在仿真运行期间重新链接 PX4 二进制，避免 Linux 的 `Text file busy`。

## 3. 模拟十通道

在另一个 PowerShell 终端进入 WSL：

```powershell
wsl -d Ubuntu-22.04
```

以下为 WSL Bash 命令：

```bash
cd /home/your-user/PX4-Autopilot-v1.18-virtual-rc/Tools/virtual_rc
python3 set_rc.py --preset neutral
python3 send_rc.py --control-file runtime/control.json
```

默认 50 Hz，十路都是原始 SBUS 数值；CH3 保持低油门。发送器运行期间，在第三个 WSL 终端调整文件：

```bash
cd /home/your-user/PX4-Autopilot-v1.18-virtual-rc/Tools/virtual_rc
python3 set_rc.py --ch 5=520
python3 set_rc.py --ch 6=1800 --ch 10=1400
python3 set_rc.py --flags 2
python3 set_rc.py --preset neutral
```

这些命令只改变测试发送器的模拟输入，不直接写飞控参数。发送器按采样时钟不断产生新测试帧；固定摇杆位置仍是新采样。它不连接 USB/HID，也不读取当前电脑上的真实遥控器。

其他测试方式（每次更换发送器前需重启接收模块）：

```bash
python3 send_rc.py --pattern modes --seconds 20
python3 send_rc.py --pattern sweep --seconds 20
python3 send_rc.py --failsafe-after 5 --seconds 10
python3 send_rc.py --freeze-after 5 --seconds 10
```

`calibrate` 波形模式仅用于连续端点运动测试；QGC 逐轴向导请使用下面的确定性预设，不要用所有轴同时变化的正弦波。

## 4. QGC Radio 校准与六档模式

1. 选择仿真载具 4，确认 Summary 中 SYS ID=4、airframe=4060、固件1.18.0。
2. Configure → Joystick：取消 Enable。本次检查时已经关闭。
3. Configure → Radio（遥控器）：Raw Channel Monitor 应显示1～10。
4. 启动上述 `--control-file` 发送器，保持飞机未解锁。点击 Calibrate，按向导进行。
5. 在第三个 WSL 终端，随向导提示逐个执行：

| 向导要求 | 命令参数（接在 python3 set_rc.py 后） |
|---|---|
| 油门最低、其它摇杆回中 | --preset neutral |
| 油门最高 | --preset throttle_high |
| 油门最低 | --preset neutral |
| 偏航最右、最左 | --preset yaw_right；然后 --preset yaw_left |
| 横滚最右、最左 | --preset roll_right；然后 --preset roll_left |
| 俯仰前推、后拉 | --preset pitch_forward；然后 --preset pitch_back |
| 所有开关/旋钮走满量程 | --preset switches_high；然后 --preset neutral |

每一步保持约2秒，观察 QGC 自动跳到下一步。最后按 Next 写入参数，PX4 控制台执行 `param save`。本次已经完整走过向导并验证 `RC_CHAN_CNT=10` 已保存；QGC 实际保存的端点为 MIN=1000、MAX=1999（输入原生转换低端为999），CH2_REV=-1，详情见 `results/qgc_calibration_px4.txt`。未来真实遥控器必须重新按实际通道方向和端点校准，不能照搬模拟预设。

默认映射：CH1 roll、CH2 pitch、CH3 throttle、CH4 yaw、CH5 六档模式；CH6～CH10 对应 AUX1～AUX5。QGC Radio 主页面可能只提供 AUX1/2 快捷项，其他映射可在 Parameters 中查 `RC_MAP_AUX3/4/5`。

| CH5原始SBUS | 等效PWM | 档位 | 初始配置 |
|---:|---:|---:|---|
| 200 | 999 | 1 | Altitude（定高） |
| 520 | 1199 | 2 | Position（定点） |
| 840 | 1399 | 3 | Stabilized（自稳） |
| 1160 | 1599 | 4 | Mission（任务） |
| 1480 | 1799 | 5 | Hold（保持） |
| 1800 | 1999 | 6 | Return（返航） |

在 Flight Modes 页，切换这些值应依次高亮1～6档，本次已逐项观察通过。实际飞行模式是否允许进入，仍受定位、任务和 PX4 状态机条件约束；档位识别通过不代表已完成对应模式飞行测试。没有加载任务时 Mission 可能被拒绝。

辅助动作继续使用原生 `RC_MAP_*`，例如 Return/Loiter/Arm/Payload 开关；参数遥调继续使用 `RC_MAP_PARAM1/2/3` 和原生参数映射。自定义程序可订阅 `rc_channels`、`manual_control_setpoint.aux1..5` 或原生开关消息，并自行实现状态/边沿逻辑。本模块只提供真实 RC 输入路径，不把 UDP 包变成任意 shell 命令，也没有实现撒播器动作程序。本阶段未验证所有辅助动作的执行效果。

## 5. UDP VRC1 协议

一个 UDP 数据报就是一帧，**固定44字节，小端序**，无 JSON、无分包、不附加换行。UDP14600是接收机端口，和 QGC 的 MAVLink UDP14550不同。

| 偏移 | 字节数 | 内容 |
|---:|---:|---|
| 0 | 4 | ASCII `VRC1` |
| 4 | 1 | 协议版本=1 |
| 5 | 1 | flags：bit0=frame_lost，bit1=failsafe，其余位必须为0 |
| 6 | 1 | channel_count=10 |
| 7 | 1 | reserved=0 |
| 8 | 4 | uint32 frame_seq，模2^32递增 |
| 12 | 8 | uint64 sample_time_us，源端单调采样时间，非0 |
| 20 | 20 | CH1～CH10，各uint16，值域0～2047 |
| 40 | 4 | 前40字节的CRC-32/IEEE，等同Python zlib.crc32 |

Python 参考实现是 `send_rc.py:packet()`：

```python
body = struct.pack("<4sBBBBIQ10H",
                   b"VRC1", 1, flags, 10, 0,
                   sequence & 0xffffffff, sample_time_us, *channels)
datagram = body + struct.pack("<I", zlib.crc32(body) & 0xffffffff)
```

数值必须为原始 SBUS 11位值，不能先转换成1000～2000微秒再发送。本实现把10路值打包进标准25字节SBUS帧，调用**未修改的 PX4 `src/lib/rc/sbus.cpp` 中 `sbus_parse()`**，因此与该版本原生解码一致。该版本整数偏移下约为：
`PWM = lround(raw * 0.625) + 874`，例如200→999、1000→1499、1800→1999。完整0～2047约对应874～2153；实际遥控行程以校准结果为准。

发布 `input_rc` 的 `channel_count=10`，其余通道65535，RSSI/link quality未知，`input_source=PX4FMU_SBUS(9)`。这是复用SBUS语义，并非声称连接了物理UART接收机。没有修改uORB消息定义。

### 顺序、超时和恢复规则

- 默认绑定127.0.0.1:14600；`virtual_rc start -p 14600 -b 127.0.0.1 -t 250` 可修改；timeout允许50～2000ms。
- 第一个结构合法的新帧锁定发送方IP和源UDP端口；其他来源计入foreign并丢弃。
- 仅接受 `0 < uint32(new_seq-old_seq) < 2^31` 且 sample_time_us严格递增的包，支持正常序号回绕。
- 使用源采样时钟和接收端 CLOCK_MONOTONIC_RAW 的相对偏移检测排队旧帧/时钟大跳变；与最低观测偏移相差超过timeout时拒绝。
- 重复帧、倒序帧、CRC/长度/范围错误、冻结采样时间、异源包，都不能更新最后有效信号时间。
- failsafe位立即置失联；frame_lost帧计数但不刷新有效信号时间。持续丢帧也进入超时。
- 连续250ms没有有效帧后发布rc_lost/rc_failsafe；周期检查约10ms，失联心跳约50ms。飞控最终RC失联动作还有 `COM_RC_LOSS_T` 等原生策略，不等于250ms后立即执行返航。
- 同一发送器同一时钟持续递增的新鲜数据可自动恢复。超时后仍保留防重放窗口，**不会为了恢复而接受旧序号**。
- 发送器重启/换源端口/MCU重启时，先停止发送器，再在PX4控制台 `virtual_rc stop`、`virtual_rc start ...`，然后重开发送器。脚本与接收器也可以一起重启。
- `stop` 会先发布一次失联；不使用MAVLink Joystick或RC_OVERRIDE绕过这一链路。

边界：没有源端时钟同步时，第一帧的绝对年龄不可判断；相对时钟策略不能识别“桥接器给缓存旧值伪造新采样时间和序号”。长时间源时钟漂移可能最终触发拒绝，本阶段未做数小时漂移试验。CRC只防传输错误，不提供身份认证；默认只绑定本机回环地址。

## 6. STM32 USB CDC → Windows UDP Bridge

STM32 工程提供板端 USB CDC 和 Windows 转发器。发送端须遵守以下约定。

1. 在真正收到一帧SBUS时产生/保留序号和源采样时间，保持原始10通道及SBUS状态位。
2. 转发时保留源帧标识；不要每20ms给缓存旧帧换新序号、换新时间。否则接收端无法知道物理遥控器已断链。
3. MCU若只有32位计时器，应扩展到连续64位微秒；在一段接收会话内不允许重置源时钟。
4. 单个持续UDP socket发送44字节协议帧。MCU/桥接器重启时按前节重启SITL接收模块。
5. WSL NAT环境下，将包发往WSL的IPv4地址；启动时绑定该地址：

```bash
ip -4 addr show eth0
./start_virtual_rc.sh --rc-bind <WSL的IPv4地址> --rc-port 14600
```

Windows localhost到WSL的UDP可达性与网络模式有关，不假定NAT下自动转发。此端口与QGC连接独立；本次没有更改Windows防火墙或网络设置。

## 7. 参数、日志与文件

以下路径相对 `Tools/virtual_rc`：

- `runtime/virtual_rc/instance_3/parameters.bson`：本次QGC校准及调参持久状态。
- `runtime/normal/instance_3/`：普通模式独立状态（第一次实际普通启动时建立）。
- 各profile下 `log/`：PX4 ULog；`launch_logs/<timestamp>/`：Gazebo及后台PX4启动日志，时间使用WSL环境时区。
- `--state-dir` 可指定其它持久目录；`--ephemeral` 的临时状态会在退出删除。
- `tuned_attitude.params`：原工程已有横滚/俯仰/偏航20项整定值，仅在新profile首次创建时加载，并按v1.18参数元数据检查范围。**不会每次覆盖后续QGC修改**。
- `assets/models/`、`assets/grassland_m6.sdf`、`assets/px4/`：从原工作空间复制到WSL的草地、六旋翼及自定义airframe。
- 新WSL场景修正了原世界级PosePublisher挂载位置，移到M6模型；Windows原模型和影像没改。
- `assets/original_parameters_v117.bson`：旧参数备份，未整包导入新版本。
- `results/qgc_calibrated_v118.bson`：本次校准后的v1.18备份。
- `assets_manifest.json`：迁移后资源的大小和SHA256。资源、测试结果与运行状态被本目录.gitignore排除，但实体文件全部在WSL中；备份整个目录时应包含这些文件，不能只复制Git补丁。

原生链路：

```text
UDP VRC1 → virtual_rc → 原生sbus_parse → input_rc
      → 原生rc_update → rc_channels / manual_control_input / manual_control_switches
      → 原生manual_control → manual_control_setpoint → 飞控控制器
      → 原生MAVLink RC_CHANNELS → QGC Radio
```

已检查 `src/drivers/rc_input`、`src/lib/rc`、`src/modules/mavlink/mavlink_receiver.cpp`、`src/modules/rc_update`。已有MAVLink RC_CHANNELS_OVERRIDE可发布input_rc，但接收的是PWM且缺少此次要求的SBUS原值、源采样时间、重复包/失联状态语义。因此新增小型UDP入口，同时复用原生SBUS解码和下游RC链路。

模块文件：
`src/modules/simulation/virtual_rc/{VirtualRC.cpp,Protocol.hpp,CMakeLists.txt,Kconfig}`。
只在 `boards/px4/sitl/default.px4board` 开启；Kconfig限制POSIX测试板，CMake进一步限制 `px4_sitl`。没有改实体板卡配置。

## 8. 编译与复测

先停止仿真，再编译：

```bash
cd /home/your-user/PX4-Autopilot-v1.18-virtual-rc
git submodule update --init --recursive
make px4_sitl_default -j4
c++ -std=c++17 -Wall -Wextra -Werror Tools/virtual_rc/protocol_test.cpp -o /tmp/vrc_protocol_test
/tmp/vrc_protocol_test
python3 Tools/virtual_rc/test_integration.py
python3 Tools/virtual_rc/test_smoke.py
```

不要并行运行编译和上述仿真测试。集成测试使用临时profile、instance8、UDP14608；不连接Windows QGC、不解锁。smoke测试读取本次已校准的instance3 profile，校验保存值；它不是面向任意未校准新安装的通用测试。重调参数后需要相应更新它的预期值。

PX4的 `pxh>` 中：

```text
ver all
virtual_rc status
listener input_rc -n 5
listener rc_channels -n 5
listener manual_control_setpoint -n 5
listener manual_control_switches -n 5
param show COM_RC_IN_MODE
param show RC_CHAN_CNT
param save
```

正常发送时：channel_count=10、rc_lost=false、rc_failsafe=false；校准后manual_control_setpoint.valid=true且data_source=1。停止发送或冻结数据后失联；恢复新的有效采样后恢复。

模块维护命令：

```text
virtual_rc stop
virtual_rc start -p 14600 -b 127.0.0.1 -t 250
virtual_rc status
```

## 9. 实际验证结果与限制

已完成并保存证据：

- 完整编译、最终增量编译成功，协议测试通过（CRC标准向量、长度、版本、保留位、数值范围、重复/倒序/回绕、冻结采样和时钟跳变）。
- 实际Gazebo+PX4集成测试 **30项通过**，详见 `results/integration_results.json`、`listeners.log`、`integration_px4.log`。
- QGC 5.1.5 Radio十通道实时显示、完整逐轴校准、CH5六个档位高亮全部实际验证；`results/qgc_ui_verification.json`为观察记录，`qgc_calibration_px4.txt`为PX4读回证据。
- 普通Gazebo图形启动成功，实际读取1280×960 RGB_INT8下视图像，原始一帧3686400字节（JSON base64为4915200字节）。
- 重启后RC_CHAN_CNT、通道映射、端点/反向、MC_ROLLRATE_P=.16、MC_PITCHRATE_P=.16、MC_YAW_P=.8均保留；见 `results/smoke_results.json`。

**尚存问题，不声称全部无错误：** 本机Gazebo8.11.0在退出阶段，无界面渲染复现返回-11；图形模式一次返回0、另一次返回1，并记录Ruby启动包装器 `killProcess: No such process`。PX4正常退出码为0，运行期间的相机/RC测试通过。具体渲染/进程退出根因未定位，日志已保留；smoke中的runtime_pass只代表启动/运行检查通过，不包含退出码全为0。还有原模型的motorNumber废弃提示、gz_frame_id扩展标签提示，未把这些提示当成飞行验收通过。

未开展：解锁/起飞和飞行品质测试、任务/返航飞行验证、真实STM32/USB/Windows桥接链路测试、长期网络压力/时钟漂移测试、全部辅助/自定义程序动作测试。整定值沿用原工程，并不表示已完成v1.18飞行重新整定。
