# SPDX-License-Identifier: Apache-2.0
"""@file mrs.py
@brief 按构建目录中记录的板型和工具链导出 MounRiver Studio 3 工程。
"""
import argparse
import json
import os
import re
import shutil
import tempfile
from ipaddress import IPv4Address
from pathlib import Path

from fetch import ECLIPSE_PACKAGES, MRS_ROOT, filex_sources, levelx_sources, package_zip
from target import ROOT, VERSIONS, abi, add_target, cmake_enabled, require, sdk_lock, select

PROJECT = "${project}/"
SDK = "${WCH:SDK:default}/RISC-V/"
# @brief MRS 用同一个系列目录管理多个料号。烧录类型取自对应的原厂 -flash.json。
SERIES = {"V407": "CH32V4X7", "X035": "CH32X035", "X315": "CH32X315", "CH569": "CH56X",
          "CH572": "CH572", "CH573": "CH57X", "CH581": "CH585", "CH583": "CH58X",
          "CH585": "CH585", "CH587": "CH587", "CH592": "CH59X", "CH595": "CH595"}

# @brief 采用原厂工程的枚举拼写。M030、V205、V407、X315 和 CH564 默认单线。
# CH572、CH585 组按 EVT 的单线选项导出。实板的调试接口仍受接线和 ISP 配置约束。
ONE_WIRE = {"V003", "V006", "CH641", "M030", "V205", "V407", "X315",
            "CH564", "CH572", "CH581", "CH585", "CH587"}

# @brief 顺序对应 Run_Core=0/1/2，每组按 V3F、V5F 排列。
H4 = {"V3Only": ("v3f",), "V5Only": ("v5f_boot", "v5f"), "AMP": ("amp_v3f", "amp_v5f")}
NETX_SERVICES = ("netx_addons", "netx_secure")
NETX_NETWORK = ("netx", *NETX_SERVICES)
USBX_EXAMPLE = ROOT / "examples/usbx"
NX = ROOT / "third_party" / ("netxduo-" + VERSIONS["NX_TAG"].removeprefix("v"))
FX = ROOT / "third_party" / ("filex-" + VERSIONS["FX_TAG"].removeprefix("v"))
LX = ROOT / "third_party" / ("levelx-" + VERSIONS["LX_TAG"].removeprefix("v"))
# 仅对应示例替换指定源码。普通 NetX 和 TLS 示例选用 Web 时仍编译上游 HTTP 服务端。
NETX_COPIES = {
    "rtsp": (NX / "addons/rtsp/nx_rtsp_server.c", b"/* WCH NetX Duo: aligned RTSP ports */"),
    "netx_secure": (NX / "nx_secure/src/nx_secure_tls_session_receive_records.c",
                    b"/* WCH NetX Secure: TLS 1.2 close_notify */"),
    "netx_addons": (NX / "addons/web/nx_web_http_server.c", b"/* WCH NetX Duo: HTTP callback response */"),
}


def check_define(rows, key, value):
    """@brief 每个编译单元都要恰好定义一次指定宏。"""
    pattern = re.compile(rf"(?:^|\s)-D{key}=(\S+)")
    for row in rows:
        require(pattern.findall(row["command"]) == [value], f"{row['file']}: 应定义 {key}={value}")


def check_netx_copy(path, marker):
    """@brief 仅接受带对应 CMake 标记的副本，避免误用原版或覆盖同名用户源文件。"""
    require(path.is_file() and path.resolve() == path, f"缺少有效的 NetX 源码副本 {path}")
    with path.open("rb") as source:
        require(source.readline(128).rstrip(b"\r\n") == marker,
                f"{path} 的 NetX 源码副本标记不符，请核对文件并重新配置")


