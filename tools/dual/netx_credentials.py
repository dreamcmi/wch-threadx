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
    from cryptography.exceptions import InvalidSignature
    from cryptography.exceptions import UnsupportedAlgorithm
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID, SignatureAlgorithmOID
except ImportError:
    raise SystemExit("请先运行 python -m pip install \"cryptography>=42\"") from None


def demo_authority(now):
    """@brief 新建只签发本次直连叶证书的测试 CA，CA 私钥不写入文件。"""
    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "NetX Lab CA")])
    cert = (x509.CertificateBuilder()
            .subject_name(name).issuer_name(name).public_key(key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now - timedelta(minutes=5)).not_valid_after(now + timedelta(days=31))
            .add_extension(x509.BasicConstraints(ca=True, path_length=0), critical=True)
            .add_extension(x509.KeyUsage(digital_signature=False, content_commitment=False,
                                         key_encipherment=False, data_encipherment=False,
                                         key_agreement=False, key_cert_sign=True, crl_sign=True,
                                         encipher_only=False, decipher_only=False), critical=True)
            .sign(key, hashes.SHA256()))
    return cert, key


def demo_identity(now, peer=False, server_ca=False):
    """@brief 新建 P-256 测试身份。直连对端由临时 CA 签发，原回显服务仍使用自签名。"""
    key = ec.generate_private_key(ec.SECP256R1())
    host, ip = ("h563.local", "192.168.41.8") if peer else ("h417.local", "169.254.41.7")
    if server_ca:
        ip = "192.168.41.7"
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, host)])
    ca, signer = demo_authority(now) if peer or server_ca else (None, key)
    names = x509.SubjectAlternativeName([
        x509.DNSName(host), x509.IPAddress(IPv4Address(ip))
    ])
    cert = (x509.CertificateBuilder()
            .subject_name(name).issuer_name(ca.subject if ca is not None else name).public_key(key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now - timedelta(minutes=5)).not_valid_after(now + timedelta(days=30))
            .add_extension(names, critical=False)
            .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
            .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
            .sign(signer, hashes.SHA256()))
    return cert, key, ca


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
    role = parser.add_mutually_exclusive_group()
    role.add_argument("--peer", action="store_true", help="为直连对端生成服务器凭据及客户端信任头")
    role.add_argument("--server-ca", action="store_true", help="为 H417 生成 CA 签发的身份和对端信任头")
    parser.add_argument("--ca", type=Path, help="直接签发对端测试证书的 P-256 CA 公有证书（PEM）")
    parser.add_argument("--certificate", type=Path, help="单个服务器叶证书（PEM）")
    parser.add_argument("--key", type=Path, help="配套的 P-256 测试私钥（PEM）")
    args = parser.parse_args()
    if bool(args.certificate) != bool(args.key):
        parser.error("--certificate 和 --key 必须成对指定")
    with_ca = args.peer or args.server_ca
    if bool(args.ca) != bool(with_ca and args.certificate):
        parser.error("直连客户端指定服务器凭据时还需 --ca，其余模式不使用此参数")
    if not hasattr(x509.Certificate, "not_valid_after_utc"):
        parser.error('请运行 python -m pip install "cryptography>=42"')
    output = args.output.resolve()
    root = Path(__file__).resolve().parents[2]
    if output.is_relative_to(root) and not output.is_relative_to(root / "build"):
        parser.error("仓库内的凭据只能放在 build/ 下")
    header = output / "netx_credentials.h"
    public = output / "netx_server.pem"
    trust = output / "netx_trust.h"
    if any(p and p.resolve() in (header, public, trust) for p in (args.certificate, args.key, args.ca)):
        parser.error("输出文件不能覆盖输入凭据")
    now = datetime.now(timezone.utc)
    if args.certificate:
        cert, key = load_identity(args.certificate, args.key, now)
        if with_ca:
            try:
                ca, = x509.load_pem_x509_certificates(args.ca.read_bytes())
                if not ca.extensions.get_extension_for_class(x509.BasicConstraints).value.ca:
                    parser.error("--ca 需要 CA 证书")
                if not isinstance(ca.public_key(), ec.EllipticCurvePublicKey) or not isinstance(
                        ca.public_key().curve, ec.SECP256R1):
                    parser.error("直连示例仅支持 P-256 CA")
                if not ca.not_valid_before_utc <= now < ca.not_valid_after_utc:
                    parser.error("CA 证书不在有效期内")
                cert.verify_directly_issued_by(ca)
            except (ValueError, TypeError, x509.ExtensionNotFound, InvalidSignature, UnsupportedAlgorithm):
                parser.error("请提供直接签发对端叶证书的单个 CA 公有证书")
    else:
        cert, key, ca = demo_identity(now, args.peer, args.server_ca)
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
    if with_ca:
        client = """/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_trust.h
 * @brief 直连示例绑定的对端公有证书和构建时间。
 */
#ifndef WCH_NETX_TRUST_H
#define WCH_NETX_TRUST_H
"""
        client += f"#define NETX_BUILD_UTC {int(now.timestamp())}UL\n"
        client += byte_array("netx_peer_cert", cert.public_bytes(der))
        client += byte_array("netx_peer_ca", ca.public_bytes(der))
        write_file(trust, (client + "#endif\n").encode("utf-8"))
    write_file(public, cert.public_bytes(serialization.Encoding.PEM))
    write_file(header, (contents + "#endif\n").encode("utf-8"))
    print("NetX Secure 服务器证书有效期至", cert.not_valid_after_utc.isoformat())


if __name__ == "__main__":
    main()
