# SPDX-License-Identifier: Apache-2.0
"""@file layout.py
@brief H417 硬件约束和镜像关系。独立核对 CMake 的输出，不从待测 ELF 推导验收值。
"""
from dataclasses import dataclass
import re
from target import require, sdk_lock

LOCK = sdk_lock("H417")
CHIP = 0x4170051D
# @brief 其他封装的 ID 取自原厂 ch32h417_gpio.c，忽略修订位 7..4。已验收板保持完整 ID。
PACKAGES = {"ch32h415reu6": 0x4150050D, "ch32h416rdu6": 0x4160050D,
            "ch32h417meu6": 0x4171050D, "ch32h417weu6": 0x4172050D}
ID_ADDRESS = 0x1FFFF704
SYSTICK_ID = 255
SYSTICK_IRQS = (12, 13)
SYSTICK_HANDLERS = ("SysTick0_Handler", "SysTick1_Handler")
IRQS = {2: 74, 3: 75, 4: 76, 5: 77, 6: 100, 7: 101}
SHARED = 0x2017F000


@dataclass(frozen=True)
class Core:
    """@brief Flash 为加载地址和最大长度。SRAM 上界不包含共享区。"""
    index: int
    flash: int
    limit: int
    ram_start: int
    ram_end: int


V3F = Core(0, 0, 0x10000, 0x20100000, SHARED)
V5F = Core(1, 0x10000, 0x20000, 0x200A0000, 0x20100000)
IMAGES = {"v3f": V3F, "v5f_boot": V3F, "v5f": V5F, "amp_v3f": V3F, "amp_v5f": V5F}
# MODES 只列运行 ThreadX 的镜像，V5F 单核烧录时还要带上引导。
MODES = {"v3f": ("v3f",), "v5f": ("v5f",), "amp": ("amp_v3f", "amp_v5f")}
KERNELS = tuple(image for group in MODES.values() for image in group)
BINS = {"v3f": "v3f.bin", "v5f": "v5f_pair.bin", "amp": "amp_pair.bin"}
COMBINED = {BINS["v5f"]: ("v5f_boot", "v5f"), BINS["amp"]: MODES["amp"]}


def tick_sources(build):
    """@brief 按 V3F、V5F 顺序读取 CMake 解析 auto 后的实际时基，拒绝混用宏或共用硬件 TIM。"""
    timers = []
    for core in ("V3F", "V5F"):
        key = f"WCH_{core}_TIM"
        values = set(re.findall(rf"(?:^|\s)-D{key}=(\S+)", build.commands))
        require(len(values) == 1, f"{key} 编译宏缺失或冲突")
        value = values.pop()
        require(value.isdecimal() and int(value) in (*IRQS, SYSTICK_ID), f"{key} 编号非法")
        if "WCH_H4_TIMERS" in build.options:
            option = build.options.get(key, "").lower()
            if option == "systick":
                option = str(SYSTICK_ID)
            require(option in ("auto", value), f"{key} 与缓存不符，请重新配置并构建")
            # 每个运行核和引导核的 C / 汇编必须看到相同的宏。公用内核库没有 Core_*。
            require(all(f"-D{key}={value}" in row["command"].split() for row in build.rows
                        if "-DCore_" in row["command"]), f"部分编译单元缺少 {key}")
        timers.append(int(value))
    require(timers[0] == SYSTICK_ID or timers[0] != timers[1], "AMP 不能共用同一个 TIM")
    if "WCH_H4_TIMERS" in build.options:
        require(build.version is not None, "缺少镜像身份版本")
        require(build.options["WCH_H4_TIMERS"] == f"{timers[0]},{timers[1]}",
                "双核时基缓存与构建清单不符，请重新配置并构建")
    return tuple(timers)


def check_combination(images, *, archive=False):
    """@brief 组包前核对两核路由。旧归档只能比对已有文件，不能据此生成下载镜像。"""
    require(len({image.timers for image in images.values()}) == 1, "H4 引导与运行镜像时基不一致")
    require(len({image.has_timers for image in images.values()}) == 1, "H4 新旧镜像不能混用")
    if not all(image.has_timers for image in images.values()):
        require(archive, "旧 H4 镜像缺少双核时基标识，请重新配置并完整构建")
        print("仅复核旧 H4 归档，无法从引导镜像确认双核时基。")
