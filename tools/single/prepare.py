# SPDX-License-Identifier: Apache-2.0
"""@file prepare.py
@brief 按单核料号选择 ABI、内存与时基，从锁定的原厂文件生成构建输入。只写构建目录。
"""
import argparse
from bisect import bisect_left
import json
from pathlib import Path
import re
import sys
import tempfile

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from fetch import filex_sources, levelx_sources, verified_zip
from target import ROOT, abi, require, select

DEVICES = json.loads((ROOT / "soc/common/devices.json").read_bytes())["devices"]
# 只供 CH32V307RC 的存储示例选择。HSI 直连或经 PLL ×12，不依赖板载晶振。
STORAGE_CLOCKS = {8: "SYSCLK_FREQ_HSI", 96: "SYSCLK_FREQ_96MHz_HSI"}
# 青稞 RV32I 支持 U 态的内核；V2A/V2C（RV32E）与 V3A 仅支持 M 态；V4J（CH564）暂标记 TBD。
V3_USER = {"V3B", "V3C", "V3F", "V3V"}
V4_USER = {"V4A", "V4B", "V4C", "V4F"}
# 硬件实现 4 区域 PMP 的内核；V4B 与 V3B 按原厂手册均为 0 区域，不支持硬件 PMP。
PMP_CORES = {"V3C", "V3F", "V3V", "V4A", "V4C", "V4F"}
# 0xBC0 (CORECFGR) bit5 关闭 U 态 0x800 (gintenr) 映射的极性：
# - 青稞 V3 新代（同 H417 V3F）：bit5=0 关闭映射（清零）
# - 青稞 V4（经 CH32V307VCT6 V4F 实板实测确认）：bit5=1 关闭映射（置位）
GINTENR_GATE = dict.fromkeys(V3_USER, 1) | dict.fromkeys(V4_USER, 2)
WIRELESS = {"CH572", "CH573", "CH581", "CH583", "CH585", "CH587", "CH592", "CH595"}
RAM_VECTOR = WIRELESS - {"CH595"}
# SysTick 时基统一使用 255，避免与 CH5xx 的 TMR0（编号 0）冲突。
SYSTICK_ID = 255


def parse_region_size(value, default, minimum, maximum, label):
    """@brief 解析用户区大小（auto 或二次幂字节数），用于 Flash 代码区与 SRAM 数据区。"""
    text = str(value).strip().lower()
    if text == "auto":
        return default
    try:
        size = int(text, 0)
    except ValueError:
        size = -1
    require(minimum <= size <= maximum and not (size & (size - 1)),
            f"{label} 必须是 auto 或 [{minimum}, {maximum}] 内的 2 的幂次字节数，收到 {value!r}")
    return size


def user_caps(board):
    """@brief 返回单核芯片的 M/U 权限、PMP 区域数、CSR 锁位及默认用户区尺寸。"""
    vec_bytes = 256 if board.sdk in RAM_VECTOR else 1024
    # RAM 容量以 KiB 计，按包含上界的区间选择用户数据区字节数。
    data_bytes = (1024, 2048, 4096, 8192)[bisect_left((12, 20, 32), board.ram)]
    return {
        "tbd": board.core == "V4J",
        "user_mode": board.core in V3_USER or board.core in V4_USER,
        "pmp_regions": 4 if board.core in PMP_CORES else 0,
        # INTSYSCR 的 bit31 仅 V3 新代内核可锁定，V4 保留只读 0。
        "intsyscr_lock": board.core in V3_USER,
        "gintenr_gate": GINTENR_GATE.get(board.core, 0),
        # V3F 响应 U 态中断时需要 PMP 取指区，V4F 经 V307 实测无需开放。
        "vector_pmp_bytes": vec_bytes if board.core == "V3F" else 0,
        "code_default": 2048 if board.flash <= 32 else 4096,
        "data_default": data_bytes,
    }


def memory(board):
    """@brief 返回可用 Flash 上界、普通 RAM 首尾和启动栈大小。区间均为左闭右开。"""
    origin = 0x20003800 if board.sdk == "CH573" else 0x20000000
    start = origin + (1024 if board.sdk == "V407" else 0)
    # 首次调度后中断使用独立栈。32 KiB 及以下保留 1 KiB 启动栈，余下空间留给线程。
    boot = 320 if board.ram == 2 else 512 if board.ram <= 8 else 1024 if board.ram <= 32 else 2048
    return board.flash * 1024, start, origin + board.ram * 1024, boot


