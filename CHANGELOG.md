# TwinJoy 更新日志

[项目首页](README.md) · [所有版本](https://github.com/easyworld/TwinJoy/releases)

## [v1.8.1](https://github.com/easyworld/TwinJoy/releases/tag/v1.8.1) · 2026-12-22

- 修复网页键盘和虚拟按钮快速连按同一键时，多个短按合并成长按的问题。支持新协议时，网页立即发送按下和松开，旧固件保留原有短按保护。
- 修复串口在同一次读取中收到按下和松开时，主机可能漏按的问题。左右手柄分别按顺序处理按键变化，摇杆和体感继续实时更新。
- 新增 `TAP` 短按、`KEYS` 统计和 `KEYS STOP` 停止指令。控制台的「连接与诊断」显示按键积压和溢出情况。详见[串口协议](SERIAL.md#快速按键)。
- [#1](https://github.com/easyworld/TwinJoy/issues/1) ESP32-C3 在保留原生 USB Serial/JTAG 的同时启用 UART0，支持 CH343 转串口开发板。感谢 @yooooohyou 提供复现步骤和参考修改。提交者已在 CH343 板上验证修复分支，合并后已在原生 USB 板上回归。

## [v1.8](https://github.com/easyworld/TwinJoy/releases/tag/v1.8) · 2026-12-22

- 加快已配对手柄从单侧横握切回双侧的过程。两侧初始化期间减少空闲报告，收齐初始化指令后同步短按 L + R，收到双侧反馈就停止重试。
- 允许合并相邻两次尝试之间到达的双侧反馈。初始化指令迟到时等待两侧就绪，必要时重建一次连接。
- ESP32-C3、S3、C6 双手柄自动确认均按住 A 约 200 ms。网页控制台显示固件实际尝试次数。
- 增加[三款开发板的 300 轮实测记录](TESTING.md)和[交互式报告](https://github.com/easyworld/TwinJoy/releases/download/v1.8/TwinJoy-v1.8-grip-report.html)，列出各阶段耗时和测试条件。

## [v1.7](https://github.com/easyworld/TwinJoy/releases/tag/v1.7) · 2026-12-18

- 新增[主机连接](docs/GUIDE.md#主机连接)管理，支持显式唤醒、重新连接、暂停回连和单独清除主机配对。可查看两侧连接间隔和外设报告的电量。
- 扩展[网页配置方案](docs/GUIDE.md#配置方案)，支持单个或批量 JSON 迁移、同名处理、复制、重命名、更新和开机配置回读。
- [amiibo 卡库](docs/GUIDE.md#卡库与读取记录)支持收藏、重命名、可选浏览器存储及最近读卡耗时。增加连刷换卡后的短暂移开时间，保留原有读取时序与写回保护。

## [v1.6](https://github.com/easyworld/TwinJoy/releases/tag/v1.6) · 2026-12-18

- 新增 [amiibo 单卡连刷](docs/GUIDE.md#单卡连刷)。网页在本地校验备份、生成随机 UID 副本并预载，切回手柄总览后仍能操作，任意页面都可停止。
- 固件在完整读卡且主机停扫后才换卡。遇到写入、断连、心跳超时或预载缺失时停止。保留普通刷卡与持续贴卡的原有时序。
- 增加 [NFC 会话事件](SERIAL.md#单卡连刷与事件)，分别记录发现、读取、停扫、换卡和预载。

## [v1.5](https://github.com/easyworld/TwinJoy/releases/tag/v1.5) · 2026-12-18

- 左手柄新增截图键，默认快捷键为 `P`。双手柄可开启模拟充电握把，使用 GL 和 GR 背键，默认对应 `N` 和 `M`。
- 新增[外观与握把](docs/GUIDE.md#外观与握把)页面，支持独立调整左右手柄的外壳、按键、滑轨和摇杆配色。保存后自动回连，设置随开发板保留。
- 新增 [`SHELL` 指令](SERIAL.md#外观与握把)。直连映射扩展到 32 项，仍接受 27、29 项写入。保留已有的电脑键位，自定义键位冲突时为新按键选择空闲键。

## [v1.4](https://github.com/easyworld/TwinJoy/releases/tag/v1.4) · 2026-12-17

- 通过右手柄模拟 [amiibo](docs/GUIDE.md#amiibo)，支持刷一次、持续贴卡和移开。可保存一张开机卡片或导出当前副本。
- 控制台新增本地卡库，支持批量导入、文件夹同名封面、搜索、去重和 `F10` 刷卡。
- 新增 [`AMI` 串口指令](SERIAL.md#amiibo)。分块上传完成并通过校验后才替换当前卡片。游戏写回只更新内存，需要手动保存或导出。

## [v1.3](https://github.com/easyworld/TwinJoy/releases/tag/v1.3) · 2026-12-17

- 在手柄总览选择仅左、左右或仅右。开发板保存握法，控制台按当前模式显示手柄、摇杆和可用按键。
- 手柄就绪后自动发送 L + R 或 SL + SR。默认开启自动确认，可关闭并保存。常规游戏回连不会自动按键。
- 从单手柄切回双手柄时先接入左侧，再接入右侧。双侧组合支持自动补按，必要时重新建立一次连接。网页显示组合进度，并提供「重新组合」。
- 新增 [`GRIP`、`AUTO_A` 和 `REGROUP` 串口指令](SERIAL.md#手柄模式)。连接提示显示在总览标题旁，避免下方控件移动。

## [v1.2](https://github.com/easyworld/TwinJoy/releases/tag/v1.2) · 2026-12-14

- [固件下载](README.md#固件下载)提供三款芯片的完整镜像、共用网页控制台和 SHA-256 校验值。
- 新增 ESP32-S3 和 ESP32-C6。ESP32-C3、ESP32-S3 和 ESP32-C6 均已通过实机验证，列为稳定支持。C6 可使用 CH343 转接的 UART0 或原生 USB 接口。
- 三款芯片共用控制页。连接后，鼠标模式区根据板型显示连接提示，断开串口时清除提示。
- [测试与验收](TESTING.md)按平台对照实机结果，分别记录切换鼠标模式与重新连接蓝牙外设时的表现。

## [v1.1](https://github.com/easyworld/TwinJoy/releases/tag/v1.1)

- 左右手柄的 SL、SR 可分别操作和改键。左侧默认使用 `V` 和 `B`，右侧继续使用 `Z` 和 `X`。
- 直连映射扩展为 29 项，兼容旧版 27 项写入。旧配置可继续使用，短写入会保留新增的两项映射。

## [v1.0](https://github.com/easyworld/TwinJoy/releases/tag/v1.0)

- 启用 TwinJoy 名称，重做双手柄控制台，支持鼠标拖动摇杆和保存游戏方案。
- 增加直连输入状态回传、按键高亮和 27 项直连映射，可在网页中改键并保存到开发板。

## [v0.9](https://github.com/easyworld/TwinJoy/releases/tag/v0.9)

- 在一块 ESP32-C3 上模拟左右 Joy-Con 2，支持蓝牙键鼠直连和网页串口控制。
- 提供右摇杆、原生鼠标和陀螺仪模拟三种鼠标模式。此版本的控制页沿用 XD2Joy Motion 名称。

## 回退 ESP32-C3 至 v1.1 及更早版本

1. 从 v1.1 或更早版本的发布页下载对应的 C3 完整包，保留当前固件和配置的备份。
2. 确认开发板是 ESP32-C3，已有兼容的引导程序和分区表，且 `factory` 应用分区从 `0x10000` 开始。断开网页串口，在解压目录执行以下命令，将 `PORT` 和 `APP.bin` 分别替换为实际串口名和包内的应用镜像文件名。

   ```sh
   esptool --chip esp32c3 -p PORT write-flash 0x10000 APP.bin
   ```

3. 用同一包内的 `controller.html` 连接开发板。旧版固件可能无法识别新版新增的映射，详情见[串口协议](SERIAL.md#直连映射)。
