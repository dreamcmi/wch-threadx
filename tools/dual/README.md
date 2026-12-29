<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 说明双核网络示例和独立测试凭据工具的使用范围。 -->

# 双核示例工具

## 当前网络示例

[NetX 示例](../../examples/NetX/README.md)中的 TLS、HTTPS 与 MQTTS 使用公共层的[内置测试身份](../../examples/NetX/common/nx_example_certs.h)，只用于本地测试。CMake 和 MRS3 导出流程都无需另行生成证书。下例在仓库根目录运行。

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx --filex
cmake --preset dual-netx-https
cmake --build --preset dual-netx-https
python tools/mrs.py build/examples/dual-netx-https
```

接线和主机操作见 [HTTPS 服务端](../../examples/NetX/HTTPS/Server/README.md)，双核组合镜像的使用方式见[烧录说明](../README.md#用原厂工具烧录)。

## 单独生成测试凭据

以下脚本供自建对端或复现历史测试使用。运行前在对应 Python 环境中安装 `python -m pip install "cryptography>=42"`。脚本输出不会自动替换当前示例的内置凭据。

- [netx_credentials.py](netx_credentials.py) 默认生成自签名服务器测试身份。使用 `--peer` 或 `--server-ca` 可分别生成直连对端或 H417 的测试身份和信任头。通过 `--help` 查看证书参数。
- [netx_ssh.py](netx_ssh.py) 生成独立的 SSH 测试头文件。当前示例集没有 SSH 构建预设。

单独检查自备的测试证书和密钥时，`--certificate` 与 `--key` 必须成对提供。用独立的输出目录保留已有文件。

```powershell
python tools/dual/netx_credentials.py --output build/board/tls-check `
  --certificate C:/local-test/h417.pem --key C:/local-test/h417-key.pem
```

仅使用测试密钥。不要提交或分发本地生成的私钥、含私钥的头文件和固件。
