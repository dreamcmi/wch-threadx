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
    """@brief H4 芯片标识和用于区分封装的掩码。"""
    address: int
    mask: int
    value: int

    def guard(self):
        """@brief 身份检查和后续操作必须使用同一连接，拒绝短读、尾随报错和多行数据。"""
        reject = f"($part & {self.mask:#x}) != {self.value:#x}"
        return (f"set line [string tolower [string trim [capture {{mdw {self.address:#x} 1}}]]]; echo $line; "
                f"if {{[scan $line {{0x{self.address:08x}: %x}} part] != 1 || "
                "![string equal [string trim [string range $line 11 end]] [format %08x $part]] || "
                f"({reject})}} {{error {{unexpected chip}}}}; ")