class Build:
    """@brief 单双核共用同一份 CMake 配置和编译清单，导出无需链接产物。"""

    def __init__(self, directory, expected):
        self.directory = directory
        info = json.loads((directory / "wch-target.json").read_bytes())
        cache = (directory / "CMakeCache.txt").read_text(encoding="utf8")
        self.options = dict(re.findall(r"^(WCH_\w+):\w+=(.*)$", cache, re.M))
        self.board = board = select(info.get("target"))
        require(expected is None or expected == board.name, f"期望目标 {expected}，实际为 {board.name}")
        require(self.options.get("WCH_TARGET") == self.options.get("WCH_CONFIGURED_TARGET") == board.name,
                "构建目录与目标板不符")
        require(type(info.get("image_format")) is int and info["image_format"] == 1,
                "缺少当前镜像身份版本，请重新配置")
        self.example = self.options["WCH_EXAMPLE"]
        self.network = self.example in NETX_NETWORK
        self.netx_app = self.options.get("WCH_NETX_APP", "default") if self.network else "default"
        self.peer_trust = self.netx_app in ("tls13", "dtls", "wss")
        self.service = self.example in NETX_SERVICES
        # 旧版 V317 单口 HS 构建没有控制器字段，H417 须显式选择，镜像清单也随控制器变化。
        self.usbx_port = self.options.get("WCH_USBX_PORT", "HS")
        require(self.usbx_port != "BOTH", "双口 USBX 需要 CMake 隔离两套设备栈，暂不支持 MRS3 导出")
        require(self.usbx_port == "HS" or (self.usbx_port == "FS" and self.example == "usbx"),
                "WCH_USBX_PORT 与示例配置不符")
        require(not self.service or board.series == "dual", "NetX 服务示例需要 H417 V5F")
        if board.series == "single":
            images = ["single"]
        elif self.example == "usbx":
            require("WCH_USBX_PORT" in self.options and "usbx_port" in info, "H417 缺少 USBX 控制器信息")
            images = list(H4["V3Only"])
            if self.usbx_port == "HS":
                images.extend(H4["V5Only"])
        else:
            images = [n for group in H4.values() for n in group if not (self.service and n == "v3f")]
        self.images = images
        fields = dict(series=board.series, soc=board.soc, port=board.port, evt=board.lock["WCH_LABEL"],
                      threadx=board.lock["TX_TAG"], commit=board.lock["TX_REV"], images=images,
                      kernels=[n for n in images if n != "v5f_boot"])
        # 组件目标、版本字段和链接保留符号必须指向同一个上游发布。
        key = "NX" if self.network or self.example == "netx_crypto" else {
            "usbx": "UX", "filex": "FX", "levelx": "LX"}.get(self.example)
        self.component = ECLIPSE_PACKAGES.get(key)
        self.addons = info.get("netx_addons", [])
        require(isinstance(self.addons, list) and
                all(isinstance(a, str) and re.fullmatch("[a-z][a-z0-9_]*", a) for a in self.addons) and
                len(set(self.addons)) == len(self.addons) and (self.network or not self.addons),
                "NetX Addons 清单无效，请重新配置")
        if self.netx_app == "client":
            require(self.example == "netx_addons" and {"dhcp", "mqtt", "websocket"} <= set(self.addons)
                    and all({a, a + "_client"}.intersection(self.addons) for a in ("web", "ftp", "tftp")),
                    "双栈客户端缺少必要组件")
        elif self.peer_trust:
            require(self.example == "netx_secure", "加密客户端需要 NetX Secure")
        elif self.netx_app in ("websecure", "datagrams", "ssh"):
            require(self.example == "netx_secure", "安全协议示例的构建类型不符")
            if self.netx_app == "websecure":
                require("websocket" in self.addons, "缺少 WebSocket 组件")
        elif self.example == "netx_addons":
            required = {
                "default": {"web", "mqtt", "dns", "sntp"},
                "v6": {"dhcpv6", "mqtt"},
                "files": {"dhcp", "ftp", "tftp"},
                "dispatch": {"auto_ip", "bsd", "smtp", "pop3", "telnet", "snmp"},
                "media": {"rtp", "rtsp", "ptp"},
                "access": {"ppp", "pppoe"},
            }
            require(self.netx_app in required and required[self.netx_app] <= set(self.addons),
                    "NetX Addons 示例缺少必要组件")
            if self.netx_app == "v6":
                require({"web", "web_client"}.intersection(self.addons), "缺少 IPv6 Web 客户端")
        if self.service or self.example == "netx_crypto":
            fields["netx_example"] = self.example
        self.pppoe = self.options.get("WCH_NETX_PPPOE_ROLE", "OFF")
        if self.pppoe != "OFF":
            require(self.pppoe in ("CLIENT", "SERVER") and "pppoe" in self.addons,
                    "PPPoE 角色与 NetX 组件清单不一致")
            fields["netx_pppoe_role"] = self.pppoe
        libraries = [key] if key else []
        if self.component == "levelx" or {"web", "http", "ftp", "tftp"}.intersection(self.addons):
            libraries.append("FX")
        self.libraries = {ECLIPSE_PACKAGES[k] for k in libraries}
        # 独立 Crypto 不定义 _nx_version_id。LevelX 只有版本宏，仍保留 FileX 的版本符号。
        self.version_flags = ",".join("--undefined=_" + k.lower() + "_version_id" for k in libraries
                                      if self.example != "netx_crypto" and k != "LX")
        mode = self.options.get("WCH_USBX_WINUSB", "OFF").upper()
        self.winusb = cmake_enabled(mode)
        require(self.winusb or mode in {"OFF", "FALSE", "NO", "N", "0"}, "WCH_USBX_WINUSB 必须为布尔值")
        require(not self.winusb or self.component == "usbx", "WinUSB 仅用于 USBX 示例")
        for key in libraries:
            package = ECLIPSE_PACKAGES[key]
            fields[package] = VERSIONS[key + "_TAG"]
            fields[package + "_commit"] = VERSIONS[key + "_REV"]
        if self.component == "usbx":
            require(info.get("usbx_port", "HS") == self.usbx_port, "USBX 控制器与缓存不符，请重新配置")
            fields["usbx_mode"] = "winusb" if self.winusb else "cdc_acm"
        elif self.component == "levelx":
            # 只有 LevelX 需要核对单核存储示例的时钟。
            from single.prepare import STORAGE_CLOCKS
            self.levelx_media = self.options.get("WCH_LEVELX_MEDIA")
            require(self.levelx_media in ("INTERNAL", "SPI"), "LevelX 存储介质无效，请重新配置")
            fields["levelx_media"] = self.levelx_media
            self.storage_mhz = info.get("storage_mhz")
            require(type(self.storage_mhz) is int and self.storage_mhz in STORAGE_CLOCKS and
                    self.options.get("WCH_STORAGE_MHZ") == str(self.storage_mhz),
                    "存储时钟与镜像清单不一致，请重新配置")
            self.storage_clock = STORAGE_CLOCKS[self.storage_mhz]
        for key, value in fields.items():
            require(info.get(key) == value, f"{key} 与目标清单不一致，请重新配置")
        require(info.get("compiler", "").startswith(f"{board.gcc}."), "GCC 版本不符")
        self.integer = cmake_enabled(self.options["WCH_INTEGER_ONLY"])
        self.abi = abi(board, self.integer)
        self.units = {}
        rows = json.loads((directory / "compile_commands.json").read_bytes())
        check_define(rows, "WCH_BOARD_ID", board.name)
        for row in rows:
            output = row.get("output", "").replace("\\", "/")
            unit = re.search(r"(?:^|/)CMakeFiles/([^/]+)\.dir/", output)
            require(unit, "编译清单缺少有效 output，请用 CMake 3.26 或更高版本重新配置")
            self.units.setdefault(unit[1], []).append(row)
        if board.series == "dual":
            self.check_timers(images)
            use_v5 = all(cmake_enabled(self.options[k])
                         for k in ("WCH_INLINE_IRQ", "WCH_V5F_SINGLE_CSR_RESTORE"))
            self.v5_kernel = "threadx_v5f" if use_v5 else "threadx"
        units = {board.port, "threadx", *images, *self.libraries}
        units.update(name + "_evt" for name in images)
        if "v5f" in images:
            units.add(self.v5_kernel)
        require(units <= self.units.keys(), f"缺少编译目标 {units - self.units.keys()}，请重新配置")
        if self.component == "usbx":
            require(units == self.units.keys(), "USBX 工程含有未登记的编译目标，请重新配置")
        self.check_trace(units)
        for name in images:
            self.check_role(name)
        if self.component == "netxduo":
            self.check_netx()

    def check_trace(self, units):
        """@brief 配置失败时缓存可能已经更新，导出前逐个核对旧编译清单中的追踪宏。"""
        symbols = []
        if cmake_enabled(self.options.get("WCH_TRACE", "OFF")):
            clock = self.options.get("WCH_TRACE_CLOCK")
            require(clock in ("timer", "sequence"), "WCH_TRACE_CLOCK 无效，请重新配置")
            symbols.append("TX_ENABLE_EVENT_TRACE")
            for key in ("WCH_TRACE_BYTES", "WCH_TRACE_OBJECTS"):
                value = self.options.get(key, "")
                require(re.fullmatch("[1-9][0-9]*", value), f"{key} 无效，请重新配置")
                symbols.append(f"{key}={value}")
            if clock == "timer":
                symbols.append("WCH_TRACE_TIMER")

        pattern = re.compile(r"(?:^|\s)-D((?:TX_ENABLE_EVENT_TRACE|WCH_TRACE_(?:BYTES|OBJECTS|TIMER))"
                             r"(?:=\S*)?)(?=\s|$)")
        for unit in units:
            # 单核经 abi 统一传递；双核的 EVT 和 V3F 引导不参与追踪。
            skip = self.board.series == "dual" and (unit.endswith("_evt") or unit == "v5f_boot")
            expected = [] if skip else sorted(symbols)
            for row in self.units[unit]:
                require(sorted(pattern.findall(row["command"])) == expected,
                        f"{unit}: {row['file']} 的 TraceX 宏与缓存不符，请重新配置")

    def check_timers(self, images):
        """@brief 引导、运行核和原厂库都必须使用 CMake 解析后的同一对时基。"""
        timers = self.options.get("WCH_H4_TIMERS", "").split(",")
        require(len(timers) == 2 and all(re.fullmatch("255|[2-7]", t) for t in timers)
                and (timers[0] == "255" or timers[0] != timers[1]), "双核时基配置无效，请重新配置")
        rows = [row for unit, group in self.units.items() if unit.removesuffix("_evt") in images for row in group]
        for core, value in zip(("V3F", "V5F"), timers):
            key = f"WCH_{core}_TIM"
            option = self.options[key].lower()
            require(option in ("auto", value) or (option == "systick" and value == "255"), f"{key} 与缓存不符")
            check_define(rows, key, value)

    def check_role(self, name):
        """@brief 引导不带示例，运行核的示例源码、配置与用途宏须一致。"""
        choice = self.example
        if name == "v5f_boot":
            role = "boot"
        elif cmake_enabled(self.options["WCH_USER_MODE"]):
            require(choice in ("auto", "user_mode"), "混合态示例选择不符")
            role = "user_amp" if name in H4["AMP"] else "user_mode"
        elif choice == "auto" or (choice == "amp" and self.board.series == "dual"):
            role = "amp" if name in H4["AMP"] else "basic"
        elif choice == "netx_crypto":
            role = "amp" if name == "amp_v3f" else choice
        elif self.network:
            if self.board.series == "dual":
                require(self.board.name == "ch32h417qeu6",
                        "NetX Duo 双核示例仅支持 ch32h417qeu6 纯 M 态")
                role = "amp" if name == "amp_v3f" else choice
            else:
                require(self.board.name in ("ch32v307vct6", "ch32v317wcu6"),
                        "NetX Duo 示例仅支持 CH32V307VCT6 和 CH32V317WCU6")
                role = choice
        elif choice == "usbx":
            require(self.board.name == "ch32v317wcu6" or
                    (self.board.name == "ch32h417qeu6" and
                     (name == "v3f" or (name == "v5f" and self.usbx_port == "HS"))),
                    "USBX 示例仅支持 CH32V317WCU6 或 CH32H417QEU6，H417 V5F 只支持 USBHS")
            role = choice
        elif choice == "filex":
            require(self.board.series == "single", "FileX RAM 盘示例仅支持单核")
            role = choice
        elif choice == "levelx":
            require(self.board.name == "ch32v307rct6", "LevelX 示例仅支持 CH32V307RCT6")
            role = choice
        else:
            require(choice in ("basic", "timer", "queue"), "未知示例")
            role = choice
        rows = self.units.get(name, ())
        examples = [p for r in rows if (p := Path(r["file"])).is_relative_to(ROOT / "examples")]
        folder = ROOT / "examples" / self.board.series
        expected = [] if role == "boot" else [folder / (role + ".c")]
        if role == "netx_crypto":
            expected = [ROOT / "examples/netx_crypto.c"]
        elif role == "usbx":
            device_class = "winusb.c" if self.winusb else "cdc_acm.c"
            expected = [USBX_EXAMPLE / unit for unit in ("echo.c", "device.c", device_class)]
        elif role in NETX_SERVICES:
            if self.netx_app != "default":
                expected = [folder / ("netx_" + self.netx_app + ".c")]
            expected.append(folder / "netx_service.c")
        require(sorted(examples) == sorted(expected), f"{name}: 示例源码与配置不符")
        check_define(rows, "WCH_IMAGE_ROLE", role)

    def check_netx(self):
        """@brief 按 CMake 已选组件核对源文件和公共头，独立 Crypto 不引入网络栈。"""
        standalone = self.example == "netx_crypto"
        secure = self.example == "netx_secure"
        ssh = self.netx_app == "ssh"
        crypto_rng = standalone and self.board.name == "ch32h417qeu6"
        symbols, paths = compile_options(self.units["netxduo"], self.board)
        require(("NX_CRYPTO_STANDALONE_ENABLE" in symbols) == standalone and
                ("WCH_NETX" in symbols) == self.network and
                ("WCH_NETX_RANDOM" in symbols) == (secure or crypto_rng) and
                ("WCH_NETX_SERVICE" in symbols) == self.service,
                "NetX 运行模式与库配置不符，请重新配置")
        self.netx_groups = {}
        if "pppoe" in self.addons:
            require("NX_LINK_PPPOE_DISCOVERY_SEND=53" in symbols, "PPPoE 命令号与链路轮询冲突，请重新配置")
        if self.pppoe != "OFF":
            require({"NX_PHYSICAL_HEADER=24", "WCH_NETX_PPPOE_" + self.pppoe} <= set(symbols),
                    "PPPoE 帧头或接收角色不正确，请重新配置")
        headers = []
        if self.network:
            self.netx_groups["NetX"] = NX / "common/src"
            headers.append(NX / "common/inc/nx_api.h")
        if standalone or (secure and not ssh):
            crypto = NX / "crypto_libraries"
            self.netx_groups["Crypto"] = crypto / "src"
            crypto_port = crypto / "ports/cortex_m3/gnu/inc/nx_crypto_port.h"
            if crypto_rng:
                crypto_port = self.directory / "crypto/nx_crypto_port.h"
                require(crypto_port.is_file() and b'#include "netx_random.h"' in crypto_port.read_bytes(),
                        "独立 Crypto 端口缺少 H417 硬件随机数绑定，请重新配置")
            headers.extend((crypto / "inc/nx_crypto.h", crypto_port))
            require("NX_SECURE_KEY_CLEAR" in symbols and (not standalone or "ALIGN_TYPE=ULONG" in symbols),
                    "NetX Crypto 配置不完整，请重新配置")
        if secure and not ssh:
            tls = NX / "nx_secure"
            self.netx_groups["Secure"] = tls / "src"
            headers.extend((tls / "inc/nx_secure_tls_api.h", tls / "ports/nx_secure_port.h"))
            require({"NX_SECURE_ENABLE", "NX_SECURE_ENABLE_ECC_CIPHERSUITE",
                     "NX_SECURE_ENABLE_AEAD_CIPHER"} <= set(symbols), "NetX Secure 配置不完整，请重新配置")
            if self.options.get("WCH_NETX_TLS_MDNS", "OFF").upper() in ("ON", "TRUE", "YES", "1"):
                require("mdns" in self.addons and
                        {"WCH_NETX_MDNS", "WCH_NETX_MULTICAST", "NX_MDNS_DISABLE_CLIENT",
                         "NX_SECURE_TLS_CLIENT_DISABLED"} <= set(symbols),
                        "TLS 和 mDNS 服务配置不完整，请重新配置")
            port = self.directory / "nx_port.h"
            require(port.is_file() and b'#include "netx_random.h"' in port.read_bytes(),
                    "NetX Secure 端口缺少硬件随机数绑定，请重新配置")
            needed = "netx_trust.h" if self.peer_trust else "netx_credentials.h"
            require((self.directory / needed).is_file(),
                    f'缺少 NetX Secure 凭据，请先执行 cmake --build "{self.directory}" --target netx_credentials')
        if self.example == "netx_addons":
            peer = IPv4Address(self.options["WCH_NETX_PEER_IP"])
            require(f"WCH_NETX_PEER_IP={int(peer):#x}UL" in symbols, "NetX Addons 主机地址不符")
            if self.netx_app in ("client", "default"):
                addon = "DHCP" if self.netx_app == "client" else "DNS"
                require(f"NX_{addon}_CLIENT_USER_CREATE_PACKET_POOL" in symbols,
                        f"NetX Addons {addon} 配置不符，请重新配置")
        sources = {p for folder in self.netx_groups.values() for p in folder.glob("*.c")}
        extra = []
        if ssh:
            require("WOLFSSL_USER_SETTINGS" in symbols and (self.directory / "ssh_client.h").is_file(),
                    "缺少 SSH 配置或凭据，请先构建 SSH 镜像")
            extra.append(ROOT / "configs/dual/ssh")
            for name, prefix, folder, units in (
                    ("wolfssh", "WS", "src", "ssh internal io log port ossh wolfsftp"),
                    ("wolfssl", "WC", "wolfcrypt/src",
                     "aes asn coding ecc hash hmac memory random sha256 signature sp_c32 sp_int wc_port wolfmath")):
                root = ROOT / "third_party" / (name + "-" + VERSIONS[prefix + "_TAG"].removeprefix("v"))
                self.netx_groups[name] = root / folder
                sources.update(root / folder / (u + ".c") for u in units.split())
                extra.append(root)
            require(set(extra) <= set(paths), "SSH 端口和依赖的头文件路径不完整")
        for addon in self.addons:
            subdir = {"bsd": "BSD", "dhcpv6": "dhcp"}.get(addon, addon.removesuffix("_client"))
            folder = NX / "addons" / subdir
            self.netx_groups["Addon_" + addon] = folder
            # 同一目录可单独选用客户端。跳过 IPv6 和 SNMP 已经提供的同名源文件。
            selected = set(folder.glob("*_client.c" if addon.endswith("_client") else "*.c"))
            if addon == "dhcp":
                selected = {p for p in selected if "dhcpv6" not in p.name}
            if addon == "dhcpv6":
                selected = {p for p in selected if "dhcpv6" in p.name}
            if addon == "websocket" and "snmp" in self.addons:
                selected.discard(folder / "nx_sha1.c")
            require(selected, f"NetX Addons 组件 {addon} 缺少源码，请重新配置")
            sources.update(selected)
            headers.extend(p.with_suffix(".h") for p in selected)
        self.netx_generated = {}
        copies = []
        if not ssh and self.example in NETX_COPIES and (self.example != "netx_addons" or "web" in self.addons):
            copies.append(self.example)
        if "rtsp" in self.addons and self.board.series == "dual":
            copies.append("rtsp")
        for copy in copies:
            original, marker = NETX_COPIES[copy]
            replacement = self.directory / original.name
            require(original in sources, f"NetX 上游缺少 {original.name}，请重新配置")
            check_netx_copy(replacement, marker)
            sources.remove(original)
            sources.add(replacement)
            self.netx_generated[replacement] = original.name
        require(sources == {Path(r["file"]) for r in self.units["netxduo"]},
                "NetX 编译清单与组件选择不符，请重新配置")
        if "filex" in self.libraries:
            self.netx_groups["FileX"] = FX / "common/src"
            headers.extend((FX / "common/inc/fx_api.h", FX / "ports/generic/inc/fx_port.h"))
            require({Path(r["file"]) for r in self.units["filex"]} == filex_sources(),
                    "FileX 编译单元与官方源码清单不符，请重新配置")
        require(all(p.parent in paths and p.is_file() for p in headers), "NetX 头文件不完整，请重新配置")
        # 按原来的 -I 顺序导出，避免同名头文件的优先级改变。
        self.netx_includes = [p for p in paths if p.is_relative_to(NX) or p.is_relative_to(FX) or p in extra]


