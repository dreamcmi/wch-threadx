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
from pathlib import Path

from fetch import ECLIPSE_PACKAGES, MRS_ROOT, filex_sources, levelx_sources, package_zip
from target import CATALOG, ROOT, VERSIONS, abi, add_target, cmake_enabled, require, sdk_lock, select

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
CONFIGS = ROOT / "configs"
SOC = ROOT / "soc"
SOC_COMMON = SOC / "common"
SOC_H4 = SOC / "ch32h4"
EXAMPLES = ROOT / "examples"
AMP = "ThreadX/Platform/DualCoreAMP"
BASIC = "ThreadX/Thread/SingleThread"
USER = "ThreadX/Platform/UserMode"
# @brief 与 cmake/examples.cmake 的短名入口对应，后续校验只使用规范路径。
ALIASES = {
    "basic": BASIC, "timer": "ThreadX/Timer/NotifyThread", "queue": "ThreadX/Queue/ProducerConsumer",
    "user_mode": USER, "amp": AMP, "filex": "FileX/Storage/RamDisk",
    "levelx": "LevelX/FileX/NorFileSystem", "netx": "NetX/Performance/ThroughputBench",
    "netx_crypto": "NetX/Crypto/Standalone",
}
NX = ROOT / "third_party" / ("netxduo-" + VERSIONS["NX_TAG"].removeprefix("v"))
FX = ROOT / "third_party" / ("filex-" + VERSIONS["FX_TAG"].removeprefix("v"))
LX = ROOT / "third_party" / ("levelx-" + VERSIONS["LX_TAG"].removeprefix("v"))
# @brief 旧版工程也可能留下受管副本，切换示例时只清理标记相符的文件。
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
        self.user = cmake_enabled(self.options["WCH_USER_MODE"])
        # 配置失败时缓存可能已经更新，不能用旧工程掩盖无效的控制器选项。
        require(self.options.get("WCH_USBX_PORT", "HS") in ("HS", "FS"),
                "WCH_USBX_PORT 必须为 HS 或 FS，请重新配置")
        for key in ("WCH_USBX_WINUSB", "WCH_USBX_CDC_STREAM", "WCH_USBX_V317_GAP"):
            value = self.options.get(key, "OFF").upper()
            if key == "WCH_USBX_V317_GAP" and value == "AUTO":
                require(board.series == "single", "WCH_USBX_V317_GAP 仅用于单核目标，请重新配置")
                continue
            require(cmake_enabled(value) or value in {"OFF", "FALSE", "NO", "N", "0"},
                    f"{key} 配置无效，请重新配置")
        choice = self.options["WCH_EXAMPLE"]
        if choice == "auto":
            choice = USER if self.user else BASIC
        elif choice == "usbx":
            winusb = cmake_enabled(self.options.get("WCH_USBX_WINUSB", "OFF"))
            choice = "USBX/Device/WinUsbBulk" if winusb else "USBX/Device/CdcAcmEcho"
        self.example = example = ALIASES.get(choice, choice)
        require(re.fullmatch(r"(ThreadX|TraceX|FileX|LevelX|NetX|USBX)(/[A-Za-z][A-Za-z0-9]*){2}", example)
                and info.get("example") == example and (EXAMPLES / example / "example.c").is_file(),
                "示例路径、构建缓存或清单不符，请用当前 CMake 重新配置")
        require((not self.user or example in (USER, AMP)) and (example != USER or self.user)
                and (example != AMP or board.series == "dual"), "用户态或 AMP 示例选择不符")
        component, category, name = example.split("/")
        self.component = component
        self.usbx_port = self.options.get("WCH_USBX_PORT") if component == "USBX" else None
        self.usbx_classes = []
        self.composite = component == "USBX" and category == "Composite"
        self.levelx_media = self.options.get("WCH_LEVELX_MEDIA", "RAM")
        self.levelx_mode = None
        self.standalone = component == "NetX" and category == "Crypto"
        self.network = component == "NetX" and not self.standalone
        self.secure = self.network and (category in ("TLS", "HTTPS") or example == "NetX/MQTT/TlsClient")
        self.ipv6 = self.network and category == "IPv6"
        self.eth = False
        self.addons = []
        # dual/target.cmake 在处理用户追加的 Addons 之前确定是否保留 V3F 独立镜像。
        v5_only = component in ("FileX", "LevelX") or self.secure or self.ipv6
        libraries = []
        fields = dict(series=board.series, soc=board.soc, port=board.port, evt=board.lock["WCH_LABEL"],
                      threadx=board.lock["TX_TAG"], commit=board.lock["TX_REV"])
        if component == "USBX":
            if category == "Device" and name in ("Audio", "Video", "IsoLoopback"):
                require(self.usbx_port in board.iso_ports, f"{board.name} 未登记所选 USBX 等时设备口")
            elif board.name in ("ch32x315mcu6", "ch585m", "ch592f"):
                require(self.usbx_port in board.iso_ports and example == "USBX/Device/CdcAcmEcho",
                        f"{board.name} 仅支持 CDC ACM 回显和等时示例")
            else:
                require(board.name in ("ch32v317wcu6", "ch32h417qeu6") and self.usbx_port in ("HS", "FS")
                        and (not self.composite or self.usbx_port == "HS"), "USBX 控制器或目标不符")
            if board.sdk not in ("V307", "H417"):
                require(not any(cmake_enabled(self.options.get(key, "OFF"))
                                for key in ("WCH_USBHS_FAST_IRQ", "WCH_USBFS_FAST_IRQ")),
                        f"{board.name} 的 USBX 设备中断必须使用 ThreadX 统一入口")
            classes = {"CdcAcmEcho": "cdc_acm", "PowerAndDescriptors": "cdc_acm", "WinUsbBulk": "winusb",
                       "Audio": "audio", "Video": "video", "IsoLoopback": "winusb",
                       "Dfu": "dfu", "CdcHid": "cdc_acm;hid",
                       "CdcMsc": "cdc_acm;storage", "DualCdc": "cdc_acm"}.get(name)
            if example in ("USBX/Device/WinUsbMultiBulk", "USBX/Device/WinUsbSerial"):
                require(board.name == "ch32h417qeu6" and self.usbx_port == "HS",
                        "七路 WinUSB 需要 CH32H417QEU6 的高速口")
                classes = "winusb"
            if example == "USBX/Composite/MultiCdc":
                require(board.name == "ch32h417qeu6" and self.usbx_port == "HS",
                        "七路 CDC 需要 CH32H417QEU6 的高速口")
                classes = "cdc_acm"
            if example == "USBX/Performance/ThroughputBench":
                require(board.name == "ch32h417qeu6" and self.usbx_port == "HS",
                        "USBX 吞吐测试需要 CH32H417QEU6 的高速口")
                classes = "winusb" if cmake_enabled(self.options.get("WCH_USBX_WINUSB", "OFF")) else "cdc_acm"
            if name.startswith(("Hid", "Msc")):
                classes = "hid" if name.startswith("Hid") else "storage"
            require(classes, f"未登记的 USBX 设备类 {name}")
            self.usbx_classes = classes.split(";")
            fields.update(usbx_port=self.usbx_port, usbx_classes=classes)
            if cmake_enabled(self.options.get("WCH_USBX_USBD", "OFF")):
                fields["usbx_controller"] = "USBD"
            elif cmake_enabled(self.options.get(f"WCH_USBX_{self.usbx_port}2", "OFF")):
                fields["usbx_controller"] = f"USB{self.usbx_port}2"
            libraries.append("UX")
        if component == "NetX":
            libraries.append("NX")
            if self.network:
                eth_targets = ("ch32v307vct6", "ch32v317wcu6", "ch32h417qeu6")
                driver = self.options["WCH_NETX_DRIVER"]
                if driver == "auto":
                    driver = "ETH" if board.name in eth_targets else "RAM"
                self.eth = driver == "ETH"
                require(driver == "RAM" or (self.eth and board.name in eth_targets), "网络驱动与板型不符")
                fields["netx_driver"] = driver
                if category in ("DHCP", "DNS", "mDNS", "MQTT", "SNTP"):
                    self.addons.append(category.lower())
                elif category in ("HTTP", "HTTPS", "FTP", "TFTP"):
                    addon = "web" if category.startswith("HTTP") else category.lower()
                    self.addons.append(addon if name == "Server" else addon + "_client")
                v5_only = v5_only or bool(self.addons)
                extra = self.options.get("WCH_NETX_ADDONS", "").lower().split(";")
                self.addons = list(dict.fromkeys(self.addons + [a for a in extra if a]))
                self.addons = [a for a in self.addons if not a.endswith("_client")
                               or a.removesuffix("_client") not in self.addons]
                require(all(re.fullmatch("[a-z][a-z0-9_]*", a) for a in self.addons)
                        and info.get("netx_addons", []) == self.addons, "NetX Addons 选择与清单不符")
        if (component == "FileX" or example.startswith("LevelX/FileX/") or
                {"web", "http", "ftp", "tftp"}.intersection(self.addons)):
            libraries.append("FX")
        if component == "LevelX" or example in ("FileX/Storage/NorFlash", "FileX/Storage/NandFlashSimulated"):
            libraries.append("LX")
            if category == "NAND" or name in ("NandFileSystem", "NandFlashSimulated"):
                self.levelx_mode = "NAND_RAM"
            elif name in ("NorFlash", "DriverAdapter") or (name == "NorFileSystem" and
                                                           self.levelx_media != "RAM"):
                self.levelx_mode = "NOR_HW"
                require(board.name == "ch32v307rct6" and self.levelx_media in ("SPI", "INTERNAL") or
                        board.name == "ch32h417qeu6" and self.levelx_media == "INTERNAL",
                        "真实 NOR 驱动与板型不符")
                if board.series == "single":
                    from single.prepare import STORAGE_CLOCKS
                    self.storage_mhz = info.get("storage_mhz")
                    require(type(self.storage_mhz) is int and self.storage_mhz in STORAGE_CLOCKS and
                            self.options.get("WCH_STORAGE_MHZ") == str(self.storage_mhz),
                            "存储时钟与镜像清单不一致，请重新配置")
                    self.storage_clock = STORAGE_CLOCKS[self.storage_mhz]
            else:
                self.levelx_mode = "NOR_RAM"
            fields["levelx_mode"] = self.levelx_mode

        self.libraries = {ECLIPSE_PACKAGES[k] for k in libraries}
        self.version_flags = ",".join("--undefined=_" + k.lower() + "_version_id" for k in libraries
                                      if not self.standalone and k != "LX")
        for key in ("NX", "UX", "FX", "LX"):
            package = ECLIPSE_PACKAGES[key]
            if key in libraries:
                fields[package] = VERSIONS[key + "_TAG"]
                fields[package + "_commit"] = VERSIONS[key + "_REV"]
            else:
                require(package not in info and package + "_commit" not in info, f"清单含多余组件 {package}")
        # 与 dual/images.cmake 一致，V5Only 必须包含引导核，USBX 和片内 NOR 不生成 AMP。
        if board.series == "single":
            images = ["single"]
        else:
            images = [] if v5_only else list(H4["V3Only"])
            if self.usbx_port != "FS":
                images.extend(H4["V5Only"])
            if not self.usbx_port and self.levelx_mode != "NOR_HW":
                images.extend(H4["AMP"])
        self.images = images
        fields.update(images=images, kernels=[n for n in images if n != "v5f_boot"])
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
        require(units == self.units.keys(), f"编译清单与目标不符 {units ^ self.units.keys()}，请重新配置")
        self.check_trace(units)
        for name in images:
            self.check_role(name)
        if self.component == "NetX":
            self.check_netx()

    def check_trace(self, units):
        """@brief 配置失败时缓存可能已经更新，导出前逐个核对旧编译清单中的追踪宏。"""
        symbols = []
        automatic = cmake_enabled(self.options.get("WCH_TRACE", "OFF"))
        if automatic or self.component == "TraceX":
            clock = self.options.get("WCH_TRACE_CLOCK")
            require(clock in ("timer", "sequence"), "WCH_TRACE_CLOCK 无效，请重新配置")
            symbols.append("TX_ENABLE_EVENT_TRACE")
            for key in (("WCH_TRACE_BYTES", "WCH_TRACE_OBJECTS") if automatic else ()):
                value = self.options.get(key, "")
                require(re.fullmatch("[1-9][0-9]*", value), f"{key} 无效，请重新配置")
                symbols.append(f"{key}={value}")
            if clock == "timer":
                require((SOC_COMMON / "trace_clock.h").is_file(), "缺少 TraceX 计时头文件")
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
        require((CONFIGS / "ch32h4_timers.h").is_file(), "缺少 H4 时基配置头文件")
        timers = self.options.get("WCH_H4_TIMERS", "").split(",")
        require(len(timers) == 2 and all(re.fullmatch("255|[2-7]", t) for t in timers)
                and (timers[0] == "255" or timers[0] != timers[1]), "双核时基配置无效，请重新配置")
        rows = [row for unit, group in self.units.items() if unit.removesuffix("_evt") in images for row in group]
        for core, value in zip(("V3F", "V5F"), timers):
            key = f"WCH_{core}_TIM"
            option = self.options[key].lower()
            require(option in ("auto", value) or (option == "systick" and value == "255"), f"{key} 与缓存不符")
            check_define(rows, key, value)

    def uses_libraries(self, name):
        """@brief V5F 的引导核和 AMP 的 V3F 配套示例不链接应用中间件。"""
        return bool(self.libraries) and name not in ("v5f_boot", "amp_v3f")

    def check_role(self, name):
        """@brief 按运行核复核完整示例、平台入口、组件公共层与可选软中断。"""
        rows = self.units[name]
        actual = {Path(row["file"]) for row in rows if Path(row["file"]).is_relative_to(EXAMPLES)}
        if name == "v5f_boot":
            require(not actual, "V5F 引导核不能包含应用示例")
            check_define(rows, "WCH_IMAGE_ROLE", "boot")
            return
        choice = self.example
        if name in H4["AMP"]:
            if self.user or (name == "amp_v3f" and self.libraries):
                choice = AMP
        elif choice == AMP:
            choice = BASIC
        check_define(rows, "WCH_IMAGE_ROLE", choice.lower().replace("/", "_"))
        component = choice.split("/")[0]
        platform = EXAMPLES / "platform/wch"
        expected = {platform / "example_app_entry.c", platform / "example_platform_wch.c"}
        folders = [EXAMPLES / "common/src", EXAMPLES / choice, EXAMPLES / component / "common"]
        if choice == "FileX/Storage/NandFlashSimulated":
            expected.add(EXAMPLES / "LevelX/common/lx_example_common.c")
        if choice.startswith("LevelX/FileX/") or re.fullmatch("NetX/(HTTPS?|T?FTP)/Server", choice):
            folders.append(EXAMPLES / "FileX/common")
        for folder in folders:
            expected.update(folder.glob("*.c"))
        swi = choice.startswith(("ThreadX/Semaphore/IsrSync", "ThreadX/EventFlags/IsrNotify",
                                 "ThreadX/Interrupt/Isr", "TraceX/Interrupt/IsrTrace"))
        if swi:
            expected.add(platform / "example_swi_vector.S")
        symbols, includes = compile_options(rows, self.board)
        require(("WCH_EXAMPLE_SWI" in symbols) == swi and actual == expected
                and {EXAMPLES / choice, EXAMPLES / "common/include"} <= set(includes),
                f"{name}: 示例源码、目录或软中断配置与 {choice} 不符，请重新配置")

    def check_netx(self):
        """@brief 按运行模式、实际驱动及 Addons 核对 NetX 组件，不把 RAM 驱动当作 ETH。"""
        standalone, secure = self.standalone, self.secure
        crypto_rng = standalone and self.board.name == "ch32h417qeu6"
        symbols, paths = compile_options(self.units["netxduo"], self.board)
        require(("NX_CRYPTO_STANDALONE_ENABLE" in symbols) == standalone and
                ("WCH_NETX" in symbols) == self.eth and
                ("WCH_NETX_USE_RAM_DRIVER" in symbols) == (self.network and not self.eth) and
                ("WCH_NETX_RANDOM" in symbols) == ((secure or standalone) and self.board.name == "ch32h417qeu6") and
                ("NX_SECURE_ENABLE" in symbols) == secure and
                ("WCH_NETX_SERVICE" in symbols) == (self.eth and self.board.series == "dual"
                                                   and self.example != ALIASES["netx"]),
                "NetX 运行模式与库配置不符，请重新配置")
        if self.network:
            require(("NX_DISABLE_IPV6" not in symbols) == self.ipv6 and
                    "NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND" in symbols,
                    "NetX 地址族或节拍配置不符")
        self.netx_groups = {}
        headers = []
        if self.network:
            self.netx_groups["NetX"] = NX / "common/src"
            headers.append(NX / "common/inc/nx_api.h")
        if standalone or secure:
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
        if secure:
            tls = NX / "nx_secure"
            self.netx_groups["Secure"] = tls / "src"
            headers.extend((tls / "inc/nx_secure_tls_api.h", tls / "ports/nx_secure_port.h"))
            require({"NX_SECURE_ENABLE", "NX_SECURE_ENABLE_ECC_CIPHERSUITE",
                     "NX_SECURE_ENABLE_AEAD_CIPHER"} <= set(symbols), "NetX Secure 配置不完整，请重新配置")
            if self.board.name == "ch32h417qeu6":
                port = self.directory / "nx_port.h"
                require(port.is_file() and b'#include "netx_random.h"' in port.read_bytes(),
                        "NetX Secure 端口缺少硬件随机数绑定，请重新配置")
        sources = {p for folder in self.netx_groups.values() for p in folder.glob("*.c")}
        for addon in self.addons:
            subdir = {"bsd": "BSD", "dhcpv6": "dhcp"}.get(addon, addon.removesuffix("_client"))
            folder = NX / "addons" / subdir
            self.netx_groups["Addon_" + subdir] = folder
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
        if secure:
            original, marker = NETX_COPIES["netx_secure"]
            replacement = self.directory / original.name
            require(original in sources, f"NetX 上游缺少 {original.name}，请重新配置")
            check_netx_copy(replacement, marker)
            sources.remove(original)
            sources.add(replacement)
            self.netx_generated[replacement] = original.name
        require(sources == {Path(r["file"]) for r in self.units["netxduo"]},
                "NetX 编译清单与组件选择不符，请重新配置")
        require(all(p.parent in paths and p.is_file() for p in headers), "NetX 头文件不完整，请重新配置")


