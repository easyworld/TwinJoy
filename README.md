# TwinJoy v0.9 · ESP32-C3

此标签从本地归档的 v0.9 源码导入。可下载[本版固件与控制页](https://github.com/easyworld/TwinJoy/releases/tag/v0.9)，或查阅[当前项目说明](https://github.com/easyworld/TwinJoy#readme)。

- 在一块 ESP32-C3 上模拟左右 Joy-Con 2，支持蓝牙键鼠直连和网页串口控制。
- 提供右摇杆、原生鼠标和陀螺仪模拟三种鼠标模式。此版本的控制页沿用 XD2Joy Motion 名称。

## 安装

使用带原生 USB Serial/JTAG 的 4 MiB ESP32-C3。先备份开发板，在 ESP-IDF 6.1.1 环境中运行以下命令，将 `PORT` 替换为实际串口。

```sh
idf.py set-target esp32c3
idf.py build
idf.py -p PORT flash
```

发布页的 `.bin` 仅包含应用，适用于已有兼容引导程序和分区表、应用分区起始地址为 `0x10000` 的开发板。请勿写入 `0x0`。用桌面版 Chrome 或 Edge 打开本版 [controller.html](controller.html)，连接串口，在 Switch 2 的“更改握法／顺序”页面完成配对。

## 来源与许可

本项目基于 [desktopsetup/XD2Joy](https://github.com/desktopsetup/XD2Joy/tree/38e3a599cccc23660951b8d01067781920d39448) 修改并移植到 ESP32-C3，蓝牙缓冲池管理参考 [espp](https://github.com/esp-cpp/espp/tree/main/components/switch2_pro)。采用 [GNU GPL v3.0](LICENSE)（GPL-3.0-only）。