def relative(path, base):
    """@brief 使用相对路径，保持整个工作区可移动。"""
    return Path(os.path.relpath(path, base)).as_posix()


def project_sources(build, name, *, kernel="threadx", component=True):
    """@brief 逐个检查工程的编译选项及源文件，阻止混用 ABI、重复编译或遗漏端口入口。"""
    board = build.board
    units = {name, name + "_evt"}
    if component:
        units.update(build.libraries)
    if kernel:
        units.update((kernel, board.port))
    require(units <= build.units.keys(), f"{name}: 缺少编译目标 {units - build.units.keys()}")
    rows = [row for unit in units for row in build.units[unit]]
    sources = set()
    for row in rows:
        path = Path(row["file"]).resolve()
        require(path.is_file() and path not in sources, f"MRS 源文件缺失或重复: {path}")
        sources.add(path)
        for key, value in zip(("march", "mabi"), build.abi):
            require(re.findall(rf"(?:^|\s)-{key}=(\S+)", row["command"]) == [value],
                    f"MRS 目标 ABI 不一致: {path.name} 应使用 -{key}={value}")
    require(ROOT / "boards" / board.series / "boot.c" in sources, f"{name}: 缺少板级引导")
    if kernel:
        for path in (board.arch_dir / "context.S", board.port_dir / "dispatch.c",
                     ROOT / "soc" / board.series / "tick.c"):
            require(path in sources, f"MRS 缺少端口源码 {path.name}，请重新配置并构建")
    return sources, rows


