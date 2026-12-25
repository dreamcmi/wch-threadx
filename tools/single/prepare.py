# SPDX-License-Identifier: Apache-2.0
"""@file prepare.py
@brief 从锁定的原厂启动文件、链接脚本、时钟例程派生单核构建输入。只写构建目录。
"""
import argparse
import hashlib
from pathlib import Path
import re
import sys
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from target import ROOT, select, require
from single.device import (DEVICES, RAM_VECTOR, SYSTICK_ID, WIRELESS, abi, memory,
                           parse_region_size, parse_timer, routes, startup, user_caps, vector,
                           handler)


def one(text, pattern, replacement):
    """@brief 替换一个且仅一个原厂锚点，避免新版 EVT 变动后套错启动约定。"""
    updated, n = re.subn(pattern, replacement, text, flags=re.M)
    require(n == 1, f"原厂文件中 {pattern!r} 命中 {n} 处，请重新核对")
    return updated


def one_uncommented(text, pattern, replacement):
    """@brief 仅在非块注释区域替换唯一锚点，保留原厂链接脚本注释字节不变。"""
    masked = re.sub(r"/\*.*?\*/", lambda m: " " * len(m[0]), text, flags=re.S)
    matches = list(re.finditer(pattern, masked, flags=re.M))
    require(len(matches) == 1, f"原厂有效区域中 {pattern!r} 命中 {len(matches)} 处，请重新核对")
    hit = matches[0]
    replaced = hit.expand(replacement) if callable(replacement) is False else replacement(hit)
    return text[:hit.start()] + replaced + text[hit.end():]


