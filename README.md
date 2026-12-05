# AirLink · C++20 Packet OFDM Receiver v1.4

从帧起点未知的 CF32 I/Q 流中恢复自定义 OFDM 数据包。流水线包括前导检测、载波与采样时钟偏差估计、信道估计、导频跟踪、均衡、软判决 Viterbi 译码和 CRC 验证。

[实验报告](evidence/report.html) · [对照结果与原始数据说明](docs/RESULTS.md) · [帧格式与算法](docs/PHY.md)

[![AirLink 实验报告预览](evidence/preview.webp)](evidence/report.html)

## 验证结果

- **宽频偏：**在 ±4.8 个子载波间隔的两个测试点，各恢复 60/60 帧；旧窄搜索各为 0/60。
- **弱信号长包：**14 dB、+100 ppm 时，全帧导频拟合与重收将原批次和留出组各自从 1/40 提升到 40/40。
- **v1.4 重收优化：**优化 Viterbi 并优先局部重收，同一批弱信号长包的离线处理 P95 从 23.82 ms 降到 3.36 ms，仍恢复 40/40。好坏帧交错的长流在三种分块方式下均恢复 120/120 个好包，零误接收。

## 构建与复现

Linux / macOS 或 Windows WSL。需要 GNU Make、C++20 编译器；独立验算和报告用 Python 3。

```sh
make test
make report
./build/airlink decode evidence/weak-clock.cf32 197 --clock-local
./build/airlink decode evidence/weak-clock.cf32 197 --track-clock
```

最后两行对照同一条 14 dB、+100 ppm 样本：局部导频跟踪未通过载荷 CRC，全帧跟踪与重收恢复 1024 字节。输入为小端交错 float32 I/Q，解码输出逐帧 JSONL；进程正常退出不等于收到有效包。

结果来自离线基带仿真和合成 IQ，未做 SDR 实测。帧格式不是 Wi-Fi / 802.11。