def relative(path, base):
    """@brief 使用相对路径，保持整个工作区可移动。"""
    return Path(os.path.relpath(path, base)).as_posix()


def project_sources(build, name, *, kernel="threadx"):
    """@brief 按应用、原厂库和内核的顺序合并编译目标，防止混入其他镜像的依赖。"""
    board = build.board
    units = [name, name + "_evt"]
    if build.uses_libraries(name):
        units.extend(sorted(build.libraries))
    if kernel:
        units.extend((kernel, board.port))
    require(set(units) <= build.units.keys(), f"{name}: 缺少编译目标 {set(units) - build.units.keys()}")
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
    soc = SOC_H4 if board.series == "dual" else SOC_COMMON
    # V5F 的引导核只负责启动，不链接 ThreadX 的节拍和中断入口。
    expected = {soc / "tick.c", soc / "vectors.S"} if kernel else set()
    actual = {p for p in sources if p.name in ("tick.c", "vectors.S") and p.is_relative_to(SOC)}
    require(actual == expected,
            f"{name}: 节拍或中断入口与运行核不符，请重新配置")
    if kernel:
        for path in (board.arch_dir / "context.S", board.port_dir / "dispatch.c"):
            require(path in sources, f"MRS 缺少端口源码 {path.name}，请重新配置并构建")
    # 应用的私有 -I 需排在库路径前。不同目标允许增加宏，同名宏的取值不得冲突。
    symbols, paths = {}, {}
    for unit in units:
        flags, includes = compile_options(build.units[unit], board)
        if board.series == "single" and unit != name:
            # 软中断入口只属于应用，其余公共宏应通过 abi 同步到内核、EVT 和组件库。
            require(set(flags) == set(symbols.values()) - {"WCH_EXAMPLE_SWI"},
                    f"{unit}: 公共宏与单核应用不一致，请重新配置")
        for flag in flags:
            key = flag.partition("=")[0]
            require(symbols.setdefault(key, flag) == flag, f"{name}: 编译目标之间的 {key} 定义冲突")
        paths.update(dict.fromkeys(includes))
    require(soc in paths, f"{name}: 缺少芯片层头文件目录 {soc}，请重新配置")
    return sources, list(symbols.values()), list(paths)


