<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 按芯片核数存放可直接运行的示例应用。 -->

# 示例目录（`examples/`）

这里只放精简干净、拿来就能改成自己业务的应用示例，不混入测试探针或压测代码。

- [single/](single/README.md) 用单个定时器演示信号量、线程唤醒和队列交接。2 KiB RAM 的芯片用单线程版本。
- [dual/](dual/README.md) 是 H4 两线程计数器示例。V3F 单核、V5F 单核和双核 AMP 共用同一份源码。

API 回归、故障注入、性能测量和 ThreadX 官方测试套件单独保存在本地 `tests/`，示例不依赖这些文件。
