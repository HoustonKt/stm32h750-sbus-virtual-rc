# PX4 v1.18.0 SITL Virtual RC

Virtual RC 接收 Windows 转发器或测试发送器发出的 VRC1 UDP 数据报，复用 PX4 原生 SBUS 解码，发布 `input_rc`，在 QGC **Radio** 页面呈现十路原始遥控输入。此模块的构建目标为 `px4_sitl`。

## 安装到 PX4

基线是官方 [PX4 v1.18.0](https://github.com/PX4/PX4-Autopilot/releases/tag/v1.18.0)，提交 `935addf1d6bec6e955b155494a52e7eb4b750eb3`。先按 [PX4 Ubuntu 开发环境说明](https://docs.px4.io/v1.18/en/dev_setup/dev_env_linux_ubuntu.html) 准备编译和 Gazebo 环境。在 WSL 中使用 Bash 执行，先将 `patch` 改成解压后补丁的实际路径。

```bash
patch=/path/to/PX4-VirtualRC/px4-v1.18.0-virtual-rc.patch
git clone --branch v1.18.0 --recurse-submodules https://github.com/PX4/PX4-Autopilot.git PX4-Autopilot-v1.18-virtual-rc
cd PX4-Autopilot-v1.18-virtual-rc
git apply --check "$patch"
git apply "$patch"
make px4_sitl_default -j4
```

补丁添加接收模块、测试、工具脚本和 SITL 板配置项 `CONFIG_MODULES_SIMULATION_VIRTUAL_RC=y`。接收端使用 `CLOCK_MONOTONIC_RAW` 进行收包判龄和失联计时，包含此前针对 WSL 时钟偏差的修复。

## 用官方 Gazebo 模型测试

在应用补丁后的 PX4 根目录启动 `make px4_sitl gz_x500`。保持仿真载具未解锁，在 `pxh>` 控制台执行以下命令。

```text
param set COM_RC_IN_MODE 0
virtual_rc start -p 14600 -b 127.0.0.1 -t 250
```

另开一个 WSL 终端，在同一个 PX4 根目录运行合成信号源。

```bash
python3 Tools/virtual_rc/send_rc.py --pattern modes --seconds 20
```

在 `pxh>` 执行 `virtual_rc status` 和 `listener input_rc -n 1`，确认 `accepted` 增长、有十路输入且 `rc_lost=false`。发送器结束后，接收器按 250 ms 超时标记失联。更换发送器或重启 STM32 后，先停止旧发送端，再执行 `virtual_rc stop` 和 `virtual_rc start ...`，以重置源端口、序号和时间戳记录。

## 接入 STM32 和 QGC

1. 在 WSL 运行 `ip -4 addr show dev eth0` 查 IPv4。把接收端 `-b` 参数改成该 IPv4，再启动或重启 `virtual_rc`。
2. 将 STM32 用 K3 切到 CDC 模式。在 Windows 运行 STM32 工程的 `Windows/Start-VirtualRC.ps1`，用 `-WslIp` 指定同一个地址。RC 默认使用 UDP 14600。
3. QGC 通过 MAVLink 连接 SITL，通常使用 Windows UDP 14550。WSL NAT 下，如 QGC 未收到心跳，可查看 `ip -4 route show default` 得到 Windows 网关，在 `pxh>` 运行 `mavlink start -x -u 14620 -o 14550 -t WINDOWS_IPV4 -r 4000000 -m normal`，将 `WINDOWS_IPV4` 换为实际地址。使用镜像网络时可按实际可达地址配置。
4. 在 QGC 选择仿真载具，关闭 **Joystick → Enable**，在 **Radio** 检查通道并校准。六档和辅助通道见下方说明。

## 随附资料

- [协议、校准、六档和失联处理](Tools/virtual_rc/readme.md)保留原 M6 验证项目的详细说明。
- `src/modules/simulation/virtual_rc/` 包含接收模块、协议实现与构建文件。
- `Tools/virtual_rc/` 包含合成发送器、通道预设、协议测试和原 M6 启动脚本。M6 脚本依赖原工作区的草地、六旋翼及自定义 airframe 资源，需另行准备。只运行官方 `gz_x500` 的步骤可直接使用上面的补丁。
- `validation/` 保存此前的协议、集成与 QGC 验证摘要。验证使用原 M6 环境和合成输入，Gazebo 退出仍有已记录的问题。

模块及其 PX4 集成资料按 [BSD 3-Clause](LICENSE) 分发。仓库根目录的 MIT 许可证适用于 STM32 工程的原创部分。
