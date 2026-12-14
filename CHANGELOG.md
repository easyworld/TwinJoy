# TwinJoy 更新日志

[项目首页](README.md) · [所有版本](https://github.com/easyworld/TwinJoy/releases)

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
