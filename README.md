# TwinJoy

**用一块 ESP32 模拟 Joy-Con 2，让键盘和鼠标控制 Nintendo Switch 2。**

[打开在线控制台](https://easyworld.github.io/controller.html) · [下载固件](#固件下载) · [快速开始](#快速开始) · [使用指南](docs/GUIDE.md) · [v1.8.1 正式版](https://github.com/easyworld/TwinJoy/releases/tag/v1.8.1)

把低功耗蓝牙（BLE）键鼠直接配对到开发板，配置完成后就能脱离电脑使用。也可以用浏览器转发电脑上的键鼠输入。两种方式可以混用，比如用笔记本键盘控制移动，用直连开发板的鼠标控制视角。

![TwinJoy 网页控制台，左侧显示双手柄和实时按键，右侧可切换鼠标模式并调整灵敏度](docs/images/preview.png)

- **三种握法**　默认左右手柄合用，也可单独横握左手柄或右手柄。开发板记住选择，连接就绪后自动组合并确认。
- **[唤醒与回连](docs/GUIDE.md#主机连接)**　用网页唤醒已配对的休眠主机，查看左右手柄状态，随时暂停或恢复自动回连。
- **三种鼠标模式**　用鼠标控制右摇杆，在 HOME 菜单和支持鼠标的游戏中移动原生光标，或在体感游戏中模拟右手柄的陀螺仪。
- **amiibo 模拟**　导入自己的备份，通过右手柄刷卡。支持单次刷卡、持续贴卡和随机 UID 连刷，可将常用的一张保存到板上。
- **交互式手柄**　在网页上点击按键、拖动摇杆，查看实时输入。左手柄支持截图，两侧的 SL 和 SR 都能独立改键。
- **[外观与握把](docs/GUIDE.md#外观与握把)**　分别设置左右手柄的外壳、按键、滑轨和摇杆颜色。开启模拟充电握把后，还能使用 GL 和 GR 背键。
- **按游戏保存配置**　在浏览器里切换多套键位和灵敏度方案，导出 JSON 在设备间迁移。可将一套常用的直连配置设为开机默认值。

## 固件下载

TwinJoy 稳定支持 **ESP32-C3、ESP32-S3 和 ESP32-C6**，三款芯片都已通过 Switch 2 实机验证。

从下表下载对应型号的固件。三款芯片共用一个[在线控制台](https://easyworld.github.io/controller.html)，也可以下载 [controller.html](https://github.com/easyworld/TwinJoy/releases/download/v1.8.1/controller.html) 离线使用。

| 开发板芯片 | 连接电脑的接口 | 固件下载 |
| --- | --- | --- |
| ESP32-C3 | CH343 转 UART0 或原生 USB Serial/JTAG | [twinjoy-esp32c3-full.bin](https://github.com/easyworld/TwinJoy/releases/download/v1.8.1/twinjoy-esp32c3-full.bin) |
| ESP32-S3 | 原生 USB Serial/JTAG | [twinjoy-esp32s3-full.bin](https://github.com/easyworld/TwinJoy/releases/download/v1.8.1/twinjoy-esp32s3-full.bin) |
| ESP32-C6 | CH343 转 UART0 或原生 USB Serial/JTAG | [twinjoy-esp32c6-full.bin](https://github.com/easyworld/TwinJoy/releases/download/v1.8.1/twinjoy-esp32c6-full.bin) |

[固件 SHA-256 校验值](firmware/SHA256SUMS.txt) · [打包下载源码、固件和控制台](https://github.com/easyworld/TwinJoy/releases/download/v1.8.1/TwinJoy-v1.8.1.zip)

## 快速开始

你需要一块至少有 4 MiB 闪存的开发板、一根 USB 数据线和一台装有桌面版 Chrome 或 Edge 的电脑。

> [!WARNING]
> 烧录会覆盖板上的原有固件和配置。请先备份需要保留的数据，并核对芯片型号。

1. **烧录固件**　用 USB 数据线连接开发板，在烧录工具中选择芯片和串口，将上表对应的文件写入地址 `0x0`，然后重启开发板。也可以[用 esptool 烧录](docs/GUIDE.md#命令行烧录)。
2. **选择握法**　用 Chrome 或 Edge 打开 [TwinJoy 在线控制台](https://easyworld.github.io/controller.html)，在 **手柄总览** 选择 **仅左手柄**、**左右手柄**（默认）或 **仅右手柄**。点击 **连接设备**，选择开发板串口。
3. **连接主机**　在 Switch 2 打开 **手柄 → 更改握法／顺序**。双手柄会自动按 L + R，单手柄会自动按 SL + SR。默认开启自动确认，组合成功后主机会返回手柄菜单。

要切换握法，先回到主机的 **更改握法／顺序**，再在网页选择新模式。如果主机仍等待组合键，点击 **重新组合**。需要手动确认时，可关闭[自动确认](docs/GUIDE.md#手柄模式)。

**电脑转发**　使用默认双手柄模式时，在 **手柄总览** 中，`W A S D` 控制左摇杆，`J` 和 `K` 对应 A 和 B。点击 **键盘和鼠标** 即可同时转发鼠标输入，按 `Esc` 退出。

**直连蓝牙鼠标**　选择包含右手柄的模式。让鼠标进入 BLE 配对模式，在 **蓝牙设备 → 扫描附近键鼠** 中选中它，点击 **连接鼠标**。按 `F7` 切换到原生鼠标模式，在 Switch 2 的 HOME 菜单快速移动鼠标即可唤醒光标。

**体感瞄准**　按 `F8` 切换到陀螺仪模式，用鼠标微调瞄准方向。试试在《塞尔达传说 王国之泪》中[用鼠标控制望远镜](docs/GUIDE.md#用鼠标控制望远镜)。

**使用 amiibo**　在控制台的 **amiibo** 页面导入自己的 `.bin` 文件或解压后的文件夹。选择 **载入**，等游戏提示扫描时点击 **刷一次**。如需连续扫描同一份备份，参见[单卡连刷](docs/GUIDE.md#单卡连刷)。项目不提供卡片数据或密钥。

## 文档与贡献

- [使用指南](docs/GUIDE.md) · [配置方案](docs/GUIDE.md#配置方案) · [默认键位](docs/GUIDE.md#默认键位) · [鼠标模式](docs/GUIDE.md#鼠标模式) · [常见问题](docs/GUIDE.md#常见问题)
- [从源码构建](docs/BUILD.md) · [串口协议](SERIAL.md) · [测试与验收](TESTING.md) · [更新日志](CHANGELOG.md)

欢迎[提交问题](https://github.com/easyworld/TwinJoy/issues)或发起 Pull Request。反馈问题时请附上开发板型号、固件版本、输入方式和复现步骤。分享日志前请移除配对码、设备地址和卡片数据。请勿提交密钥或个人备份。

## 致谢与许可

TwinJoy 基于 [desktopsetup/XD2Joy](https://github.com/desktopsetup/XD2Joy/tree/38e3a599cccc23660951b8d01067781920d39448) 移植，沿用了手柄报告样本和运动处理算法，配色与握把报告也参考了该项目。连刷时的卡片布局与密钥派生参考了 [XD2Joy-Webtool](https://github.com/desktopsetup/XD2Joy-Webtool/tree/a2d35da1141826661f22e10788750fd1ccd7c154)。蓝牙缓冲池管理参考了 [espp 的 switch2_pro 组件](https://github.com/esp-cpp/espp/tree/main/components/switch2_pro)。

项目采用 [GNU GPL v3.0](LICENSE)（GPL-3.0-only）许可。TwinJoy 是独立开源项目，与任天堂无隶属关系。