def validate_user_options(board, user_mode, pmp, code_size, data_size):
    """@brief 按内核硬件能力校验 M/U 与 PMP 开关，并解析 Flash/SRAM 用户区尺寸。"""
    caps = user_caps(board)
    require(not pmp or user_mode, "WCH_PMP requires WCH_USER_MODE")
    if not user_mode:
        return caps, 0, 0
    require(not caps["tbd"],
            f"{board.name} ({board.core}) 的 M/U 与 PMP 适配当前标记为 TBD（启动文件占用并锁定 PMP0/1 且异常符号非标），暂未开放")
    require(caps["user_mode"],
            f"{board.name} ({board.core}) 硬件仅支持 M 态，无法启用 WCH_USER_MODE")
    if pmp:
        require(caps["pmp_regions"] >= 4,
                f"{board.name} ({board.core}) 硬件不含可用 PMP 区域，仅支持 WCH_USER_MODE=ON 且 WCH_PMP=OFF")
    flash, begin, end, boot = memory(board)
    code_bytes = parse_region_size(code_size, caps["code_default"], 256, flash // 2, "WCH_USER_CODE_SIZE")
    data_bytes = parse_region_size(data_size, caps["data_default"], 256, (end - begin - boot) // 2,
                                   "WCH_USER_DATA_SIZE")
    return caps, code_bytes, data_bytes


def reset_source(board, text, integer, user_mode=False):
    """@brief 保留原厂分段搬运、缓存和时钟顺序。MIE/MPIE 都留给首次调度打开。"""
    base, mode = vector(board)
    instructions = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    require(re.search(rf"la\s+t0,\s*{base}\s+ori\s+t0,\s*t0,\s*{mode}\s+csrw\s+mtvec", instructions),
            f"{board.name} 的 mtvec 约定已变化")
    text = one(text, r"^handle_reset:[ \t]*$", "handle_reset:\n    csrci mstatus, 8")
    status = "0x1800" if integer else "0x7800"
    text = one(text, r"li\s+t0,\s*0x(?:88|1880|1888|6088|688)\s+csrw?s?\s+mstatus,\s*t0",
               f"li t0, {status}\n    csrw mstatus, t0")
    # V3A 没有 INTSYSCR (0x804)，硬件压栈与中断嵌套由 PFIC->CFGR (0xE000E048) 写 KEY1|3 关闭。
    if board.core == "V3A":
        require("0x804" not in text, "V3A 不应访问 INTSYSCR")
        text = one(text, rf"(li\s+t0,\s*{status}\n\s+csrw\s+mstatus,\s*t0)",
                   r"\1\n    li t0, 0xe000e048\n    li t1, 0xfa050003\n    sw t1, 0(t0)")
    else:
        # 启用混合态时在复位路径即清零 mscratch，确立 M 态 mscratch == 0 约定，无需污染 boot.c。
        clear = "csrw 0x804, zero\n    csrw mscratch, zero" if user_mode else "csrw 0x804, zero"
        text = one(text, r"li\s+t0,\s*0x0?[37bB]\s+csrw\s+0x804,\s*t0", clear)
    for _, stem in routes(board).values():
        require(re.search(rf"\.weak\s+{handler(stem)}\b", text), f"缺少弱向量 {stem}")
    if user_mode:
        for sym in ("NMI_Handler", "HardFault_Handler", "Ecall_M_Mode_Handler",
                    "Ecall_U_Mode_Handler", "Break_Point_Handler"):
            require(re.search(rf"\.weak\s+{sym}\b", text), f"{board.name} 缺少混合态弱向量 {sym}")
    return text


def apply_user_sections(board, text, caps, pmp, code_bytes, data_bytes):
    """@brief 在 Flash 划出 U 代码区、在 SRAM .bss (NOLOAD) 划出 U 数据区；有 PMP 时按 NAPOT 对齐。"""
    # GCC 为自定义栈段标注 PROGBITS。显式声明 NOLOAD，避免把整块零值用户栈写入 Flash BIN。
    text = one_uncommented(text, r"^[ \t]*\.bss[ \t]*:", lambda m: m.group(0)[:-1] + " (NOLOAD) :")
    if pmp:
        code_section = (
            f"\n    .wch_user_code : ALIGN({code_bytes})\n"
            f"    {{\n"
            f"        __wch_user_code_start = .;\n"
            f"        KEEP(*(.wch_user.text .wch_user.text.* .wch_user.rodata .wch_user.rodata.*))\n"
            f"        __wch_user_code_used = .;\n"
            f"        . = __wch_user_code_start + {code_bytes};\n"
            f"        __wch_user_code_end = .;\n"
            f"    }} >FLASH AT>FLASH\n"
        )
        data_section = (
            f"        . = ALIGN({data_bytes});\n"
            f"        __wch_user_data_start = .;\n"
            f"        KEEP(*(.wch_user.bss .wch_user.bss.*))\n"
            f"        __wch_user_data_used = .;\n"
            f"        . = __wch_user_data_start + {data_bytes};\n"
            f"        __wch_user_data_end = .;\n"
        )
    else:
        code_section = (
            "\n    .wch_user_code :\n"
            "    {\n"
            "        . = ALIGN(4);\n"
            "        __wch_user_code_start = .;\n"
            "        KEEP(*(.wch_user.text .wch_user.text.* .wch_user.rodata .wch_user.rodata.*))\n"
            "        __wch_user_code_used = .;\n"
            "        . = ALIGN(4);\n"
            "        __wch_user_code_end = .;\n"
            "    } >FLASH AT>FLASH\n"
        )
        data_section = (
            "        . = ALIGN(16);\n"
            "        __wch_user_data_start = .;\n"
            "        KEEP(*(.wch_user.bss .wch_user.bss.*))\n"
            "        __wch_user_data_used = .;\n"
            "        . = ALIGN(16);\n"
            "        __wch_user_data_end = .;\n"
        )
    text = one_uncommented(text, r"PROVIDE\s*\(\s*_etext\s*=\s*\.\s*\)\s*;",
                           lambda m: code_section + "    " + m.group(0))
    text = one_uncommented(text, r"PROVIDE\s*\(\s*_ebss\s*=\s*\.\s*\)\s*;",
                           lambda m: data_section + "        " + m.group(0))
    asserts = [
        'ASSERT(__wch_user_code_start == LOADADDR(.wch_user_code), "User code VMA/LMA mismatch")',
        'ASSERT(__wch_user_code_start <= __wch_user_code_used && __wch_user_code_used <= __wch_user_code_end, "User code exceeds region")',
        'ASSERT(__wch_user_data_start <= __wch_user_data_used && __wch_user_data_used <= __wch_user_data_end, "User data exceeds region")',
    ]
    if pmp:
        asserts.extend([
            f'ASSERT((__wch_user_code_start % {code_bytes}) == 0 && (__wch_user_code_end - __wch_user_code_start) == {code_bytes}, "User code PMP NAPOT alignment")',
            f'ASSERT((__wch_user_data_start % {data_bytes}) == 0 && (__wch_user_data_end - __wch_user_data_start) == {data_bytes}, "User data PMP NAPOT alignment")',
        ])
        vec_bytes = caps["vector_pmp_bytes"]
        if vec_bytes:
            if board.sdk in {"X315", "V407"}:
                text = one_uncommented(
                    text, r"KEEP\s*\(\s*\*\s*\(\s*SORT_NONE\s*\(\s*\.init\s*\)\s*\)\s*\)",
                    lambda m: (
                        f"__wch_vectors_start = _sinit;\n"
                        f"        {m.group(0)}\n"
                        f"        __wch_vectors_used = .;\n"
                        f"        . = __wch_vectors_start + {vec_bytes};\n"
                        f"        __wch_vectors_end = .;"
                    ))
            elif board.sdk in RAM_VECTOR or board.sdk == "CH595":
                text = one_uncommented(
                    text, r"\*\(\.vector\);",
                    lambda m: (
                        f"__wch_vectors_start = .;\n"
                        f"        {m.group(0)}\n"
                        f"        __wch_vectors_used = .;\n"
                        f"        . = __wch_vectors_start + {vec_bytes};\n"
                        f"        __wch_vectors_end = .;"
                    ))
            else:
                text = one_uncommented(
                    text, r"\*\(\.vector\);",
                    lambda m: (
                        f"__wch_vectors_start = _sinit;\n"
                        f"        {m.group(0)}\n"
                        f"        __wch_vectors_used = .;\n"
                        f"        . = __wch_vectors_start + {vec_bytes};\n"
                        f"        __wch_vectors_end = .;"
                    ))
            asserts.append(
                f'ASSERT(__wch_vectors_used <= __wch_vectors_end && '
                f'(__wch_vectors_start % {vec_bytes}) == 0 && '
                f'(__wch_vectors_end - __wch_vectors_start) == {vec_bytes}, "PMP vector alignment")'
            )
        else:
            asserts.extend([
                "PROVIDE(__wch_vectors_start = 0);",
                "PROVIDE(__wch_vectors_end = 0);",
            ])
    return text, "\n".join(asserts) + "\n"


def link_source(board, text, heap=0, *, user_mode=False, pmp=False, code_bytes=0, data_bytes=0):
    """@brief 只调整已启用的分区和启动栈。CH573 的 JAL 指令必须能跳到 RAM 中的处理函数。"""
    flash, begin, end, boot = memory(board)
    reserve = (heap + 15) & ~15
    require(0 <= heap and reserve < end - begin - boot, f"{board.name}: Invalid WCH_LIBC_HEAP_SIZE")
    # 保留原厂注释（其中常有多组备用 MEMORY），用等长遮罩定位生效的声明。
    masked = re.sub(r"/\*.*?\*/", lambda m: " " * len(m[0]), text, flags=re.S)
    replacements = []
    for name, start, size in [("FLASH", 0, flash), ("RAM", begin, end - begin)]:
        matches = list(re.finditer(rf"\b{name}\s*\(\w+\)\s*:\s*ORIGIN\s*=\s*0x[\da-fA-F]+(?:\s*\+\s*\d+)?\s*,"
                                   r"\s*LENGTH\s*=\s*\d+K(?:\s*-\s*\d+K)?", masked))
        require(len(matches) == 1, f"{board.name} 缺少唯一的 {name} 段")
        pos = matches[0]
        replacements.append((pos.start(), pos.end(), text[pos.start():pos.end()].split(":", 1)[0] +
                             f": ORIGIN = 0x{start:08x}, LENGTH = {size // 1024}K"))
    for a, b, item in sorted(replacements, reverse=True):
        text = text[:a] + item + text[b:]
    if "__stack_size" in masked:
        text = one(text, r"\b__stack_size\s*=\s*\d+\s*;", f"__stack_size = {boot};")
    else:
        text = one(text, r"\.stack\s+ORIGIN\(RAM\)\s*\+\s*LENGTH\(RAM\)\s*:\s*\{",
                   f".stack ORIGIN(RAM) + LENGTH(RAM) - {boot} (NOLOAD) :\n    {{\n"
                   f"        _susrstack = .;\n        . += {boot};")
    if board.sdk == "CH573":
        text = one(text, r"\*\(\.vector\);(?=\s*KEEP\(\*\(SORT_NONE\(\.vector_handler\)\)\))",
                   "*(.vector);\n        *(.text.*Handler .text.wch_context)")
    user_asserts = ""
    if user_mode:
        text, user_asserts = apply_user_sections(board, text, user_caps(board), pmp, code_bytes, data_bytes)
    # 有些原厂脚本把整个剩余区交给 _sbrk，有些只定义起点。单核统一在 BSS 后划独立区间。
    text = one(text, r"PROVIDE\s*\(\s*_end\s*=\s*_ebss\s*\)\s*;", "")
    text = one(text, r"PROVIDE\s*\(\s*end\s*=\s*\.\s*\)\s*;", "")
    if "_heap_end" in masked:
        text = one(text, r"PROVIDE\s*\(\s*_heap_end\s*=\s*\.\s*\)\s*;", "")
    return text + f"""
/* ThreadX */
_end = ALIGN(_ebss, 16);
end = _end;
_heap_end = _end + {reserve};
__tx_free_memory_start = _heap_end;
__tx_free_memory_end = _susrstack;
ASSERT(_ebss <= _end && _end <= _heap_end, "bad libc heap")
ASSERT(_start == 0, "bad reset address")
ASSERT(_eusrstack == 0x{end:08x} && (_eusrstack % 16) == 0, "bad stack top")
ASSERT(_eusrstack - _susrstack == {boot}, "bad startup stack size")
ASSERT(__tx_free_memory_start <= __tx_free_memory_end, "ThreadX RAM overlaps startup stack")
ASSERT((_sbss % 4) == 0 && (_ebss % 4) == 0, "unaligned bss")
ASSERT((_data_lma % 4) == 0 && (_data_vma % 4) == 0 && (_edata % 4) == 0, "unaligned data")
{user_asserts}"""


def system_source(text, hw):
    """@brief 选用例程中已有的内部时钟设置，避免假定用户板安装了与评估板相同的晶振。"""
    clock = hw["clock"]
    if clock == "reset":
        value = "/* HSI */"
    else:
        options = re.findall(rf"(?m)^[ \t]*(?://[ \t]*)?#define\s+{clock}\s+(\w+)", text)
        require(len(options) == 1, f"时钟配置 {clock} 不唯一")
        value = f"#define {clock} {options[0]}"
    return one(text, r"^[ \t]*#define[ \t]+SYSCLK_\w+[ \t]+[^\n]+", value)


def timer_header(board, hw, number):
    """@brief C 和汇编共用定时器、IRQ、核级权限能力与实例名。编译器直接覆盖宏时也检查合法性。"""
    modes = routes(board)
    choose = parse_timer(board, number)
    caps = user_caps(board)
    config = [
        "/** SPDX-License-Identifier: Apache-2.0",
        " * @file wch_device.h",
        " * @brief 由芯片清单生成的时钟、向量与特权能力配置。",
        " * @details WCH_TIM 默认为 WCH_TIM_SYSTICK（255），即使用内核 SysTick 作为 RTOS 时基；",
        " *          也可在 CMake 通过 -DWCH_TIM=<硬件定时器编号> 切回 TIM/TMR。",
        " * @warning 使用 SysTick 作为 RTOS 时基时，严禁在内核启动后调用原厂 SDK 的 SysTick 延时函数",
        " *          （Delay_Init / Delay_Us / Delay_Ms，CH569 另含 mDelayuS / mDelaymS），",
        " *          否则会改写 SysTick 寄存器导致 RTOS 节拍停振或异常；任务内延时请使用 tx_thread_sleep()。",
        " */",
        "#pragma once",
        f'#define WCH_CHIP_HEADER "{hw["header"]}.h"',
        f'#define WCH_SDK_{board.sdk} 1',
        f'#define WCH_BUS_{hw["bus"]} 1',
        f'#define WCH_TIMER_HZ {hw["mhz"] * 1000000}u',
        f'#define WCH_CLOCK_SOURCE {hw["clock"]}',
        f'#define WCH_TIM_SYSTICK {SYSTICK_ID}',
        f'#define WCH_CORE_PMP_REGIONS {caps["pmp_regions"]}',
        f'#define WCH_CORE_HAS_INTSYSCR_LOCK {1 if caps["intsyscr_lock"] else 0}',
        f'#define WCH_CORE_GINTENR_GATE {caps["gintenr_gate"]}',
        f'#define WCH_CORE_PMP_VECTOR_X {1 if caps["vector_pmp_bytes"] else 0}',
        '#ifndef WCH_TIM',
        f'#define WCH_TIM {choose}',
        '#endif',
    ]
    for i, (n, (irq, stem)) in enumerate(modes.items()):
        config.extend([f"#{'elif' if i else 'if'} WCH_TIM == {n}", f"#define WCH_IRQ_NUMBER {irq}",
                       f"#define WCH_IRQ_NAME {stem}_IRQn", f"#define WCH_IRQ_HANDLER {handler(stem)}"])
        if stem == "SysTick":
            config.append("#define WCH_SYSTICK 1")
            if board.sdk == "V103":
                config.append("#define WCH_SYSTICK_V103 1")
            elif board.sdk in {"CH569", "CH573"}:
                config.append("#define WCH_SYSTICK_CNTFG 1")
            else:
                config.append("#define WCH_SYSTICK_SR 1")
        elif hw["bus"] == "TMR":
            timer = "TMR" if board.sdk == "CH572" else f"TMR{n}"
            for bits, suffix in [(8, "CTRL_MOD"), (8, "INTER_EN"), (8, "INT_FLAG"), (32, "CNT_END")]:
                config.append(f"#define WCH_{suffix} R{bits}_{timer}_{suffix}")
        else:
            bus = hw["bus"] + ("2" if n == 1 else "1")
            reload = "ATRLR_TIM4" if n == 4 and board.sdk in {"L103", "V205", "X315"} else "ATRLR"
            config.extend([f'#define WCH_RCC_HEADER "{hw["header"]}_rcc.h"', f"#define WCH_TIMER TIM{n}",
                           f"#define WCH_RELOAD WCH_TIMER->{reload}", f"#define WCH_ENABLE RCC_{bus}Periph_TIM{n}",
                           f"#define WCH_CLOCK_REG RCC->{bus}PCENR"])
    config.extend(["#else", '#error "Unsupported WCH_TIM"', "#endif", ""])
    return "\n".join(config)

def generate(board, out, timer, integer, heap=0, *, user_mode=False, pmp=False,
             code_size="auto", data_size="auto"):
    """@brief 核对原厂输入，并为 CMake、MRS3 产出相同的汇编、链接脚本和配置头。"""
    require(board.series == "single", "此工具只准备单核镜像")
    _, code_bytes, data_bytes = validate_user_options(board, user_mode, pmp, code_size, data_size)
    out = out.resolve()
    require(not any(out.is_relative_to((ROOT / folder).resolve()) for folder in ("third_party", ".cache")),
            "生成目录不能覆盖原厂源码或下载缓存")
    lock = board.lock
    package = ROOT / ".cache" / (lock["WCH_LABEL"] + ".zip")
    digest = hashlib.sha256()
    with package.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
        require(digest.hexdigest() == lock["WCH_SHA"], f"原厂包摘要不符 {package}")
        with zipfile.ZipFile(source) as archive:
            prepare_inputs(board, out, timer, integer, package, archive, heap,
                           user_mode=user_mode, pmp=pmp, code_bytes=code_bytes, data_bytes=data_bytes)


def prepare_inputs(board, out, timer, integer, package, archive, heap, *,
                   user_mode=False, pmp=False, code_bytes=0, data_bytes=0):
    """@brief 使用已校验摘要的同一文件句柄核对启动、驱动和头文件，再登记增量构建依赖。"""
    hw = DEVICES[board.sdk]
    march, mabi = abi(board, integer)
    evt = board.evt
    src = evt if board.sdk in {"CH564", "CH581"} else evt / "SRC"
    vendor = ROOT / "third_party" / board.lock["WCH_LABEL"]
    inputs = [package]
    out.mkdir(parents=True, exist_ok=True)

    def write(name, data):
        dest = out / name
        require(dest.resolve().parent == out and not dest.is_symlink(), f"生成路径异常 {dest}")
        if not dest.is_file() or dest.read_bytes() != data:
            # 即使旧文件为硬链接，也不能原地改写其他位置的文件。
            with tempfile.NamedTemporaryFile(dir=out, delete=False) as tmp:
                tmp.write(data)
            try:
                Path(tmp.name).replace(dest)
            finally:
                Path(tmp.name).unlink(missing_ok=True)

    def checked(path):
        """@brief 原样校验输入。按字节保留原厂文件可能使用的 GBK 和 UTF-8 注释。"""
        raw = path.read_bytes()
        inputs.append(path)
        require(raw == archive.read(path.relative_to(vendor).as_posix()), f"原厂文件已改动 {path}")
        return raw.decode("latin1").replace("\r\n", "\n").replace("\r", "\n")

    write("wch_device.h", timer_header(board, hw, timer).encode("utf8"))
    write("startup.S", reset_source(board, checked(src / "Startup" / startup(board)), integer,
                                    user_mode=user_mode).encode("latin1"))
    # 原厂注释保留原字节，新增链接断言只使用 ASCII。
    script = link_source(board, checked(src / "Ld/Link.ld"), heap,
                         user_mode=user_mode, pmp=pmp, code_bytes=code_bytes, data_bytes=data_bytes)
    write("Link.ld", script.encode("latin1"))
    support = []
    if board.sdk in WIRELESS:
        inc = [src / "RVMSIS", src / "StdPeriphDriver/inc"]
        clock = src / "StdPeriphDriver" / (hw["header"].replace("common", "sys") + ".c")
        original = checked(clock)
        if board.sdk == "CH572":
            support.append(src / "StdPeriphDriver/CH57x_clk.c")
            checked(support[0])
        if board.sdk == "CH573":
            require('section(".highcode")' in original and ".highcode.*" in script, "CH573 RAM 函数变动")
            clock_body = re.sub(r'section\("\.highcode"\)',
                                lambda m: f'section(".highcode.wch{m.start()}")', original)
        else:
            # 原厂把复位、Flash 操作和调频放进同一输入段。保留每个函数的 RAM 属性，
            # 分成可独立回收的子段，避免仅用时钟就引入整个 ISP 库。
            common = checked(inc[1] / (hw["header"] + ".h"))
            match = re.search(r'^#define\s+__HIGH_CODE\s+(__attribute__\(\(section\("\.highcode"\).+)$',
                              common, re.M)
            require(match and ".highcode.*" in script and "__HIGH_CODE" in original, "highcode 约定变动")
            clock_body = re.sub(r"^__HIGH_CODE[ \t]*$",
                                lambda m: match[1].replace(".highcode", f".highcode.wch{m.start()}"),
                                original, flags=re.M)
        write("clock.c", clock_body.encode("latin1"))
        clock = out / "clock.c"
    elif board.sdk == "CH569":
        inc = [src / "RVMSIS", src / "Peripheral/inc"]
        clock = src / "Peripheral/src/CH56x_clk.c"
        checked(clock)
    else:
        user = evt / ("User" if board.sdk == "CH564" else "GPIO/GPIO_Toggle/User")
        inc = [src / "Core", src / "Peripheral/inc", src / "Debug", user]
        if board.sdk == "CH564":
            inc.append(src / "Flashlib")
            support.append(src / "Debug/debug.c")
            checked(support[0])
            checked(src / "Flashlib/libISP564.a")
        system = user / ("system_" + hw["header"] + ".c")
        clock_body = system_source(checked(system), hw)
        write("clock.c", clock_body.encode("latin1"))
        for tag, marker in [("gpio", "GPIO_IPD_Unused"), ("rcc", "RCC_"), ("pwr", "ISINK_ADJ")]:
            if marker in clock_body:
                driver = src / "Peripheral/src" / f"{hw['header']}_{tag}.c"
                checked(driver)
                support.append(driver)
        clock = out / "clock.c"
    # 时钟代码还会间接包含 SFR、conf 和调试头。按压缩包枚举，漏解压或混入别的版本都要报错。
    names = archive.namelist()
    for folder in inc:
        prefix = folder.relative_to(vendor).as_posix() + "/"
        expected = {name[len(prefix):] for name in names if name.startswith(prefix) and
                    "/" not in name[len(prefix):] and name.lower().endswith(".h")}
        current = {p.name for p in folder.iterdir() if p.suffix.lower() == ".h"}
        require(expected == current, f"{folder} 原厂头文件清单不一致 {expected ^ current}")
        for name in sorted(expected):
            if folder / name not in inputs:
                checked(folder / name)
    variables = dict(WCH_MARCH=march, WCH_MABI=mabi, WCH_RAM_KB=board.ram, WCH_PART=board.define,
                     WCH_CLOCK=";".join(p.as_posix() for p in [clock, *support]),
                     WCH_INCLUDES=";".join(p.as_posix() for p in inc),
                     WCH_VENDOR_FILES=";".join(p.as_posix() for p in inputs))
    cmake = ["# SPDX-License-Identifier: Apache-2.0", "## @file device.cmake", "# @brief 本次单核构建的输入。"]
    cmake.extend(f'set({k} [==[{value}]==])' for k, value in variables.items())
    write("device.cmake", ("\n".join(cmake) + "\n").encode("utf8"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target")
    parser.add_argument("output", type=Path)
    parser.add_argument("timer")
    parser.add_argument("integer", choices=["0", "1"])
    parser.add_argument("--heap", type=int, default=0)
    parser.add_argument("--user-mode", action="store_true")
    parser.add_argument("--pmp", action="store_true")
    parser.add_argument("--user-code-size", default="auto")
    parser.add_argument("--user-data-size", default="auto")
    args = parser.parse_args()
    generate(select(args.target), args.output.resolve(), args.timer, args.integer == "1", args.heap,
             user_mode=args.user_mode, pmp=args.pmp,
             code_size=args.user_code_size, data_size=args.user_data_size)
