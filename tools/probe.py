# SPDX-License-Identifier: Apache-2.0
"""@file probe.py
@brief 各板共用的 OpenOCD 安装路径、时间戳和内存读回格式。这里不连接设备。
"""
from dataclasses import dataclass
import datetime
import os
from pathlib import Path
import re

OPENOCD = Path(os.environ.get("WCH_OPENOCD_BIN",
    "C:/MounRiver/MounRiver_Studio3/resources/app/resources/win32/components/WCH/OpenOCD/OpenOCD/bin"))


def now():
    """@brief 以带时区的本机时间记录每次连接。"""
    return datetime.datetime.now().astimezone().isoformat(timespec="milliseconds")


def read_words(address, count):
    """@brief 生成从指定地址读取若干个 32 位字的命令。"""
    return f"echo [capture {{mdw 0x{address:x} {count}}}]; "


def parse_words(output):
    """@brief 按地址整理 OpenOCD 的 mdw 输出，忽略工具的其他日志。"""
    words = {}
    for line in output.splitlines():
        match = re.match(r"^0x([a-fA-F0-9]+):\s+([0-9a-fA-F ]+)$", line.strip())
        if match:
            address = int(match[1], 16)
            for i, word in enumerate(match[2].split()):
                words[address + 4 * i] = int(word, 16)
    return words


@dataclass(frozen=True)
class Identity:
    """@brief 仅忽略原厂明确给出的芯片修订位。部分近似型号还须区分内核或封装位。"""
    address: int
    mask: int
    value: int
    core: int = 0
    alternates: tuple[int, ...] = ()

    def matches(self, word):
        """@brief 每个原厂允许值单独比对，不能为了兼容两个批次而扩大掩码。"""
        return word & self.mask in (self.value, *self.alternates)

    def guard(self):
        """@brief 身份检查和后续操作必须使用同一连接。解析失败时先停止，绝不进入写入分支。"""
        reject = " && ".join(f"($part & {self.mask:#x}) != {value:#x}"
                             for value in (self.value, *self.alternates))
        # scan 遇到非十六进制字符会返回前缀。按原宽度重建全文，拒绝短读、尾随报错和多行数据。
        code = (f"set line [string tolower [string trim [capture {{mdw {self.address:#x} 1}}]]]; echo $line; "
                f"if {{[scan $line {{0x{self.address:08x}: %x}} part] != 1 || "
                "![string equal [string trim [string range $line 11 end]] [format %08x $part]] || "
                f"({reject})}} {{error {{unexpected chip}}}}; ")
        if self.core:
            # 同一芯片识别值可能由不同内核使用。再检查 marchid 中的系列码和版本码。
            code += ("set regline [string trim [capture {reg marchid}]]; echo $regline; "
                     "if {![regexp {^marchid[^:]*: +0x([0-9a-fA-F]+)$} $regline _ hex] || "
                     "[string length $hex] != 8 || [scan $hex %x arch] != 1 || "
                     f"($arch & 0x3ff) != {self.core:#x}}} {{error {{unexpected core}}}}; ")
        return code
