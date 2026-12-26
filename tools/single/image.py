# SPDX-License-Identifier: Apache-2.0
"""@file image.py
@brief 独立核对单核 ELF、BIN、向量、ABI、内存和定时器。校验不依赖开发板。
"""
import struct

from elf_image import ElfImage
from target import cmake_enabled, require
from .device import (abi, DEVICES, RAM_VECTOR, memory, parse_timer, routes, validate_user_options,
                     vector, handler)


def jump(pc, word):
    """@brief 解码 JAL x0, offset，V3A 指令表和复位入口均使用 4 字节槽。"""
    require(word & 0xfff == 0x6f, f"{pc:#x}: 不是 JAL x0, offset ({word:#x})")
    relative = ((word >> 31) << 20 | (word & 0xff000) | ((word >> 20) & 1) << 11 |
                ((word >> 21) & 0x3ff) << 1)
    return pc + relative - ((relative & 0x100000) << 1)


class Image(ElfImage):
    """@brief Flash 容量和普通 RAM 范围由型号约束，不能从待检 ELF 反推。"""
    flash = 0

    def __init__(self, directory, name, *, target=None):
        if target is None:
            from target import from_build
            target = from_build(directory)
        self.name = name
        self.target = target
        commands = self.read_image(directory, target, 0, "single")
        self.limit, self.begin, self.end, self.boot = memory(target)
        base, self.mode = vector(target)
        self.base = self.sym[base]
        self.integer = cmake_enabled(self.config["WCH_INTEGER_ONLY"])
        self.user_mode = cmake_enabled(self.config.get("WCH_USER_MODE", "OFF"))
        self.pmp = cmake_enabled(self.config.get("WCH_PMP", "OFF"))
        self.fast_ecall = self.user_mode and cmake_enabled(self.config.get("WCH_FAST_ECALL", "ON"))
        # 旧归档可能只有编译宏。带镜像身份的新构建还要核对 CMake 缓存。
        self.compact_tick = " -DWCH_COMPACT_TICK " in commands
        if "wch_image_id" in self.sym or "WCH_COMPACT_TICK" in self.config:
            require("WCH_COMPACT_TICK" in self.config and
                    cmake_enabled(self.config["WCH_COMPACT_TICK"]) == self.compact_tick,
                    "WCH_COMPACT_TICK 缓存与编译宏不一致，请重新配置并构建")
        self.timer, self.irq, self.clock, self.hz = struct.unpack("<4I", self.data(self.sym["wch_tick_config"], 16))

    def data(self, address, count):
        """@brief 按运行地址读出真正有加载数据的字节，适用于搬到 SRAM 的向量表。"""
        for start, _, _, raw in self.segments:
            offset = address - start
            if 0 <= offset and offset + count <= len(raw):
                return raw[offset:offset + count]
        raise ValueError(f"{self.name}: 缺少加载数据 {address:#x}")

    def vector(self, index):
        """@brief 返回向量所指的中断入口，区分 V3A 指令表和其他核的地址表。"""
        pc = self.base + 4 * index
        word = int.from_bytes(self.data(pc, 4), "little")
        return jump(pc, word) if self.mode == 1 else word

    def check_regions(self):
        """@brief 校验每个运行段、数据搬运范围、启动栈、IRQ 栈、空闲栈以及应用空闲区。"""
        s = self.sym
        high = 0
        for start, load, size, raw in sorted(self.segments):
            if not size:
                continue
            require(start >= high, f"运行段重叠 {start:#x}")
            high = start + size
            require((start == load and high <= self.limit) or (self.begin <= start and high <= self.end),
                    f"运行段越界 {start:#x}..{high:#x}")
            require(not raw or load + len(raw) <= self.limit, "段加载地址越界")
        require(self.begin <= s["_data_vma"] <= s["_edata"] <= s["_sbss"] <= s["_ebss"] <=
                s["__tx_free_memory_start"] <= s["__tx_free_memory_end"] == s["_susrstack"] <
                s["_eusrstack"] == self.end, "数据段或启动栈范围错误")
        require(s["_eusrstack"] - s["_susrstack"] == self.boot, "启动栈大小不符")
        requested = int(self.config["WCH_LIBC_HEAP_SIZE"])
        require(requested >= 0 and s["end"] == s["_end"] == (s["_ebss"] + 15) & ~15 and
                s["_heap_end"] == s["__tx_free_memory_start"] == s["_end"] + ((requested + 15) & ~15),
                "C 库堆和 ThreadX 应用区不符")
        require(s["__tx_free_memory_start"] % 16 == 0 and s["_eusrstack"] % 16 == 0, "栈或空闲区对齐错误")
        for name in ("irq_stack", "idle_stack"):
            require(s[name] % 16 == 0 and s["_sbss"] <= s[name] < s[name] + self.sizes[name] <= s["_ebss"],
                    f"{name} 未对齐或越界")
        self.free = s["__tx_free_memory_end"] - s["__tx_free_memory_start"]
        ram_vector = self.target.sdk in RAM_VECTOR
        require(ram_vector == (self.begin <= self.base < self.end) and self.base % 4 == 0, "向量区不符")
        if ram_vector:
            require(self.base < s["_data_vma"], "向量表与数据区重叠")
        if self.target.sdk == "CH595":
            require(self.base % 1024 == 0, "CH595/596 Flash 向量表须按 1 KiB 对齐")
        for part in ("_highcode_init", "_highcode", "_data"):
            if part + "_lma" not in s:
                continue
            start, stop = ((s["_data_vma"], s["_edata"]) if part == "_data" else
                           (s[part + "_vma_start"], s[part + "_vma_end"]))
            source = s[part + "_lma"]
            require(self.begin <= start <= stop <= s["_sbss"] and (source | start | stop) % 4 == 0,
                    f"{part} 搬运越界或未对齐")
            if stop > start:
                require(self.data(start, stop - start) == self.binary[source:source + stop - start],
                        f"{part} 加载地址错误")

    def verify(self):
        """@brief 同时核对指令集、镜像身份和真正接管原厂弱向量的强符号。"""
        board = self.target
        march, _ = abi(board, self.integer)
        small = board.rv32e
        flags = {"rv32e" if small else "rv32i", *march.split("_")[0][5:]}
        if board.core == "V2C":
            flags.add("zmmul")
        if board.sdk == "CH564":
            flags.add("xw")
        self.check_abi(flags, 0 if self.integer else 2, reduced=small)
        require(board.core != "V2A" or "zmmul" not in self.isa, "V2A 不支持硬件乘法")
        self.verify_load(0, self.limit, board.lock)
        version = board.lock["WCH_LABEL"] + " ThreadX-" + board.lock["TX_TAG"] + " " + board.name
        require(self.data(self.sym["wch_firmware"], len(version) + 1) == version.encode() + b"\0",
                "镜像型号或版本不符")
        require(self.sym["_start"] == 0 and jump(0, int.from_bytes(self.binary[:4], "little")) ==
                self.sym["handle_reset"], "复位入口错误")
        self.check_regions()
        hw = DEVICES[board.sdk]
        expected = self.config["WCH_TIM"]
        require(self.timer == parse_timer(board, expected), "定时器与缓存不一致")
        # C 版 advance_tick 可能被内联，只有汇编版会链接上游的强符号。
        require(not small or self.compact_tick, "RV32E 必须启用 WCH_COMPACT_TICK")
        require(("_tx_timer_interrupt" in self.strong) != self.compact_tick,
                "ELF 节拍入口与 WCH_COMPACT_TICK 不符，请重新构建")
        irq, stem = routes(board)[self.timer]
        require((self.irq, self.clock, self.hz) == (irq, hw["mhz"] * 1000000, 1000), "节拍参数错误")
        for index, symbol in [(2, "NMI_Handler"), (3, "HardFault_Handler"), (irq, handler(stem))]:
            require(symbol in self.strong and self.vector(index) == self.sym[symbol],
                    f"向量 {index} 未进入 {symbol}")
        self.check_user_mode(board)
        require("tx_application_define" in self.strong, "未链接 tx_application_define")
        require("example_count" in self.strong, "缺少单核示例计数器")
        if self.example_name in ("basic", "timer"):
            require(("on_timer" in self.sym) == (self.example_name == "timer") and
                    "worker_entry" in self.sym, "单核工作线程或定时器入口不符")
            require(self.sym["worker_stack"] % 16 == 0, "worker_stack 未对齐")
        else:
            old = self.example_name in ("app", "user_app")
            names = ["sender_stack"]
            if not old or board.ram > 2:
                names.append("receiver_stack")
            require(all(k in self.sym and self.sym[k] % 16 == 0 for k in names), "示例线程栈不符")
            require(("send_value" if old else "sender_entry") in self.sym, "发送线程入口不符")
        for key in ("_tx_thread_schedule", "wch_irq_entry", "wch_tick_isr",
                    "_tx_timer_expiration_process", "_tx_thread_time_slice",
                    "_tx_thread_stack_build", "_tx_thread_system_return", "wch_context_mret"):
            require(key in self.strong, f"未链接 {key}")
        mode = ""
        if self.user_mode:
            mode = " M/U+PMP" if self.pmp else " M/U"
        print(f"{board.name} {board.core} {march} {stem} IRQ{irq}{mode} "
              f"BIN={len(self.binary)} 空闲 RAM={self.free} B OK")

    def check_user_mode(self, board):
        """@brief 核对单核 M/U 与 PMP 符号、Flash U 代码区、SRAM U 数据区及异常路由。"""
        s = self.sym
        require(("wch_user_run" in self.strong) == self.user_mode, "user mode selection")
        require(("wch_user_setup" in self.strong) == self.user_mode, "user setup selection")
        if self.pmp and "wch_image_id" in s:
            require("WCH_USER_CODE_SIZE" in self.config and "WCH_USER_DATA_SIZE" in self.config,
                    "缺少 PMP 用户区尺寸配置，请重新配置并构建")
        caps, code_bytes, data_bytes = validate_user_options(
            board, self.user_mode, self.pmp, self.config.get("WCH_USER_CODE_SIZE", "auto"),
            self.config.get("WCH_USER_DATA_SIZE", "auto"))
        for symbol in ("wch_ecall_save", "wch_ecall_restore", "wch_ecall_commit"):
            require((symbol in self.strong) == self.fast_ecall, "ECALL 路径选择不正确")
        if not self.user_mode:
            return
        for index, symbol in [(5, "Ecall_M_Mode_Handler"), (8, "Ecall_U_Mode_Handler"),
                              (9, "Break_Point_Handler")]:
            require(symbol in self.strong and self.vector(index) == s[symbol],
                    f"向量 {index} 未进入 {symbol}")
        code, code_used, code_end = (s["__wch_user_code_start"], s["__wch_user_code_used"],
                                     s["__wch_user_code_end"])
        data, data_used, data_end = (s["__wch_user_data_start"], s["__wch_user_data_used"],
                                     s["__wch_user_data_end"])
        require(0 < code <= code_used <= code_end <= self.limit, "Flash U 代码区越界")
        require(s["_sbss"] <= data <= data_used <= data_end <= s["_ebss"], "SRAM U 数据区越界")
        require(code < code_used and data < data_used, "U 代码或数据区为空")
        require(data % 16 == 0 and data_end % 16 == 0, "U 数据区未按 16 字节对齐")
        require(all(end <= data or start >= data_end
                    for start, end in ((v, v + len(raw)) for v, _, _, raw in self.segments)),
                "用户栈不应进入 Flash")
        if self.pmp:
            for label, begin, end, expected in (("WCH_USER_CODE_SIZE", code, code_end, code_bytes),
                                                ("WCH_USER_DATA_SIZE", data, data_end, data_bytes)):
                size = end - begin
                require(size == expected,
                        f"{board.name}: {label} 要求 {expected} 字节，ELF 为 {size} 字节，请重新构建")
                require(size >= 256 and not (size & (size - 1)) and begin % size == 0,
                        f"{board.name}: PMP {label} 未满足 NAPOT 对齐")
            vec_bytes = caps["vector_pmp_bytes"]
            if vec_bytes:
                vs, ve = s["__wch_vectors_start"], s["__wch_vectors_end"]
                require(ve - vs == vec_bytes and vs % vec_bytes == 0 and vs <= self.base < ve,
                        "向量表 PMP 区间未对齐或未覆盖向量表")
                for key in ("wch_irq_entry", "wch_user_dispatch"):
                    require(s[key] < vs or s[key] >= ve, f"{key} 落入向量表 PMP 区间")
            else:
                require(s.get("__wch_vectors_start", 0) == 0 and s.get("__wch_vectors_end", 0) == 0,
                        "未使用向量表 PMP 时区间应为零")
        else:
            # 关闭 PMP 时只保留链接脚本要求的 4/16 字节对齐，不应继续使用旧的整块 NAPOT 区。
            require(code_end == (code_used + 3) & ~3 and data_end == (data_used + 15) & ~15,
                    "ELF 用户区布局与 WCH_PMP=OFF 不符，请重新构建")
        for key in ("wch_user_dispatch", "wch_irq_entry", "wch_user_setup"):
            require(s[key] < code or s[key] >= code_end, f"M 函数 {key} 落入 U 代码区")
        for key in ("irq_stack", "idle_stack", "wch_fault", "wch_fault_caller", "wch_fault_detail",
                    "wch_user_fault"):
            require(s["_sbss"] <= s[key] < s[key] + self.sizes[key] <= data,
                    f"M 数据 {key} 落入 U 数据区")
        if self.fast_ecall:
            require(s["Ecall_U_Mode_Handler"] < s["wch_ecall_save"] <
                    s["wch_ecall_restore"] < s["wch_ecall_commit"] < code,
                    "快速 ECALL 入口或返回点越出内核区")
        sender, receiver = (("send_value", "receive") if self.example_name == "user_app"
                            else ("sender_entry", "receiver_entry"))
        require(sender in s and receiver in s and code <= s[sender] < code_used and
                data <= s["user_stack"] < s["user_stack"] + self.sizes["user_stack"] <= data_used and
                s["sender_stack"] < data and s["receiver_stack"] < data and
                (s[receiver] < code or s[receiver] >= code_end), "单核混合态示例分区不符")