def sync_credentials(directory, folder, needed, name="netx_credentials.h"):
    """@brief 服务端导出身份，客户端只导出信任头，切换示例时移除旧的生成副本。"""
    source = directory / name
    dest = folder / source.name
    if not needed and not dest.exists():
        return
    require(folder.resolve() == folder and dest.resolve() == dest,
            "凭据导出目录或目标文件不能是符号链接")
    if dest.exists():
        with dest.open("rb") as previous:
            header = previous.read(512)
        guard = "WCH_" + name.upper().replace(".", "_")
        require(f"@file {name}".encode() in header and f"#ifndef {guard}".encode() in header,
                f"{dest} 不是自动生成的凭据，请保留原件并改用独立的构建目录")
        if not needed:
            dest.unlink()
    if needed:
        require(source.is_file() and source.resolve() == source, "缺少有效的 NetX Secure 凭据，请重新配置")
        # 临时文件与目标同目录，写完再替换，避免中断导出时留下部分凭据或改写硬链接。
        output = tempfile.NamedTemporaryFile(dir=folder, delete=False)
        temporary = Path(output.name)
        try:
            with output, source.open("rb") as current:
                shutil.copyfileobj(current, output)
            temporary.replace(dest)
        finally:
            temporary.unlink(missing_ok=True)


