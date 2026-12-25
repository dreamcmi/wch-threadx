# SPDX-License-Identifier: Apache-2.0
"""@file layout.py
@brief H417 硬件约束和镜像关系。独立核对 CMake 的输出，不从待测 ELF 推导验收值。
"""
from dataclasses import dataclass
from target import sdk_lock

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
IPC = 0xE000D020
PENDING = 0xE000E200


@dataclass(frozen=True)
class Core:
    """@brief Flash 为加载地址和最大长度。SRAM 上界不包含共享区。"""
    index: int
    flash: int
    limit: int
    ram_start: int
    ram_end: int
    clock: int


V3F = Core(0, 0, 0x10000, 0x20100000, SHARED, 0xE000F008)
V5F = Core(1, 0x10000, 0x20000, 0x200A0000, 0x20100000, 0xE000F088)
IMAGES = {"v3f": V3F, "v5f_boot": V3F, "v5f": V5F, "amp_v3f": V3F, "amp_v5f": V5F}
# 运行时采样跳过引导核，实际烧录时 V5F 单核必须带上引导。
MODES = {"v3f": ("v3f",), "v5f": ("v5f",), "amp": ("amp_v3f", "amp_v5f")}
KERNELS = tuple(image for group in MODES.values() for image in group)
BINS = {"v3f": "v3f.bin", "v5f": "v5f_pair.bin", "amp": "amp_pair.bin"}
COMBINED = {BINS["v5f"]: ("v5f_boot", "v5f"), BINS["amp"]: MODES["amp"]}
