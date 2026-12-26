# SPDX-License-Identifier: Apache-2.0
"""@file mrs.py
@brief 由已构建的单核镜像导出 MRS3 工程。编译目录决定源码、头文件顺序、宏和 ABI。
"""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import zipfile

from target import ROOT, require, sdk_lock
from .device import abi
from .image import Image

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


def relative(path, output):
    """@brief 工程随整个工作区移动，不能写入开发机安装路径。"""
    return Path(os.path.relpath(path, output)).as_posix()


def project_template():
    """@brief 只借用原厂公开的单核工程格式。部分 EVT 的 wvproj 不是 JSON，不能直接改写。"""
    lock = sdk_lock("V006")
    archive = ROOT / ".cache" / (lock["WCH_LABEL"] + ".zip")
    if not archive.exists():
        from fetch import prepare
        prepare("WCH", lock)
    require(hashlib.sha256(archive.read_bytes()).hexdigest() == lock["WCH_SHA"], "MRS 工程模板摘要不符")
    with zipfile.ZipFile(archive) as z:
        data = z.read(lock["WCH_ROOT"] + "/GPIO/GPIO_Toggle/GPIO_Toggle.wvproj")
    return json.loads(data.decode("utf-8-sig"))


def chip(board):
    """@brief 读取本机 MRS3 已安装的烧录和 SVD 描述。只取元数据，不执行下载命令。"""
    from fetch import MRS_ROOT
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


def compile_options(commands, board, image):
    """@brief 所有编译单元的目标选项必须一致，拒绝把不同官方测试的宏合并进同一个工程。"""
    options = set()
    for item in commands:
        cmd = item["command"]
        flags = tuple(re.findall(r" -D([\w=]+)", cmd))
        includes = tuple(Path(a or b).resolve() for a, b in
                         re.findall(r'(?: -I ?| -isystem )(?:"([^"]+)"|(\S+))', cmd))
        isa, calling = abi(board, image.integer)
        require(f" -march={isa} " in cmd and f" -mabi={calling} " in cmd, "MRS 目标 ABI 不一致")
        options.add((flags, includes))
    require(len(options) == 1, "MRS 只导出普通示例或独立的 API 测试，请分开构建")
    symbols, includes = options.pop()
    require("WCH_BOARD_ID=" + board.name in symbols and "TX_INCLUDE_USER_DEFINE_FILE" in symbols,
            "MRS 缺少目标或 ThreadX 宏")
    port_paths = {p for p in includes if p.is_relative_to(board.port_dir)}
    require(port_paths == {board.port_dir, board.arch_dir}, "青稞端口头文件路径不匹配，请重新配置并构建后再导出")
    require(all(p.is_dir() for p in includes), "MRS 头文件目录缺失")
    return list(symbols), includes


def source_groups(directory, output, sources):
    """@brief 生成的启动和时钟代码放在工程内。其余源码链接到原目录并排除无关单元。"""
    generated = output / "Generated"
    generated.mkdir(parents=True, exist_ok=True)
    copied = {p for p in sources if p.parent == directory / "device"}
    require(directory / "device/startup.S" in copied, "缺少启动汇编")
    for path in (*sorted(copied), directory / "device/Link.ld", directory / "device/wch_device.h",
                 directory / "firmware_versions.h"):
        shutil.copyfile(path, generated / path.name)
    groups, excluded = [], []
    for i, src in enumerate(sorted({p.parent for p in sources - copied})):
        label = f"{src.name}_{i}"
        groups.append(dict(name=label, location=relative(src, output)))
        for path in sorted(src.iterdir()):
            if path not in sources and (path.is_dir() or path.suffix.lower() in {".c", ".s", ".cpp", ".cc"}):
                excluded.append(PROJECT + label + "/" + path.name)
    return groups, excluded


def generate(directory, board):
    """@brief 每个构建目录只生成一个单核项目。导出后只用 MRS 打开 .wvproj 即可。"""
    directory = directory.resolve()
    image = Image(directory, "single", target=board)
    image.verify()
    commands = json.loads((directory / "compile_commands.json").read_bytes())
    sources = {Path(c["file"]).resolve() for c in commands}
    require(board.arch_dir / "context.S" in sources and board.port_dir / "dispatch.c" in sources,
            "端口目录已调整，请重新配置并构建后再导出")
    symbols, paths = compile_options(commands, board, image)
    require(len(sources) == len(commands) and all(p.is_file() for p in sources), "编译清单有重复项或丢失的文件")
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
    basic["linkedFolders"], config["excludeResources"] = source_groups(directory, output, sources)
    includes = list(dict.fromkeys(PROJECT + ("Generated" if p in (directory, directory / "device")
                                             else relative(p, output)) for p in paths))
    for kind in ("assembler", "ccompiler"):
        config[kind]["preprocessor"]["defined_symbols"] = symbols
        config[kind]["includes"]["include_paths"] = includes
    config["ccompiler"]["optimization"]["language_standard"] = "gnu11"
    config["optimization"]["level"] = "size"
    march, _ = abi(board, image.integer)
    base = march.split("_")[0]
    fp = "none" if image.integer else "single"
    config["riscvTargetProcessor"].update(
        architecture=base[:5], multiply_extension="m" in base, atomic_extension="a" in base,
        multiplication_subset_of_the_M_extension="zmmul" in march, compressed_extension=True,
        extra_compressed_extension=False, bit_extension=False, floating_point=fp,
        integer_ABI="ilp32e" if base.startswith("rv32e") else "ilp32", floating_point_ABI=fp,
        small_data_limit=0, save_restore=False, other_target_flags="")
    for kind in ("clinker", "cpplinker"):
        config[kind]["general"]["scriptFiles"] = [PROJECT + "Generated/Link.ld"]
        misc = config[kind]["miscellaneous"]
        flags = "-Wl,--wrap=_sbrk,--undefined=wch_firmware,--undefined=wch_tick_config"
        if image.user_tests:
            # 与 single_user_attach_tests 一致，确保探针真正接管中断和系统调用。
            flags += ",--wrap=wch_irq_dispatch,--wrap=wch_user_dispatch"
        misc.update(use_wch_printf=False, other_linker_flags=flags)
        if board.sdk == "CH564":
            misc["other_objects"] = [PROJECT + relative(board.evt / "Flashlib/libISP564.a", output)]
    chain = "${WCH:Toolchain:GCC" + str(board.gcc) + "}"
    config["component_toolchain"] = chain
    proj["flashConfig"].update(mcutype=flash["type"], address=flash["flash_address"],
                               target_path=f"obj\\{name}.hex", erase=False,
                               debug_interface_mode="1-wire serial" if board.sdk in ONE_WIRE
                               else "2-wires serial")
    debug = proj["debugConfigurations"]
    debug["gdbCfg"].update(executable=chain, commands=["set mem inaccessible-by-default off",
                                         "set architecture riscv:rv32", "set remotetimeout unlimited"])
    debug["svdpath"] = svd
    debug["reserve"].update(PROGRAM_NAME=f"obj/{name}.elf", PROJECT_ATTR=name)
    project = output / (name + ".wvproj")
    project.write_text(json.dumps(proj, indent=2, ensure_ascii=False) + "\n", encoding="utf8")
    print(board.name, len(sources), "个源文件", relative(project, ROOT))
    return project
