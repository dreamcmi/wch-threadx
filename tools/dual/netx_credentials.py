# SPDX-License-Identifier: Apache-2.0
"""@file netx_credentials.py
@brief 为 H417 NetX Secure 示例生成本机构建专用的 ECDSA 凭据和主机验证用公有证书。
"""
import argparse
from datetime import datetime, timedelta, timezone
from ipaddress import IPv4Address
from pathlib import Path
from tempfile import NamedTemporaryFile

try:
    from cryptography import x509
    from cryptography.exceptions import UnsupportedAlgorithm
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID, SignatureAlgorithmOID
except ImportError:
    raise SystemExit("请先运行 python -m pip install \"cryptography>=42\"") from None


def demo_identity(now):
    """@brief 每次生成新的 P-256 密钥和仅供直连演示的 30 天自签名叶证书。"""
    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "h417.local")])
    names = x509.SubjectAlternativeName([
        x509.DNSName("h417.local"), x509.IPAddress(IPv4Address("169.254.41.7"))
    ])
    cert = (x509.CertificateBuilder()
            .subject_name(name).issuer_name(name).public_key(key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now - timedelta(minutes=5)).not_valid_after(now + timedelta(days=30))
            .add_extension(names, critical=False)
            .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
            .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
            .sign(key, hashes.SHA256()))
    return cert, key


def load_identity(certificate, private_key, now):
    """@brief 检查用户提供的单份 PEM 服务器证书和配套 PEM 私钥，拒绝不兼容的凭据。"""
    try:
        certs = x509.load_pem_x509_certificates(certificate.read_bytes())
        key = serialization.load_pem_private_key(private_key.read_bytes(), password=None)
    except (ValueError, TypeError, UnsupportedAlgorithm):
        raise SystemExit("无法解析 PEM 证书或私钥，请使用未加密的 P-256 测试私钥") from None
    if len(certs) != 1:
        raise SystemExit("仅支持单个 PEM 叶证书")
    cert = certs[0]
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(key.curve, ec.SECP256R1):
        raise SystemExit("服务器私钥必须使用 P-256")
    if cert.public_key() != key.public_key():
        raise SystemExit("服务器私钥与证书不匹配")
    if cert.signature_algorithm_oid != SignatureAlgorithmOID.ECDSA_WITH_SHA256:
        raise SystemExit("本示例仅启用 ECDSA-SHA256 证书签名")
    if not cert.not_valid_before_utc <= now < cert.not_valid_after_utc:
        raise SystemExit("服务器证书不在有效期内")
    for extension in cert.extensions:
        usage = extension.value
        if isinstance(usage, x509.BasicConstraints) and usage.ca:
            raise SystemExit("请使用服务器叶证书，不能使用 CA 私钥")
        if isinstance(usage, x509.KeyUsage) and not usage.digital_signature:
            raise SystemExit("证书缺少 digitalSignature 用途")
        if isinstance(usage, x509.ExtendedKeyUsage) and ExtendedKeyUsageOID.SERVER_AUTH not in usage:
            raise SystemExit("证书缺少 serverAuth 用途")
    if x509.ExtensionOID.SUBJECT_ALTERNATIVE_NAME not in {ext.oid for ext in cert.extensions}:
        raise SystemExit("服务器叶证书必须包含客户端可校验的 SAN")
    return cert, key


def byte_array(name, data, qualifier=""):
    """@brief 以静态字节数组保存 DER，原数据不进入编译命令行。"""
    if len(data) > 65535:
        raise SystemExit("数据长度超过 NetX Secure 的 USHORT 接口范围")
    lines = [f"static {qualifier}unsigned char {name}[] =", "{"]
    for i in range(0, len(data), 12):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 12]) + ",")
    return "\n".join(lines + ["};", ""])


def write_file(path, data):
    """@brief 在输出目录创建独占临时文件，写完再原子替换，避免泄漏半写入文件。"""
    tmp = NamedTemporaryFile(dir=path.parent, delete=False)
    source = Path(tmp.name)
    try:
        with tmp:
            tmp.write(data)
        source.replace(path)
    finally:
        source.unlink(missing_ok=True)


def main():
    """@brief 仅在构建目录生成 netx_credentials.h 和供主机信任的 netx_server.pem。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="构建目录")
    parser.add_argument("--certificate", type=Path, help="单个服务器叶证书（PEM）")
    parser.add_argument("--key", type=Path, help="配套的 P-256 测试私钥（PEM）")
    args = parser.parse_args()
    if bool(args.certificate) != bool(args.key):
        parser.error("--certificate 和 --key 必须成对指定")
    if not hasattr(x509.Certificate, "not_valid_after_utc"):
        parser.error('请运行 python -m pip install "cryptography>=42"')
    output = args.output.resolve()
    root = Path(__file__).resolve().parents[2]
    if output.is_relative_to(root) and not output.is_relative_to(root / "build"):
        parser.error("仓库内的凭据只能放在 build/ 下")
    header = output / "netx_credentials.h"
    public = output / "netx_server.pem"
    if any(p and p.resolve() in (header, public) for p in (args.certificate, args.key)):
        parser.error("输出文件不能覆盖输入凭据")
    now = datetime.now(timezone.utc)
    if args.certificate:
        cert, key = load_identity(args.certificate, args.key, now)
    else:
        cert, key = demo_identity(now)
    der = serialization.Encoding.DER
    private = key.private_bytes(der, serialization.PrivateFormat.TraditionalOpenSSL,
                                serialization.NoEncryption())
    contents = """/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_credentials.h
 * @brief 自动生成，含服务器测试私钥。请勿提交或分发。
 */
#ifndef WCH_NETX_CREDENTIALS_H
#define WCH_NETX_CREDENTIALS_H
"""
    contents += byte_array("netx_server_cert", cert.public_bytes(der))
    contents += byte_array("netx_server_key", private, "const ")
    output.mkdir(parents=True, exist_ok=True)
    write_file(public, cert.public_bytes(serialization.Encoding.PEM))
    write_file(header, (contents + "#endif\n").encode("utf-8"))
    print("NetX Secure 服务器证书有效期至", cert.not_valid_after_utc.isoformat())


if __name__ == "__main__":
    main()
