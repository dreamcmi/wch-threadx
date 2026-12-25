# SPDX-License-Identifier: Apache-2.0
"""@file image.py
@brief 校验 H417 各 ELF 的向量、内存、指令集、二进制和运行模式。
"""
import json
from pathlib import Path
import re

from elf_image import ElfImage
from target import ROOT, from_build, require
from .layout import IMAGES, IRQS, KERNELS, LOCK, MODES, SYSTICK_HANDLERS, SYSTICK_ID, SYSTICK_IRQS

API_FIELDS = ("interrupts", "received", "redirects", "rounds", "inherited", "aborted",
              "timeouts", "callbacks", "isr_rejections", "line", "actual", "expected")


class Image(ElfImage):
    """@brief 读取链接器实际生成的指令、数据与符号，供静态检查和离线运行共用。"""

    def __init__(self, directory, name, *, build=None, target=None):
        """@brief 收集一个 ELF 的可加载段和板级配置。"""
        self.name = name
        board = target or from_build(build or directory)
        require(board.series == "dual" and board.lock == LOCK, "H4 双核镜像与目标板不匹配")
        self.legacy = not ((build or directory) / "wch-target.json").is_file()
        self.layout = IMAGES[name]
        self.core = self.layout.index
        self.boot = name not in KERNELS
        self.amp = name in MODES["amp"]
        self.flash = self.layout.flash
        cache = ((build or directory) / "compile_commands.json").read_text(encoding="utf8")
        self.regression = build is not None
        self.example = "-DWCH_EXAMPLE" in cache and not self.boot
        self.example_name = None
        if self.example:
            example_root = (ROOT / "examples" / "dual").resolve()
            for row in json.loads(cache):
                if f"/CMakeFiles/{name}.dir/" not in row["output"].replace("\\", "/"):
                    continue
                src = Path(row["file"]).resolve()
                if src.is_relative_to(example_root):
                    self.example_name = src.stem
                    break
            require(self.legacy or self.example_name is not None, f"{name}: 缺少双核示例源码")
        self.user_mode = bool(re.search(r"-DWCH_USER_MODE\b", cache)) and not self.boot
        self.fast_ecall = "-DWCH_FAST_ECALL" in cache and not self.boot
        self.ecall_timing = "-DWCH_ECALL_TIMING" in cache and not self.boot
        self.user_tests = "-DWCH_USER_TESTS" in cache and not self.boot
        self.user_bench = "-DWCH_USER_BENCH" in cache and not self.boot
        periods = set(re.findall(r"-DWCH_BENCH_PERIOD=(\d+)u\b", cache))
        require(len(periods) <= 1, "测试 TIM 周期定义不一致")
        self.bench_period = int(next(iter(periods), "50021"))
        self.pmp = bool(re.search(r"-DWCH_PMP\b", cache)) and not self.boot
        pairs = set(re.findall(r"-DWCH_(V[35]F)_TIM=(\d+)", cache))
        require(len(pairs) == 2, "inconsistent timer definitions")
        timers = dict(pairs)
        self.timers = (int(timers["V3F"]), int(timers["V5F"]))
        self.tim = self.timers[self.core]
        self.systick = self.tim == SYSTICK_ID
        require(self.systick or self.tim in IRQS, timers)
        require(self.timers[0] == SYSTICK_ID or self.timers[0] != self.timers[1], timers)
        extra = set(re.findall(r"-DWCH_TEST_(V[35]F)_TIM=(\d+)", cache))
        self.test_timers = ()
        if "-DWCH_API_TESTS" in cache:
            require(len(extra) == 2, "inconsistent API test timers")
            self.test_timers = tuple(int(dict(extra)[core]) for core in ("V3F", "V5F"))
            hw_ticks = tuple(t for t in self.timers if t != SYSTICK_ID)
            used = set(hw_ticks + self.test_timers)
            require(len(used) == len(hw_ticks) + len(self.test_timers) and used <= IRQS.keys(), used)
        self.probe = self.test_timers[self.core] if self.test_timers and not self.boot else None
        self.profile = bool(re.search(r"-DWCH_PROFILE\b", cache)) and not self.boot
        self.trace_pc = "-DWCH_PROFILE_PC" in cache and not self.boot
        self.trace_tail = "-DWCH_PROFILE_TAIL" in cache and not self.boot
        self.trace_wake = "-DWCH_PROFILE_WAKE" in cache and bool(self.core)
        self.trace_lock = "-DWCH_PROFILE_LOCK" in cache and bool(self.core)
        self.trace_detail = "-DWCH_PROFILE_WAKE_DETAIL" in cache and bool(self.core)
        self.trace_handoff = "-DWCH_PROFILE_HANDOFF" in cache and bool(self.core)
        self.sweep = "-DWCH_PROFILE_SWEEP" in cache and bool(self.core)
        self.fast_switch = "-DWCH_FAST_SWITCH" in cache and not self.boot
        has_int = bool(re.search(r"-mabi=ilp32\b", cache))
        has_fp = bool(re.search(r"-mabi=ilp32f\b", cache))
        require(has_int != has_fp, "inconsistent ABI flags in compile_commands.json")
        self.integer_only = has_int
        self.frame_size = 144 if self.integer_only else 272
        self.call_size = 80 if self.integer_only and self.fast_switch else self.frame_size
        self.base_status = 0x1800 if self.integer_only else 0x7800
        self.compact_tick = "-DWCH_COMPACT_TICK" in cache and not self.boot
        self.read_elf(directory, self.flash)
        if board.name != "ch32h417qeu6":
            signature = LOCK["WCH_LABEL"] + " ThreadX-" + LOCK["TX_TAG"] + " " + board.name
            require(signature.encode() + b"\0" in self.binary, f"{name} 缺少对应料号")
            require(self.flash + len(self.binary) <= board.flash * 1024, f"{name} 超过芯片容量")
            require("wch_last_value" in self.strong and "USART_Printf_Init" not in self.strong,
                    "通用 H4 目标误用了板载串口")
        else:
            require("wch_last_value" not in self.strong, "通用 H4 目标误选为 QEU6 官方板")
        isa = {"rv32i", "m", "a", "c"}
        if not self.integer_only:
            isa.add("f")
        self.check_abi(isa, 0 if self.integer_only else 2)
        if self.probe and not self.user_bench:
            require(self.sizes.get("api_report") == 4 * len(API_FIELDS), "api_report layout")

    def verify(self):
        """@brief 对比执行地址、加载地址、镜像内容及选中定时器的强符号。"""
        top = self.layout.ram_end
        low = self.layout.ram_start
        require(self.sym["_eusrstack"] == top and self.sym["_susrstack"] == top - 4096, "stack")
        require(self.sym["_vector_base"] == low and self.sym["_ebss"] <= top - 4096, "RAM")
        if not self.legacy or "__tx_free_memory_start" in self.sym:
            # 修复前的存档 ELF 没有这两个符号，仍允许离线复核旧测量。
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
        require(("wch_user_run" in self.strong) == self.user_mode, "user mode selection")
        require(not self.fast_ecall or self.user_mode, "快速 ECALL 需要用户态")
        for symbol in ("wch_ecall_save", "wch_ecall_restore", "wch_ecall_commit"):
            require((symbol in self.strong) == self.fast_ecall, "ECALL 路径选择不正确")
        require(("wch_user_test" in self.sym) == self.user_tests, "user test selection")
        require(("wch_ecall_samples" in self.strong) == self.ecall_timing, "ECALL 计时区选择")
        if self.ecall_timing:
            require(self.user_tests and self.sizes["wch_ecall_samples"] == 4 + 256 * 16
                    and self.sym["__wch_ecall_clock"] == self.layout.clock,
                    "ECALL 计时器或样本区不匹配")
        padded = self.pmp or (self.user_mode and self.user_bench)
        require(("__wch_vectors_start" in self.sym) == (padded and not self.core),
                "V3F vector permission")
        if self.user_mode:
            vectors.update({2: "NMI_Handler", 5: "Ecall_M_Mode_Handler",
                            8: "Ecall_U_Mode_Handler", 9: "Break_Point_Handler"})
            for region in ("code", "data"):
                begin, used, end = (self.sym[f"__wch_user_{region}_{part}"]
                                    for part in ("start", "used", "end"))
                size = end - begin
                require(size > 0 and not size & (size - 1) and begin % size == 0 and
                        begin <= used <= end, f"{self.name}: PMP {region}")
            code, data = self.sym["__wch_user_code_start"], self.sym["__wch_user_data_start"]
            if padded and not self.core:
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
                # 既是实际返回路径的顺序，也是按中断 PC 统计抢占落点的边界。
                require(low <= self.sym["Ecall_U_Mode_Handler"] < self.sym["wch_ecall_save"]
                        < self.sym["wch_ecall_restore"] < self.sym["wch_ecall_commit"] < code,
                        "快速 ECALL 入口或返回点越出内核区")
            if self.user_tests:
                require("__wrap_wch_user_dispatch" in self.strong
                        and self.sym["__wrap_wch_user_dispatch"] < code
                        and code <= self.sym["wch_test_ecall_regs"]
                        < self.sym["wch_test_ecall_regs"] + self.sizes["wch_test_ecall_regs"]
                        <= self.sym["__wch_user_code_used"], "寄存器探针或服务包装分区不符")
                protected = ["wch_user_test", "stacks"]
                if self.ecall_timing:
                    protected.append("wch_ecall_samples")
                require(all(self.sym["_sbss"] <= self.sym[k] < self.sym[k] + self.sizes[k] <= data
                            for k in protected), "内核栈、回归结果或时间戳进入了用户区")
                require(all(data <= self.sym[k] < self.sym[k] + self.sizes[k]
                            <= self.sym["__wch_user_data_used"] for k in ("registers", "user_stacks")),
                        "寄存器对照区或用户栈越界")
        require(("_tx_thread_schedule" in self.sym) != self.boot, "boot image")
        uses_amp_poll = self.amp and (not self.example or self.example_name in ("amp", "user_amp", "app", None))
        require(("amp_poll" in self.sym) == uses_amp_poll, "AMP objects")
        require(("api_report" in self.sym) == bool(self.probe and not self.user_bench), "test profile")
        require(("perf_info" in self.sym) == (self.profile and not self.user_bench), "performance profile")
        require(("bench_info" in self.sym) == self.user_bench, "独立特权计时负载")
        require(("perf_pc" in self.sym) == self.trace_pc, "PC trace profile")
        require(("perf_tail" in self.sym) == self.trace_tail, "tail trace profile")
        require(("perf_lock_probe" in self.strong) == self.trace_lock, "lock probe")
        require(("perf_sweep" in self.strong) == self.sweep, "sweep probe")
        if self.sweep:
            require(self.profile and self.sizes["perf_sweep"] == 7 * 512 * 3 * 2, "sweep layout")
        if self.trace_lock:
            require(self.profile and not (self.trace_wake or self.trace_pc), "lock profile")
        require(("__wrap_wch_irq_dispatch" in self.strong) == (self.trace_wake or self.user_tests),
                "IRQ test wrapper")
        for symbol in ("perf_wake", "__wrap__txe_queue_send"):
            require((symbol in self.strong) == self.trace_wake, symbol)
        if self.trace_wake:
            require(self.profile and self.sizes["perf_wake"] == 512 * 15 * 4, "wake layout")
        for symbol in ("perf_detail", "__wrap__tx_thread_system_resume",
                       "__wrap__tx_timer_system_deactivate", "__wrap__tx_thread_stack_analyze"):
            require((symbol in self.strong) == self.trace_detail, symbol)
        if self.trace_detail:
            require(self.trace_wake and self.sizes["perf_detail"] == 512 * 5 * 4, "detail layout")
        for symbol, size in (("perf_handoff", (4 + 2 * 256 * 4) * 4), ("perf_front", 512 * 4 * 4)):
            require((symbol in self.strong) == self.trace_handoff, symbol)
            if self.trace_handoff:
                require(self.trace_wake and self.sizes[symbol] == size, "handoff layout")
        if self.trace_tail:
            require(self.trace_pc and self.sizes["perf_tail"] == (1 + 9 * 192) * 4, "tail layout")
        if self.trace_pc:
            require(self.profile and self.sizes["perf_pc"] == 512 * 4, "PC trace layout")
        if self.user_bench:
            require(self.profile and self.probe and "wch_raw_return" in self.strong
                    and "USART2_IRQHandler" not in self.strong, "特权计时向量")
            require("bench_irq" in self.strong and "bench_calls" in self.strong
                    and "bench_worker" in self.strong, "特权计时数据区或入口缺失")
            if self.user_mode:
                require(code <= self.sym["bench_worker"] < self.sym["__wch_user_code_used"]
                        and data <= self.sym["user_stacks"] < self.sym["__wch_user_data_used"]
                        and self.sym["bench_calls"] < data and self.sym["bench_irq"] < data
                        and self.sym["stacks"] < data, "特权计时 M/U 分区")
        elif self.profile:
            require(self.probe and self.sizes["perf_info"] == 13 * 4 and
                    self.sizes["perf_data"] == 6 * 512 * 4 and
                    "wch_raw_return" in self.strong, "performance layout")
            owner = self.name != "amp_v5f"
            require(("profile_uart_isr" in self.strong) == owner and
                    ("USART2_IRQHandler" in self.strong) == owner, "USART2 owner")
            if owner:
                vectors[45] = "USART2_IRQHandler"
        if self.probe:
            vectors[IRQS[self.probe]] = f"TIM{self.probe}_IRQHandler"
            require("api_timer_isr" in self.strong and
                    (self.user_bench or "api_test_init" in self.strong), "API tests")
        if not self.boot:
            if self.systick:
                tick_irq = SYSTICK_IRQS[self.core]
                tick_handler = SYSTICK_HANDLERS[self.core]
            else:
                tick_irq = IRQS[self.tim]
                tick_handler = f"TIM{self.tim}_IRQHandler"
            vectors.update({14: "SW_Handler", tick_irq: tick_handler})
            require(("_tx_timer_interrupt" in self.sym) != self.compact_tick, "tick implementation")
            for symbol in ("_tx_thread_system_return", "_tx_thread_stack_build", "wch_tick_isr",
                           "_tx_timer_expiration_process", "_tx_thread_time_slice",
                           "_tx_initialize_low_level", "wch_irq_entry", "wch_irq_dispatch"):
                require(symbol in self.strong, symbol)
            stacks = ["irq_stack", "idle_stack"]
            if self.example:
                require(not self.probe and not self.profile and "wch_report" not in self.sym
                        and "api_report" not in self.sym, "示例混入了测试代码")
                require("tx_application_define" in self.sym, "示例入口不完整")
                if self.example_name in ("basic", "amp"):
                    require("worker_entry" in self.sym, "示例入口不完整")
                    stacks.append("worker_stack")
                elif self.example_name == "timer":
                    require({"on_timer", "worker_entry"} <= self.sym.keys(), "定时器示例入口不完整")
                    stacks.append("worker_stack")
                elif self.example_name == "queue":
                    require({"sender_entry", "receiver_entry"} <= self.sym.keys(), "队列示例入口不完整")
                    stacks.extend(("sender_stack", "receiver_stack"))
                elif self.example_name in ("user_mode", "user_amp"):
                    require({"count_samples", "print_count"} <= self.sym.keys(), "混合态示例入口不完整")
                    stacks.extend(("producer_stack", "consumer_stack"))
                    require(code <= self.sym["count_samples"] < self.sym["__wch_user_code_used"]
                            and data <= self.sym["user_stack"] < self.sym["__wch_user_data_used"]
                            and self.sym["producer_stack"] < data
                            and self.sym["print_count"] < code, "混合态示例分区")
                elif self.legacy:
                    require(all(k in self.sym for k in ("count_samples", "print_count", "on_timer")),
                            "示例入口不完整")
                    stacks.extend(("producer_stack", "consumer_stack"))
                else:
                    raise ValueError(f"未知双核示例: {self.example_name}")
            elif self.user_tests:
                require(self.user_mode and "__wrap_wch_irq_dispatch" in self.strong,
                        "缺少用户态抢占测试入口")
                stacks.extend(("stacks", "user_stacks"))
            elif self.regression:
                require(("test_control_return" in self.strong or "__wrap_exit" in self.strong)
                        and "wch_report" not in self.sym,
                        "upstream test image")
            else:
                stacks.append("stacks")
            require(all(self.sym[k] % 16 == 0 for k in stacks), "alignment")
        for n in IRQS:
            handler = f"TIM{n}_IRQHandler"
            require((handler in self.strong) == (not self.boot and n in (self.tim, self.probe)), handler)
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
