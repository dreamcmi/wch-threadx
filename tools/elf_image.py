# SPDX-License-Identifier: Apache-2.0
"""@file elf_image.py
@brief 读 RV32 ELF、核对调用约定和实际加载字节。芯片地址及期望的指令集由各系列传入。
"""
import json
import re
import struct
from elftools.elf.elffile import ELFFile
from target import require


class ElfImage:
    """@brief 从最终 ELF 文件读取段、符号和 ISA，不依赖固定的链接顺序。"""

    def check_identity(self, build, board, core, *, boot=False, amp=False):
        """@brief 从配置和编译单元独立确定用途，再检查 ELF 加载段中的实际身份。"""
        cache = (build / "CMakeCache.txt").read_text(encoding="utf8")
        self.config = dict(re.findall(r"^((?:WCH|TX)_\w+):\w+=(.*)$", cache, re.M))

        def enabled(key):
            return self.config.get(key, "").upper() in {"1", "ON", "TRUE", "YES", "Y"}

        # 先判断测试用途。示例文件名或 example_count 不能让回归固件变成示例。
        tests = (("WCH_UPSTREAM_TESTS", "upstream"), ("WCH_USER_TESTS", "user_tests"),
                 ("WCH_USER_BENCH", "bench"), ("WCH_PROFILE", "profile"),
                 ("WCH_API_TESTS", "api"), ("WCH_SMOKE_TESTS", "smoke"),
                 ("WCH_TEST_RESTORE", "smoke"), ("TX_ENABLE_EXECUTION_CHANGE_NOTIFY", "smoke"))
        role = "boot" if boot else next((v for k, v in tests if enabled(k)), None)
        self.example = role is None
        self.example_name = None
        commands = (build / "compile_commands.json").read_text(encoding="utf8")
        units = [row for row in json.loads(commands)
                 if f"/CMakeFiles/{self.name}.dir/" in ("/" + row.get("output", "").replace("\\", "/"))]
        examples = [match.groups() for row in units
                    if (match := re.search(r"(?:^|/)examples/([^/]+)/(\w+)\.c$", row["file"].replace("\\", "/")))]
        stamp = build / "wch-target.json"
        version = json.loads(stamp.read_bytes()).get("image_format") if stamp.is_file() else None
        if self.example:
            if "WCH_EXAMPLE" not in self.config and version is None:
                # 拆分前的工程按旧文件名和符号校验，最早的归档没有逐目标 output。
                role = "user_app" if board.series == "single" and enabled("WCH_USER_MODE") else "app"
                require([name for _, name in examples] == [role] or (not stamp.is_file() and not examples),
                        f"{self.name}: 旧示例编译清单不符")
            else:
                choice = self.config.get("WCH_EXAMPLE")
                if enabled("WCH_USER_MODE"):
                    require(choice in ("auto", "user_mode"), "混合态示例选择不符")
                    role = "user_amp" if amp else "user_mode"
                elif choice == "auto" or (choice == "amp" and board.series == "dual"):
                    role = "amp" if amp else "basic"
                else:
                    require(choice in ("basic", "timer", "queue"), "未知示例")
                    role = choice
                require(examples == [(board.series, role)], f"{self.name}: 示例源码与配置不符 {examples} / {role}")
            self.example_name = role
        else:
            require(not examples, f"{self.name}: 引导或测试镜像混入示例")

        self.role = role
        if version is None:
            require("wch_image_id" not in self.sym and "-DWCH_IMAGE_ROLE=" not in commands,
                    f"{self.name}: 缺少镜像身份版本")
            return commands
        require(type(version) is int and version == 1, f"{self.name}: 未知镜像身份版本")
        require(units and all(f"-DWCH_IMAGE_ROLE={role}" in row["command"].split() for row in units),
                f"{self.name}: 编译用途不符")
        expected = f"wch1/{board.name}/{core}/{role}".encode("ascii") + b"\0"
        key = "wch_image_id"
        require(key in self.strong and self.sizes[key] == len(expected) and
                any(0 <= (offset := self.sym[key] - start) and raw[offset:offset + len(expected)] == expected
                    for start, _, _, raw in self.segments),
                f"{self.name}: 固件身份与 {core}/{role} 不符，请重新构建")
        return commands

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
