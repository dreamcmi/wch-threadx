# SPDX-License-Identifier: Apache-2.0
"""@file target.py
@brief 从仓库清单选择板型。使用构建产物时还要核对缓存、版本和镜像列表。
"""
from dataclasses import dataclass
from functools import cached_property
from importlib import import_module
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

    def tool(self, component):
        """@brief 模块名来自仓库登记的系列，禁止直接把构建目录中的字符串当作路径导入。"""
        return import_module(f"{self.series}.{component}")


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


class ImageConfig:
    """@brief 从构建清单核对各镜像的示例源码和用途，配置后即可供 MRS3 导出使用。"""

    def __init__(self, directory):
        cache = (directory / "CMakeCache.txt").read_text(encoding="utf8")
        self.options = dict(re.findall(r"^(WCH_\w+):\w+=(.*)$", cache, re.M))
        self.commands = (directory / "compile_commands.json").read_text(encoding="utf8")
        self.rows = json.loads(self.commands)
        stamp = directory / "wch-target.json"
        self.legacy = not stamp.is_file()
        self.version = None if self.legacy else json.loads(stamp.read_bytes()).get("image_format")

    def role(self, board, image, *, boot=False, amp=False):
        """@brief 仅接受本板型的示例或引导，返回 ELF 中应有的用途标记。"""
        user = cmake_enabled(self.options.get("WCH_USER_MODE", "OFF"))
        if self.version is not None:
            require(type(self.version) is int and self.version == 1, f"{image}: 未知镜像身份版本")
            require(all(row.get("output") for row in self.rows),
                    "编译清单缺少 output，请使用 CMake 3.26 或更高版本重新配置并构建")
        units = [row for row in self.rows
                 if f"/CMakeFiles/{image}.dir/" in ("/" + row.get("output", "").replace("\\", "/"))]
        examples = [match.groups() for row in units
                    if (match := re.search(r"(?:^|/)examples/([^/]+)/(\w+)\.c$", row["file"].replace("\\", "/")))]
        if boot:
            role = "boot"
            require(not examples, f"{image}: 引导镜像混入示例")
        elif "WCH_EXAMPLE" not in self.options and self.version is None:
            # 最早的归档没有逐目标 output，仍须从原编译清单确认示例源文件。
            role = "user_app" if board.series == "single" and user else "app"
            if self.legacy and not units:
                require(any(re.search(rf"(?:^|/)examples/(?:[^/]+/)?{role}\.c$", row["file"].replace("\\", "/"))
                            for row in self.rows), f"{image}: 缺少旧示例源码")
            else:
                require([name for _, name in examples] == [role], f"{image}: 旧示例编译清单不符")
        else:
            choice = self.options.get("WCH_EXAMPLE")
            if user:
                require(choice in ("auto", "user_mode"), "混合态示例选择不符")
                role = "user_amp" if amp else "user_mode"
            elif choice == "auto" or (choice == "amp" and board.series == "dual"):
                role = "amp" if amp else "basic"
            else:
                require(choice in ("basic", "timer", "queue"), "未知示例")
                role = choice
            require(examples == [(board.series, role)], f"{image}: 示例源码与配置不符 {examples} / {role}")

        if self.version is None:
            require("-DWCH_IMAGE_ROLE=" not in self.commands, f"{image}: 缺少镜像身份版本")
        else:
            require(units and all(re.findall(r"(?:^|\s)-DWCH_IMAGE_ROLE=(\S+)", row["command"]) == [role]
                                  for row in units), f"{image}: 编译用途不符")
        return role


