# AirLink · C++20 Packet OFDM Receiver v1.4

AirLink 从起点未知的 CF32 IQ 流中恢复自定义 OFDM 数据包。它实现了接收机，而不只是预先知道边界的链路仿真：短前导检测、长前导精定时、两级频偏估计、信道估计、导频相位跟踪、ZF / MMSE、软判决 Viterbi，以及 CRC 错包剔除和失锁重搜。

v1.4 加快重收：复用已定位的长训练位置，只在 ±6 个采样点内找峰；重新校验帧头与载荷 CRC，局部失败仍可完整重搜。另精简了 Viterbi 热循环，帧格式未变。

v1.3 修复低信噪比时导频抖动拖累长帧的问题：保留逐符号跟踪，再用全帧导频拟合一个时钟速率，必要时重采样重收一次。14 dB、+100 ppm 的原批次和独立种子留出组均从 1/40 提升到 40/40。

v1.2 新增采样时钟失配跟踪，面向易积累定时误差的长包。默认保留固定窗口行为；用 `--track-clock` 开启导频跟踪和 CRC 回退。

v1.1 新增宽频偏盲搜索：在本项目多径模型中，±4.8 个子载波间隔上的各 60 个数据包均逐字节恢复；同一批 IQ 用 v1.0 窄搜索均未恢复。帧格式不变。

- [离线交互报告](evidence/report.html) · [重收测速 CSV](evidence/retry.csv) · [长流结果](evidence/soak.csv) · [逐帧丢包追踪 CSV](evidence/diagnosis.csv) · [采样时钟扫描 CSV](evidence/clock.csv) · [频偏扫描 CSV](evidence/cfo.csv) · [噪声扫描 CSV](evidence/sweep.csv) · [实测解读](docs/RESULTS.md) · [帧格式与算法](docs/PHY.md)
- FFT、接收机、CLI 不依赖第三方运行库。Python 3 仅用于独立验算和生成报告。

[![AirLink 实验报告预览](evidence/preview.webp)](evidence/report.html)

## 运行

Linux / macOS：需要 GNU Make、支持 C++20 的 C++ 编译器。Windows 可用 WSL 跑同样的命令；也提供 CMake 工程，原生 Windows 需自行验收。

```sh
make test
make report
./build/airlink decode build/demo.cf32 73 --detail
```

复现 14 dB、+100 ppm 的同一条失败样本：

```sh
./build/airlink decode evidence/weak-clock.cf32 197 --clock-local
./build/airlink decode evidence/weak-clock.cf32 197 --clock-v13
./build/airlink decode evidence/weak-clock.cf32 197 --track-clock
```

第一行复现 v1.2 的载荷 CRC 失败；第二、三行分别用 v1.3 完整重搜和 v1.4 局部重收恢复全部 1024 字节，均可对照 `weak-clock-expected.json`。使用 `diagnose` 生成逐帧 CSV；其中“已知时钟”仅供归因对照，不参与真实盲接收。用 `bench-retry` 跑配对性能测试，用 `soak` 把坏包和正常包交错送入接收机。

用独立 Python 生成的长包复现采样时钟失配：

```sh
./build/airlink decode evidence/clock-demo.cf32 43 --track-clock
./build/airlink decode evidence/clock-demo.cf32 43
```

示例叠加 +1100 ppm 采样时钟失配、−2.37 个子载波间隔的载波频偏和回波。跟踪模式恢复 1024 字节（序号 701），固定窗口不通过。预期载荷 SHA-256 在配套 JSON 文件。重新生成 IQ：`python3 tests/reference.py --clock-fixture build/clock-demo.cf32`。

在 v1.1 附带的大频偏 IQ 上对照新旧模式：

```sh
./build/airlink decode evidence/wide-demo.cf32 73
./build/airlink decode evidence/wide-demo.cf32 73 --narrow
```

用浏览器打开 `build/report.html`。仓库也附带一份已经生成的报告，可直接离线打开。

```sh
./build/airlink encode 48656c6c6f build/hello.cf32
./build/airlink decode build/hello.cf32 17
```

`decode` 的 stdout 是逐帧 JSONL；CRC 失败不会输出载荷。统计和错误写入 stderr。输入是交错的 little-endian float32 I, Q。成功使用跟踪算法的帧提供 `clock_ppm` 和 `clock_shift_samples`；CRC 回退到固定窗口时没有这两个估计字段。JSON 的 `cfo_alias` 为相对于短前导模 2 估计的分支索引（每级为两个子载波间隔）。命令成功只表示读取正常，不能据退出码判断是否收到包。

## 实验范围

这是自定义 PHY，不是 Wi-Fi/802.11 兼容实现。发布证据均为离线基带仿真和独立合成 IQ，未连接 SDR、未发射，也未在 Windows 原生环境实测。