def sync_generated(build, folder, generated):
    """@brief 同一构建目录切换示例时，避免 MRS 自动编译旧副本或引入旧端口头。"""
    require(folder.resolve() == folder, "工程生成目录不能是符号链接")
    for name in ("ssh_client.h", "netx_credentials.h", "netx_trust.h"):
        dest = folder / name
        if dest.exists() or dest.is_symlink():
            require(dest.is_file() and dest.resolve() == dest, f"生成文件路径无效 {dest}")
            with dest.open("rb") as source:
                header = source.read(512)
            guard = "WCH_" + name.upper().replace(".", "_")
            require(f"@file {name}".encode() in header and f"#ifndef {guard}".encode() in header,
                    f"{dest} 不是自动生成的凭据，请保留原件并改用独立构建目录")
            dest.unlink()
    managed = {path.name: marker for path, marker in NETX_COPIES.values()}
    managed["nx_crypto_port.h"] = b'#include "netx_random.h"'
    for name, marker in managed.items():
        old = folder / name
        if old.exists() or old.is_symlink():
            check_netx_copy(old, marker)
            if name == "nx_crypto_port.h":
                previous = build.directory / "crypto" / name
                require(previous.is_file() and previous.resolve() == previous and
                        old.read_bytes() == previous.read_bytes(),
                        f"{old} 与生成的 Crypto 端口头不同，请保留原件并使用独立构建目录")
            if name not in generated.values():
                old.unlink()
    msc = folder / MSC_NAME
    if msc.exists() or msc.is_symlink():
        check_msc_copy(msc)
        if MSC_NAME not in generated.values():
            msc.unlink()
    for src, name in generated.items():
        dest = folder / name
        require(not dest.is_symlink() and dest.resolve() == dest, f"生成文件路径无效 {dest}")
        with tempfile.NamedTemporaryFile(dir=folder, delete=False) as temp:
            path = Path(temp.name)
        try:
            shutil.copyfile(src, path)
            path.replace(dest)
        finally:
            path.unlink(missing_ok=True)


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
        dirs.remove(src)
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
    generated[build.directory / "firmware_versions.h"] = "firmware_versions.h"
    sync_generated(build, folder, generated)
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
    """@brief 同一 CMake 目标内的编译单元须使用相同的宏和头文件路径。"""
    options = set()
    for item in commands:
        cmd = item["command"]
        flags = tuple(re.findall(r"(?:^|\s)-D(\S+)", cmd))
        includes = tuple(a or b for a, b in
                         re.findall(r'(?: -I ?| -isystem )(?:"([^"]+)"|(\S+))', cmd))
        options.add((flags, includes))
    # 按原始选项去重后再解析路径，兼容同一目录的不同写法，减少 NetX Duo 工程的磁盘访问。
    options = {(flags, tuple(Path(p).resolve() for p in paths)) for flags, paths in options}
    require(len(options) == 1, "MRS 工程要求所有编译单元使用相同的宏和头文件路径")
    symbols, includes = options.pop()
    require("WCH_BOARD_ID=" + board.name in symbols and "TX_INCLUDE_USER_DEFINE_FILE" in symbols,
            "MRS 缺少目标或 ThreadX 宏")
    # 共用 tx_user.h 按芯片系列和 SRAM 容量裁剪，C 和汇编必须选中同一套配置。
    selector = "WCH_SOC_CH32H4" if board.series == "dual" else f"WCH_RAM_KB={board.ram}"
    require([s for s in symbols if s.partition("=")[0] in ("WCH_SOC_CH32H4", "WCH_RAM_KB")] == [selector]
            and CONFIGS in includes and (CONFIGS / "tx_user.h").is_file(),
            f"{board.name}: ThreadX 配置目录、芯片系列或 SRAM 容量不符，请重新配置")
    if "WOLFSSL_USER_SETTINGS" in symbols:
        settings = CONFIGS / "ssh/user_settings.h"
        require(settings.parent in includes and settings.is_file(), "SSH 配置头文件不完整，请重新配置")
    port_paths = {p for p in includes if p.is_relative_to(board.port_dir)}
    require(port_paths == {board.port_dir, board.arch_dir}, "青稞端口头文件路径不匹配，请重新配置并构建后再导出")
    require(all(p.is_dir() for p in includes), "MRS 头文件目录缺失")
    return list(symbols), includes