def write_project(build, output, proj, *, sources, groups, generated, includes, defines):
    """@brief 按编译清单链接源目录，复制生成文件并统一设置汇编、C、链接及调试工具链。"""
    board = build.board
    basic = proj["basic"]
    config, = proj["buildConfig"]["configurations"]
    linked, excluded = [], []
    selected = sources.intersection(generated)
    dirs = {p.parent for p in sources - selected}
    if groups is None:
        groups = {f"{p.name}_{i}": p for i, p in enumerate(sorted(dirs))}
    for label, src in groups.items():
        if src not in dirs:
            continue
        linked.append({"name": label, "location": relative(src, output)})
        for item in sorted(src.iterdir()):
            if item in sources:
                selected.add(item)
            elif item.is_dir() or item.suffix.lower() in {".c", ".s", ".cpp", ".cc"}:
                excluded.append(PROJECT + label + "/" + item.name)
    require(selected == sources, f"MRS 未归组的源码 {sources - selected}")
    basic["linkedFolders"] = linked
    config["excludeResources"] = excluded
    chain = "${WCH:Toolchain:GCC" + str(board.gcc) + "}"
    config["component_toolchain"] = chain
    proj["debugConfigurations"]["gdbCfg"]["executable"] = chain
    config["ccompiler"]["optimization"]["language_standard"] = "gnu11"
    # 保留 MRS3 的 -Os 设置，H417 V5F 的 TLS 镜像需要与 CMake 服务示例相同的体积优化。
    config["optimization"]["level"] = "size"
    fp = "none" if build.integer else "single"
    config["riscvTargetProcessor"].update(floating_point=fp, floating_point_ABI=fp,
                                         extra_compressed_extension=False, bit_extension=False,
                                         small_data_limit=0, save_restore=False)
    includes = [PROJECT + relative(path, output) for path in includes]
    for kind in ("assembler", "ccompiler"):
        config[kind]["includes"]["include_paths"] = includes
        config[kind]["preprocessor"]["defined_symbols"] = defines
    linker, = [name for name in generated.values() if name.endswith(".ld")]
    for kind in ("clinker", "cpplinker"):
        config[kind]["general"]["scriptFiles"] = [PROJECT + "Generated/" + linker]
    folder = output / "Generated"
    folder.mkdir(parents=True, exist_ok=True)
    if board.series == "dual":
        secure = build.example == "netx_secure" and "WCH_NETX" in defines
        ssh = build.netx_app == "ssh"
        sync_credentials(build.directory, folder, secure and ssh, "ssh_client.h")
        sync_credentials(build.directory, folder, secure and not ssh and not build.peer_trust)
        sync_credentials(build.directory, folder, secure and build.peer_trust, "netx_trust.h")
        # Generated 优先于上游头路径。复用目录切换示例时只清理与构建副本一致的端口头。
        port = folder / "nx_crypto_port.h"
        if port.exists() or port.is_symlink():
            previous = build.directory / "crypto" / port.name
            check_netx_copy(port, b'#include "netx_random.h"')
            require(previous.is_file() and previous.resolve() == previous and
                    port.read_bytes() == previous.read_bytes(),
                    f"{port} 与自动生成的 Crypto 端口头不同，请保留原件并使用独立构建目录")
            if port.name not in generated.values():
                port.unlink()
        # MRS3 会自动编译 Generated 目录中的 C 文件。切换示例后只移除有标记的旧副本。
        for original, marker in NETX_COPIES.values():
            old = folder / original.name
            if old.exists() or old.is_symlink():
                check_netx_copy(old, marker)
                if original.name not in generated.values():
                    old.unlink()
    generated[build.directory / "firmware_versions.h"] = "firmware_versions.h"
    for src, name in generated.items():
        shutil.copyfile(src, folder / name)
    project = output / (basic["projectName"] + ".wvproj")
    project.write_text(json.dumps(proj, indent=2, ensure_ascii=False) + "\n", encoding="utf8")
    return project


def project_template():
    """@brief 只借用原厂公开的单核工程格式。部分 EVT 的 wvproj 不是 JSON，不能直接改写。"""
    lock = sdk_lock("V006")
    with package_zip("WCH", lock) as z:
        data = z.read(lock["WCH_ROOT"] + "/GPIO/GPIO_Toggle/GPIO_Toggle.wvproj")
    return json.loads(data.decode("utf-8-sig"))


def chip(board):
    """@brief 读取本机 MRS3 已安装的烧录和 SVD 描述。只取元数据，不执行下载命令。"""
    series = SERIES.get(board.sdk, board.soc.upper())
    base = MRS_ROOT / "SDK/default/RISC-V"
    info = base / series / "NoneOS"
    # CCT6 和早期 V203 同名，但硬件和烧录类型属于 V205。
    key = "CH32V205" if board.sdk == "V205" else series
    directory = base / key / "NoneOS"
    metadata = directory / (key + "-flash.json")
    require(metadata.is_file(), f"请将 WCH_MRS_ROOT 指向 MRS3 的 components/WCH，缺少 {metadata}")
    flash = json.loads(metadata.read_bytes())
    svd, = directory.glob("*.svd")
    part = board.name.upper()
    if part.startswith("CH32") and part[-1].isdigit() and not (info / (part + ".zip")).exists():
        part = part[:-1]
    if not (info / (part + ".zip")).is_file():
        print(f"{board.name} 本机 MRS3 暂无该封装的模板，保留真实型号，导出后需核对 IDE 识别")
    return series, part, flash, SDK + svd.relative_to(base).as_posix()


def compile_options(commands, board):
    """@brief 所有编译单元的目标选项必须一致，避免导出时混用不同宏和头文件。"""
    options = set()
    for item in commands:
        cmd = item["command"]
        flags = tuple(re.findall(r" -D([\w=]+)", cmd))
        includes = tuple(a or b for a, b in
                         re.findall(r'(?: -I ?| -isystem )(?:"([^"]+)"|(\S+))', cmd))
        options.add((flags, includes))
    # 按原始选项去重后再解析路径，兼容同一目录的不同写法，减少 NetX Duo 工程的磁盘访问。
    options = {(flags, tuple(Path(p).resolve() for p in paths)) for flags, paths in options}
    require(len(options) == 1, "MRS 工程要求所有编译单元使用相同的宏和头文件路径")
    symbols, includes = options.pop()
    require("WCH_BOARD_ID=" + board.name in symbols and "TX_INCLUDE_USER_DEFINE_FILE" in symbols,
            "MRS 缺少目标或 ThreadX 宏")
    port_paths = {p for p in includes if p.is_relative_to(board.port_dir)}
    require(port_paths == {board.port_dir, board.arch_dir}, "青稞端口头文件路径不匹配，请重新配置并构建后再导出")
    require(all(p.is_dir() for p in includes), "MRS 头文件目录缺失")
    return list(symbols), includes


def usb_drivers(sources):
    """@brief 按完整路径区分同名的板级、芯片层 USB 驱动，另计中断入口和 DCD 源文件。"""
    names = {"usbfs.c", "usbhs.c", "usbfs_irq.S", "usbhs_irq.S"}
    return {p for p in sources if p.name in names or p.is_relative_to(ROOT / "ports/usbx")}


