<!-- SPDX-License-Identifier: Apache-2.0 -->
# H417 的 SSH 配置

[端口设置](user_settings.h)只用于 [dual-netx-ssh](../../../examples/dual/README.md#直连协议示例)。H417 使用单线程 wolfSSH 客户端和 wolfCrypt 的 P-256、AES-CTR、HMAC-SHA256 实现。硬件 RNG 提供种子。TCP 回调和分包处理在 [netx_ssh_io.h](../../../examples/dual/netx_ssh_io.h)。缓冲区与上下文由服务线程独占。

上游源文件中的许可证为 GPL-3.0-or-later。其他 NetX 预设不依赖这两套库。