def validate_user_options(board, user_mode, pmp, code_size, data_size):
    """@brief 为链接脚本核对 M/U 能力、用户区默认值和容量上限。"""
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


def routes(board):
    """@brief 返回时基编号到 (IRQ、处理函数前缀) 的映射。全系列开放 SysTick，并保留已核对的硬件定时器。"""
    hw = DEVICES[board.sdk]
    mapping = {SYSTICK_ID: (12, "SysTick")}
    if board.name == "ch571k":
        return mapping
    for key, irq in hw["timers"].items():
        number = int(key)
        # CH32V307DS0 表 1-1-1。V303 的 128 KiB 版只有 TIM1 和 TIM2～4。
        if board.name in {"ch32v303cbt6", "ch32v303rbt6"} and number > 4:
            continue
        # CH32V103DS0 第 2 页。C6T6 只有两个通用定时器，不能照搬 C8/R8 的 TIM4。
        if board.name == "ch32v103c6t6" and number == 4:
            continue
        if board.name in {"ch592d", "ch595d"} and number > 1:
            continue
        if board.name in {"ch571d", "ch591d", "ch596d"} and number > 2:
            continue
        if board.sdk == "CH572":
            stem = "TMR"
        elif hw["bus"] == "TMR":
            stem = ("TIM" if board.sdk == "CH564" else "TMR") + key
        else:
            update = number == 1 or (number == 2 and board.sdk in {"X035", "CH643"})
            stem = "TIM" + key + ("_UP" if update else "")
        mapping[number] = (irq, stem)
    return mapping


def parse_timer(board, value, *, modes=None):
    """@brief 解析 WCH_TIM（auto、systick、255 或硬件定时器编号）并校验该型号是否支持。"""
    modes = modes if modes is not None else routes(board)
    text = str(value).strip().lower()
    if text in ("auto", "systick"):
        return SYSTICK_ID
    for number in modes:
        if str(number) == text:
            return number
    hw_timers = sorted(k for k in modes if k != SYSTICK_ID)
    hint = f"systick 或 {hw_timers}" if hw_timers else "systick"
    raise ValueError(f"{board.name} 只支持 WCH_TIM={hint}")


def handler(stem):
    """@brief SysTick 属于异常表，其余为外设向量。"""
    return stem + ("_Handler" if stem == "SysTick" else "_IRQHandler")


def vector(board):
    """@brief V3A 用跳转表，部分新核从零地址直接查表，其余用独立向量段。"""
    base = "_start" if board.sdk in {"M030", "V003", "V006", "V205", "V407", "X315", "CH641"} else "_vector_base"
    return base, 1 if board.core == "V3A" else 3


def startup(board):
    """@brief 选择 EVT 文件名，保留大小写以支持区分大小写的文件系统。"""
    if board.sdk == "CH564":
        return "startup_ch564_ram_64k.S"
    if board.sdk in {"V307", "V20X"}:
        return "startup_" + board.define[:5].lower() + board.define[5:] + ".S"
    if board.sdk == "CH569":
        return "startup_CH56x.S"
    stem = board.sdk if board.sdk in WIRELESS else DEVICES[board.sdk]["header"]
    return f"startup_{stem}.S"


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
    return text[:hit.start()] + replacement(hit) + text[hit.end():]