def check_usbx(build, sources, symbols, paths):
    """@brief 核对 USBX 设备类、控制器和中断入口，返回工程要链接的 USBX 源目录和头文件目录。"""
    board = build.board
    expected_usb = {"WCH_USBX_WINUSB"} if build.winusb else set()
    if build.component == "usbx":
        expected_usb.update(("WCH_USBX", "UX_INCLUDE_USER_DEFINE_FILE"))
    if build.usbx_port == "FS":
        expected_usb.add("WCH_USBX_FS")
        if board.series == "dual":
            expected_usb.add("WCH_USBX_H417")
            fast = build.options.get("WCH_USBFS_FAST_IRQ_ACTIVE")
            require(fast in ("ON", "OFF"), "缺少 H417 USBFS 中断配置，请重新配置")
            if fast == "ON":
                require(cmake_enabled(build.options.get("WCH_USBFS_FAST_IRQ", "OFF")) and
                        not cmake_enabled(build.options.get("WCH_TRACE", "OFF")),
                        "H417 USBFS 快速中断与缓存不符，请重新配置")
                expected_usb.add("WCH_USBFS_FAST_IRQ")
    elif build.component == "usbx" and board.series == "dual":
        expected_usb.update(("WCH_USBX_H417", "WCH_USBX_HS"))
    elif (build.component == "usbx" and build.integer and
          cmake_enabled(build.options.get("WCH_USBHS_FAST_IRQ", "OFF")) and
          cmake_enabled(build.options["WCH_FAST_SWITCH"]) and
          not cmake_enabled(build.options.get("WCH_TRACE", "OFF"))):
        expected_usb.add("WCH_USBHS_FAST_IRQ")
    selectors = {"WCH_USBX", "UX_INCLUDE_USER_DEFINE_FILE", "WCH_USBX_WINUSB", "WCH_USBX_FS", "WCH_USBX_HS",
                 "WCH_USBX_DUAL", "WCH_USBX_H417", "WCH_USBHS_FAST_IRQ", "WCH_USBFS_FAST_IRQ"}
    require(sorted(s for s in symbols if s.partition("=")[0] in selectors) == sorted(expected_usb),
            "USBX 控制器、设备类或中断入口与构建配置不符")
    if build.component != "usbx":
        return
    if board.series == "dual":
        # 双核系列按目标合并宏。导出前逐个检查 USBX 宏，避免合并时掩盖汇编和 C 的差异。
        pattern = re.compile(r"(?:^|\s)-D((?:" + "|".join(selectors) + r")(?:=\S*)?)(?=\s|$)")
        for rows in build.units.values():
            for row in rows:
                require(sorted(pattern.findall(row["command"])) == sorted(expected_usb),
                        f"{row['file']}: USBX 宏与构建配置不符，请重新配置")
    ux = ROOT / "third_party" / ("usbx-" + VERSIONS["UX_TAG"].removeprefix("v"))
    core, classes = ux / "common/core", ux / "common/usbx_device_classes"
    controller = "usb" + build.usbx_port.lower()
    dcd = ROOT / "ports/usbx" / controller
    driver = "ux_dcd_wch_usbfs" if build.usbx_port == "FS" else "ux_dcd_wch"
    board_dir = ROOT / "boards" / board.series
    if board.series == "single":
        board_dir /= board.soc
        require((board_dir / "usb_phy.h").is_file(), "缺少 V317 USB PHY 配置，请重新配置")
    headers = (core / "inc/ux_api.h", classes / "inc/ux_device_class_cdc_acm.h",
               ux / "ports/generic/inc/ux_port.h", ROOT / "configs" / board.series / "ux_user.h",
               dcd / (driver + ".h"))
    if build.usbx_port == "HS":
        headers += (dcd / "ux_dcd_wch_common.h",)
    require(all(p.parent in paths and p.is_file() for p in headers), "USBX 配置不完整，请重新配置")
    # H417 和 V317 的 USBHS 共用接口头，寄存器和 DMA 实现各自独立。
    if board.series == "dual" and build.usbx_port == "HS":
        driver = "ux_dcd_wch_h417"
    drivers = {board_dir / (controller + ".c"), dcd / (driver + ".c")}
    peripheral = board.evt / "SRC/Peripheral/src"
    if board.series == "dual":
        soc = ROOT / "soc/dual"
        drivers.update((soc / (controller + ".c"), soc / (controller + "_irq.S")))
        require((soc / "usb_gap.h").is_file() and peripheral / "ch32h417_gpio.c" in sources,
                "H417 USBX 缺少包间隔计时头文件或原厂 GPIO 驱动，请重新配置")
        require("WCH_V3F_TIM=6" not in symbols and
                (build.usbx_port == "FS" or "WCH_V5F_TIM=6" not in symbols),
                "H417 USBX 运行核需要独占 TIM6，请重新配置")
        rcc = peripheral / "ch32h417_rcc.c"
    else:
        rcc = peripheral / "ch32v30x_rcc.c"
    required = {core / "src/ux_system_initialize.c", core / "src/ux_device_stack_initialize.c",
                core / "src/ux_device_stack_transfer_request.c"}
    if build.winusb:
        required.add(core / "src/ux_device_stack_microsoft_extension_register.c")
    else:
        required.update((classes / "src").glob("ux_device_class_cdc_acm_*.c"))
        required.add(classes / "src/ux_device_class_cdc_acm_entry.c")
    units = {Path(r["file"]) for r in build.units["usbx"]}
    require(usb_drivers(sources) == drivers and rcc in sources and required <= units and
            {p for p in sources if p.is_relative_to(classes)} == {p for p in required if p.is_relative_to(classes)},
            "USBX 设备栈、设备类或控制器驱动与配置不符，请重新配置")
    groups = {"USBX": core / "src", "USBXClasses": classes / "src", "USBXPort": dcd}
    return groups, [p for p in paths if p.is_relative_to(ux) or p == dcd]


def check_storage(build, sources, symbols, paths):
    """@brief 检查文件系统源码和介质选择，不将板上另一种存储器的写入驱动混入工程。"""
    if build.component in ("filex", "levelx"):
        headers = (FX / "common/inc/fx_api.h", FX / "ports/generic/inc/fx_port.h",
                   ROOT / "configs/single/fx_user.h")
        require({"WCH_FILEX", "FX_INCLUDE_USER_DEFINE_FILE"} <= set(symbols) and
                all(p.parent in paths and p.is_file() for p in headers), "FileX 配置不完整，请重新配置")
        units = {Path(r["file"]) for r in build.units["filex"]}
        require(units == filex_sources(), "FileX 编译单元与官方源码清单不符，请重新配置")
    if build.component != "levelx":
        return
    # 避免部分配置失败后，把旧 PLL 配置和新节拍重装值导出到同一个工程。
    device = build.directory / "device"
    clock = device / "clock.c"
    source = build.storage_clock
    header = (device / "wch_device.h").read_text(encoding="utf8").splitlines()
    require(clock in sources and f"#define WCH_TIMER_HZ {build.storage_mhz * 1000000}u" in header and
            f"#define WCH_CLOCK_SOURCE {source}" in header and
            re.findall(r"^[ \t]*#define[ \t]+(SYSCLK_\w+)", clock.read_text(encoding="latin1"), re.M) == [source],
            "存储示例的系统时钟和节拍配置不一致，请重新配置")
    board = ROOT / "boards/single" / build.board.soc
    storage = ROOT / "ports/storage"
    port = ROOT / "ports/levelx"
    drivers = {
        "INTERNAL": {ROOT / "soc/single/ch32v30x/internal_nor.c",
                     build.board.evt / "SRC/Peripheral/src/ch32v30x_flash.c"},
        "SPI": {board / "spi_bus.c", storage / "spi_nor.c"},
    }
    common = {port / "fx_wch_nor.c", port / "lx_wch_nor.c", board / "storage.c"}
    selectors = {"WCH_LEVELX", "WCH_LEVELX_INTERNAL", "WCH_LEVELX_SPI"}
    headers = (LX / "common/inc/lx_api.h", ROOT / "configs/single/lx_user.h", port / "fx_wch_nor.h")
    require("LX_INCLUDE_USER_DEFINE_FILE" in symbols and
            all(p.parent in paths and p.is_file() for p in headers), "LevelX 配置不完整，请重新配置")
    units = {Path(r["file"]) for r in build.units["levelx"]}
    require(units == levelx_sources(), "LevelX NOR 编译单元与官方源码清单不符，请重新配置")
    expected = drivers[build.levelx_media] | common
    flags = {"WCH_LEVELX", "WCH_LEVELX_" + build.levelx_media}
    actual = sorted(s for s in symbols if s.partition("=")[0] in selectors)
    actual_drivers = sources.intersection(common.union(*drivers.values()))
    require(actual == sorted(flags) and actual_drivers == expected,
            "CH32V307RCT6 存储介质、编译宏或驱动与构建配置不符，请重新配置")


