# TwinJoy

**用一块 ESP32 同时模拟左右两只 Joy-Con 2，在 Nintendo Switch 2 上使用键盘和鼠标。**

[下载固件](#固件下载) · [快速开始](#快速开始) · [使用指南](docs/GUIDE.md) · [v1.2 正式版](https://github.com/easyworld/TwinJoy/releases/tag/v1.2)

把低功耗蓝牙（BLE）键鼠直接配对到开发板，配置完成后就能脱离电脑使用。也可以用浏览器转发电脑上的键鼠输入。两种方式可以混用，比如用笔记本键盘控制移动，用直连开发板的鼠标控制视角。

![TwinJoy 网页控制台，左侧显示双手柄和实时按键，右侧可切换鼠标模式并调整灵敏度](docs/images/preview.png)

- **三种鼠标模式**　用鼠标控制右摇杆，在 HOME 菜单和支持鼠标的游戏中移动原生光标，或在体感游戏中模拟右手柄的陀螺仪。
- **交互式手柄**　在网页上点击按键、拖动摇杆，也可以单独使用左手柄或右手柄。两侧的 SL 和 SR 都能独立改键。
- **按游戏保存配置**　在浏览器里保存多套键位和灵敏度方案。将常用的直连配置写入开发板，通电后自动生效。

## 固件下载

TwinJoy 稳定支持 **ESP32-C3、ESP32-S3 和 ESP32-C6**，三款芯片都已通过 Switch 2 实机验证。

从下表下载对应型号的固件，再下载三款芯片共用的[网页控制台（controller.html）](https://github.com/easyworld/TwinJoy/releases/download/v1.2/controller.html)。无需编译或部署服务器。

| 开发板芯片 | 连接电脑的接口 | 固件下载 |
| --- | --- | --- |
| ESP32-C3 | 原生 USB Serial/JTAG | [twinjoy-esp32c3-full.bin](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32c3-full.bin) |
| ESP32-S3 | 原生 USB Serial/JTAG | [twinjoy-esp32s3-full.bin](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32s3-full.bin) |
| ESP32-C6 | CH343 转 UART0 或原生 USB Serial/JTAG | [twinjoy-esp32c6-full.bin](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32c6-full.bin) |

[固件 SHA-256 校验值](firmware/SHA256SUMS.txt) · [打包下载源码、固件和控制台](https://github.com/easyworld/TwinJoy/archive/refs/heads/main.zip)

## 快速开始

你需要一块至少有 4 MiB 闪存的开发板、一根 USB 数据线和一台装有桌面版 Chrome 或 Edge 的电脑。

> [!WARNING]
> 烧录会覆盖板上的原有固件和配置。请先备份需要保留的数据，并核对芯片型号。

1. **烧录固件**　用 USB 数据线连接开发板，在烧录工具中选择芯片和串口，将上表对应的文件写入地址 `0x0`，然后重启开发板。也可以[用 esptool 烧录](docs/GUIDE.md#命令行烧录)。
2. **连接控制台**　用 Chrome 或 Edge 打开下载的 `controller.html`，点击 **连接设备**，选择开发板串口。
3. **配对手柄**　在 Switch 2 打开 **手柄 → 更改握法／顺序**。等网页顶部的左右手柄都显示在线，点击 **合并 L + R**。看到两只手柄出现在同一玩家位置后，点击网页手柄上的 **A** 确认。

**电脑转发**　在 **手柄总览** 中，`W A S D` 控制左摇杆，`J` 和 `K` 对应 A 和 B。点击 **键盘和鼠标** 即可同时转发鼠标输入，按 `Esc` 退出。

**直连蓝牙鼠标**　让鼠标进入 BLE 配对模式，在 **蓝牙设备 → 扫描附近键鼠** 中选中它，点击 **连接鼠标**。按 `F7` 切换到原生鼠标模式，在 Switch 2 的 HOME 菜单快速移动鼠标即可唤醒光标。

## 文档与贡献

- [使用指南](docs/GUIDE.md) · [默认键位](docs/GUIDE.md#默认键位) · [鼠标模式](docs/GUIDE.md#鼠标模式) · [常见问题](docs/GUIDE.md#常见问题)
- [从源码构建](docs/BUILD.md) · [串口协议](SERIAL.md) · [测试与验收](TESTING.md) · [更新日志](CHANGELOG.md)

欢迎[提交问题](https://github.com/easyworld/TwinJoy/issues)或发起 Pull Request。反馈问题时请附上开发板型号、固件版本、输入方式和复现步骤。分享日志前请移除配对码和设备地址。

## 致谢与许可

TwinJoy 基于 [desktopsetup/XD2Joy](https://github.com/desktopsetup/XD2Joy/tree/38e3a599cccc23660951b8d01067781920d39448) 移植，沿用了手柄报告样本和运动处理算法。蓝牙缓冲池管理参考了 [espp 的 switch2_pro 组件](https://github.com/esp-cpp/espp/tree/main/components/switch2_pro)。

项目采用 [GNU GPL v3.0](LICENSE)（GPL-3.0-only）许可。TwinJoy 是独立开源项目，与任天堂无隶属关系。
