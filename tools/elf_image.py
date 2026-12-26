# SPDX-License-Identifier: Apache-2.0
"""@file elf_image.py
@brief 读 RV32 ELF、核对调用约定和实际加载字节。芯片地址及期望的指令集由各系列传入。
"""
import re
import struct
from elftools.elf.elffile import ELFFile
from target import ImageConfig, require


class ElfImage:
    """@brief 从最终 ELF 文件读取段、符号和 ISA，不依赖固定的链接顺序。"""

    def read_image(self, directory, board, entry, core, *, boot=False, amp=False, build=None):
        """@brief 先确认构建用途，再核对 ELF 加载段中的实际身份。"""
        build = build or ImageConfig(directory)
        role = build.role(board, self.name, boot=boot, amp=amp)
        self.config = build.options
        self.example_name = None if boot else role
        self.read_elf(directory, entry)
        if build.version is None:
            require("wch_image_id" not in self.sym, f"{self.name}: 缺少镜像身份版本")
            return build.commands
        expected = f"wch1/{board.name}/{core}/{role}".encode("ascii") + b"\0"
        self.check_loaded_symbol("wch_image_id", expected, f"固件身份与 {core}/{role} 不符")
        return build.commands

    def check_loaded_symbol(self, key, expected, detail):
        """@brief 核对强符号的大小和加载段内的实际字节，避免只凭符号名判定配置。"""
        require(key in self.strong and self.sizes[key] == len(expected) and
                any(0 <= (offset := self.sym[key] - start) and raw[offset:offset + len(expected)] == expected
                    for start, _, _, raw in self.segments),
                f"{self.name}: {detail}，请重新构建")

    def read_elf(self, directory, entry):
        """@brief 读取 ELF 和配套 BIN，保留符号大小与强弱绑定信息。"""
        self.binary = (directory / (self.name + ".bin")).read_bytes()
        with (directory / (self.name + ".elf")).open("rb") as stream:
            elf = ELFFile(stream)
            require(elf.elfclass == 32 and elf.little_endian and elf["e_machine"] == "EM_RISCV",
                    f"{self.name}: ELF 不是小端 RV32")
            require(elf["e_entry"] == entry, f"{self.name}: 入口地址错误")
            self.flags = elf["e_flags"]
            attributes = elf.get_section_by_name(".riscv.attributes")
            require(attributes is not None, f"{self.name}: 缺少 ISA 属性")
            arch = [a.value for s in attributes.iter_subsections() for b in s.iter_subsubsections()
                    for a in b.iter_attributes() if a.tag == "TAG_ARCH"]
            require(len(arch) == 1, f"{self.name}: ISA 属性 {arch}")
            self.isa = {re.sub(r"\d+p\d+$", "", part) for part in arch[0].split("_")}
            self.segments = [(s["p_vaddr"], s["p_paddr"], s["p_memsz"], s.data())
                             for s in elf.iter_segments() if s["p_type"] == "PT_LOAD"]
            table = elf.get_section_by_name(".symtab")
            require(table is not None, f"{self.name}: 缺少符号表")
            symbols = list(table.iter_symbols())
            self.sym = {s.name: s["st_value"] for s in symbols}
            self.sizes = {s.name: s["st_size"] for s in symbols}
            self.strong = {s.name for s in symbols if s["st_info"]["bind"] == "STB_GLOBAL"}

    def check_abi(self, required, float_abi, *, reduced=False):
        """@brief 分开核对浮点 ABI、寄存器集和指令集，拦截软 ABI 混入硬浮点指令的情况。"""
        require(self.flags & 6 == float_abi and bool(self.flags & 8) == reduced,
                f"{self.name}: ELF ABI {self.flags:#x}")
        optional = {"zmmul", "zicsr", "zifencei"}
        require(required <= self.isa <= required | optional, f"{self.name}: ISA {self.isa}")

    def verify_load(self, start, capacity, lock):
        """@brief 按 ELF 的加载地址逐段比对 BIN，检查末尾长度及固件版本。"""
        require(0 < len(self.binary) <= capacity, f"{self.name}: Flash 越界")
        signature = (lock["WCH_LABEL"] + " ThreadX-" + lock["TX_TAG"]).encode("ascii")
        require(signature in self.binary, f"{self.name}: 固件版本不符")
        end = 0
        # 每个 BIN 由 objcopy -O binary 产生，段间空隙应为零。组合镜像的擦除值另行校验。
        for _, load, _, data in sorted(self.segments, key=lambda part: part[1]):
            if not data:
                continue
            offset = load - start
            require(end <= offset and self.binary[offset:offset + len(data)] == data,
                    f"{self.name}: LMA {load:#x}")
            require(not any(self.binary[end:offset]), f"{self.name}: 段间填充异常")
            end = offset + len(data)
        require(end == len(self.binary), f"{self.name}: ELF 与 BIN 长度不同")

    def vector(self, index):
        """@brief 读取入口地址表。使用指令向量的系列需另行解码。"""
        address = self.sym["_vector_base"] + 4 * index
        for start, _, _, data in self.segments:
            if start <= address and address + 4 <= start + len(data):
                return struct.unpack_from("<I", data, address - start)[0]
        raise ValueError(f"{self.name}: 缺少向量 {index}")