def export_single(build):
    """@brief 每个构建目录只生成一个单核项目。导出后只用 MRS 打开 .wvproj 即可。"""
    directory, board = build.directory, build.board
    sources, commands = project_sources(build, "single")
    require(len(commands) == sum(map(len, build.units.values())), "单核工程包含未识别的编译目标")
    symbols, paths = compile_options(commands, board)
    check_usbx(build, sources, symbols, paths)
    check_storage(build, sources, symbols, paths)
    series, part, flash, svd = chip(board)
    name = "ThreadX_" + board.name.upper()
    output = directory / "mrs3" / name
    proj = project_template()
    basic = proj["basic"]
    basic["projectName"] = name
    basic["chipInfo"].update(series=series, mcu=part, peripheral_version="1.0",
                             description=f"@file {name}.wvproj @brief {board.name} {board.core} "
                                         f"{board.lock['WCH_LABEL']} 单核移植。")
    config, = proj["buildConfig"]["configurations"]
    device = directory / "device"
    copied = {p for p in sources if p.parent == device}
    require(device / "startup.S" in copied, "缺少启动汇编")
    generated = {p: p.name for p in (*copied, device / "Link.ld", device / "wch_device.h")}
    if build.network:
        required = {"WCH_NETX", "TX_NO_WFI", "NX_DRIVER_DEFERRED_PROCESSING", "NX_DISABLE_IPV6",
                    "NX_ENABLE_LOW_WATERMARK", "NX_ENABLE_DUAL_PACKET_POOL",
                    "NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND"}
        require(required <= set(symbols) and (device / "nx_port.h").is_file(),
                "NetX Duo 配置不完整，请重新配置")
        phy = ROOT / "boards/single" / board.soc / "ethernet.c"
        soc = ROOT / "soc/single/ch32v30x"
        mac = ROOT / "ports/netxduo/eth"
        drivers = {phy, soc / "ethernet_common.c", mac / "netx_driver.c"}
        driver_names = {p.name for p in drivers}
        v317 = board.soc == "ch32v317"
        markers = {"WCH_NETX_V317", "NX_TCP_MAXIMUM_TX_QUEUE", "NX_ENABLE_INTERFACE_CAPABILITY"}
        actual = sorted(s for s in symbols if s.partition("=")[0] in markers)
        expected = ["NX_ENABLE_INTERFACE_CAPABILITY", "NX_TCP_MAXIMUM_TX_QUEUE=4", "WCH_NETX_V317"]
        peripheral = "ch32v30x_gpio.c" if v317 else "ch32v30x_dbgmcu.c"
        require(actual == (expected if v317 else []) and
                {peripheral, "ch32v30x_rcc.c", "ch32v30x_eth.c"} <= {p.name for p in sources} and
                {soc, mac} <= set(paths) and
                {p for p in sources if p.name in driver_names} == drivers,
                "NetX Duo 的 ETH 端口、芯片配置或 PHY 与板型不符，请重新配置")
        generated[device / "nx_port.h"] = "nx_port.h"
    includes = list(dict.fromkeys(output / "Generated" if p in (directory, device) else p for p in paths))
    march, _ = build.abi
    base = march.split("_")[0]
    config["riscvTargetProcessor"].update(
        architecture=base[:5], multiply_extension="m" in base, atomic_extension="a" in base,
        multiplication_subset_of_the_M_extension="zmmul" in march, compressed_extension=True,
        integer_ABI="ilp32e" if base.startswith("rv32e") else "ilp32", other_target_flags="")
    for kind in ("clinker", "cpplinker"):
        misc = config[kind]["miscellaneous"]
        flags = "-Wl,--wrap=_sbrk,--undefined=wch_firmware,--undefined=wch_tick_config"
        if build.version_flags:
            flags += "," + build.version_flags
        misc.update(use_wch_printf=False, other_linker_flags=flags)
        if board.sdk == "CH564":
            misc["other_objects"] = [PROJECT + relative(board.evt / "Flashlib/libISP564.a", output)]
    proj["flashConfig"].update(mcutype=flash["type"], address=flash["flash_address"],
                               target_path=f"obj\\{name}.hex", erase=False,
                               debug_interface_mode="1-wire serial" if board.sdk in ONE_WIRE
                               else "2-wires serial")
    debug = proj["debugConfigurations"]
    debug["gdbCfg"]["commands"] = ["set mem inaccessible-by-default off", "set architecture riscv:rv32",
                                   "set remotetimeout unlimited"]
    debug["svdpath"] = svd
    debug["reserve"].update(PROGRAM_NAME=f"obj/{name}.elf", PROJECT_ATTR=name)
    project = write_project(build, output, proj, sources=sources, groups=None, generated=generated,
                            includes=includes, defines=symbols)
    print(board.name, len(sources), "个源文件", relative(project, ROOT))
    return project


