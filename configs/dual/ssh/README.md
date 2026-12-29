<!-- SPDX-License-Identifier: Apache-2.0 -->
# H417 的 SSH 配置

[端口设置](user_settings.h)保留给历史 H417 单线程 wolfSSH 客户端工程。该配置选择 wolfCrypt 的 P-256、AES-CTR、HMAC-SHA256 实现，硬件 RNG 提供种子。当前 [NetX 示例](../../../examples/NetX/README.md)未提供 SSH 构建预设。独立凭据工具见[双核示例工具](../../../tools/dual/README.md)。

上游源文件中的许可证为 GPL-3.0-or-later。其他 NetX 预设不依赖这两套库。