def reset_source(board, text, integer, user_mode=False, usbx=False):
    """@brief 保留原厂分段搬运、缓存和时钟顺序。MIE/MPIE 都留给首次调度打开。"""
    base, mode = vector(board)
    instructions = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    require(re.search(rf"la\s+t0,\s*{base}\s+ori\s+t0,\s*t0,\s*{mode}\s+csrw\s+mtvec", instructions),
            f"{board.name} 的 mtvec 约定已变化")
    text = one(text, r"^handle_reset:[ \t]*$", "handle_reset:\n    csrci mstatus, 8")
    status = "0x1800" if integer else "0x7800"
    setup = f"li t0, {status}\n    csrw mstatus, t0"
    if board.core == "V3A":
        # V3A 没有 INTSYSCR，改用 PFIC->CFGR 写 KEY1|3 关闭硬件压栈和嵌套。
        require("0x804" not in text, "V3A 不应访问 INTSYSCR")
        setup += "\n    li t0, 0xe000e048\n    li t1, 0xfa050003\n    sw t1, 0(t0)"
    else:
        # 混合态复位时确立 M 态 mscratch == 0 约定。
        clear = "csrw 0x804, zero" + ("\n    csrw mscratch, zero" if user_mode else "")
        text = one(text, r"li\s+t0,\s*0x0?[37bB]\s+csrw\s+0x804,\s*t0", clear)
        if usbx and board.sdk == "CH585":
            # 与 CH585EVT-1.9 的 RTOS 启动配置一致。仅清 0x804 时，USB 与 TMR2
            # 同时到达可能使空闲帧保存的 mepc 为 0，返回时跳到 Flash 入口。
            text = one(text, r"li\s+t0,\s*0x1\s+csrw\s+0xbc1,\s*t0", "csrw 0xbc1, zero")
    weak = set(re.findall(r"\.weak\s+(\w+)", instructions))
    required = {handler(stem) for _, stem in routes(board).values()}
    if user_mode:
        required.update(("NMI_Handler", "HardFault_Handler", "Ecall_M_Mode_Handler",
                         "Ecall_U_Mode_Handler", "Break_Point_Handler"))
    require(required <= weak, f"{board.name} 缺少弱向量 {sorted(required - weak)}")
    return one(text, r"li\s+t0,\s*0x(?:88|1880|1888|6088|688)\s+csrw?s?\s+mstatus,\s*t0", setup)


def apply_user_sections(board, text, caps, pmp, code_bytes, data_bytes):
    """@brief 在 Flash 划出 U 代码区、在 SRAM .bss (NOLOAD) 划出 U 数据区；有 PMP 时按 NAPOT 对齐。"""
    # GCC 为自定义栈段标注 PROGBITS。显式声明 NOLOAD，避免把整块零值用户栈写入 Flash BIN。
    text = one_uncommented(text, r"^[ \t]*\.bss[ \t]*:", lambda m: m.group(0)[:-1] + " (NOLOAD) :")
    # PMP 的段起点由链接器按 NAPOT 大小对齐。关闭 PMP 时仅对齐段内的位置计数器。
    code_align = f" ALIGN({code_bytes})" if pmp else ""
    code_start = "" if pmp else "        . = ALIGN(4);\n"
    code_end = f"__wch_user_code_start + {code_bytes}" if pmp else "ALIGN(4)"
    data_end = f"__wch_user_data_start + {data_bytes}" if pmp else "ALIGN(16)"
    code_section = f"""
    .wch_user_code :{code_align}
    {{
{code_start}        __wch_user_code_start = .;
        KEEP(*(.wch_user.text .wch_user.text.* .wch_user.rodata .wch_user.rodata.*))
        __wch_user_code_used = .;
        . = {code_end};
        __wch_user_code_end = .;
    }} >FLASH AT>FLASH
"""
    data_section = f"""        . = ALIGN({data_bytes if pmp else 16});
        __wch_user_data_start = .;
        KEEP(*(.wch_user.bss .wch_user.bss.*))
        __wch_user_data_used = .;
        . = {data_end};
        __wch_user_data_end = .;
"""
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
            # 向量可能嵌在 .init，或由启动代码搬到 RAM。仅锚点和起点不同。
            anchor = r"\*\(\.vector\);"
            start = "_sinit"
            if board.sdk in {"X315", "V407"}:
                anchor = r"KEEP\s*\(\s*\*\s*\(\s*SORT_NONE\s*\(\s*\.init\s*\)\s*\)\s*\)"
            elif board.sdk in RAM_VECTOR or board.sdk == "CH595":
                start = "."
            text = one_uncommented(text, anchor, lambda m: f"""__wch_vectors_start = {start};
        {m.group(0)}
        __wch_vectors_used = .;
        . = __wch_vectors_start + {vec_bytes};
        __wch_vectors_end = .;""")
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


