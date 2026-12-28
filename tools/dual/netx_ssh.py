# SPDX-License-Identifier: Apache-2.0
"""@file netx_ssh.py
@brief 为隔离直连示例生成临时 SSH 身份。H417 仅接收对端公钥及一次性演示口令。
"""
import base64
from pathlib import Path
import secrets
import sys

from cryptography.hazmat.primitives import serialization as ser
from cryptography.hazmat.primitives.asymmetric import ec


def array(name, data):
    """@brief 将二进制 SSH 公钥或 DER 私钥格式化为只读 C 数组。"""
    values = ", ".join(f"0x{x:02x}" for x in data)
    return f"static const unsigned char {name}[] = {{{values}}};\n"


def generate(out):
    """@brief 每次重新生成时同时替换两端文件，禁止跨构建混用。"""
    key = ec.generate_private_key(ec.SECP256R1())
    public = key.public_key().public_bytes(ser.Encoding.OpenSSH, ser.PublicFormat.OpenSSH)
    secret = key.private_bytes(ser.Encoding.DER, ser.PrivateFormat.TraditionalOpenSSL,
                               ser.NoEncryption())
    password = secrets.token_hex(16)
    for name, symbol, value in (("ssh_client", "host_key", base64.b64decode(public.split()[1])),
                                ("ssh_peer", "host_der", secret)):
        text = f"""/**
 * SPDX-License-Identifier: Apache-2.0
 * @file {name}.h
 * @brief 构建生成的直连测试凭据，禁止用于部署。
 */
#ifndef WCH_{name.upper()}_H
#define WCH_{name.upper()}_H
static const unsigned char demo_password[] = "{password}";
"""
        (out / (name + ".h")).write_text(text + array(symbol, value) + "#endif\n", encoding="utf8")


if __name__ == "__main__":
    generate(Path(sys.argv[1]))