def export_core(build, folder, target, core, mode):
    """@brief 继承 EVT 芯片和调试设置，仅纳入此目标实际使用的源文件。"""
    directory, board = build.directory, build.board
    evt = board.evt
    example = evt / "GPIO/GPIO_Toggle"
    tx = ROOT / "third_party" / ("threadx-" + board.lock["TX_TAG"].lstrip("v"))
    output = folder / core
    name = f"ThreadX_{folder.name}_{core}"
    template = "GPIO_Toggle_" + core
    raw = (example / core / (template + ".wvproj")).read_text("utf-8-sig")
    proj = json.loads(raw.replace(template, name))
    basic = proj["basic"]
    basic["chipInfo"]["mcu"] = board.name[:-1].upper()
    basic["chipInfo"]["description"] = f"@file {name}.wvproj @brief {board.lock['WCH_LABEL']} 双核系列适配工程。"
    basic["projectName"] = name
    if mode == 0:
        basic["kernel"]["mate"] = ""
        basic["kernel"]["debugOptions"]["dualCoreDebug"] = False
        basic["kernel"]["mergedOptions"]["mergedList"]["files"] = []
    kernel = None
    if target != "v5f_boot":
        kernel = build.v5_kernel if core == "V5F" else "threadx"
    uses_library = build.component == "netxduo" and target not in ("v5f_boot", "amp_v3f")
    uses_network = uses_library and build.network
    uses_usbx = build.component == "usbx" and target != "v5f_boot"
    hardware_rng = build.example == "netx_secure" or (
        build.example == "netx_crypto" and board.name == "ch32h417qeu6")
    sources, entries = project_sources(build, target, kernel=kernel, component=uses_library or uses_usbx)
    defines = sorted({d for c in entries for d in re.findall(r" -D([\w=]+)", c["command"])})
    keys = {d.split("=")[0] for d in defines}
    required = {"TX_INCLUDE_USER_DEFINE_FILE", "WCH_V3F_TIM", "WCH_V5F_TIM", f"Core_{core}"}
    require(required <= keys and f"Run_Core={mode}" in defines, f"{target}: {defines}")
    require(("WCH_H4_ETH" in keys) == (build.network and core == "V3F"),
            f"{target}: WCH_H4_ETH 宏与运行角色不符，请重新配置")
    require(("WCH_NETX" in keys) == uses_network and
            ("NX_CRYPTO_STANDALONE_ENABLE" in keys) == (uses_library and not uses_network),
            f"{target}: NetX 宏与运行角色不符，请重新配置")
    groups = {"Core": evt / "SRC/Core", "Debug": evt / "SRC/Debug",
              "Startup": evt / "SRC/Startup", "Driver": evt / "SRC/Peripheral/src",
              "System": example / core / "User", "Board": ROOT / "boards" / board.series,
              "SoC": ROOT / "soc" / board.series, "Kernel": tx / "common/src",
              "RV32": tx / "ports/risc-v32/gnu/src", "Port": board.port_dir, "Context": board.arch_dir,
              "Example": ROOT / "examples" / board.series, "SharedExample": ROOT / "examples"}
    require(("WCH_NETX_RANDOM" in keys) == hardware_rng and
            (groups["SoC"] / "netx_random.c" in sources) == hardware_rng and
            (groups["Driver"] / "ch32h417_rng.c" in sources) == hardware_rng,
            f"{target}: H417 硬件随机数配置与示例不符，请重新配置")
    require((groups["SoC"] / "fault.S" in sources) == ("WCH_USER_MODE" not in keys),
            f"{target}: fault.S 与运行模式不符，请重新配置并构建后再导出")
    startup = directory / (target + "_startup.S")
    require(startup in sources, f"{target}: 缺少启动汇编")
    generated = {startup: startup.name, directory / (target + ".ld"): "layout.ld"}
    includes = [output / "Generated", ROOT / "configs" / board.series, groups["Context"], groups["Port"],
                tx / "common/inc", tx / "ports/risc-v32/common",
                groups["SoC"], groups["System"], groups["Core"], groups["Debug"], evt / "SRC/Peripheral/inc"]
    if uses_library:
        groups.update(build.netx_groups)
        includes.extend(build.netx_includes)
        if hardware_rng and not uses_network:
            generated[directory / "crypto/nx_crypto_port.h"] = "nx_crypto_port.h"
    if uses_usbx:
        _, paths = compile_options(build.units["usbx"], board)
        usb_groups, usb_includes = check_usbx(build, sources, defines, paths)
        # 只链接应用子目录，避免 MRS3 从 examples/ 重复扫描或编译未选中的设备类。
        groups["SharedExample"] = USBX_EXAMPLE
        groups.update(usb_groups)
        includes.extend(usb_includes)
    elif build.component == "usbx":
        require(not usb_drivers(sources), "V5F 的 V3F 引导工程不应包含 USB 驱动，请重新配置")
    if uses_network:
        mac = ROOT / "ports/netxduo/eth"
        nx_required = {"WCH_NETX", "WCH_NETX_PAYLOAD=1568u",
                       "NX_DRIVER_DEFERRED_PROCESSING", "NX_ENABLE_LOW_WATERMARK",
                       "NX_ENABLE_DUAL_PACKET_POOL", "NX_ENABLE_INTERFACE_CAPABILITY",
                       "NX_TCP_MAXIMUM_TX_QUEUE=36", "NX_TCP_MAXIMUM_RX_QUEUE=40",
                       "NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND"}
        if build.netx_app in ("client", "v6"):
            nx_required.update(("WCH_NETX_MULTICAST", "WCH_NETX_DHCP" if build.netx_app == "client"
                                else "WCH_NETX_DHCPV6"))
            require("NX_DISABLE_IPV6" not in defines, "双栈客户端不能关闭 IPv6")
        else:
            nx_required.add("NX_DISABLE_IPV6")
        drivers = {groups["Board"] / "ethernet.c", groups["SoC"] / "ethernet.c", mac / "netx_driver.c"}
        require(nx_required <= set(defines) and (directory / "nx_port.h").is_file() and
                drivers <= sources and "ch32h417_eth.c" in {p.name for p in sources},
                f"{target}: NetX Duo 配置或驱动文件不完整，请重新配置")
        groups["NetXPort"] = mac
        generated[directory / "nx_port.h"] = "nx_port.h"
        # 将构建副本列为生成文件，write_project 会据源码清单排除同名原版。
        generated.update(build.netx_generated)
        includes.append(mac)
    if uses_network or uses_usbx:
        config, = proj["buildConfig"]["configurations"]
        use_lto = uses_network and build.netx_app in ("tls13", "websecure", "ssh", "wss")
        if use_lto:
            config["optimization"]["link_time_optimizer"] = True
        for kind in ("clinker", "cpplinker"):
            misc = config[kind]["miscellaneous"]
            extra = misc.get("other_linker_flags", "")
            if use_lto:
                extra += " -flto -flto-partition=one -Os -msave-restore"
            misc["other_linker_flags"] = (extra + " -Wl," + build.version_flags).strip()
    project = write_project(build, output, proj, sources=sources, groups=groups, generated=generated,
                            includes=includes, defines=defines)
    print(target, len(sources), "sources", relative(project, ROOT))


def export_dual(build):
    """@brief 分开生成已配置的模式，保持 Run_Core 与原厂枚举一致。"""
    template = (build.board.evt / "GPIO/GPIO_Toggle/GPIO_Toggle.wvsln").read_text(encoding="utf-8-sig")
    if build.netx_app == "ssh":
        print("注意：Generated/ssh_client.h 和固件含临时测试凭据，请勿提交或分发。")
    elif build.example == "netx_secure" and not build.peer_trust:
        print("注意：V5F 工程的 Generated/netx_credentials.h 和固件含测试私钥，请勿提交或分发。")
    for mode, (name, targets) in enumerate(H4.items()):
        if targets[0] not in build.images:
            continue
        folder = build.directory / "mrs3" / name
        for target, core in zip(targets, ("V3F", "V5F")):
            export_core(build, folder, target, core, mode)
        lines = [line for line in template.splitlines() if mode or not line.endswith("V5F")]
        (folder / ("ThreadX_" + name + ".wvsln")).write_text("\n".join(lines) + "\n", encoding="utf8")


def generate(directory, expected=None):
    """@brief 校验目标身份，模板和编译单元的选择交给对应系列。"""
    build = Build(directory.resolve(), expected)
    return export_single(build) if build.board.series == "single" else export_dual(build)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    add_target(parser, default=None)
    args = parser.parse_args()
    generate(args.directory, args.target)
