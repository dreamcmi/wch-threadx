# SPDX-License-Identifier: Apache-2.0
"""@file firmware.py
@brief 复用仓库目标清单和示例构建入口，按控制器隔离固件并保存校验依据。
"""
import json
import subprocess
import sys

from . import CASES, ECHO, REPO, check, digest
from .image import validate

# 直接使用工程的目标选择逻辑，避免再维护一份板型、ABI 和 SDK 列表。
sys.path.insert(0, str(REPO / "tools"))
import target

PORTS = {"fs": "fs", "hs": "hs", "fs2": "fs", "hs2": "hs", "usbd": "fs"}


def ports(board):
    """@brief 返回端口名。在仅引出独立设备口的目标上用 usbd 代替 fs。"""
    catalog = target.CATALOG
    usbd = catalog["usbx_usbd"]
    names = [speed.lower() for speed in board.iso_ports]
    if "fs" in names and board.name in usbd["only"]:
        names[names.index("fs")] = "usbd"
    if "fs" in names and board.name in usbd["optional"]:
        names.append("usbd")
    for extra in ("fs2", "hs2"):
        if PORTS[extra] in names and board.name in catalog["usbx_" + extra]:
            names.append(extra)
    return names


def list_targets():
    """@brief 端口表示可选构建配置，不能据此判断实测状态。"""
    for name in sorted(target.CATALOG["usbx_iso"]):
        board = target.select(name)
        print(f"{name:20} {' '.join(ports(board))}")


def select(name, port):
    board = target.select(name)
    allowed = ports(board)
    check(allowed, f"{name} 未登记等时设备口")
    check(port == "all" or port in allowed, f"{name} 的端口可选 {' '.join(allowed)}")
    return board, allowed if port == "all" else [port]


def folder(board, port, case):
    return REPO / "build/examples" / f"usbx-iso-{board.name}-{port}-{case}"


def configure(board, port, case):
    """@brief 显式指定端口、目标和 ABI，端口按实际 IP 选择独立开关。"""
    args = ["cmake", "--preset", board.series + "-release", "-B", folder(board, port, case),
            "-DWCH_TARGET=" + board.name, "-DWCH_USBX_PORT=" + PORTS[port].upper(),
            "-DWCH_EXAMPLE=USBX/Device/" + CASES[case][0],
            "-DWCH_INTEGER_ONLY=" + ("ON" if board.series == "single" else "OFF")]
    if port in ("fs2", "hs2", "usbd"):
        args.append("-DWCH_USBX_" + port.upper() + "=ON")
    return args


def inspect(board, port, case):
    directory = folder(board, port, case)
    _, abi = target.abi(board, board.series == "single")
    info = validate(directory, board, port, PORTS[port], case, abi)
    if case == "loopback":
        info["echo_sha256"] = digest(ECHO.read_bytes())
    return info


def verify(board, port, case):
    """@brief 从 ELF、BIN 和映射文件重新计算，拒绝与构建时清单不符的文件。"""
    directory = folder(board, port, case)
    manifest = directory / "iso-manifest.json"
    check(manifest.is_file(), f"缺少构建清单，请先运行 python tests/usbx/iso.py firmware "
          f"--target {board.name} --port {port} --case {case}")
    saved = json.loads(manifest.read_bytes())
    actual = inspect(board, port, case)
    check(actual == saved["image"], f"与上次校验的固件或回显程序不同 {directory}")
    return actual


def candidate(path, case, speed):
    """@brief 只关联用户指定的本地构建，不根据 VID/PID 推测板型或板上固件。"""
    record = json.loads(path.with_name("iso-manifest.json").read_bytes())["image"]
    board, _ = select(record["target"]["target"], record["port"])
    check(record["case"] == case and record["speed"] == PORTS[record["port"]]
          and (speed == "fs" or record["speed"] == "hs"),
          "候选固件与示例或总线速率不匹配")
    check(path.name == record["name"] and digest(path.read_bytes()) == record["sha256"],
          "候选固件与构建清单不匹配")
    return dict(target=board.name, port=record["port"], name=path.name, sha256=record["sha256"])


def firmware(args):
    """@brief 逐项构建或复核，不调用烧录工具。失败的配置不发布新清单。"""
    board, selected = select(args.target, args.port)
    cases = CASES if args.case == "all" else [args.case]
    for port in selected:
        for case in cases:
            directory = folder(board, port, case)
            print(board.name, port, case, flush=True)
            if args.command == "firmware":
                cmd = configure(board, port, case)
                subprocess.run(cmd, cwd=REPO, check=True)
                subprocess.run(["cmake", "--build", directory, "-j", str(args.jobs)],
                               cwd=REPO, check=True)
                record = dict(image=inspect(board, port, case), preset=cmd[2], options=cmd[5:])
                if (REPO / ".git").exists():
                    record["commit"] = subprocess.check_output(
                        ["git", "rev-parse", "HEAD"], cwd=REPO, text=True).strip()
                    record["dirty"] = bool(subprocess.check_output(
                        ["git", "status", "--porcelain"], cwd=REPO))
                (directory / "iso-manifest.json").write_text(
                    json.dumps(record, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
            item = verify(board, port, case)
            print("PASS", directory / item["name"], item["size"], "B", item["sha256"], flush=True)