def source_target(directory, cache, *, legacy, port=None, series=None):
    """@brief 从实际参与编译的板级源码识别板型。没有构建标记的旧工程还要核对芯片和原厂包。"""
    commands = json.loads((directory / "compile_commands.json").read_bytes())
    # 仓库自身也可能放在 D:/boards/... 下。先去掉当时的源码根目录，再找项目内的板级文件。
    home = re.search(r"^CMAKE_HOME_DIRECTORY:\w+=(.+)$", cache, re.M)
    prefix = home.group(1).replace("\\", "/").rstrip("/") + "/" if home else ""
    files = {"/" + row["file"].replace("\\", "/").removeprefix(prefix) for row in commands}
    boards = {part for path in files for part in re.findall(r"(?:^|/)boards/([^/]+)/", path)}
    require(len(boards) == 1, f"{directory}: 无法唯一确认编译清单中的板型，请重新配置")
    board_path = boards.pop()
    ids = {value for row in commands
           for value in re.findall(r"-DWCH_BOARD_ID=([a-z0-9_]+)\b", row.get("command", ""))}
    # H4 旧工程从板名识别官方板，其他封装额外带有 WCH_BOARD_ID。
    # 新工程的 single、dual 目录都由多个型号共用，绝不能靠目录猜默认板。
    archived_h4 = board_path == "ch32h417qeu6"
    if board_path in {"single", "dual"} or ids:
        require(not legacy, "共用板级目录的工程缺少构建身份")
        require(len(ids) == 1, "编译清单缺少唯一的目标型号")
        board = select(ids.pop())
        require(board.series == board_path or (archived_h4 and board.series == "dual"), "板级源码和目标不匹配")
        require(all(f"-DWCH_BOARD_ID={board.name}" in row["command"].split() for row in commands),
                "有编译单元未声明正确的目标型号")
    else:
        board = select(board_path)
    if not legacy:
        expected_series = "h417" if archived_h4 else board.series
        require(series == expected_series, f"{directory}: series 与板级源码不符，请重新配置")
    if legacy:
        require(any(f"/soc/{board.soc}/" in f for f in files), "旧工程的芯片与板型不符")
        label = board.lock["WCH_LABEL"]
        require(any(f"/third_party/{label}/" in f for f in files), "旧工程的 EVT 版本不符")
    elif board.series in {"single", "dual"}:
        soc_dir = board.soc if archived_h4 else board.series
        soc_paths = {f.split("/")[2] for f in files if f.startswith("/soc/")}
        require(soc_paths == {soc_dir}, "芯片源码与板级目录不匹配")
        # 旧归档只认当时的端口名和汇编路径组合，新工程的 i、e 目录不能混用。
        contexts = {f for f in files if f.startswith("/ports/threadx/") and f.endswith("/context.S")}
        expected = "/" + (board.arch_dir / "context.S").relative_to(ROOT).as_posix()
        old_port = "qingke_e" if board.rv32e else "qingke"
        require((port == board.port and contexts == {expected}) or
                ((archived_h4 or board.series == "single") and port == old_port and
                 contexts == {f"/ports/threadx/{old_port}/context.S"}),
                f"{directory}: 端口和上下文汇编不匹配，请重新配置")
    else:
        require(port == board.port, f"{directory}: port 与目标清单不一致，请重新配置")
    return board


def from_build(directory, expected=None):
    """@brief 检查实际构建身份。新工程缺少清单、缓存冲突或切换 SDK 后必须重新配置。"""
    cache = (directory / "CMakeCache.txt").read_text(encoding="utf8")
    stamp = directory / "wch-target.json"
    keys = dict(re.findall(r"^(WCH_TARGET|WCH_CONFIGURED_TARGET):\w+=(.*)$", cache, re.M))
    if not keys and not stamp.exists():
        board = source_target(directory, cache, legacy=True)
    else:
        require(stamp.is_file(), f"{directory}: 缺少 wch-target.json，请重新配置")
        info = json.loads(stamp.read_bytes())
        board = select(info["target"])
        require(keys.get("WCH_TARGET") == keys.get("WCH_CONFIGURED_TARGET") == board.name,
                f"{directory}: 构建目录与目标板不符")
        require(source_target(directory, cache, legacy=False, port=info.get("port"),
                              series=info.get("series")) == board,
                f"{directory}: 参与编译的板型不符")
        lock = board.lock
        layout = board.tool("layout")
        fields = dict(soc=board.soc, evt=lock["WCH_LABEL"],
                      threadx=lock["TX_TAG"], commit=lock["TX_REV"],
                      images=list(layout.IMAGES), kernels=list(layout.KERNELS))
        for key, value in fields.items():
            require(info.get(key) == value, f"{directory}: {key} 与目标清单不一致，请重新配置")
        require(info["compiler"].startswith(f"{board.gcc}."), f"{directory}: GCC 版本不符")
    require(expected is None or board.name == expected,
            f"{directory}: 期望目标 {expected}，实际为 {board.name}")
    return board