def usb_drivers(sources):
    """@brief 核对板级 USB 初始化、芯片层计时和中断入口，以及 DCD 源文件。"""
    names = {"usbfs.c", "usbhs.c", "usbfs_gap.c", "usbhs_gap.c", "usb_gap_tmr2.c",
             "usbfs_irq.S", "usbhs_irq.S"}
    return {p for p in sources if p.name in names or p.is_relative_to(ROOT / "ports/usbx")}


MSC_NAME = "ux_device_class_storage_thread.c"


def check_msc_copy(path):
    """@brief 检查高速 MSC 的 CBW 接收容量修正，禁止同时编入原版与构建副本。"""
    source = ROOT / "third_party" / ("usbx-" + VERSIONS["UX_TAG"].removeprefix("v"))
    original = (source / "common/usbx_device_classes/src" / MSC_NAME).read_bytes().replace(b"\r\n", b"\n")
    old = b"_ux_device_stack_transfer_request(transfer_request, 64, 64)"
    mps = b"endpoint_out->ux_slave_endpoint_descriptor.wMaxPacketSize"
    new = b"_ux_device_stack_transfer_request(transfer_request, " + mps + b", " + mps + b")"
    require(path.is_file() and path.resolve() == path and original.count(old) == 1
            and path.read_bytes().replace(b"\r\n", b"\n") == original.replace(old, new),
            f"{path} 与 USBX 生成副本不符，请核对文件并重新配置")


