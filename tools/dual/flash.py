# SPDX-License-Identifier: Apache-2.0
"""@file flash.py
@brief 通过 WCH-Link 在 CH32H417QEU6 上校验或烧录单核和双核镜像。
@details 显式指定 --flash 才会写入。写入和独立校验期间保持停核，校验通过后再复位运行。
"""
import hashlib
import subprocess

from check import combine
from probe import OPENOCD, Identity, now, parse_words
from target import DEFAULT, from_build, require
from .image import Image
from .layout import BINS, CHIP, COMBINED, ID_ADDRESS, MODES, PACKAGES


class Board:
    """@brief 选择单核或双核镜像，校验目标芯片并记录 OpenOCD 输出。"""

    def __init__(self, directory, mode, log, *, checked=None):
        """@brief 从 ELF 解析符号，避免不同优化级别下地址漂移。"""
        self.mode = mode
        self.target = from_build(directory)
        self.key = (Identity(ID_ADDRESS, 0xffffffff, CHIP) if self.target.name == DEFAULT else
                    Identity(ID_ADDRESS, 0xffffff0f, PACKAGES[self.target.name]))
        self.bin = directory / BINS[mode]
        if checked is None:
            self.images = [Image(directory, name, target=self.target) for name in MODES[mode]]
            data = self.bin.read_bytes()
        else:
            # --plan 也支持仅完成构建的目录，组合文件缺失时直接使用已校验的各段。
            self.images = [checked[name] for name in MODES[mode]]
            parts = COMBINED.get(self.bin.name)
            data = combine(checked, parts) if parts else self.images[0].binary
        self.size = len(data)
        self.sha = hashlib.sha256(data).hexdigest()
        self.log = log
        self.prefix = f"{directory.name}-{mode}"

    def plan(self):
        """@brief 只打印期望的硬件 ID、掩码和完整下载范围。"""
        print(self.target.name, self.mode, self.bin.name, "0x0", self.size, self.sha,
              f"ID {self.key.value:#x} mask={self.key.mask:#x}")

    def run(self, cmd, *, timeout=75, reset_run=True):
        """@brief 先检查 ID。板测采样后默认复位，写入和校验时保持停核。"""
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

    def program(self, flash, previous=None):
        """@brief 将写入和校验分开，只有完整镜像校验通过才能采样。"""
        require(hashlib.sha256(self.bin.read_bytes()).hexdigest() == self.sha, "image changed")
        if flash:
            guard = ""
            if previous:
                guard = (f"set check [capture {{verify_image {previous.bin.name} 0 bin}}]; "
                         f"if {{[string first {{verified {previous.size} bytes}} $check] < 0}} "
                         "{error {previous image changed}}; ")
            output = self.run(f"reset halt; {guard}echo [capture {{flash write_image erase {self.bin.name} 0 bin}}]; ",
                              reset_run=False)
            for line in output.splitlines():
                if "Error:" in line:
                    print("Flash diagnostic:", line, flush=True)
        output = self.run(f"reset halt; echo [capture {{verify_image {self.bin.name} 0 bin}}]; ",
                          reset_run=False)
        require(f"verified {self.size} bytes" in output and "Error:" not in output, output[-1200:])
        # 回读连接结束且完整镜像通过校验后，再独立核对芯片身份并释放双核。
        output = self.run("")
        require("Error:" not in output, output[-1200:])
        print(now(), self.prefix, "verified", self.size, self.sha, flush=True)
