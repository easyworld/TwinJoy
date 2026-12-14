# TwinJoy

**用一块 ESP32 开发板，把键盘和鼠标接到 Nintendo Switch 2。**

TwinJoy 让 Switch 2 把同一块开发板识别为左、右两只 Joy-Con 2。你可以把蓝牙键鼠直接配对到开发板，也可以用电脑上的浏览器转发输入。两种方式可以混用，例如让鼠标直连开发板，用笔记本键盘控制移动。

[v1.2 正式版](https://github.com/easyworld/TwinJoy/releases/tag/v1.2) · [下载固件](#固件下载) · [快速开始](#快速开始) · [下载完整包](https://github.com/easyworld/TwinJoy/releases/download/v1.2/TwinJoy-v1.2.zip) · [默认键位](#默认键位) · [串口协议](SERIAL.md) · [测试与验收](TESTING.md) · [更新日志](CHANGELOG.md) · [许可证](LICENSE)

![TwinJoy 手柄总览，左侧为可交互的双手柄，右侧为鼠标模式与灵敏度设置](docs/images/preview.png)

## 功能

- **双手柄**　将左右手柄合并到同一个玩家位置，也可单独使用一侧。两侧的 SL、SR 可以独立改键。
- **三种鼠标模式**　用鼠标控制右摇杆、移动主机原生光标，或模拟右手柄的陀螺仪。
- **本地控制台**　打开一个 HTML 文件即可配对设备、拖动摇杆、查看按键和运动轨迹，无需部署服务。
- **按游戏保存配置**　在浏览器中保存多套方案，把常用的一套写入开发板。使用蓝牙直连时，配置完成后只需为开发板供电。

## 固件下载

按开发板型号选择一行。首次安装下载 **完整镜像**，已使用 TwinJoy 标准分区布局的开发板可下载 **升级镜像**。每次只需烧录一个文件，无需编译。

| 芯片 | 支持状态 | 首次安装 · `0x0` | 仅升级应用 · `0x10000` | 连接电脑 |
| --- | --- | --- | --- | --- |
| ESP32-C3 | 稳定版 | [C3 完整镜像](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32c3-full.bin) | [C3 升级镜像](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32c3-app.bin) | 原生 USB Serial/JTAG |
| ESP32-S3 | 稳定版 | [S3 完整镜像](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32s3-full.bin) | [S3 升级镜像](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32s3-app.bin) | 原生 USB Serial/JTAG |
| ESP32-C6 | 实验支持 | [C6 完整镜像](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32c6-full.bin) | [C6 升级镜像](https://github.com/easyworld/TwinJoy/releases/download/v1.2/twinjoy-esp32c6-app.bin) | CH343 转 UART0 或原生 USB Serial/JTAG |

> [!IMPORTANT]
> 完整镜像（`-full.bin`）包含引导程序、分区表和应用，写入时会清除 TwinJoy 配对和设置。升级镜像（`-app.bin`）仅用于已有兼容引导程序且 `factory` 分区起始地址为 `0x10000` 的开发板，可保留配对和设置。请勿跨芯片混刷，也不要将升级镜像写到 `0x0`。

三款芯片共用 [controller.html](https://github.com/easyworld/TwinJoy/releases/download/v1.2/controller.html)，下载后即可在本地打开。也可下载 [TwinJoy v1.2 完整包](https://github.com/easyworld/TwinJoy/releases/download/v1.2/TwinJoy-v1.2.zip)，解压后在根目录找到控制页，在 [firmware](firmware/) 目录找到全部镜像和 [SHA-256 校验值](firmware/SHA256SUMS.txt)。

- 开发板至少需要 4 MiB 闪存，无需 PSRAM。请使用支持数据传输的 USB 线，一次连接一个串口。
- 控制台需要支持 Web Serial 的桌面版 Chrome 或 Microsoft Edge。
- 直连外设需支持低功耗蓝牙 HID，键盘和鼠标各可保存一台。

## 快速开始

### 1. 安装固件

已安装当前固件的开发板可以直接[连接主机](#2-连接主机)。首次安装或升级前，先备份板上数据并断开网页串口。

**使用图形烧录工具**　选择与板子匹配的芯片型号和串口，添加下载的一个 `.bin` 文件，按上表填写写入地址。升级时不要勾选整片擦除。

**使用命令行**　在下载目录运行以下命令。请将 `PORT` 替换为实际串口名，如 `COM7` 或 `/dev/ttyACM0`。以下以 S3 为例，C3 和 C6 用户需将芯片参数和文件名中的 `esp32s3` 一并换为 `esp32c3` 或 `esp32c6`。

```sh
python -m pip install "esptool>=5,<6"
```

首次安装或需要重置设置时，写入完整镜像。

```sh
python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x0 twinjoy-esp32s3-full.bin
```

仅升级应用时，跳过上面的完整烧录，只执行下方命令。

```sh
python -m esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x10000 twinjoy-esp32s3-app.bin
```

若原固件占用了原生 USB 接口，可按住 BOOT，短按并松开 RESET 后再松开 BOOT，等待串口出现。烧录后若仍在下载模式，松开 BOOT 并按一次 RESET。

### 2. 连接主机

1. 用 Chrome 或 Edge 打开与固件配套的 `controller.html`，文件位于项目根目录。点击 **连接设备**，在串口列表中选择开发板。
2. 在 Switch 2 上打开 **手柄 → 更改握法／顺序**，等待控制台顶部显示左、右手柄在线。
3. 在 **手柄总览** 点击 **合并 L + R**。主机将两侧显示在同一玩家位置后，点击图中的 **A** 确认。

单手柄使用时，可以选择 **单左 SL + SR** 或 **单右 SL + SR**。如需停用另一侧，在 **连接与诊断** 中选择 **仅左侧** 或 **仅右侧**。重启后恢复双侧。

### 3. 选择输入方式

| 输入方式 | 操作 |
| --- | --- |
| 蓝牙直连 | 让键盘或鼠标进入 BLE 配对模式，打开 **蓝牙设备 → 扫描附近键鼠**，选中设备后点击 **连接鼠标** 或 **连接键盘**。若出现配对码，在待配对键盘上输入并按回车 |
| 电脑键盘 | 保持 **手柄总览** 在前台。连接后默认启用，按 `Esc` 暂停，点击 **启用键盘** 恢复 |
| 电脑键鼠 | 点击 **键盘和鼠标** 锁定电脑指针，按 `Esc` 退出。使用经典蓝牙或 USB 外设时，可先将其连接到电脑 |
| 网页手柄 | 点击图中按键，或[拖动摇杆](docs/images/stick-drag.png)控制方向和幅度。松手自动回中，单击摇杆发送 LS 或 RS，在摇杆上按住鼠标右键可模拟长按 |

鼠标直连开发板后，移动和点击会发送到主机。若要用同一只鼠标操作电脑网页，需要先切回电脑通道。

## 鼠标模式

| 功能 | 快捷键 | 用法 |
| --- | --- | --- |
| 右摇杆 | `F6` 或 `1` | 鼠标位移转换为右摇杆偏移，停止移动后自动回中 |
| 原生鼠标 | `F7` 或 `2` | 在 HOME 菜单或支持鼠标的软件中快速移动一小段唤醒光标，静置约 10 秒后休眠 |
| 陀螺仪 | `F8` 或 `3` | 将水平和垂直位移转换为右手柄的模拟旋转，可调节体感增益 |
| 体感回正 | `F9` 或 `4` | 在陀螺仪模式下重置模拟姿态。游戏可能另有视角重置操作 |

在右摇杆、原生鼠标和陀螺仪之间切换时，C3 模拟的手柄偶尔会与 Switch 2 短暂断开，S3 和 C6 通常保持连接。请看控制页顶部的手柄状态。显示「在线」时可直接操作，显示「等待中」时请等手柄自动回连。

浏览器占用功能键时，可在 **手柄总览** 使用主键盘数字键。焦点在输入框或下拉框内时，数字快捷键暂停。已映射为游戏按键的数字优先使用自定义映射。

## 默认键位

| 键盘 | 手柄 | 键盘 | 手柄 |
| --- | --- | --- | --- |
| `W A S D` | 左摇杆 | 方向键 | 十字键 |
| `J K U I` | A / B / X / Y | `G` / `F` | LS / RS |
| `R` / 左 `Shift` | L / ZL | `Q` / `E` | R / ZR |
| `V` / `B` | 左 SL / SR | `Z` / `X` | 右 SL / SR |
| `Backspace` / `Enter` | − / + | `H` / `C` | HOME / C |

| 鼠标 | 手柄 |
| --- | --- |
| 左键 / 右键 | 原生鼠标模式默认为 R / ZR，其他模式为 ZR / R |
| 中键 | RS |
| 后退 / 前进 | B / A |
| 滚轮上 / 下 | X / Y |

## 改键与保存

- **按手柄选键**　在总览点击 **改键**，点选目标按键，再选择直连键盘或鼠标上的输入。蓝色代表左侧，橙色代表右侧。左手柄下方的方块仅作示意，目前不支持截图键。
- **按输入设备选键**　在 **按键映射** 中选择直连鼠标、直连键盘或电脑键鼠。切换映射前请先松开按键。
- **保存游戏方案**　在 **配置方案** 中命名并保存。方案和电脑转发设置保存在当前浏览器，更换浏览器、移动网页文件或清除本地数据后可能无法访问。
- **设置开机默认值**　点击 **保存到板子**，将当前模式、直连参数和直连映射写入开发板。板上保留一套开机配置。

## 常见问题

**浏览器里找不到开发板？**

确认使用数据线，并关闭其他占用串口的程序或控制页。控制台列出原生 USB Serial/JTAG（`303a:1001`）和 CH343（`1a86:55d3`）。若列表中有多块设备，请按实际端口选择。

**切换鼠标的蓝牙通道后，手柄为什么会短暂断开？**

鼠标上的通道键用于切换连接的设备。切回开发板时，移动鼠标唤醒连接。为接入鼠标，开发板有时需要短暂断开手柄与 Switch 2 的连接。请等手柄自动回连。若主机要求重新组合，回到“更改握法／顺序”页面。

## 从源码构建

下载并解压[主分支源码](https://github.com/easyworld/TwinJoy/archive/refs/heads/main.zip)，在 ESP-IDF **6.1.1** 命令环境中进入项目根目录。选择与开发板对应的目标 `esp32c3`、`esp32s3` 或 `esp32c6`，再构建和烧录。下面以 S3 为例。

```sh
idf.py set-target esp32s3
idf.py build
idf.py -p PORT -b 460800 flash
```

仅升级兼容布局上的应用时，将最后一条命令中的 `flash` 改为 `app-flash`。

## 参与开发

固件入口在 [main/main.c](main/main.c)，蓝牙键鼠和映射由 [hid_host.h](main/hid_host.h) 处理，鼠标与体感算法在 [motion.h](main/motion.h)。网页与固件通过[串口协议](SERIAL.md)通信。双手柄依赖蓝牙控制器内部接口，源码会检查目标芯片和 ESP-IDF 版本。参见 [C3 与 S3 的适配代码](main/btdm_identity.h)和 [C6 的适配代码](main/c6_identity.h)。

C6 使用独立的蓝牙控制器库。[构建脚本](tools/c6_controller.py)会核对 ESP-IDF 6.1.1 中 `libble_app.a` 的 SHA-256，在构建目录生成副本，接入双手柄身份判断，并允许主机以 5 ms 间隔回连。该间隔低于常规 BLE 最小连接间隔。脚本不改动已安装的 ESP-IDF，库版本不匹配时会停止构建。

欢迎提交 Issue 或 Pull Request。反馈问题时，请附上开发板型号、固件版本、输入方式和复现步骤。提交日志前请移除配对码和设备地址。

## 致谢与许可

TwinJoy 基于 [desktopsetup/XD2Joy](https://github.com/desktopsetup/XD2Joy/tree/38e3a599cccc23660951b8d01067781920d39448) 移植，沿用了手柄报告样本和运动处理算法。蓝牙缓冲池管理参考了 [espp 的 switch2_pro 组件](https://github.com/esp-cpp/espp/tree/main/components/switch2_pro)。

项目采用 [GNU GPL v3.0](LICENSE)（GPL-3.0-only）许可。TwinJoy 是独立开源项目，与任天堂无隶属关系。
