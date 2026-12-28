<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 双核示例使用的本机构建工具。 -->

# 双核示例工具

## NetX Secure 服务器证书

在[直连加密客户端](../../examples/dual/README.md#双栈和加密客户端)预设中，构建系统向脚本传入 `--peer`。脚本新建一次性测试 CA，签发含 `h563.local` 和 `192.168.41.8` 的叶证书。CA 私钥只存在于生成进程中。`netx_trust.h` 只含 CA 和叶证书的公有部分、构建时间。H417 不链接对端的私钥。两个加密预设使用独立构建目录。自定义身份时同时给出 `WCH_NETX_CERTIFICATE`、`WCH_NETX_KEY` 和 `WCH_NETX_CA`，最后一项是直接签发叶证书的 P-256 CA 公有证书（PEM）。

[netx_credentials.py](netx_credentials.py) 供 [H417 的 TLS 回显示例](../../examples/dual/netx_secure.c)
构建时调用。在仓库根目录使用 PowerShell。先按[工具说明](../README.md)安装构建依赖，
确保执行脚本的 Python 环境安装了 `cryptography>=42`。

```powershell
cmake --preset dual-netx-secure
cmake --build --preset dual-netx-secure
```

每次实际运行脚本时，默认重新生成 P-256 测试私钥和 30 天有效的自签名服务器叶证书。
证书的 SAN 覆盖 `169.254.41.7` 和 `h417.local`。增量构建可以复用已有凭据。
若证书到期，可在新的构建目录构建，重新烧录后让主机信任这一版对应的公有证书。
示例由客户端验证服务器身份，服务器不要求客户端提供证书。

| 构建输出 | 用途 |
| --- | --- |
| `netx_server.pem` | 供测试客户端单独加载的公有证书。不要导入系统根证书库 |
| `netx_credentials.h` | 供固件编译的 DER 数组，含明文测试私钥。MRS3 导出的 V5F 工程也会复制此头文件 |

**只用测试私钥。** 将原始私钥、生成头文件、目标文件、固件和 MRS3 导出工程保存在仅本人
可访问的位置。不要提交或分发这些文件，也不要把生产密钥写进示例固件。

## 直连服务器与 SSH

`dual-netx-websecure` 和 `dual-netx-datagrams` 通过 `--server-ca` 为 H417 生成测试身份。服务器包含 `netx_credentials.h`，对端使用 `netx_trust.h`。WSS 客户端预设 `dual-netx-wss` 与 HTTPS 客户端使用相同的 `--peer` 流程，每个预设各自生成一套证书。

[netx_ssh.py](netx_ssh.py) 为 `dual-netx-ssh` 单独生成 `ssh_client.h` 和 `ssh_peer.h`。前者含主机公钥和演示口令，后者含对端私钥和相同口令。两者均不得提交或对外分发。重新生成后须同步重建两端。MRS3 只导出 H417 对应的头文件。

## 使用自己的测试证书

同时设置 `WCH_NETX_CERTIFICATE` 和 `WCH_NETX_KEY`，传入两份位于仓库外的 PEM 文件路径。
下例使用独立的构建目录，以免沿用默认演示凭据。

```powershell
cmake --preset dual-netx-secure -B build/examples/dual-netx-secure-local `
  "-DWCH_NETX_CERTIFICATE=C:/local-test/h417.pem" "-DWCH_NETX_KEY=C:/local-test/h417-key.pem"
cmake --build build/examples/dual-netx-secure-local
```

证书文件仅放一张有效期内的服务器叶证书，使用 P-256 公钥和 ECDSA-SHA256 签名。
SAN 应与主机验证的 IP 地址或 DNS 名称一致。若证书限制用途，须允许数字签名和服务器认证。
私钥文件使用配套的未加密 P-256 测试私钥。脚本拒绝不匹配的密钥和 CA 证书。

需要单独检查凭据格式时，可直接执行脚本。仓库内仅允许写入 `build/` 下的目录。
`--certificate` 和 `--key` 必须成对提供，省略两者则生成新的演示凭据。

```powershell
python tools/dual/netx_credentials.py --output build/board/tls-check `
  --certificate C:/local-test/h417.pem --key C:/local-test/h417-key.pem
```

上板运行和观察方式见[双核示例说明](../../examples/dual/README.md)。