def check_usbx(build, sources, symbols, paths, generated):
    """@brief 核对设备类、控制器和中断入口，使用 CMake 修改过的 MSC 接收副本。"""
    board = build.board
    expected_usb = set()
    ch5xx = board.sdk.startswith(("CH57", "CH58", "CH59"))
    usb_board = None
    usbd = cmake_enabled(build.options.get("WCH_USBX_USBD", "OFF"))
    iso = build.example in ("USBX/Device/Audio", "USBX/Device/Video", "USBX/Device/IsoLoopback")
    if build.usbx_port:
        expected_usb.update(("WCH_USBX", "UX_INCLUDE_USER_DEFINE_FILE"))
        if board.series == "single":
            pma = CATALOG["usbx_usbd"]
            if usbd:
                require(iso and build.usbx_port == "FS" and board.name in pma["only"] + pma["optional"],
                        "独立 USBD 只开放已登记的全速等时设备")
                expected_usb.add("WCH_USBX_USBD")
                usb_board = "usbd"
            else:
                require(board.name not in pma["only"], "当前封装只支持独立 USBD")
                usb_board = board.usb_profile.get(build.usbx_port)
            if board.sdk != "V307":
                expected_usb.add("WCH_USBX_" + board.sdk)
            if board.name == "ch564c":
                expected_usb.add("WCH_USBX_CH564C")
            if usb_board == "ch5xx":
                expected_usb.add("WCH_USBX_CH5XX")
            if board.name in (pma["shared_sdi"] if usbd else CATALOG["usbx_shared_sdi"]):
                expected_usb.add("WCH_USBFS_SHARED_SDI")
            for port in ("HS", "FS"):
                option = "WCH_USBX_" + port + "2"
                if cmake_enabled(build.options.get(option, "OFF")):
                    require(board.name in CATALOG["usbx_" + port.lower() + "2"] and build.usbx_port == port,
                            f"当前目标没有第二个 USB{port} 控制器")
                    expected_usb.add(option)
        if iso:
            expected_usb.add("WCH_USBX_ISO")
            if (ch5xx or usbd or board.sdk in ("X035", "CH643")) and build.usbx_port == "FS":
                expected_usb.add("WCH_USBFS_ISO_SMALL")
        if ch5xx:
            require("TX_NO_WFI" in symbols, f"{board.name} USBX 缺少 TX_NO_WFI，请重新配置")
        if "winusb" in build.usbx_classes:
            expected_usb.add("WCH_USBX_WINUSB")
        elif build.usbx_classes != ["cdc_acm"]:
            expected_usb.update(("WCH_USBX_CUSTOM_CLASSES", "UX_DEVICE_ENDPOINT_BUFFER_OWNER=0"))
    # 按芯片和控制器独立核对 CMake 选出的 IP、源文件和计时能力。
    if build.usbx_port == "FS":
        driver = "usbd_pma.c" if usbd else "usbfs_packet_dma.c"
        expected_usb.add("WCH_USBX_FS")
        if board.sdk in ("CH585", "CH592") and board.name != "ch592d":
            expected_usb.add("WCH_USBFS_RX_GAP")
        elif board.series == "dual":
            expected_usb.update(("WCH_USBX_H417", "WCH_USBFS_RX_GAP"))
            fast = build.options.get("WCH_USBFS_FAST_IRQ_ACTIVE")
            require(fast in ("ON", "OFF"), "缺少 H417 USBFS 中断配置，请重新配置")
            if fast == "ON":
                require(not iso and cmake_enabled(build.options.get("WCH_USBFS_FAST_IRQ", "OFF")) and
                        not cmake_enabled(build.options.get("WCH_TRACE", "OFF")),
                        "H417 USBFS 快速中断与缓存不符，请重新配置")
                expected_usb.add("WCH_USBFS_FAST_IRQ")
    elif build.usbx_port == "HS" and board.sdk in ("H417", "X315", "CH585", "V407", "V205", "CH587", "CH564"):
        driver = "usbhs_burst_dma.c"
        expected_usb.update(("WCH_USBX_HS", "WCH_USBHS_BURST"))
        if board.sdk in ("H417", "X315", "CH585"):
            expected_usb.add("WCH_USBHS_RX_GAP")
        if board.sdk == "X315":
            expected_usb.add("WCH_USBX_X315")
            require("TX_NO_WFI" in symbols, "X315 USBHS 缺少 TX_NO_WFI，请重新配置")
        elif board.soc == "ch32h417":
            expected_usb.add("WCH_USBX_H417")
    elif build.usbx_port == "HS" and board.sdk == "CH569":
        require(iso and "TX_NO_WFI" in symbols, "CH569 USBHS 只开放等时示例并保持内核运行")
        driver = "usbhs_ch569.c"
        expected_usb.add("WCH_USBX_HS")
    elif build.usbx_port:
        require(board.sdk == "V307" and board.define == "CH32V30x_D8C", "未登记的 USBHS 控制器")
        driver = "usbhs_pingpong_dma.c"
        expected_usb.update(("WCH_USBX_HS", "WCH_USBHS_PINGPONG"))
        if (not iso and not build.composite and build.integer and
                cmake_enabled(build.options.get("WCH_USBHS_FAST_IRQ", "OFF")) and
                cmake_enabled(build.options["WCH_FAST_SWITCH"]) and
                not cmake_enabled(build.options.get("WCH_TRACE", "OFF"))):
            expected_usb.add("WCH_USBHS_FAST_IRQ")
    hs_echo = build.usbx_port == "HS" and build.example == "USBX/Device/CdcAcmEcho"
    if build.example in ("USBX/Device/WinUsbMultiBulk", "USBX/Device/WinUsbSerial"):
        expected_usb.update(("UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT", "WCH_USBHS_TX_AF"))
        require("UX_MAX_DEVICE_ENDPOINTS=14" in symbols, "七路 WinUSB 需要 14 个端点地址")
    if build.example == "USBX/Composite/MultiCdc":
        expected_usb.update(("UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT", "WCH_USBHS_TX_AF"))
        require({"UX_MAX_SLAVE_CLASS_DRIVER=7", "UX_MAX_SLAVE_INTERFACES=14",
                 "UX_MAX_DEVICE_INTERFACES=14", "UX_MAX_DEVICE_ENDPOINTS=21",
                 "UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH=512"}.issubset(symbols),
                "七路 CDC 需要 7 个类实例、14 个接口、21 个端点地址和 512 字节控制缓冲")
    if build.example == "USBX/Performance/ThroughputBench" and build.usbx_classes == ["cdc_acm"]:
        expected_usb.add("WCH_USBX_CDC_STREAM")
    if cmake_enabled(build.options.get("WCH_USBX_CDC_STREAM", "OFF")):
        require(hs_echo and "WCH_USBHS_BURST" in expected_usb,
                "连续回显仅用于支持突发 DMA 的高速 CDC ACM，请重新配置")
        expected_usb.add("WCH_USBX_CDC_STREAM")
    gap = build.options.get("WCH_USBX_V317_GAP", "OFF").lower()
    v317_echo = hs_echo and board.soc == "ch32v317"
    if (gap == "auto" and v317_echo) or cmake_enabled(gap):
        require(v317_echo, "TIM2 空闲检测仅用于 V317 高速 CDC ACM，请重新配置")
        expected_usb.add("WCH_USBHS_RX_GAP")
    # 旧版 V317 单口工程可沿用原 DMA 宏。重新导出时要求用当前 CMake 配置。
    selectors = {"WCH_USBX", "UX_INCLUDE_USER_DEFINE_FILE", "WCH_USBX_WINUSB", "WCH_USBX_FS", "WCH_USBX_HS",
                 "WCH_USBX_CUSTOM_CLASSES", "UX_DEVICE_ENDPOINT_BUFFER_OWNER", "WCH_USBFS_ISO_IN",
                 "WCH_USBX_ISO", "WCH_USBFS_ISO_SMALL", "WCH_USBX_CH5XX", "WCH_USBFS_SHARED_SDI",
                 "WCH_USBX_HS2", "WCH_USBX_FS2", "WCH_USBX_USBD", "WCH_USBX_CH564C",
                 *("WCH_USBX_" + name for name in CATALOG["usbx_single"]),
                 "WCH_USBX_DUAL", "WCH_USBX_H417", "WCH_USBX_X315", "WCH_USBX_CH585", "WCH_USBX_CH592",
                 "WCH_USBX_CDC_STREAM", "WCH_USBHS_BURST", "WCH_USBHS_PINGPONG", "WCH_USBHS_DOUBLE_BUFFER",
                 "WCH_USBHS_RX_GAP", "WCH_USBFS_RX_GAP", "UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT",
                 "WCH_USBHS_TX_AF",
                 "WCH_USBX_V317_GAP", "WCH_USBHS_FAST_IRQ", "WCH_USBFS_FAST_IRQ"}
    require(sorted(s for s in symbols if s.partition("=")[0] in selectors) == sorted(expected_usb),
            "USBX 控制器、设备类或中断入口与构建配置不符")
    if not build.usbx_port:
        require(not usb_drivers(sources), "非 USBX 示例含有 USB 驱动")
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
    dcd = ROOT / "ports/usbx" / ("usbd" if usbd else controller)
    board_dir = ROOT / "boards" / board.series
    if board.series == "single":
        require(usb_board, "缺少 USBX 板级配置")
        board_dir /= usb_board
        if board.define == "CH32V30x_D8C" and not usbd:
            require((board_dir / "usb_phy.h").is_file(), "缺少 V317 USB PHY 配置，请重新配置")
    headers = (core / "inc/ux_api.h", ux / "ports/generic/inc/ux_port.h",
               CONFIGS / "ux_user.h", dcd / f"wch_{controller}.h")
    # 驱动通过相对路径引用共用私有头，不将其目录加入应用的头文件搜索路径。
    for name in ("dcd_state.h", "dcd_transfer.h", "dcd_control.h", "dcd_requests.h"):
        require((dcd.parent / name).is_file(), f"USBX 驱动缺少共用头文件 {name}")
    if build.usbx_port == "FS" and not usbd:
        regs = "ch5xx" if ch5xx or board.sdk == "V103" else "x035" if board.sdk in ("X035", "CH643") else "ch32"
        headers += (dcd / f"usbfs_regs_{regs}.h",)
    elif build.usbx_port == "HS":
        headers += (dcd / "usbhs_common.h",)
        if board.sdk in ("CH585", "CH587", "CH564"):
            headers += (dcd / "usbhs_regs_burst.h",)
        if board.sdk in ("CH585", "CH587"):
            headers += (dcd / "usbhs_regs_ch585.h",)
        elif board.sdk == "CH564":
            headers += (dcd / "usbhs_regs_ch564.h",)
            require("TX_NO_WFI" in symbols, "CH564 USBHS 缺少 TX_NO_WFI")
    if board.sdk in ("V307", "X315") and "WCH_USBHS_RX_GAP" in expected_usb:
        require((SOC_COMMON / "usb_gap_tim2.h").is_file(), "USBHS 缺少 TIM2 计时头文件")
    require(all(p.parent in paths and p.is_file() for p in headers), "USBX 配置不完整，请重新配置")
    drivers = {board_dir / (controller + ".c"), dcd / driver}
    peripheral = (board.evt if board.sdk == "CH564" else board.evt / "SRC") / "Peripheral/src"
    if board.series == "dual":
        drivers.update((SOC_H4 / f"{controller}_gap.c", SOC_H4 / f"{controller}_irq.S"))
        require((SOC_H4 / "usb_gap_tim6.h").is_file() and peripheral / "ch32h417_gpio.c" in sources,
                "H417 USBX 缺少包间隔计时头文件或原厂 GPIO 驱动，请重新配置")
        require("WCH_V3F_TIM=6" not in symbols and
                (build.usbx_port == "FS" or "WCH_V5F_TIM=6" not in symbols),
                "H417 USBX 运行核需要独占 TIM6，请重新配置")
        clock_driver = peripheral / "ch32h417_rcc.c"
    else:
        device = build.directory / "device"
        header = (device / "wch_device.h").read_text(encoding="utf8").splitlines()
        freq = board.usb_profile["mhz"] * 1000000
        source = board.usb_profile["clock"]
        clock = peripheral / "CH56x_clk.c" if board.sdk == "CH569" else device / "clock.c"
        if board.name == "ch564c":
            body = clock.read_bytes()
            require(b"#define HSE_VALUE 20000000u" in body and b"ETH->PHY_CR" not in body and
                    b"USB_PLL_SOURCE_SELECT(USB_PLL_SOURCE_HSE);" in body,
                    "CH564C 的 USB PLL 须直接使用 20 MHz HSE")
        require(clock in sources and f"#define WCH_TIMER_HZ {freq}u" in header and
                f"#define WCH_CLOCK_SOURCE {source}" in header,
                f"{board.name} USBX 时钟或节拍配置不符，请重新配置")
        if board.sdk == "CH569":
            clock_driver = clock
            require(b".usb_dma (NOLOAD)" in (device / "Link.ld").read_bytes(),
                    "CH569 的 USBHS DMA 缓冲须放在 RAMX")
        elif ch5xx:
            clock_driver = clock
            require(f"FREQ_SYS={freq}" in symbols, "USBX 系统时钟不符，请重新配置")
            if source.startswith("CLK_SOURCE_HSE_PLL"):
                require(f"SYSCLK_FREQ={source}" in symbols, "USBX 时钟源不符，请重新配置")
            if board.sdk == "CH585":
                require(b"csrw 0xbc1, zero" in (device / "startup.S").read_bytes(),
                        "CH585M USBX 启动文件缺少中断嵌套配置，请重新配置")
            elif board.sdk == "CH592":
                require(b".text.wch_usbfs_isr" in (device / "Link.ld").read_bytes(),
                        "CH592F USBFS 中断处理函数须放在 SRAM 中，请重新配置")
        else:
            devices = json.loads((SOC_COMMON / "devices.json").read_bytes())["devices"]
            clock_driver = peripheral / (devices[board.sdk]["header"] + "_rcc.c")
        if {"WCH_USBHS_RX_GAP", "WCH_USBFS_RX_GAP"} & expected_usb:
            timer = "TMR2" if ch5xx else "TIM2"
            drivers.add(SOC / "ch5xx/usb_gap_tmr2.c" if ch5xx else SOC / usb_board / "usbhs_gap.c")
            require(build.options.get("WCH_TIM") != "2" and
                    "#define WCH_TIM 2" not in header and "WCH_TIM=2" not in symbols,
                    f"{board.soc} USB{build.usbx_port} 空闲检测独占 {timer}，请重新配置")
    required = {src for prefix in ("ux_system_", "ux_utility_", "ux_trace_", "ux_device_stack_")
                for src in (core / "src").glob(prefix + "*.c")}
    require({"ux_system_initialize.c", "ux_device_stack_initialize.c", "ux_device_stack_transfer_request.c"}
            <= {p.name for p in required}, "USBX 设备栈入口不完整，请重新准备依赖")
    for cls in build.usbx_classes:
        if cls == "winusb":
            require(core / "src/ux_device_stack_microsoft_extension_register.c" in required,
                    "WinUSB 缺少 Microsoft 扩展")
            continue
        prefix = "ux_device_class_" + cls
        header = classes / "inc" / (prefix + ".h")
        selected = set((classes / "src").glob(prefix + ("*.c" if cls == "audio" else "_*.c")))
        require(header.is_file() and header.parent in paths and
                classes / "src" / (prefix + "_entry.c") in selected, f"缺少 USBX 设备类 {cls}")
        required.update(selected)
    if "storage" in build.usbx_classes:
        copy = build.directory / "generated" / MSC_NAME
        check_msc_copy(copy)
        required.remove(classes / "src" / MSC_NAME)
        required.add(copy)
        generated[copy] = MSC_NAME
    units = {Path(r["file"]) for r in build.units["usbx"]}
    require(usb_drivers(sources) == drivers and clock_driver in sources and required == units,
            "USBX 设备栈、设备类或控制器驱动与配置不符，请重新配置")


