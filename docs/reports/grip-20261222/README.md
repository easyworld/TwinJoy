# 从单侧横握切回双手柄

[测试与验收](../../../TESTING.md) · [下载交互式报告](https://github.com/easyworld/TwinJoy/releases/download/v1.8/TwinJoy-v1.8-grip-report.html) · [下载 HTML 和三份 CSV](https://github.com/easyworld/TwinJoy/releases/download/v1.8/TwinJoy-v1.8-grip-results.zip)

下载后打开 [index.html](index.html) 即可离线筛选开发板、起始握法和计时项目。数据已嵌入 HTML，无需启动服务器或连接串口。

| 数据 | 自动 A 按住时长 | 起始握法 | 样本数 |
| --- | ---: | --- | ---: |
| [ESP32-C6](C6.csv) | 200 ms | 仅左、仅右各 50 轮 | 100 |
| [ESP32-C3](C3.csv) | 200 ms | 仅左、仅右各 50 轮 | 100 |
| [ESP32-S3](S3.csv) | 180 ms | 仅左、仅右各 50 轮 | 100 |

每款板各一块，分时段测试。S3 的候选固件使用 180 ms，v1.8 三款正式镜像均为 200 ms。测试未连接蓝牙键鼠。主机和开发板的设备标识、日志原文与采集画面未写入本目录。

## 逐轮数据

每行对应一次切换。时间点以电脑发送 `GRIP BOTH` 为零点，单位为秒。带 `_ms` 后缀的字段为毫秒。固件状态取电脑收到串口日志的时间，画面事件取采集卡帧到达时间，均包含传输延迟。

| 字段 | 含义 |
| --- | --- |
| `board`、`i`、`src` | 型号、轮次、起始手柄。L 表示仅左，R 表示仅右 |
| `ok`、`rebuilt` | 是否完成全程验收、是否触发固件自动重建连接 |
| `attempts`、`probes` | 启动 L + R 的次数、菜单向下探测次数。收到反馈可提前结束组合 |
| `nominal_ms`、`observed_ms` | 自动 A 设定时长、从串口观察到的确认状态持续时间 |
| `disc` | 原横握手柄断开 |
| `left*`、`right*` | 左右两侧的广播（Adv）、连接（Connect）、加密（Enc）、开始报告指令（Stream）和末段初始化指令（Init） |
| `setup`、`chord`、`merged` | 收齐两侧初始化指令、首次启动 L + R、画面显示双手柄合并 |
| `phaseA`、`menu`、`control`、`returned` | 开始自动确认、回到菜单、焦点首次下移、焦点上移回到首项 |
| `guard`、`setup_to_A_s`、`after` | 初始化完成至首次组合、初始化完成至自动 A、自动 A 至可操作的分段耗时 |
| `maskcount` | 状态采样中仅右 A 按下的独立记录次数 |
| `LR_delta_ms` | 板端首次 L、R 报告提交时差的绝对值。主机实际接收时差未知 |
| `chord_to_feedback_s` | 首次启动组合至观察到两侧首条 `0a/02` 的耗时，组合结果以主机画面确认 |
