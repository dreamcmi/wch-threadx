# SPDX-License-Identifier: Apache-2.0
"""@file iso.py
@brief USBX 等时测试入口。构建固件、构建上位机、测试和报告复核可独立运行。
"""
import argparse
import json
import struct
import subprocess
import sys
from pathlib import Path

from suite import AV, BUILD, CASES, REPORTS, ROOT
from suite.device import probe
from suite.firmware import PORTS, firmware, list_targets
from suite.review import audit, matrix
from suite.run import PROFILES, run


def build_host():
    """@brief 用本机 Visual Studio 构建 Windows x64 上位机，自检通过后再安装。"""
    out = BUILD / "host"
    for cmd in (["cmake", "-S", ROOT, "-B", out, "-A", "x64",
                 "-DPython3_EXECUTABLE=" + sys.executable],
                ["cmake", "--build", out, "--config", "Release"],
                ["ctest", "--test-dir", out, "-C", "Release", "--output-on-failure"],
                ["cmake", "--install", out, "--config", "Release", "--prefix", BUILD]):
        subprocess.run(cmd, check=True)


def options():
    parser = argparse.ArgumentParser(description="USBX 等时测试。工具不会烧录固件或更改系统驱动。")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("build", help="编译并自检 Windows x64 音视频上位机")
    commands.add_parser("selftest", help="离线运行原生和 Python 用例，不访问硬件")
    commands.add_parser("targets", help="列出清单中可构建的目标和控制器")
    report = commands.add_parser("matrix", help="汇总一个结果目录下六种组合的最近记录")
    report.add_argument("--out", type=Path, default=REPORTS, help="与 test 使用相同的结果目录")
    review = commands.add_parser("audit", help="用原始统计重新核对一份 PASS 报告")
    review.add_argument("folder", type=Path, help="含 summary.json 的单次测试目录")
    for name, desc in (("firmware", "构建并检查固件"), ("verify", "重新校验已构建的固件")):
        fw = commands.add_parser(name, help=desc)
        fw.add_argument("--target", required=True, help="从 targets 输出中选择完整目标名")
        fw.add_argument("--port", choices=[*PORTS, "all"], default="all",
                        help="控制器名称，默认使用该目标支持的全部控制器")
        fw.add_argument("--case", choices=[*CASES, "all"], default="all", help="默认构建或校验全部示例")
        if name == "firmware":
            fw.add_argument("--jobs", type=int, default=8, help="并行编译数，默认 8")
    for name, desc in (("probe", "仅读取设备身份、路径和端点"), ("test", "测当前设备并生成报告")):
        p = commands.add_parser(name, help=desc)
        p.add_argument("case", choices=CASES)
        p.add_argument("speed", choices=("fs", "hs"), help="本次要求的实际总线速率")
        p.add_argument("--route", choices=("any", "direct", "hub"), default="any")
        p.add_argument("--wait", type=int, default=0, help="等待枚举秒数，范围 0 到 900")
        if name == "test":
            p.add_argument("--profile", choices=PROFILES, default="smoke")
            p.add_argument("--out", type=Path, default=REPORTS, help="本组结果目录，换板时用新目录")
            p.add_argument("--image", type=Path, help="可选，记录 firmware 构建的候选 BIN")
    args = parser.parse_args()
    if not 0 <= getattr(args, "wait", 0) <= 900:
        parser.error("--wait 必须在 0 到 900 秒之间")
    if not 1 <= getattr(args, "jobs", 1) <= 64:
        parser.error("--jobs 必须在 1 到 64 之间")
    if getattr(args, "profile", "") == "long" and args.case == "loopback":
        parser.error("回显不支持 long，请用 smoke 或 standard")
    return args


def main():
    args = options()
    if args.command == "test":
        return run(args)
    if args.command == "probe":
        info, _ = probe(args.case, args.speed, args.route, args.wait)
        print(json.dumps(info, ensure_ascii=False, indent=2))
    elif args.command == "build":
        build_host()
    elif args.command == "targets":
        list_targets()
    elif args.command == "audit":
        report = audit(args.folder)
        print("PASS", report["case"], report["speed"], len(report["runs"]))
    elif args.command == "matrix":
        matrix(args.out.resolve())
    elif args.command == "selftest":
        if not AV.exists():
            raise ValueError("未找到原生程序，请运行 python tests/usbx/iso.py build")
        result = subprocess.check_output([AV, "selftest"], text=True)
        for line in result.splitlines():
            if "offline_cases" in line:
                print(line, flush=True)
        subprocess.run([sys.executable, "-B", "-m", "unittest", "discover", "-s", "checks", "-v"],
                       cwd=ROOT, check=True)
    elif args.command in ("firmware", "verify"):
        firmware(args)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, KeyError, IndexError, struct.error, subprocess.CalledProcessError) as exc:
        sys.exit(f"未完成，{exc or type(exc).__name__}")
