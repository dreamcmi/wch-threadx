# SPDX-License-Identifier: Apache-2.0
"""@file flash.py
@brief 单核 WCH-Link 下载前核对硬件。写入后重新连接，独立读回从零地址开始的全部固件。
"""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

from probe import OPENOCD, Identity, now, parse_words
from target import ROOT, from_build, require
from .image import Image
from .layout import BINS

IDS = json.loads((ROOT / "soc/single/chip_ids.json").read_bytes())


def identity(board):
    """@brief 返回只读识别规则。只给系列 ID 的芯片无法区分封装，需人工核对完整丝印。"""
    if board.name in IDS["package"]:
        address = {"V003": 0x1ffff7c4, "CH641": 0x1ffff7c4, "M030": 0x1ffff384,
                   "V103": 0x1ffff884}.get(board.sdk, 0x1ffff704)
        mask = 0xffffff0e if board.sdk in {"X035", "CH643"} else 0xffffff0f
        extra = tuple(int(value, 16) for value in IDS["alternates"].get(board.name, ()))
        return Identity(address, mask, int(IDS["package"][board.name], 16), alternates=extra)
    codes = IDS["family"]
    code = codes.get(board.name, codes.get(board.soc))
    if code is None:
        return None
    # R8_CHIP_ID 位于字地址的第 2 个字节。仅 CH586/587 还需读同一字的 RB_CHIP_ID1。
    address = 0x40001000 if board.sdk == "CH569" else 0x40001040
    mask = 0xff80 if board.sdk == "CH587" else 0xff00
    value = (int(code, 16) << 8) | (0x80 if board.soc == "ch587" else 0)
    return Identity(address, mask, value, 0x83 if code == "0x92" else 0)


class Board:
    """@brief 构造和 plan 只读构建产物。仅 program 会接触调试器。"""
    def __init__(self, directory, mode, log, *, checked=None):
        self.target = from_build(directory)
        require(self.target.series == "single" and mode == "single", "单核模式不符")
        if checked is None:
            self.image = Image(directory, mode, target=self.target)
            self.image.verify()
        else:
            self.image = checked[mode]
        self.bin = directory / BINS[mode]
        self.sha = hashlib.sha256(self.image.binary).hexdigest()
        self.key = identity(self.target)
        self.log = log

    def plan(self):
        """@brief 列出将要检查的地址和镜像长度。无 ID 时只允许离线检查。"""
        print(self.target.name, self.target.core, "0x0", len(self.image.binary), self.sha)
        if self.key is None:
            print("没有经过核对的硬件 ID，自动下载已禁用。")
        else:
            print(f"读取 {self.key.address:#x} & {self.key.mask:#x}，期望 {self.key.value:#x}")
            if self.key.alternates:
                print("原厂列出的另一批次", *(hex(value) for value in self.key.alternates))
            if self.key.core:
                print(f"另查 marchid & 0x3ff == {self.key.core:#x}")
            if self.key.mask <= 0xffff:
                print("仅能确认系列，下载前须核对芯片完整型号。")

    def run(self, folder, cmd, *, reset_run, timeout=90, allow_diagnostic=False):
        """@brief 先检查 ID。写入和回读阶段保持停核，逐字节比对通过后独立复位。"""
        require(self.key, "未确认芯片 ID")
        before = "tcl_port disabled; telnet_port disabled; gdb_port disabled; init; halt; "
        operation = f"reset halt; {cmd}; " if cmd else ""
        after = "reset run; shutdown" if reset_run else "halt; shutdown"
        args = [str(OPENOCD / "openocd.exe"), "-f", str(OPENOCD / "wch-riscv.cfg"), "-c",
                before + self.key.guard() + operation + after]
        result = subprocess.run(args, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        output = result.stdout.decode(errors="replace")
        with (self.log / (self.target.name + ".log")).open("a", encoding="utf8") as log:
            log.write(now() + "\n" + output + "\n")
        require(result.returncode == 0 and "shutdown command invoked" in output and
                (allow_diagnostic or "Error:" not in output), output[-1400:])
        words = parse_words(output)
        require(self.key.address in words and self.key.matches(words[self.key.address]),
                "芯片 ID 与镜像不符")
        return output

    def program(self, flash):
        """@brief 无 --flash 时只读回核对。写入和下载后比对使用不同的 OpenOCD 进程。"""
        self.plan()
        require(self.key is not None, f"{self.target.name} 缺少可靠的硬件识别值，拒绝连接")
        raw = self.image.binary
        require(self.bin.read_bytes() == raw, "镜像已更换")
        self.log.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=self.log) as temp:
            folder = Path(temp)
            if flash:
                (folder / "firmware.bin").write_bytes(raw)
                # WCH OpenOCD 写 Flash 时可能打印非致命寄存器告警，写入结果由随后的独立回读校验判定。
                output = self.run(folder, "flash write_image erase firmware.bin 0 bin",
                                  allow_diagnostic=True, reset_run=False)
                for line in output.splitlines():
                    if "Error:" in line:
                        print("Flash diagnostic:", line, flush=True)
            self.run(folder, f"dump_image readback.bin 0 {len(raw)}", reset_run=False)
            require((folder / "readback.bin").read_bytes() == raw, "读回数据与镜像不一致")
            # 完整比对通过后另起连接，重新核对芯片身份才允许固件启动。
            self.run(folder, "", reset_run=True)
        print(now(), self.target.name, "校验通过", self.sha)
