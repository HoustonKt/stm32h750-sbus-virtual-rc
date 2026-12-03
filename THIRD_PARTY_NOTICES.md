# 第三方组件及许可

根目录的 MIT 许可证适用于STM32 工程的原创部分，包括应用源码、脚本、工程配置、测试及说明文档。以下组件和固件中对应的编译代码沿用各自的许可。

| 组件 | 许可文件 |
| --- | --- |
| STM32H7 HAL | [Vendor/HAL/LICENSE.md](Vendor/HAL/LICENSE.md) |
| STM32H7 CMSIS Device | [Vendor/Device/LICENSE.md](Vendor/Device/LICENSE.md) |
| Arm CMSIS-Core | [Vendor/CMSIS/LICENSE.txt](Vendor/CMSIS/LICENSE.txt) |
| STM32 USB Device Core | [Vendor/USB/LICENSE.md](Vendor/USB/LICENSE.md) |
| `STM32H7x_128k.FLM`（Keil STM32H7xx DFP 4.1.3） | [Keil/Flash/LICENSES.txt](Keil/Flash/LICENSES.txt) |
| PX4 SITL Virtual RC | [PX4/VirtualRC/LICENSE](PX4/VirtualRC/LICENSE) |

STM32 USB Device Core 采用 ST 的 SLA0044，适用该协议对 STM32 硬件及再分发的条款。预编译镜像面向 STM32H750VBT6，并包含第三方组件。

编译需另行安装 Keil MDK 和 Arm Compiler 6。Windows 转发器通过 `Windows/requirements.txt` 安装 pySerial。
