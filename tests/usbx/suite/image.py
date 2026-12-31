# SPDX-License-Identifier: Apache-2.0
"""@file image.py
@brief 用 ELF 装载段、向量表和链接映射复核 USBX 固件，核对组合镜像的两个分区。
"""
import json
import re
import struct

from . import CASES, check, digest


def regions(path):
    """@brief 从当前目标的 GNU ld 映射读取各区起止地址，区间右端不包含在内。"""
    text = path.read_text(encoding="utf-8", errors="replace")
    block = text.partition("Memory Configuration")[2].partition("Linker script and memory map")[0]
    entries = re.findall(r"^(\w+)\s+(0x\w+)\s+(0x\w+)", block, re.MULTILINE)
    return {name: (int(start, 16), int(start, 16) + int(size, 16))
            for name, start, size in entries}


def vectors(raw, sections, symbols, port, speed):
    """@brief 识别地址表或 JAL 跳转表，只接受绑定到强符号的 USB 中断入口。"""
    handlers = sorted(k for k, (_, _, bind) in symbols.items()
                      if bind == 1 and k.startswith("USB") and k.endswith("IRQHandler"))
    special = {"usbd": ["USB_HP_CAN1_TX_IRQHandler", "USB_LP_CAN1_RX0_IRQHandler"],
               "fs2": ["USB2_IRQHandler"], "hs2": ["USBHS2_IRQHandler"]}
    check(handlers == special[port] if port in special else len(handlers) == 1,
          f"{port} USB 中断入口异常 {handlers}")
    check(f"wch_usb{speed}_isr" in symbols, f"未链接 USB{speed.upper()} 服务程序")
    base = symbols.get("_vector_base", symbols["_start"])[0]
    table = next((s for s in sections if s[1] == 1 and s[3] <= base < s[3] + s[5]), None)
    check(table, "向量表不在可装载段中")
    slots = {}
    for slot in range(16, min(256, (table[3] + table[5] - base) // 4)):
        offset = base + 4 * slot
        word, = struct.unpack_from("<I", raw, table[4] + offset - table[3])
        if word & 127 == 0x6f:
            delta = (word & 0xff000) | (word >> 20 & 1) << 11 | (word >> 21 & 1023) << 1
            word = offset + delta - ((word >> 31) << 20)
        for irq in handlers:
            if word == symbols[irq][0]:
                slots.setdefault(irq, slot)
    check(len(slots) == len(handlers), f"{port} 中断向量未指向 {handlers}")
    return slots


def validate_elf(directory, name, port, speed, case, abi):
    """@brief 按链接器定义的 Flash 和 DMA 区间检查入口、ABI、段内容与缓冲区布局。"""
    raw = (directory / (name + ".elf")).read_bytes()
    binary = (directory / (name + ".bin")).read_bytes()
    memory = regions(directory / (name + ".map"))
    base, limit = memory["FLASH"]

    def unpack(fmt, offset):
        return struct.unpack_from("<" + fmt, raw, offset)

    ident, kind, arch, _, entry, ph, sh, flags, _, psz, pn, ssz, sn, si = unpack("16sHHIIIIIHHHHHH", 0)
    check(ident[:6] == b"\x7fELF\x01\x01" and kind == 2 and arch == 243 and
          flags == {"ilp32": 1, "ilp32f": 3, "ilp32e": 9}[abi], f"{name} ELF 架构或 ABI 错误")
    check(entry == base and 0 < len(binary) <= limit - base and psz == 32 and ssz == 40,
          f"{name} 入口、分区大小或文件头错误")
    sections = [unpack("10I", sh + i * ssz) for i in range(sn)]

    def section(s):
        return raw[s[4]:s[4] + s[5]]

    def string(table, pos):
        return table[pos:table.index(b"\0", pos)].decode()

    names = section(sections[si])
    symbols = {}
    for s in sections:
        if s[1] != 2:
            continue
        texts = section(sections[s[6]])
        for off in range(s[4], s[4] + s[5], s[9]):
            key, value, length, info, _, index = unpack("IIIBBH", off)
            if key and index and info >> 4 != 2:
                symbols[string(texts, key)] = (value, length, info >> 4)
    check(symbols["_start"][0] == entry, "启动符号与 ELF 入口不符")
    end = 0
    for i in range(pn):
        pt, pos, _, pa, length, *_ = unpack("8I", ph + i * psz)
        if pt == 1 and length:
            start = pa - base
            check(0 <= start < start + length <= len(binary) and
                  binary[start:start + length] == raw[pos:pos + length], f"{name} 装载段校验失败")
            end = max(end, start + length)
    check(end == len(binary), f"{name} BIN 边界与装载段不一致")
    details = dict(bytes=len(binary), entry=hex(entry), elf_sha256=digest(raw),
                   sha256=digest(binary), abi=abi)
    if name == "v5f_boot":
        return details
    details["vectors"] = vectors(raw, sections, symbols, port, speed)
    dma = next((s for s in sections if string(names, s[0]) == ".usb_dma"), None)
    if name == "v5f" or "USB_DMA" in memory or dma:
        check(dma and dma[1] == 8, "缺少 USB DMA 保留段")
        lo, hi = dma[3], dma[3] + dma[5]
        lower, upper = memory["USB_DMA"] if "USB_DMA" in memory else memory["RAMX"]
        check(lower <= lo < hi <= upper and lo % 16 == 0, "USB DMA 段越界")
        # 单核专用 DMA 区容纳普通池。分池配置只将端点缓冲放到 DMA 可访问区。
        if case == "loopback":
            buffers = ["tx_data", "rx_data"]
        else:
            buffers = ["endpoint_pool"] if name == "v5f" else ["g_ux_pool"]
        details["dma"] = {}
        for key in ["ep0", *buffers]:
            symbol = next((v for k, v in symbols.items() if k.split(".")[0] == key), None)
            check(symbol, f"未找到 DMA 缓冲 {key}")
            start, length, _ = symbol
            check(lo <= start < start + length <= hi and not start % 4, f"{key} DMA 地址无效")
            details["dma"][key] = dict(address=hex(start), bytes=length)
        if "endpoint_pool" in buffers:
            start, length, _ = symbols["g_ux_pool"]
            low, high = memory["RAM"]
            check(low <= start < start + length <= high, "USBX 普通池未放入 RAM")
            details["regular_pool"] = hex(start)
    return details


def validate(directory, board, port, speed, case, abi):
    """@brief 验证编译目标、示例和端口，返回实际应烧录文件及参与构建的 ELF 摘要。"""
    example, serial, cls, _ = CASES[case]
    cfg = json.loads((directory / "wch-target.json").read_bytes())
    controller = {"fs2": "USBFS2", "hs2": "USBHS2", "usbd": "USBD"}.get(port)
    check(cfg["target"] == board.name and cfg["series"] == board.series
          and cfg["example"] == "USBX/Device/" + example and cfg["usbx_port"] == speed.upper()
          and cfg.get("usbx_controller") == controller and cfg["usbx_classes"] == cls,
          "构建清单的目标、示例或控制器不符")
    if board.series == "single":
        names, filename, role = ["single"], "single.bin", "single"
    elif speed == "hs":
        names, filename, role = ["v3f", "v5f_boot", "v5f"], "v5f_pair.bin", "v5f/1"
    else:
        names, filename, role = ["v3f"], "v3f.bin", "v3f/0"
    check(cfg["images"] == names, f"意外的构建镜像 {cfg['images']}")
    elf = {n: validate_elf(directory, n, port, speed, case, abi) for n in names}
    blob = (directory / filename).read_bytes()
    version = f"wch1/{board.name}/{role}/usbx_device_{example.lower()}\0"
    check(serial.encode() in blob and version.encode() in blob, "固件标识与示例不符")
    if board.series == "single":
        check(len(blob) <= board.flash * 1024, "超出目标 Flash 容量")
    if "v5f" in names:
        boot = (directory / "v5f_boot.bin").read_bytes()
        app = (directory / "v5f.bin").read_bytes()
        offset = int(elf["v5f"]["entry"], 16) - int(elf["v5f_boot"]["entry"], 16)
        check(0 < len(boot) <= offset <= len(blob) and blob == boot.ljust(offset, b"\xff") + app,
              "组合镜像偏移、填充或内容错误")
    return dict(port=port, speed=speed, case=case, name=filename, size=len(blob),
                sha256=digest(blob), elf=elf, target=cfg)
