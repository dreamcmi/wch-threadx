# SPDX-License-Identifier: Apache-2.0
"""@file evt_flash.py
@brief H417 官方板的备用下载通路。仅显式 --flash 时写入已通过 ELF 校验的镜像。
@details 通过 OpenOCD 将官方 EVT 编程函数和镜像送入 SRAM。V3F 校验后写入程序区，
         逐字对比，再由独立调试会话校验原始 BIN。无需改写保护配置或 WCH-Link 固件。
"""
import hashlib
from pathlib import Path
import re
import subprocess
import tempfile
import zlib

from probe import parse_words, read_words
from target import from_build, require
from .layout import LOCK


def build_loader(directory, work):
    """@brief 用当前工程的 WCH GCC 和已锁定的 CH32H417EVT-1.81 构建 V3F 驻 RAM 程序。"""
    evt = from_build(directory).evt
    cache = (directory / "CMakeCache.txt").read_text("utf8")
    gcc = Path(re.search(r"^CMAKE_C_COMPILER:\w+=(.+)$", cache, re.M).group(1))
    includes = ["GPIO/GPIO_Toggle/V3F/User", "SRC/Core", "SRC/Debug", "SRC/Peripheral/inc"]
    subprocess.run([gcc, "-DCore_V3F", "-DRun_Core=0", *["-I" + str(evt / p) for p in includes],
                    "-Os", "-march=rv32imafc", "-mabi=ilp32f", "-msmall-data-limit=0",
                    "-mno-save-restore", "-ffunction-sections", "-fdata-sections", "-nostdlib",
                    "-nostartfiles", "-Wl,--gc-sections,-Ttext=0x20100000,-e,_start",
                    Path(__file__).with_name("evt_load.c"), evt / "SRC/Peripheral/src/ch32h417_flash.c",
                    "-o", "download.elf"], cwd=work, check=True)
    subprocess.run([gcc.with_name("riscv-wch-elf-objcopy.exe"), "-O", "binary",
                    "download.elf", "ram.bin"], cwd=work, check=True)
    program = (work / "ram.bin").read_bytes()
    require(0 < len(program) <= 0x10000, "RAM loader size")
    program += b"\0" * (-len(program) % 4)
    (work / "ram.bin").write_bytes(program)
    return len(program)


def program(board):
    """@brief 暂存数据限 128 KiB，只有芯片、驱动校验、长度、保护状态和 CRC 均合格才开始。"""
    directory = board.bin.parent
    data = board.bin.read_bytes()
    require(hashlib.sha256(data).hexdigest() == board.sha and 0 < len(data) <= 131072, "image")
    data += b"\xff" * (-len(data) % 256)
    crc = zlib.crc32(data)
    with tempfile.TemporaryDirectory(dir=directory, prefix="evt-") as temp:
        work = Path(temp)
        n = build_loader(directory, work)
        (work / "stage.bin").write_bytes(data)
        loader = f"{work.name}/ram.bin 0x20100000 bin"
        cmd = ("reset halt; mww 0x20118008 0; mww 0x2011800c 0; "
               f"load_image {loader}; set check [capture {{verify_image {loader}}}]; echo $check; "
               f"if {{[string first {{verified {n} bytes}} $check] < 0}} {{error {{RAM mismatch}}}}; "
               f"load_image {work.name}/stage.bin 0x20120000 bin; "
               f"mww 0x20118000 {len(data)}; mww 0x20118004 0x{crc:x}; "
               "mww 0x20118008 0x417fc001; resume 0x20100000; sleep 3000; halt; "
               + read_words(0x20118000, 12))
        print(board.prefix, "EVT", LOCK["WCH_LABEL"], "bytes", len(data), "CRC32", hex(crc), flush=True)
        result = board.run(cmd, timeout=320, reset_run=False)
        mem = parse_words(result)
        require("Error:" not in result and mem[0x2011800c] == 6 and mem[0x2011801c] == crc,
                result[-1000:])
    board.program(False)
