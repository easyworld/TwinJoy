# TwinJoy 固件构建

[项目首页](../README.md) · [串口协议](../SERIAL.md) · [测试与验收](../TESTING.md)

## 从源码构建

下载并解压[主分支源码](https://github.com/easyworld/TwinJoy/archive/refs/heads/main.zip)，在 ESP-IDF **6.1.1** 命令环境中进入项目根目录。烧录前请先备份板上数据，并关闭网页串口。开发板至少需要 4 MiB 闪存，无需 PSRAM。

选择与开发板对应的目标 `esp32c3`、`esp32s3` 或 `esp32c6`，再构建和烧录。下面以 S3 为例，将 `PORT` 替换为开发板的串口名。

```sh
idf.py set-target esp32s3
idf.py build
idf.py -p PORT -b 460800 flash
```

## 固件结构

[edges.h](../main/edges.h) 为每侧保存串口按键变化，提交报告时推进队列。摇杆位移单独更新。

[amiibo.h](../main/amiibo.h) 处理右手柄 NFC 请求、分块读写和报告状态。[amiibo_control.h](../main/amiibo_control.h) 处理串口传输与 NVS 存储。连刷复用现有两个 540 字节缓冲区，网页使用浏览器自带的 Web Crypto 处理本地副本，固件只接收卡片数据。编译和[离线测试](../TESTING.md#本地自动化测试)无需任何卡片文件。

[shell.h](../main/shell.h) 负责验证配色、修改 SPI 颜色响应和判断充电握把生效时机。

[console.h](../main/console.h) 负责显式唤醒、暂停和主机配对管理。[motion_control.h](../main/motion_control.h) 提供开机配置快照。固件入口在 [main/main.c](../main/main.c)，[grip.h](../main/grip.h) 处理握法切换、组合键重试与自动确认，蓝牙键鼠和映射由 [hid_host.h](../main/hid_host.h) 处理，鼠标与体感算法在 [motion.h](../main/motion.h)。网页与固件通过[串口协议](../SERIAL.md)通信。双手柄依赖蓝牙控制器内部接口，源码会检查目标芯片和 ESP-IDF 版本。参见 [C3 与 S3 的适配代码](../main/btdm_identity.h)和 [C6 的适配代码](../main/c6_identity.h)。

C6 使用独立的蓝牙控制器库。[构建脚本](../tools/c6_controller.py)会核对 ESP-IDF 6.1.1 中 `libble_app.a` 的 SHA-256，在构建目录生成副本，接入双手柄身份判断，并允许主机以 5 ms 间隔回连。该间隔低于常规 BLE 最小连接间隔。脚本不改动已安装的 ESP-IDF，库版本不匹配时会停止构建。
