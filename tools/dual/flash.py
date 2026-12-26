# SPDX-License-Identifier: Apache-2.0
"""@file flash.py
@brief 通过 WCH-Link 在 CH32H417QEU6 上校验或烧录单核和双核镜像。
@details 显式指定 --flash 才会写入。写入和独立校验期间保持停核，校验通过后再复位运行。
"""
import hashlib
import subprocess

from check import check, combine
from probe import OPENOCD, Identity, now, parse_words
from target import DEFAULT, from_build, require
from .layout import BINS, CHIP, COMBINED, ID_ADDRESS, PACKAGES, check_combination


class Board:
    """@brief 选择单核或双核镜像，校验目标芯片并记录 OpenOCD 输出。"""

    def __init__(self, directory, mode, log, *, checked=None):
        """@brief 根据已校验的镜像确定下载范围和摘要，预览时无需生成组合文件。"""
        self.mode = mode
        self.target = from_build(directory)
        self.key = (Identity(ID_ADDRESS, 0xffffffff, CHIP) if self.target.name == DEFAULT else
                    Identity(ID_ADDRESS, 0xffffff0f, PACKAGES[self.target.name]))
        self.bin = directory / BINS[mode]
        if checked is None:
            checked = check(directory, self.target.name, write=False, allow_missing=True)
        else:
            # 调用方也可能传入只读复核的旧归档，不能用于下载或复位。
            check_combination(checked)
        parts = COMBINED.get(self.bin.name)
        data = combine(checked, parts) if parts else checked[mode].binary
        self.size = len(data)
        self.sha = hashlib.sha256(data).hexdigest()
        self.log = log
        self.prefix = f"{directory.name}-{mode}"

    def plan(self):
        """@brief 只打印期望的硬件 ID、掩码和完整下载范围。"""
        print(self.target.name, self.mode, self.bin.name, "0x0", self.size, self.sha,
              f"ID {self.key.value:#x} mask={self.key.mask:#x}")

    def run(self, cmd, *, reset_run, timeout=75):
        """@brief 先检查 ID。写入和校验时保持停核，校验通过后独立复位。"""
        self.log.mkdir(exist_ok=True, parents=True)
        before = "tcl_port disabled; telnet_port disabled; init; targets wch_riscv.cpu.0; halt; "
        after = "reset run; shutdown" if reset_run else "halt; shutdown"
        args = [str(OPENOCD / "openocd.exe"), "-f", str(OPENOCD / "wch-dual-core.cfg"),
                "-c", before + self.key.guard() + cmd + after]
        result = subprocess.run(args, cwd=self.bin.parent, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=timeout)
        text = result.stdout.decode(errors="replace")
        with (self.log / (self.prefix + ".log")).open("a", encoding="utf8") as raw:
            raw.write(now() + "\n" + text + "\n")
        require(result.returncode == 0 and "shutdown command invoked" in text, text[-1200:])
        words = parse_words(text)
        require(ID_ADDRESS in words and words[ID_ADDRESS] & self.key.mask == self.key.value,
                "unexpected board")
        return text

    def program(self, flash):
        """@brief 将写入和校验分开，完整镜像校验通过后才允许启动。"""
        require(hashlib.sha256(self.bin.read_bytes()).hexdigest() == self.sha, "image changed")
        if flash:
            output = self.run(f"reset halt; echo [capture {{flash write_image erase {self.bin.name} 0 bin}}]; ",
                              reset_run=False)
            for line in output.splitlines():
                if "Error:" in line:
                    print("Flash diagnostic:", line, flush=True)
        output = self.run(f"reset halt; echo [capture {{verify_image {self.bin.name} 0 bin}}]; ",
                          reset_run=False)
        require(f"verified {self.size} bytes" in output and "Error:" not in output, output[-1200:])
        # 回读连接结束且完整镜像通过校验后，再独立核对芯片身份并释放双核。
        output = self.run("", reset_run=True)
        require("Error:" not in output, output[-1200:])
        print(now(), self.prefix, "verified", self.size, self.sha, flush=True)
