# SPDX-License-Identifier: Apache-2.0
"""@file image.py
@brief 校验 H417 各 ELF 的向量、内存、指令集、二进制和运行模式。
"""
import re

from elf_image import ElfImage
from target import ImageConfig, from_build, require
from .layout import (IMAGES, IRQS, KERNELS, LOCK, MODES, SYSTICK_HANDLERS, SYSTICK_ID,
                     SYSTICK_IRQS, tick_sources)


class Image(ElfImage):
    """@brief 读取链接器实际生成的指令、数据和符号，核对双核示例与引导镜像。"""

    def __init__(self, directory, name, *, target=None):
        """@brief 收集一个 ELF 的可加载段和板级配置。"""
        self.name = name
        board = target or from_build(directory)
        require(board.series == "dual" and board.lock == LOCK, "H4 双核镜像与目标板不匹配")
        self.legacy = not (directory / "wch-target.json").is_file()
        self.layout = IMAGES[name]
        self.core = self.layout.index
        self.boot = name not in KERNELS
        self.amp = name in MODES["amp"]
        self.flash = self.layout.flash
        mode = 2 if self.amp else 1 if self.boot or self.core else 0
        core = "v5f" if self.core else "v3f"
        build = ImageConfig(directory)
        self.timers = tick_sources(build)
        cache = self.read_image(directory, board, self.flash, f"{core}/{mode}", boot=self.boot,
                                amp=self.amp, build=build)
        # 引导不含节拍 ISR，但它负责 V5F 的 TIM 时钟和中断路由，也必须验证两核编号。
        self.has_timers = "WCH_H4_TIMERS" in self.config
        require(self.has_timers == ("wch_h4_timers" in self.sym),
                f"{name}: 双核时基记录缺失，请重新配置并完整构建")
        if self.has_timers:
            self.check_loaded_symbol("wch_h4_timers", bytes(self.timers), "双核时基与编译配置不符")
        self.user_mode = bool(re.search(r"-DWCH_USER_MODE\b", cache)) and not self.boot
        self.fast_ecall = "-DWCH_FAST_ECALL" in cache and not self.boot
        self.pmp = bool(re.search(r"-DWCH_PMP\b", cache)) and not self.boot
        self.tim = self.timers[self.core]
        self.systick = self.tim == SYSTICK_ID
        has_int = bool(re.search(r"-mabi=ilp32\b", cache))
        has_fp = bool(re.search(r"-mabi=ilp32f\b", cache))
        require(has_int != has_fp, "inconsistent ABI flags in compile_commands.json")
        self.integer_only = has_int
        self.compact_tick = "-DWCH_COMPACT_TICK" in cache and not self.boot
        if board.name != "ch32h417qeu6":
            signature = LOCK["WCH_LABEL"] + " ThreadX-" + LOCK["TX_TAG"] + " " + board.name
            require(signature.encode() + b"\0" in self.binary, f"{name} 缺少对应料号")
            require(self.flash + len(self.binary) <= board.flash * 1024, f"{name} 超过芯片容量")
            require("wch_last_value" in self.strong and "USART_Printf_Init" not in self.strong,
                    "通用 H4 目标误用了板载串口")
        else:
            require("wch_last_value" not in self.strong, "通用 H4 目标误选为 QEU6 官方板")
            # 早期拆分的示例没有镜像标识，也未调用 amp_poll。官方板的 V5F 只有独立运行时
            # 才初始化串口，AMP 中该串口归 V3F。其他封装没有这一板级约定。
            if (self.core and "wch_image_id" not in self.sym
                    and self.example_name in ("basic", "timer", "queue")):
                require(("USART_Init" in self.strong) == (not self.amp), "V5F 串口归属与运行模式不符")
        isa = {"rv32i", "m", "a", "c"}
        if not self.integer_only:
            isa.add("f")
        self.check_abi(isa, 0 if self.integer_only else 2)

    def verify(self):
        """@brief 对比执行地址、加载地址、镜像内容及选中定时器的强符号。"""
        top = self.layout.ram_end
        low = self.layout.ram_start
        require(self.sym["_eusrstack"] == top and self.sym["_susrstack"] == top - 4096, "stack")
        require(self.sym["_vector_base"] == low and self.sym["_ebss"] <= top - 4096, "RAM")
        if not self.legacy or "__tx_free_memory_start" in self.sym:
            # 早期示例 ELF 没有这两个符号，保留旧镜像的离线校验。
            require("__tx_free_memory_start" in self.sym and "__tx_free_memory_end" in self.sym,
                    f"{self.name}: 缺少 ThreadX 应用区边界")
            start, end = self.sym["__tx_free_memory_start"], self.sym["__tx_free_memory_end"]
            require(self.sym["_ebss"] <= self.sym["_end"] <= self.sym["_heap_end"] == start < end
                    and end == self.sym["_susrstack"] and not (start | end) % 16, "heap overlap")
        self.verify_load(self.flash, self.layout.limit, LOCK)
        for start, _, size, _ in self.segments:
            if start >= 0x20000000:
                require(low <= start and start + size <= top, f"{self.name}: RAM {start:#x}")
        vectors = {3: "HardFault_Handler"}
        if self.has_timers or self.user_mode:
            vectors[2] = "NMI_Handler"
        if self.has_timers:
            require(("wch_h4_fault" in self.strong) == (not self.user_mode), "H4 异常入口不符")
        require(("wch_user_run" in self.strong) == self.user_mode, "user mode selection")
        require(not self.fast_ecall or self.user_mode, "快速 ECALL 需要用户态")
        for symbol in ("wch_ecall_save", "wch_ecall_restore", "wch_ecall_commit"):
            require((symbol in self.strong) == self.fast_ecall, "ECALL 路径选择不正确")
        require(not self.pmp or self.user_mode, "WCH_PMP requires WCH_USER_MODE")
        require(("__wch_vectors_start" in self.sym) == (self.pmp and not self.core),
                "V3F vector permission")
        if self.user_mode:
            vectors.update({5: "Ecall_M_Mode_Handler", 8: "Ecall_U_Mode_Handler", 9: "Break_Point_Handler"})
            for region in ("code", "data"):
                begin, used, end = (self.sym[f"__wch_user_{region}_{part}"]
                                    for part in ("start", "used", "end"))
                size = end - begin
                require(size > 0 and not size & (size - 1) and begin % size == 0 and
                        begin <= used <= end, f"{self.name}: PMP {region}")
            code, data = self.sym["__wch_user_code_start"], self.sym["__wch_user_data_start"]
            if self.pmp and not self.core:
                require(self.sym["__wch_vectors_start"] == low and
                        self.sym["__wch_vectors_end"] == low + 1024 and
                        self.sym["wch_irq_entry"] >= low + 1024, "向量表必须独占 PMP 取指区")
            require(low < code < self.sym["__wch_user_code_end"] <= self.sym["_sbss"] <=
                    data < self.sym["__wch_user_data_end"] <= self.sym["_ebss"], "U image layout")
            require(all(end <= data or start >= self.sym["__wch_user_data_end"]
                        for start, end in ((v, v + len(raw)) for v, _, _, raw in self.segments)),
                    "用户栈不应进入 Flash")
            require(self.sym["wch_user_dispatch"] < code and self.sym["wch_irq_entry"] < code
                    and self.sym["irq_stack"] < data, "M symbols in U region")
            if self.fast_ecall:
                # 快速 ECALL 的保存与恢复代码必须留在可信内核区。
                require(low <= self.sym["Ecall_U_Mode_Handler"] < self.sym["wch_ecall_save"]
                        < self.sym["wch_ecall_restore"] < self.sym["wch_ecall_commit"] < code,
                        "快速 ECALL 入口或返回点越出内核区")
        require(("_tx_thread_schedule" in self.sym) != self.boot, "boot image")
        require(("amp_init" in self.strong) == (self.amp and not self.core), "AMP 引导模式不符")
        uses_amp_poll = self.amp and self.example_name in ("amp", "user_amp", "app")
        require(("amp_poll" in self.sym) == uses_amp_poll, "AMP objects")
        if not self.boot:
            if self.systick:
                tick_irq = SYSTICK_IRQS[self.core]
                tick_handler = SYSTICK_HANDLERS[self.core]
            else:
                tick_irq = IRQS[self.tim]
                tick_handler = f"TIM{self.tim}_IRQHandler"
            vectors[tick_irq] = tick_handler
            require(("_tx_timer_interrupt" in self.sym) != self.compact_tick, "tick implementation")
            for symbol in ("_tx_thread_system_return", "_tx_thread_stack_build", "wch_tick_isr",
                           "_tx_timer_expiration_process", "_tx_thread_time_slice",
                           "_tx_initialize_low_level", "wch_irq_entry", "wch_irq_dispatch"):
                require(symbol in self.strong, symbol)
            stacks = ["irq_stack", "idle_stack"]
            require("tx_application_define" in self.strong, "示例入口不完整")
            if self.example_name in ("basic", "amp"):
                require("worker_entry" in self.sym and "on_timer" not in self.sym, "示例入口不符")
                stacks.append("worker_stack")
            elif self.example_name == "timer":
                require({"on_timer", "worker_entry"} <= self.sym.keys(), "定时器示例入口不完整")
                stacks.append("worker_stack")
            elif self.example_name == "queue":
                require({"sender_entry", "receiver_entry"} <= self.sym.keys(), "队列示例入口不完整")
                stacks.extend(("sender_stack", "receiver_stack"))
            elif self.example_name in ("user_mode", "user_amp", "app"):
                require({"count_samples", "print_count"} <= self.sym.keys(), "示例入口不完整")
                stacks.extend(("producer_stack", "consumer_stack"))
                if self.example_name == "app":
                    require("on_timer" in self.sym, "旧示例缺少定时器入口")
            else:
                raise ValueError(f"未知双核示例: {self.example_name}")
            if self.user_mode:
                require(code <= self.sym["count_samples"] < self.sym["__wch_user_code_used"]
                        and data <= self.sym["user_stack"] < self.sym["__wch_user_data_used"]
                        and self.sym["producer_stack"] < data
                        and self.sym["print_count"] < code, "混合态示例分区")
            require(all(k in self.sym and self.sym[k] % 16 == 0 for k in stacks), "alignment")
        for n in IRQS:
            handler = f"TIM{n}_IRQHandler"
            require((handler in self.strong) == (not self.boot and n == self.tim), handler)
        for idx, handler in enumerate(SYSTICK_HANDLERS):
            require((handler in self.strong) == (not self.boot and self.systick and idx == self.core), handler)
        for index, handler in vectors.items():
            require(handler in self.strong and self.vector(index) == self.sym[handler], handler)
        if self.boot:
            label = "boot"
        elif self.systick:
            label = f"SysTick{self.core} IRQ{SYSTICK_IRQS[self.core]}"
        else:
            label = f"TIM{self.tim} IRQ{IRQS[self.tim]}"
        print(f"{self.name:10s} {label:14s} Flash={self.flash:#07x} bytes={len(self.binary)} OK")