def link_source(board, text, heap=0, *, user_mode=False, pmp=False, code_bytes=0, data_bytes=0, caps=None):
    """@brief 只调整已启用的分区和启动栈。CH573 的 JAL 指令必须能跳到 RAM 中的处理函数。"""
    flash, begin, end, boot = memory(board)
    reserve = (heap + 15) & ~15
    require(0 <= heap and reserve < end - begin - boot, f"{board.name}: Invalid WCH_LIBC_HEAP_SIZE")
    # 保留原厂注释（其中常有多组备用 MEMORY），用等长遮罩定位生效的声明。
    masked = re.sub(r"/\*.*?\*/", lambda m: " " * len(m[0]), text, flags=re.S)
    for name, start, size in [("FLASH", 0, flash), ("RAM", begin, end - begin)]:
        pattern = (rf"\b{name}\s*\(\w+\)\s*:\s*ORIGIN\s*=\s*0x[\da-fA-F]+(?:\s*\+\s*\d+)?\s*,"
                   r"\s*LENGTH\s*=\s*\d+K(?:\s*-\s*\d+K)?")
        text = one_uncommented(text, pattern, lambda m: text[m.start():m.end()].split(":", 1)[0] +
                               f": ORIGIN = 0x{start:08x}, LENGTH = {size // 1024}K")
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
        text, user_asserts = apply_user_sections(board, text, caps or user_caps(board), pmp, code_bytes, data_bytes)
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
    """@brief 选用例程中已有的时钟配置，默认使用内部时钟。"""
    clock = hw["clock"]
    if clock == "reset":
        value = "/* HSI */"
    else:
        options = re.findall(rf"(?m)^[ \t]*(?://[ \t]*)?#define\s+{clock}\s+(\w+)", text)
        require(len(options) == 1, f"时钟配置 {clock} 不唯一")
        value = f"#define {clock} {options[0]}"
    return one(text, r"^[ \t]*#define[ \t]+SYSCLK_\w+[ \t]+[^\n]+", value)


def ch564c_usb_clock(text):
    """@brief CH564C 没有以太网 PHY，USB PLL 直接使用 20 MHz 外部晶振。"""
    # CH564MRS-1.0.0 默认 25 MHz。只修改已校验的构建副本，保留原厂 PLL 启动次序和延时。
    text = one(text, r'^#include "ch564.h"$',
               '#include "ch564.h"\n#undef HSE_VALUE\n#define HSE_VALUE 20000000u')
    text = one(text, r"^\s*/\* Close ETH PHY \*/[\s\S]+?RCC_SlpWakeCtrl\( RB_SLP_ETH_PWR_DN , ENABLE \);",
               "\n\tDelay_Us( HSI_STARTUP_TIME );")
    return one(text, r"RCC_SlpWakeCtrl\(RB_SLP_ETH_PWR_DN, DISABLE\);\s+"
               r"RCC_SET_PLL_SYS_OUT_DIV\(0x3\);\s+USB_PLL_SOURCE_SELECT\(USB_PLL_SOURCE_ETH_PLL_OUT\);",
               "RCC_SET_PLL_SYS_OUT_DIV(0x3);\n\tUSB_PLL_SOURCE_SELECT(USB_PLL_SOURCE_HSE);")


def timer_header(board, hw, number, *, caps=None):
    """@brief C 和汇编共用定时器、IRQ、核级权限能力与实例名。编译器直接覆盖宏时也检查合法性。"""
    modes = routes(board)
    choose = parse_timer(board, number, modes=modes)
    caps = caps or user_caps(board)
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
            for bits, suffix in [(8, "CTRL_MOD"), (8, "INTER_EN"), (8, "INT_FLAG"),
                                 (32, "CNT_END"), (32, "COUNT")]:
                config.append(f"#define WCH_{suffix} R{bits}_{timer}_{suffix}")
        else:
            bus = hw["bus"] + ("2" if n == 1 else "1")
            suffix = "_TIM4" if n == 4 and board.sdk in {"L103", "V205", "X315"} else ""
            config.extend([f'#define WCH_RCC_HEADER "{hw["header"]}_rcc.h"', f"#define WCH_TIMER TIM{n}",
                           f"#define WCH_RELOAD WCH_TIMER->ATRLR{suffix}", f"#define WCH_COUNT WCH_TIMER->CNT{suffix}",
                           f"#define WCH_ENABLE RCC_{bus}Periph_TIM{n}",
                           f"#define WCH_CLOCK_REG RCC->{bus}PCENR"])
    config.extend(["#else", '#error "Unsupported WCH_TIM"', "#endif", ""])
    return "\n".join(config)