def check_storage(build, sources, symbols, paths):
    """@brief 检查文件系统源码和介质选择，不将板上另一种存储器的写入驱动混入工程。"""
    if "filex" in build.libraries:
        headers = (FX / "common/inc/fx_api.h", FX / "ports/generic/inc/fx_port.h", CONFIGS / "fx_user.h")
        require({"WCH_FILEX", "FX_INCLUDE_USER_DEFINE_FILE"} <= set(symbols) and
                all(p.parent in paths and p.is_file() for p in headers), "FileX 配置不完整，请重新配置")
        units = {Path(r["file"]) for r in build.units["filex"]}
        require(units == filex_sources(), "FileX 编译单元与官方源码清单不符，请重新配置")
    else:
        require("WCH_FILEX" not in symbols, "未选择 FileX 却启用了文件系统")
    if "levelx" not in build.libraries:
        require("WCH_LEVELX" not in symbols, "未选择 LevelX 却启用了磨损均衡")
        return
    port = ROOT / "ports/levelx"
    series = build.board.series
    headers = (LX / "common/inc/lx_api.h", CONFIGS / "lx_user.h")
    require("LX_INCLUDE_USER_DEFINE_FILE" in symbols and
            all(p.parent in paths and p.is_file() for p in headers), "LevelX 配置不完整，请重新配置")
    units = {Path(r["file"]) for r in build.units["levelx"]}
    require(units == levelx_sources(nand=build.levelx_mode == "NAND_RAM"),
            "LevelX 编译单元与官方源码清单不符，请重新配置")
    flags = {"WCH_LEVELX"}
    expected = set()
    if build.levelx_mode == "NOR_HW":
        flags.update(("WCH_LEVELX_HW", "WCH_LEVELX_" + build.levelx_media))
        board = ROOT / "boards" / series
        if series == "single":
            board /= build.board.soc
            device = build.directory / "device"
            clock = device / "clock.c"
            header = (device / "wch_device.h").read_text(encoding="utf8").splitlines()
            require(clock in sources and f"#define WCH_TIMER_HZ {build.storage_mhz * 1000000}u" in header and
                    f"#define WCH_CLOCK_SOURCE {build.storage_clock}" in header and
                    re.findall(r"^[ \t]*#define[ \t]+(SYSCLK_\w+)", clock.read_text(encoding="latin1"),
                               re.M) == [build.storage_clock], "存储时钟和节拍配置不一致，请重新配置")
            if build.levelx_media == "SPI":
                expected.update((board / "spi_bus.c", ROOT / "ports/storage/spi_nor.c"))
            else:
                require(SOC in paths and (SOC / "ch32v30x/internal_nor.h").is_file(),
                        "V307 片内 NOR 缺少 soc 头文件目录或 ch32v30x/internal_nor.h，请重新配置")
                expected.update((SOC / "ch32v30x/internal_nor.c",
                                 build.board.evt / "SRC/Peripheral/src/ch32v30x_flash.c"))
        else:
            expected.add(SOC_H4 / "internal_nor.c")
            require(build.board.evt / "SRC/Peripheral/src/ch32h417_flash.c" in sources,
                    "缺少 H417 Flash 驱动")
        expected.update((board / "storage.c", port / "lx_wch_nor.c"))
        if "filex" in build.libraries:
            expected.add(port / "fx_wch_nor.c")
        require({board, port, ROOT / "ports"} <= set(paths), "缺少板级存储头文件目录")
    else:
        flags.add("WCH_LEVELX_NAND_SIM" if build.levelx_mode == "NAND_RAM" else "WCH_LEVELX_NOR_SIM")
    drivers = {"storage.c", "internal_nor.c", "ch32v30x_flash.c", "spi_bus.c", "spi_nor.c",
               "fx_wch_nor.c", "lx_wch_nor.c"}
    require({s for s in symbols if s.startswith("WCH_LEVELX")} == flags and
            {p for p in sources if p.name in drivers} == expected, "存储介质、编译宏或驱动与清单不符")


