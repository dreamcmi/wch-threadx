# SPDX-License-Identifier: Apache-2.0
"""@file target.py
@brief 从清单选择板型、工具链 ABI 和锁定的原厂包。
"""
from dataclasses import dataclass
from functools import cached_property
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
MANIFESTS = ROOT / "manifests"
CATALOG = json.loads((MANIFESTS / "targets.json").read_bytes())
TARGETS = CATALOG["targets"]
DEFAULT = CATALOG["default"]
FLOAT_CORES = {"V3F", "V4F"}


def require(ok, detail):
    """@brief 拒绝不符合约定的配置和镜像。python -O 下同样生效。"""
    if not ok:
        raise ValueError(detail)


def cmake_enabled(value):
    """@brief 统一识别 CMake 布尔选项的真值拼写。"""
    return value.upper() in {"1", "ON", "TRUE", "YES", "Y"}


def read_versions(path):
    """@brief 只接受清单约定的单行字符串，不能默默漏掉 CMake 中的表达式或重名键。"""
    values = {}
    for line in path.read_text(encoding="utf8").splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        pair = re.fullmatch(r'set\(([A-Z0-9_]+) "([^"$\\]+)"\)', line.strip())
        require(pair, f"{path}: 不支持的版本声明 {line}")
        key, value = pair.groups()
        require(key not in values, f"{path}: 重复声明 {key}")
        values[key] = value
    return values


VERSIONS = read_versions(MANIFESTS / "versions.cmake")


def sdk_lock(sdk):
    """@brief 选择一个 EVT 和公共 ThreadX，保留报告脚本原来使用的键名。"""
    prefix = f"WCH_{sdk}_"
    lock = {k: v for k, v in VERSIONS.items() if k.startswith("TX_")}
    lock.update({"WCH_" + k[len(prefix):]: v for k, v in VERSIONS.items() if k.startswith(prefix)})
    required = {"TX_TAG", "TX_REV", "TX_SHA", "TX_URL", "TX_INCLUDE",
                "WCH_LABEL", "WCH_URL", "WCH_ROOT", "WCH_SHA", "WCH_INCLUDE"}
    require(required <= lock.keys(), f"{sdk} 缺少版本信息 {required - lock.keys()}")
    for k in ("TX_SHA", "WCH_SHA"):
        require(re.fullmatch("[0-9a-f]{64}", lock[k]), k)
    require(re.fullmatch("[0-9a-f]{40}", lock["TX_REV"]), "TX_REV")
    require(re.fullmatch(r"[A-Za-z0-9_]+-\d+[\w.-]*", lock["WCH_LABEL"]), "EVT 包名须带版本")
    require(lock["TX_URL"] == "https://codeload.github.com/eclipse-threadx/threadx/zip/" + lock["TX_TAG"],
            "ThreadX 地址与发布标签不一致")
    return lock


@dataclass(frozen=True)
class Target:
    """@brief 板型决定系列工具和 SDK。同一芯片可以有多种板级接线。"""
    name: str
    series: str
    soc: str
    sdk: str
    port: str
    gcc: int
    core: str = ""
    flash: int = 0
    ram: int = 0
    define: str = ""

    @property
    def iso_ports(self):
        """@brief 封装实际引出且已有设备端初始化的等时控制器，首项为默认值。"""
        return tuple(CATALOG["usbx_iso"].get(self.name, ()))

    @property
    def usb_profile(self):
        """@brief 单核 USBX 的板级初始化目录和时钟，按原厂 SDK 共用。"""
        profile = CATALOG["usbx_single"][self.sdk]
        if self.name in ("ch32v203f8p6", "ch32v203f8u6", "ch32v203g8r6"):
            # 小封装没有引出外部晶振脚。
            return dict(profile, clock="SYSCLK_FREQ_96MHz_HSI")
        return profile

    @property
    def rv32e(self):
        """@brief 寄存器数量由实际内核决定，关闭硬件浮点不会把 RV32I 变成 RV32E。"""
        return self.core in {"V2A", "V2C"}

    @property
    def port_dir(self):
        """@brief 两个寄存器版本共用的 ThreadX 端口目录。"""
        return ROOT / "ports/threadx" / self.port

    @property
    def arch_dir(self):
        """@brief 栈帧和上下文汇编必须来自同一子目录。"""
        return self.port_dir / ("e" if self.rv32e else "i")

    @cached_property
    def lock(self):
        """@brief 仅在当前目标实例内复用已核对的 EVT 和 ThreadX 版本锁。"""
        return sdk_lock(self.sdk)

    @property
    def evt(self):
        """@brief 返回 EVT 例程所在的目录，包内层级由版本清单指定。"""
        lock = self.lock
        return ROOT / "third_party" / lock["WCH_LABEL"] / lock["WCH_ROOT"]


def select(name):
    """@brief 登记表是支持清单。未知板型不会退回默认开发板。"""
    require(name in TARGETS, f"Unknown WCH_TARGET: {name}")
    info = TARGETS[name]
    if isinstance(info, str):
        info = CATALOG["profiles"][info]
    board = Target(name=name, **info)
    require(re.fullmatch("[a-z][a-z0-9_]*", board.name), f"非法板型名称 {board.name}")
    for value in (board.series, board.soc, board.sdk, board.port):
        require(re.fullmatch("[A-Za-z][A-Za-z0-9_]*", value), f"非法目标名 {value}")
    require(type(board.gcc) is int and board.gcc > 0, "gcc")
    require(board.series in ("single", "dual"), f"不支持的目标分组 {board.series}")
    if board.series == "single":
        require(name.startswith(board.soc) and board.flash > 0 and board.ram >= 2, f"无效分区 {name}")
        require(re.fullmatch(r"V[234][A-Z]", board.core), f"无效内核 {board.core}")
        require(re.fullmatch(r"[A-Za-z0-9_]*", board.define), "原厂型号宏非法")
        require(board.port == "qingke" and board.rv32e == board.core.startswith("V2"), f"端口与内核不符 {name}")
    return board


def add_target(parser, *, default=DEFAULT):
    """@brief 未构建时用默认板型。已有构建目录时可用此参数额外指定期望的板型。"""
    parser.add_argument("--target", choices=sorted(TARGETS), metavar="WCH_TARGET", default=default,
                        help="目标型号，运行 python tools/fetch.py --list-targets 查看")


def abi(board, integer):
    """@brief 只启用实际使用的 ISA。V2C 支持乘法子集，V3V 基线不启用向量。"""
    if board.series == "dual":
        require(board.sdk == "H417", f"未登记的双核 ABI {board.sdk}")
        return ("rv32imac", "ilp32") if integer else ("rv32imafc", "ilp32f")
    require(integer or board.core in FLOAT_CORES, f"{board.name} 不支持单精度浮点上下文，请设 WCH_INTEGER_ONLY=ON")
    if not integer:
        return "rv32imafc", "ilp32f"
    if board.rv32e:
        return ("rv32ec" if board.core == "V2A" else "rv32ec_zmmul"), "ilp32e"
    if board.core in {"V3B", "V3C"}:
        return "rv32imc", "ilp32"
    require(board.core in FLOAT_CORES | {"V3V", "V3A", "V4A", "V4B", "V4C", "V4J"},
            f"未知内核 {board.core}")
    return "rv32imac", "ilp32"