def generate(board, out, timer, integer, heap=0, *, user_mode=False, pmp=False,
             code_size="auto", data_size="auto", netx=False, usbx=False, levelx=False, storage_mhz=None):
    """@brief 核对原厂输入，并为 CMake、MRS3 产出相同的汇编、链接脚本和配置头。"""
    require(board.series == "single", "此工具只准备单核镜像")
    regions = validate_user_options(board, user_mode, pmp, code_size, data_size)
    out = out.resolve()
    require(not any(out.is_relative_to((ROOT / folder).resolve()) for folder in ("third_party", ".cache")),
            "生成目录不能覆盖原厂源码或下载缓存")
    lock = board.lock
    package = ROOT / ".cache" / (lock["WCH_LABEL"] + ".zip")
    with verified_zip(package, lock["WCH_SHA"]) as archive:
        prepare_inputs(board, out, timer, integer, package, archive, heap, user_mode, pmp, regions,
                       netx, usbx, levelx, storage_mhz)


def prepare_inputs(board, out, timer, integer, package, archive, heap, user_mode, pmp, regions,
                   netx=False, usbx=False, levelx=False, storage_mhz=None):
    """@brief 使用已校验摘要的同一文件句柄核对启动、驱动和头文件，再登记增量构建依赖。"""
    caps, code_bytes, data_bytes = regions
    hw = DEVICES[board.sdk]
    require(sum((netx, usbx, levelx)) <= 1, "单核镜像只能选择一个示例")
    require(levelx or storage_mhz is None, "--storage-mhz 只用于 LevelX")
    if netx:
        require(board.name in ("ch32v307vct6", "ch32v317wcu6") and not user_mode,
                "NetX Duo 示例仅支持 CH32V307VCT6 和 CH32V317WCU6 纯 M 态")
        # 与 CH32V307EVT 的 MAC_RAW 示例一致，8 MHz 外部晶振同时供系统 PLL 和 PHY 的 PLL3 使用。
        hw = dict(hw, clock="SYSCLK_FREQ_96MHz_HSE", mhz=96)
    elif usbx:
        require(board.iso_ports and not user_mode, f"{board.name} 未登记 USBX 设备口或未选纯 M 态")
        if board.sdk in ("CH585", "CH592"):
            require(parse_timer(board, timer) != 2, f"{board.name} USBX 独占 TMR2")
        elif board.sdk == "X315":
            require(parse_timer(board, timer) != 2, "CH32X315 USBHS 独占 TIM2，请选 SysTick、TIM3 或 TIM4")
        hw = dict(hw, clock=board.usb_profile["clock"], mhz=board.usb_profile["mhz"])
    elif levelx:
        require(board.name == "ch32v307rct6" and not user_mode, "LevelX 示例仅支持 CH32V307RCT6 纯 M 态")
        mhz = 96 if storage_mhz is None else storage_mhz
        require(type(mhz) is int and mhz in STORAGE_CLOCKS, "存储示例仅支持 HSI 8 MHz 或 HSI 倍频至 96 MHz")
        # 使用同一份局部配置生成 clock.c 和节拍头，保留 V307 系列的通用时钟。
        hw = dict(hw, clock=STORAGE_CLOCKS[mhz], mhz=mhz)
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

    write("wch_device.h", timer_header(board, hw, timer, caps=caps).encode("utf8"))
    write("startup.S", reset_source(board, checked(src / "Startup" / startup(board)), integer,
                                    user_mode=user_mode, usbx=usbx).encode("latin1"))
    # 原厂注释保留原字节，新增链接断言只使用 ASCII。
    script = link_source(board, checked(src / "Ld/Link.ld"), heap,
                         user_mode=user_mode, pmp=pmp, code_bytes=code_bytes, data_bytes=data_bytes, caps=caps)
    if usbx and board.sdk == "CH569":
        # EVT 的 RAMX 已预留 32 KiB。独立 NOLOAD 段不占镜像，也不改变原厂 .DMADATA 的装载地址。
        require("RAMX (xrw) : ORIGIN = 0x20020000, LENGTH = 32K" in script,
                "CH569 的 RAMX 分区已变化")
        script += """
SECTIONS { .usb_dma (NOLOAD) : ALIGN(16) { *(.usb_dma .usb_dma.*) } >RAMX }
ASSERT(SIZEOF(.usb_dma) > 0, "missing USBHS DMA buffers")
"""
    if usbx and board.sdk == "CH592":
        # CH592F 每 64 B 都要重装 USBFS DMA。把中断和收发线程交接时常用的代码放入
        # EVT 启动时搬到 SRAM 的 .highcode 段。各向量用 j 跳到 wch_irq_entry，需同段放置。
        hot = """
        *(.text.wch_context .text.SysTick_Handler .text.*_IRQHandler)
        *(.text.wch_irq_dispatch .text.wch_dispatch .text.idle)
        *(.text.wch_usbfs_isr .text.wch_usbfs_gap_* .text.pause_endpoint)
        *(.text._tx_thread_system_suspend .text._tx_thread_system_resume)
        *(.text._tx_semaphore_get .text._tx_semaphore_put)
        *(.text._txe_semaphore_get .text._txe_semaphore_put)
        *(.text._ux_device_stack_transfer_request .text.dispatch)
        *(.text._ux_device_class_cdc_acm_read .text._ux_device_class_cdc_acm_write)"""
        script = one_uncommented(script, r"\*\(\.highcode\.\*\);", lambda m: m[0] + hot)
        handlers = ["wch_irq_entry", "USB_IRQHandler", "wch_usbfs_isr"]
        if board.name != "ch592d":
            handlers.append("TMR2_IRQHandler")
        for symbol in handlers:
            script += (f"ASSERT({symbol} >= _highcode_vma_start && {symbol} < _highcode_vma_end, "
                       f'"{symbol} must run from SRAM")\n')
    write("Link.ld", script.encode("latin1"))
    support = []
    clock_body = None
    if board.sdk in WIRELESS:
        inc = [src / "RVMSIS", src / "StdPeriphDriver/inc"]
        original = checked(src / "StdPeriphDriver" / (hw["header"].replace("common", "sys") + ".c"))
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
        if usbx and board.name == "ch564c":
            clock_body = ch564c_usb_clock(clock_body)
        markers = {"gpio": "GPIO_IPD_Unused", "rcc": "RCC_", "pwr": "ISINK_ADJ"}
        drivers = [tag for tag, marker in markers.items() if marker in clock_body]
        if netx:
            drivers.extend(["rcc", "eth", "gpio" if board.soc == "ch32v317" else "dbgmcu"])
        elif usbx:
            drivers.append("rcc")
            if board.sdk in ("L103", "X035", "CH643", "V20X", "V103"):
                drivers.append("gpio")
        elif levelx:
            # 内部 Flash 驱动由 CMake 按介质选择编译，这里只核对原厂输入。
            checked(src / "Peripheral/src" / f"{hw['header']}_flash.c")
        for tag in dict.fromkeys(drivers):
            driver = src / "Peripheral/src" / f"{hw['header']}_{tag}.c"
            checked(driver)
            support.append(driver)
    if clock_body is not None:
        write("clock.c", clock_body.encode("latin1"))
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
    variables = dict(WCH_MARCH=march, WCH_MABI=mabi, WCH_RAM_KB=board.ram, WCH_FLASH_KB=board.flash,
                     WCH_PART=board.define,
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
    component = parser.add_mutually_exclusive_group()
    component.add_argument("--filex", action="store_true")
    component.add_argument("--levelx", action="store_true")
    component.add_argument("--netx", action="store_true")
    component.add_argument("--usbx", action="store_true")
    parser.add_argument("--storage-mhz", type=int, choices=tuple(STORAGE_CLOCKS))
    parser.add_argument("--pmp", action="store_true")
    parser.add_argument("--user-code-size", default="auto")
    parser.add_argument("--user-data-size", default="auto")
    args = parser.parse_args()
    if args.filex or args.levelx:
        filex_sources()
    if args.levelx:
        levelx_sources()
    generate(select(args.target), args.output.resolve(), args.timer, args.integer == "1", args.heap,
             user_mode=args.user_mode, pmp=args.pmp,
             code_size=args.user_code_size, data_size=args.user_data_size, netx=args.netx, usbx=args.usbx,
             levelx=args.levelx, storage_mhz=args.storage_mhz)
