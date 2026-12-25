# SPDX-License-Identifier: Apache-2.0
"""@file layout.py
@brief 单核目标仅有一份带 ThreadX 的应用，从 Flash 零地址启动。
"""
IMAGES = ("single",)
KERNELS = IMAGES
MODES = {"single": IMAGES}
BINS = {"single": "single.bin"}
COMBINED = {}
