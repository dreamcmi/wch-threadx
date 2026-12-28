<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 按芯片核数与场景拆分的极简可运行示例目录。 -->

# 示例目录（`examples/`）

每个示例可以独立构建和运行。通过 `-DWCH_EXAMPLE=<名称>` 切换示例，默认值为 `auto`。

- V307RC 开发板上的 [LevelX 示例](single/README.md#levelx-启动计数)将启动次数保存在片内或外部 Flash 上。
- [single/](single/README.md) 包括 `basic`（单线程休眠）、`timer`（定时器 + 信号量）、`queue`（双线程消息队列）、`user_mode`（M/U 混合态）、[`filex`（RAM 盘读写）](../docs/filex.md)、[`netx`（V307 和 V317 直连回显）](single/README.md#netx-duo-直连回显)和 [`usbx`（CH32V317WCU6 单口或双口 CDC ACM 与 WinUSB 回显）](single/README.md#usbx-高速虚拟串口)。
- [dual/](dual/README.md)：双核示例，拆分为 `basic`（单线程）、`timer`（定时器 + 信号量）、`queue`（双线程消息队列）、`amp`（双核 AMP 握手）、`user_mode`（M/U 混合态）以及 [`netx`（CH32H417QEU6 直连回显）](dual/README.md#netx-duo-直连回显)。混合态的 AMP 镜像自动选用 `user_amp.c`。单双核的 NetX Duo 示例共用 [netx_echo.h](netx_echo.h)。
- CH32H417QEU6 上的 [NetX Duo Addons（`netx_addons`）和 NetX Secure（`netx_secure`）](dual/README.md#netx-duo-应用服务) 分别使用 `dual-netx-addons` 和 `dual-netx-secure` 预设。要在同一镜像中通过 mDNS 发布 TLS 服务器地址，使用 `dual-netx-secure-mdns`。
- [NetX Crypto（`netx_crypto`）](#独立运行-netx-crypto) 由单核和双核共用，无需网卡。
- [USBX 回显示例](usbx/README.md)由 H417 的 [P1](dual/README.md#usbx-全速设备)、[P2](dual/README.md#usbx-高速设备)与 [V317 P4/P6](single/README.md#usbx-高速虚拟串口) 共用。收发线程在 [echo.c](usbx/echo.c)，CDC ACM 和 WinUSB 各自实现设备类。

## 独立运行 NetX Crypto

[netx_crypto.c](netx_crypto.c) 在一个 ThreadX 线程中调用 NetX Crypto 软件方法，不创建 IP 实例。使用纯 M 态，接好供电和调试器即可。CH32V317WCU6 见[单核构建命令](single/README.md#独立运行-netx-crypto)。CH32H417QEU6 在仓库根目录运行以下命令。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx
cmake --preset dual-netx-crypto
cmake --build --preset dual-netx-crypto
```

从 `build/examples/dual-netx-crypto/` 选择一个镜像，按[双核烧录与串口接线](dual/README.md#构建与串口输出)操作。`v3f.bin` 或 `v5f_pair.bin` 单独运行时，串口应输出一次 `3 crypto 00000004` 或 `5 crypto 00000004`。`amp_pair.bin` 由 V3F 打印 `count` 和 `peer`，请在 V5F 上查看计算结果。V5F 完成计算后继续参与双核握手。

每次复位只运行一轮。CH32H417QEU6 先经 `NX_CRYPTO_RAND()` 读取一个硬件随机数，不保存该值。下列操作均使用固定输入，V317 示例只运行这四项。调试器中的 `example_count` 表示已成功返回的操作数，到 4 后保持不变。展开 `crypto_result` 可查看四项结果。

| `example_count` | 操作 | `crypto_result` 字段及预期内容 |
| --- | --- | --- |
| 1 | 对 `abc` 计算 SHA-256 | `sha256` 为 32 字节摘要，以 `ba 78 16 bf` 开头 |
| 2 | 按 RFC 4231 用例 2 计算 HMAC-SHA-256 | `hmac_sha256` 为 32 字节消息认证码，以 `5b dc c1 46` 开头 |
| 3 | 用 AES-128-GCM 加密 60 字节消息，同时认证 20 字节附加数据 | `ciphertext` 前 60 字节是密文，末尾 16 字节为认证标签 |
| 4 | 用同一组附加数据认证并解密 | 标签校验成功后才写入 `plaintext`，其内容应与 `message` 相同 |

**示例密钥和 nonce 仅供这组公开测试数据使用，严禁用于实际通信。** 实际应用应另行配置密钥，同一 AES-GCM 密钥下每次加密必须使用不同的 nonce。示例中 `iv` 的首字节 `12` 是 NetX Crypto 要求的长度，后面 12 字节才是 nonce。

## 共用的错误检查

所有示例都包含 [example.h](example.h)。`tx_application_define()` 先调用 `example_init()`，在创建应用对象前用 `tx_thread_stack_error_notify()` 注册本核的线程栈错误通知。复制示例时请保留这个头文件及其相对路径。

- M 态调用预期成功的 API 时用 `example_check()` 核对结果。注册通知或其他调用失败会以 `0x20` 停机，`wch_fault_detail` 保存原始返回值。允许超时的调用先单独处理预期的超时状态。
- ThreadX 发现线程栈异常时，回调以 `0xE6` 停机，`wch_fault_detail` 保存出错的 `TX_THREAD` 地址。中断栈哨兵损坏由端口单独报告 `0xE1`。混合态下 ThreadX 检查的是线程的内核栈，U 栈异常另查 [wch_user_fault](../docs/user-mode.md#出错先查哪里)。
- U 态示例检查 `wch_u_sleep()` 和 `wch_u_queue_send()` 的返回值。调用失败时计数线程直接返回，由 ThreadX 线程外壳完成退出。