def export_single(build):
    """@brief 每个构建目录只生成一个单核项目。导出后只用 MRS 打开 .wvproj 即可。"""
    directory, board = build.directory, build.board
    sources, symbols, paths = project_sources(build, "single")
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
    check_usbx(build, sources, symbols, paths, generated)
    check_storage(build, sources, symbols, paths)
    if build.network:
        generated[device / "nx_port.h"] = "nx_port.h"
        generated.update(build.netx_generated)
    if build.eth:
        required = {"WCH_NETX", "TX_NO_WFI", "NX_DRIVER_DEFERRED_PROCESSING",
                    "NX_ENABLE_LOW_WATERMARK", "NX_ENABLE_DUAL_PACKET_POOL",
                    "NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND"}
        require(required <= set(symbols) and (device / "nx_port.h").is_file(),
                "NetX Duo 配置不完整，请重新配置")
        phy = ROOT / "boards/single" / board.soc / "ethernet.c"
        soc = SOC / "ch32v30x"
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
    uses_library = build.uses_libraries(target)
    uses_network = uses_library and build.network
    hardware_rng = (build.secure or build.standalone) and board.name == "ch32h417qeu6"
    sources, defines, paths = project_sources(build, target, kernel=kernel)
    keys = {d.split("=")[0] for d in defines}
    required = {"TX_INCLUDE_USER_DEFINE_FILE", "WCH_V3F_TIM", "WCH_V5F_TIM", f"Core_{core}"}
    require(required <= keys and f"Run_Core={mode}" in defines, f"{target}: {defines}")
    require(("WCH_H4_ETH" in keys) == (build.eth and core == "V3F"),
            f"{target}: WCH_H4_ETH 宏与运行角色不符，请重新配置")
    require(("WCH_NETX" in keys) == (uses_network and build.eth) and
            ("NX_CRYPTO_STANDALONE_ENABLE" in keys) == (uses_library and build.standalone),
            f"{target}: NetX 宏与运行角色不符，请重新配置")
    groups = {"Core": evt / "SRC/Core", "Debug": evt / "SRC/Debug",
              "Startup": evt / "SRC/Startup", "Driver": evt / "SRC/Peripheral/src",
              "System": example / core / "User", "Board": ROOT / "boards" / board.series,
              "SoC": SOC_H4, "Kernel": tx / "common/src",
              "RV32": tx / "ports/risc-v32/gnu/src", "Port": board.port_dir, "Context": board.arch_dir,
              "Example": EXAMPLES / build.example, "Common": EXAMPLES / "common/src",
              "Platform": EXAMPLES / "platform/wch"}
    require(("WCH_NETX_RANDOM" in keys) == hardware_rng and
            (groups["SoC"] / "netx_random.c" in sources) == hardware_rng and
            (groups["Driver"] / "ch32h417_rng.c" in sources) == hardware_rng,
            f"{target}: H417 硬件随机数配置与示例不符，请重新配置")
    require((groups["SoC"] / "fault.S" in sources) == ("WCH_USER_MODE" not in keys),
            f"{target}: fault.S 与运行模式不符，请重新配置并构建后再导出")
    startup = directory / (target + "_startup.S")
    require(startup in sources, f"{target}: 缺少启动汇编")
    generated = {startup: startup.name, directory / (target + ".ld"): "layout.ld"}
    # 工程只引用实际参与本核编译的目录，复制 CMake 生成的端口头和适配源文件。
    generated_dirs = {directory, directory / "crypto"}
    includes = list(dict.fromkeys(output / "Generated" if p in generated_dirs else p for p in paths))
    if uses_library:
        check_storage(build, sources, defines, paths)
        if build.component == "NetX":
            groups.update(build.netx_groups)
            if hardware_rng and build.standalone:
                generated[directory / "crypto/nx_crypto_port.h"] = "nx_crypto_port.h"
        if build.usbx_port:
            check_usbx(build, sources, defines, paths, generated)
    elif build.usbx_port:
        require(not usb_drivers(sources), "V5F 的 V3F 引导工程不应包含 USB 驱动，请重新配置")
    if uses_network:
        generated[directory / "nx_port.h"] = "nx_port.h"
        generated.update(build.netx_generated)
        if build.eth:
            mac = ROOT / "ports/netxduo/eth"
            required = {"WCH_NETX_PAYLOAD=1568u", "NX_DRIVER_DEFERRED_PROCESSING",
                        "NX_ENABLE_LOW_WATERMARK", "NX_ENABLE_DUAL_PACKET_POOL",
                        "NX_ENABLE_INTERFACE_CAPABILITY", "NX_TCP_MAXIMUM_TX_QUEUE=24",
                        "NX_TCP_MAXIMUM_RX_QUEUE=24"}
            drivers = {groups["Board"] / "ethernet.c", groups["SoC"] / "ethernet.c",
                       mac / "netx_driver.c", groups["Driver"] / "ch32h417_eth.c"}
            require(required <= set(defines) and drivers <= sources and mac in paths,
                    f"{target}: NetX Duo 配置或 ETH 驱动文件不完整，请重新配置")
            groups["NetXPort"] = mac
    if uses_library:
        config, = proj["buildConfig"]["configurations"]
        if build.secure:
            config["optimization"]["link_time_optimizer"] = True
        for kind in ("clinker", "cpplinker"):
            misc = config[kind]["miscellaneous"]
            extra = misc.get("other_linker_flags", "")
            if build.secure:
                extra += " -flto -flto-partition=one -Os -msave-restore"
            if build.version_flags:
                extra += " -Wl," + build.version_flags
            misc["other_linker_flags"] = extra.strip()
    # 组件公共层、外设及中间件的目录随示例变化，保留已命名的板级分组。
    missing = {src.parent for src in sources - generated.keys()} - set(groups.values())
    for index, path in enumerate(sorted(missing)):
        groups[f"{path.name}_{index}"] = path
    project = write_project(build, output, proj, sources=sources, groups=groups, generated=generated,
                            includes=includes, defines=defines)
    print(target, len(sources), "sources", relative(project, ROOT))


def export_dual(build):
    """@brief 分开生成已配置的模式，保持 Run_Core 与原厂枚举一致。"""
    template = (build.board.evt / "GPIO/GPIO_Toggle/GPIO_Toggle.wvsln").read_text(encoding="utf-8-sig")
    for mode, (name, targets) in enumerate(H4.items()):
        folder = build.directory / "mrs3" / name
        if targets[0] not in build.images:
            if folder.exists():
                print(f"注意：{folder} 来自其他配置，本次未导出该运行模式。")
            continue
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
