# SPDX-License-Identifier: Apache-2.0
"""@file __init__.py
@brief 统一示例名称、USB 身份和工程路径，所有默认产物均位于仓库 build 下。
"""
import hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPO = ROOT.parents[1]
BUILD = REPO / "build/tests/usbx"
REPORTS = REPO / "build/board/usbx"
ECHO = REPO / "examples/USBX/Device/IsoLoopback/echo.py"
AV = BUILD / "bin/usbx-iso-media.exe"

# 对应示例目录、序列号、USBX 类、PID。相同固件在不同板上使用相同的 USB 身份。
CASES = {"loopback": ("IsoLoopback", "WCHISO001", "winusb", 0xFE32),
         "audio": ("Audio", "WCHAUD0100", "audio", 0xFE30),
         "video": ("Video", "WCHUVC0100", "video", 0xFE31)}


def check(ok, message):
    """@brief 运行 Python 优化模式时仍保留测试判定。"""
    if not ok:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()
