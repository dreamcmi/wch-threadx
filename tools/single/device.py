# SPDX-License-Identifier: Apache-2.0
"""@file device.py
@brief 单核芯片的指令集、存储范围和节拍路由。生成镜像和独立检查都按目标料号查表。
"""
import json
from target import ROOT, require

TABLE = ROOT / "soc/single/devices.json"
DEVICES = json.loads(TABLE.read_bytes())["devices"]
FLOAT_CORES = {"V3F", "V4F"}
# 青稞 RV32I 支持 U 态的内核；V2A/V2C（RV32E）与 V3A 仅支持 M 态；V4J（CH564）暂标记 TBD。
USER_CORES = {"V3B", "V3C", "V3F", "V3V", "V4A", "V4B", "V4C", "V4F"}
USER_TBD_CORES = {"V4J"}
# 硬件实现 4 区域 PMP 的内核；V4B 与 V3B 按原厂手册均为 0 区域，不支持硬件 PMP。
PMP_CORES = {"V3C", "V3F", "V3V", "V4A", "V4C", "V4F"}
# 0x804 (INTSYSCR) bit31 锁定仅见于青稞 V3 新代内核（带 0xBC1）；V4 系列该位保留只读 0。
INTSYSCR_LOCK_CORES = {"V3B", "V3C", "V3F", "V3V"}
# 0xBC0 (CORECFGR) bit5 关闭 U 态 0x800 (gintenr) 映射的极性：
# - 青稞 V3 新代（同 H417 V3F）：bit5=0 关闭映射（清零）
# - 青稞 V4（经 CH32V307VCT6 V4F 实板实测确认）：bit5=1 关闭映射（置位）
GINTENR_GATE_CLEAR_CORES = {"V3B", "V3C", "V3F", "V3V"}
GINTENR_GATE_SET_CORES = {"V4A", "V4B", "V4C", "V4F"}
# U 态响应中断时硬件检查向量表取指权限的内核（需在 PMP Slot 2 开放向量表只执行区）。
# 经 CH32V307VCT6 实测 V4F 无需开放 Slot 2；V3F 与 H417 V3F 同代需要开放。
VECTOR_PMP_CORES = {"V3F"}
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
    pmp_regions = 4 if board.core in PMP_CORES else 0
    if board.core in VECTOR_PMP_CORES:
        vec_bytes = 256 if board.sdk in RAM_VECTOR else 1024
    else:
        vec_bytes = 0
    code_default = 2048 if board.flash <= 32 else 4096
    if board.ram <= 12:
        data_default = 1024
    elif board.ram <= 20:
        data_default = 2048
    elif board.ram <= 32:
        data_default = 4096
    else:
        data_default = 8192
    if board.core in GINTENR_GATE_CLEAR_CORES:
        gintenr_gate = 1  # 清零 0xBC0 bit5
    elif board.core in GINTENR_GATE_SET_CORES:
        gintenr_gate = 2  # 置位 0xBC0 bit5
    else:
        gintenr_gate = 0
    return {
        "tbd": board.core in USER_TBD_CORES,
        "user_mode": board.core in USER_CORES,
        "pmp_regions": pmp_regions,
        "intsyscr_lock": board.core in INTSYSCR_LOCK_CORES,
        "gintenr_gate": gintenr_gate,
        "vector_pmp_bytes": vec_bytes,
        "code_default": code_default,
        "data_default": data_default,
    }


def abi(board, integer):
    """@brief 只启用实际使用的 ISA。V2C 支持乘法子集，V3V 基线不启用向量。"""
    require(integer or board.core in FLOAT_CORES, f"{board.name} 不支持单精度浮点上下文，请设 WCH_INTEGER_ONLY=ON")
    if not integer:
        return "rv32imafc", "ilp32f"
    if board.rv32e:
        return ("rv32ec" if board.core == "V2A" else "rv32ec_zmmul"), "ilp32e"
    if board.core in {"V3B", "V3C"}:
        return "rv32imc", "ilp32"
    require(board.core in FLOAT_CORES | {"V3V", "V3A", "V4A", "V4B", "V4C", "V4J"},
            f"未知内核 {board.core}")
    return "rv32imac", "ilp32"


def memory(board):
    """@brief 返回可用 Flash 上界、普通 RAM 首尾和启动栈大小。区间均为左闭右开。"""
    origin = 0x20003800 if board.sdk == "CH573" else 0x20000000
    start = origin + (1024 if board.sdk == "V407" else 0)
    # 首次调度后中断使用独立栈。32 KiB 及以下保留 1 KiB 启动栈，余下空间留给线程。
    boot = 320 if board.ram == 2 else 512 if board.ram <= 8 else 1024 if board.ram <= 32 else 2048
    return board.flash * 1024, start, origin + board.ram * 1024, boot


def validate_user_options(board, user_mode, pmp, code_size, data_size):
    """@brief 生成链接脚本和校验 ELF 时共用同一套 M/U 能力检查、用户区默认值和容量上限。"""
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


def default_timer(board):
    """@brief 单核默认使用内核 SysTick 作为 RTOS 时基，释放全部硬件 TIM/TMR。"""
    _ = board
    return SYSTICK_ID


def parse_timer(board, value):
    """@brief 解析 WCH_TIM（auto、systick、255 或硬件定时器编号）并校验该型号是否支持。"""
    modes = routes(board)
    text = str(value).strip().lower()
    if text == "auto":
        return default_timer(board)
    if text == "systick":
        return SYSTICK_ID
    try:
        choose = int(text)
    except ValueError:
        choose = -1
    hw_timers = sorted(k for k in modes if k != SYSTICK_ID)
    hint = f"systick 或 {hw_timers}" if hw_timers else "systick"
    require(choose in modes and str(choose) == text, f"{board.name} 只支持 WCH_TIM={hint}")
    return choose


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
